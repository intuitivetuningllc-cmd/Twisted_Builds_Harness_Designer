// SPDX-License-Identifier: GPL-3.0-or-later
#include "diagnostics/LocalDiagnostics.h"
#include "print/PdfExport.h"
#include "model/DrawingZones.h"
#include "ui/DrawingFrame.h"

#include "SelectionModel.h"
#include "bom/BomCsv.h"
#include "bom/BuildSheets.h"
#include "calc/WireLength.h"
#include "calc/Protection.h"
#include "calc/LabelFit.h"
#include "model/Library.h"
#include "layout/LayoutScene.h"
#include "layout/LayoutItems.h"
#include "model/Queries.h"
#include "schematic/SchematicScene.h"
#include "ui/Format.h"
#include "ui/LabelText.h"
#include "ui/WireColors.h"
#include "ui/properties/PanelWidgets.h"
#include "ui/theme/Theme.h"

#include <QCoreApplication>
#include <QDate>
#include <QFontMetricsF>
#include <QJsonArray>
#include <QLocale>
#include <QPainter>
#include <QPdfWriter>
#include <QTextLayout>
#include <QTextOption>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>

namespace tbh::app {

namespace {

class Tr
{
    Q_DECLARE_TR_FUNCTIONS(PdfExport)
};

// Device units are 1/1200 inch; sizes below are given in points (1/72 inch) through pt().
constexpr int kResolution = 1200;
constexpr qreal pt(qreal points) { return points * kResolution / 72.0; }

const QColor kInk(0x1d, 0x20, 0x24);
const QColor kGrid(0xa0, 0xa4, 0xaa);
const QColor kCaption(0x5f, 0x64, 0x6b);
const QColor kHeaderFill(0xe4, 0xe6, 0xe9);
const QColor kStripeFill(0xf4, 0xf5, 0xf6);

QFont font(qreal points, bool bold = false)
{
    QFont f;
    f.setPointSizeF(points);
    f.setBold(bold);
    return f;
}

// Scenes drawn on paper: no grid, plain white.
class PrintSchematicScene : public SchematicScene
{
public:
    using SchematicScene::SchematicScene;

protected:
    void drawBackground(QPainter *painter, const QRectF &rect) override {
        painter->fillRect(rect, Qt::white);
        if (const auto grid = sceneWorkspaceGrid(*this))
            paintWorkspaceGridLines(painter, *grid, rect, QColor(210, 216, 222));
    }
    void drawForeground(QPainter *painter, const QRectF &rect) override {
        SchematicScene::drawForeground(painter,rect);
    }
};

class PrintLayoutScene : public LayoutScene
{
public:
    using LayoutScene::LayoutScene;

protected:
    void drawBackground(QPainter *painter, const QRectF &rect) override {
        painter->fillRect(rect, Qt::white);
        if (const auto grid = sceneWorkspaceGrid(*this))
            paintWorkspaceGridLines(painter, *grid, rect, QColor(210, 216, 222));
    }
    void drawForeground(QPainter *, const QRectF &) override {}
};

// ---- Tables -------------------------------------------------------------------------

struct Column
{
    QString header;
    qreal weight; // share of the table width
    Qt::Alignment align = Qt::AlignLeft;
};

struct Cell
{
    QString text;
    QString wireColor;   // base color: draws a swatch before the text
    QString wireStripe;
    bool checkbox = false;
    bool literalLabel = false; // one hard line or a report-only continuation
};

Cell textCell(const QString &text)
{
    Cell cell;
    cell.text = text;
    return cell;
}

Cell checkboxCell()
{
    Cell cell;
    cell.checkbox = true;
    return cell;
}

QString colorText(const QString &base, const QString &stripe)
{
    return stripe.isEmpty() ? base : QStringLiteral("%1/%2").arg(base, stripe);
}

// Color code text with a swatch of the wire color in front.
Cell colorCell(const QString &base, const QString &stripe)
{
    Cell cell;
    cell.text = colorText(base, stripe);
    cell.wireColor = base;
    cell.wireStripe = stripe;
    return cell;
}

struct TableBlock
{
    QString heading; // drawn above the table; empty = none
    std::vector<Column> columns;
    std::vector<std::vector<Cell>> rows;
};

// Part of a block on one sheet.
struct BlockSlice
{
    const TableBlock *block;
    size_t firstRow;
    size_t rowCount;
    bool continued; // the block started on an earlier sheet
};

// Title block: a name row and three rows of two fields.
constexpr qreal kTitleNameHeight = pt(26);
constexpr qreal kTitleRowHeight = pt(20);
constexpr qreal kTitleBlockHeight = kTitleNameHeight + 3 * kTitleRowHeight;

constexpr qreal kRowHeight = pt(14);
constexpr qreal kHeadingHeight = pt(20);
constexpr qreal kBlockGap = pt(12);

qreal fixedHeight(const TableBlock &block)
{
    return (block.heading.isEmpty() ? 0 : kHeadingHeight) + kRowHeight;
}

// Flows blocks down sheets of `height`. A block that does not fit in what is left of a
// sheet moves to the next one if it fits there whole; otherwise it is split, and each part
// repeats its heading and column headers.
std::vector<std::vector<BlockSlice>> paginate(const std::vector<TableBlock> &blocks, qreal height)
{
    std::vector<std::vector<BlockSlice>> sheets(1);
    qreal y = 0;
    auto newSheet = [&] {
        sheets.emplace_back();
        y = 0;
    };
    for (const TableBlock &block : blocks) {
        const qreal fixed = fixedHeight(block);
        size_t row = 0;
        bool continued = false;
        while (true) {
            const size_t left = block.rows.size() - row;
            const qreal gap = sheets.back().empty() ? 0 : kBlockGap;
            const qreal room = height - y - gap - fixed;
            size_t fit = room > 0 ? size_t(room / kRowHeight) : 0;
            if (!sheets.back().empty() && fit < left && (fixed + qreal(left) * kRowHeight <= height || fit == 0)) {
                newSheet();
                continue;
            }
            fit = std::max<size_t>(fit, 1); // a sheet too small for one row still makes progress
            const size_t take = std::min(fit, left);
            sheets.back().push_back({&block, row, take, continued});
            y += gap + fixed + qreal(take) * kRowHeight;
            row += take;
            if (row >= block.rows.size())
                break;
            newSheet();
            continued = true;
        }
    }
    return sheets;
}

void drawSwatch(QPainter &p, const QRectF &box, const QString &base, const QString &stripe)
{
    const QColor fill = wireColor(base);
    if (!fill.isValid())
        return;
    p.setPen(QPen(kInk, pt(0.5)));
    p.setBrush(fill);
    p.drawRect(box);
    const QColor band = wireColor(stripe);
    if (band.isValid()) {
        p.setPen(Qt::NoPen);
        p.setBrush(band);
        p.drawRect(QRectF(box.left(), box.center().y() - box.height() / 6, box.width(), box.height() / 3));
    }
}

// Returns the height used.
qreal drawSlice(QPainter &p, const BlockSlice &slice, const QRectF &area)
{
    const TableBlock &block = *slice.block;
    qreal y = area.top();
    if (!block.heading.isEmpty()) {
        p.setFont(font(10, true));
        p.setPen(kInk);
        const QString heading = slice.continued ? Tr::tr("%1 (continued)").arg(block.heading) : block.heading;
        p.drawText(QRectF(area.left(), y, area.width(), kHeadingHeight), Qt::AlignLeft | Qt::AlignVCenter, heading);
        y += kHeadingHeight;
    }

    qreal totalWeight = 0;
    for (const Column &c : block.columns)
        totalWeight += c.weight;
    std::vector<qreal> xs{area.left()};
    for (const Column &c : block.columns)
        xs.push_back(xs.back() + area.width() * c.weight / totalWeight);

    const qreal pad = pt(3);
    auto drawRow = [&](qreal top, const std::vector<Cell> &cells, bool header, bool shaded) {
        const QRectF rowRect(area.left(), top, area.width(), kRowHeight);
        if (header || shaded)
            p.fillRect(rowRect, header ? kHeaderFill : kStripeFill);
        p.setFont(font(8, header));
        const QFontMetricsF metrics(p.font(), p.device());
        for (size_t c = 0; c < block.columns.size(); ++c) {
            QRectF box(xs[c] + pad, top, xs[c + 1] - xs[c] - 2 * pad, kRowHeight);
            const Cell &cell = cells[c];
            if (cell.checkbox) {
                const qreal side = pt(7);
                p.setPen(QPen(kInk, pt(0.6)));
                p.setBrush(Qt::NoBrush);
                p.drawRect(QRectF(box.center().x() - side / 2, box.center().y() - side / 2, side, side));
                continue;
            }
            if (!cell.wireColor.isEmpty() && wireColor(cell.wireColor).isValid()) {
                const QRectF swatch(box.left(), box.center().y() - pt(3.5), pt(14), pt(7));
                drawSwatch(p, swatch, cell.wireColor, cell.wireStripe);
                box.setLeft(swatch.right() + pt(4));
            }
            p.setPen(kInk);
            const Qt::Alignment align = header ? Qt::AlignLeft : block.columns[c].align;
            if (cell.literalLabel) {
                QTextOption option(align | Qt::AlignVCenter | Qt::AlignAbsolute);
                option.setWrapMode(QTextOption::NoWrap);
                option.setFlags(QTextOption::IncludeTrailingSpaces);
                option.setTabStopDistance(metrics.horizontalAdvance(QStringLiteral("    ")));
                p.drawText(box, cell.text, option);
            } else {
                p.drawText(box, int(align | Qt::AlignVCenter), metrics.elidedText(cell.text, Qt::ElideRight, box.width()));
            }
        }
        p.setPen(QPen(kGrid, pt(0.4)));
        p.drawLine(rowRect.bottomLeft(), rowRect.bottomRight());
    };

    std::vector<Cell> header;
    for (const Column &c : block.columns)
        header.push_back(textCell(c.header));
    const qreal tableTop = y;
    drawRow(y, header, true, false);
    y += kRowHeight;
    for (size_t r = 0; r < slice.rowCount; ++r) {
        const size_t index = slice.firstRow + r;
        drawRow(y, block.rows[index], false, index % 2 == 1);
        y += kRowHeight;
    }
    p.setPen(QPen(kGrid, pt(0.4)));
    p.setBrush(Qt::NoBrush);
    for (const qreal x : xs)
        p.drawLine(QPointF(x, tableTop), QPointF(x, y));
    p.drawLine(QPointF(area.left(), tableTop), QPointF(area.right(), tableTop));
    return y - area.top();
}

// ---- Sheet content ------------------------------------------------------------------

TableBlock cutListBlock(const Harness &harness, const Library &library)
{
    const Units units = harness.info.units;
    TableBlock block;
    block.columns = {{Tr::tr("Cut"), 0.5, Qt::AlignCenter},  {Tr::tr("#"), 0.5, Qt::AlignRight},
                     {Tr::tr("Circuit ID"), 0.8},            {Tr::tr("Wire"), 1.7},
                     {Tr::tr("Gauge"), 1.0},
                     {Tr::tr("Color"), 1.7},                 {Tr::tr("Type"), 1.0},
                     {Tr::tr("Cable"), 1.2},
                     {Tr::tr("Cut length"), 1.2, Qt::AlignRight}, {Tr::tr("From"), 2.4},
                     {Tr::tr("To"), 2.4},                    {Tr::tr("Note"), 1.3}};
    const auto lines = bom::cutListInCuttingOrder(bom::buildBom(harness, library).cutList);
    int number = 0;
    for (const bom::CutLine &c : lines) {
        const QString note = !c.cutMm ? Tr::tr("Not routed") : (c.overridden ? Tr::tr("Manual length") : QString());
        block.rows.push_back({checkboxCell(),
                              textCell(QString::number(++number)),
                              textCell(c.circuitId),
                              textCell(c.name),
                              textCell(gaugeText(c.gauge)),
                              colorCell(c.baseColor, c.stripeColor),
                              textCell(c.wireTypeName),
                              textCell(bom::cutLineCableText(c)),
                              textCell(c.cutMm ? formatLength(*c.cutMm, units) : QStringLiteral("—")),
                              textCell(c.endA),
                              textCell(c.endB),
                              textCell(note)});
    }
    return block;
}

std::vector<TableBlock> lengthReviewBlocks(const Harness &harness, const Library &library)
{
    const auto bom = bom::buildBom(harness, library);
    const auto units = harness.info.units;
    TableBlock cuts;
    cuts.heading = Tr::tr("Cut length components (%1)").arg(unitsSymbol(units));
    cuts.columns = {{Tr::tr("Circuit"),1.3},{Tr::tr("Base"),1},{Tr::tr("Adder"),1},{Tr::tr("Twist/lay"),1},
        {Tr::tr("Ends"),1},{Tr::tr("Service"),1},{Tr::tr("Round"),1},{Tr::tr("Cut length"),1.2},{Tr::tr("Basis"),2.0}};
    for (const auto &cut : bom.cutList) {
        const auto component = [&](double mm) { return textCell(cut.cutMm && !cut.overridden ? formatLength(mm,units) : QString()); };
        QString basis = !cut.cutMm ? Tr::tr("Not routed") : cut.overridden ? Tr::tr("Manual length")
            : cut.geometricLayUsed ? Tr::tr("Geometric lay") : Tr::tr("Flat allowances");
        if (cut.layFallback && !cut.overridden) basis += Tr::tr(" / flat fallback");
        cuts.rows.push_back({textCell(cut.circuitId),component(cut.baseMm),component(cut.cutAdderMm),component(cut.twistMm),
            component(cut.endAllowanceMm),component(cut.serviceLoopMm),component(cut.roundingMm),
            textCell(cut.cutMm ? formatLength(*cut.cutMm,units) : QString()),textCell(basis)});
    }
    TableBlock purchase;
    purchase.heading = Tr::tr("Wire purchasing (%1)").arg(unitsSymbol(units));
    purchase.columns = {{Tr::tr("Wire type"),2},{Tr::tr("Color"),1.2},{Tr::tr("Gauge"),1},{Tr::tr("Pieces"),0.8},
        {Tr::tr("Cut length"),1.4},{Tr::tr("Purchase waste"),1.5},{Tr::tr("Purchase length"),1.5}};
    for (const auto &wire : bom.wires)
        purchase.rows.push_back({textCell(wire.wireTypeName),colorCell(wire.baseColor,wire.stripeColor),textCell(gaugeText(wire.gauge)),
            textCell(QString::number(wire.pieces)),textCell(formatLength(wire.lengthMm,units)),
            textCell(formatLength(wire.lengthWithWasteMm-wire.lengthMm,units)),textCell(formatLength(wire.lengthWithWasteMm,units))});
    std::vector<TableBlock> blocks;
    if (!cuts.rows.empty()) blocks.push_back(std::move(cuts));
    if (!purchase.rows.empty()) blocks.push_back(std::move(purchase));
    return blocks;
}

// One row per cable: what it is, its wires by circuit id, the twist and the run its wires
// share (where the jacket or braid goes). Empty without cables.
std::vector<TableBlock> cableBlocks(const Harness &harness)
{
    if (harness.cables.empty())
        return {};
    const Units units = harness.info.units;
    const calc::LayoutGraph graph(harness);
    TableBlock block;
    block.heading = Tr::tr("Cables");
    block.columns = {{Tr::tr("Cable"), 0.9},       {Tr::tr("Kind"), 2.0},          {Tr::tr("Part number"), 1.6},
                     {Tr::tr("Wires"), 2.4},       {Tr::tr("Shield"), 0.9},        {Tr::tr("One twist every"), 1.2},
                     {Tr::tr("Run length"), 1.2, Qt::AlignRight}};
    auto circuitOf = [&](const QString &wireId) {
        const auto it = std::find_if(harness.wires.begin(), harness.wires.end(),
                                     [&](const Wire &w) { return w.id == wireId; });
        return it == harness.wires.end() ? QString() : (it->circuitId.isEmpty() ? it->name : it->circuitId);
    };
    for (const Cable &c : harness.cables) {
        QStringList kind;
        if (c.twisted)
            kind << Tr::tr("twisted");
        if (c.shielded())
            kind << Tr::tr("shielded");
        kind << (c.source == CableSource::Bought ? Tr::tr("bought") : Tr::tr("built"));
        QStringList wires;
        for (const QString &id : c.wireIds)
            wires << circuitOf(id);
        const QString partNumber = c.source == CableSource::Bought ? c.partNumber : c.shieldPartNumber;
        const auto run = calc::cableRunLengthMm(graph, harness, c);
        block.rows.push_back({textCell(c.label), textCell(kind.join(QStringLiteral(", "))), textCell(partNumber),
                              textCell(wires.join(QStringLiteral(", "))),
                              textCell(c.shielded() ? circuitOf(c.shieldWireId) : QStringLiteral("—")),
                              textCell(c.twisted && c.layLengthMm ? formatLength(*c.layLengthMm, units)
                                                                  : QStringLiteral("—")),
                              textCell(run ? formatLength(*run, units) : Tr::tr("Not routed"))});
    }
    return {block};
}

std::vector<TableBlock> pinoutBlocks(const Harness &harness, const QPaintDevice *device, qreal width)
{
    const std::vector<Column> columns = {{Tr::tr("Pin"), 0.7},    {Tr::tr("Circuit"), 2.0},
                                         {Tr::tr("Circuit ID"), 0.8}, {Tr::tr("Wire"), 1.7},
                                         {Tr::tr("Color"), 1.7},  {Tr::tr("Gauge"), 1.0},   {Tr::tr("Cable"), 0.9},
                                         {Tr::tr("Goes to"), 2.6}};
    std::vector<TableBlock> blocks;
    for (const bom::PinoutTable &table : bom::pinoutTables(harness)) {
        TableBlock block;
        QStringList heading{table.title};
        if (!table.partNumber.isEmpty())
            heading << table.partNumber;
        if (!table.description.isEmpty())
            heading << table.description;
        if (!table.backshellPartNumber.isEmpty())
            heading << Tr::tr("backshell %1").arg(table.backshellPartNumber);
        if (!table.strainReliefPartNumber.isEmpty())
            heading << Tr::tr("strain relief %1").arg(table.strainReliefPartNumber);
        block.heading = heading.join(QStringLiteral(" — "));
        block.columns = columns;
        const bool hasFactoryFunctions = std::any_of(table.rows.begin(), table.rows.end(), [](const auto &row) {
            return !row.baseFunction.isEmpty();
        });
        qreal functionWidth = 0;
        if (hasFactoryFunctions) {
            block.columns.insert(block.columns.begin() + 1, {Tr::tr("Factory function"), 3.0});
            block.columns[3].weight = 1.15; // Keep the Circuit ID header readable with the added column.
            qreal totalWeight = 0;
            for (const auto &column : block.columns)
                totalWeight += column.weight;
            functionWidth = width * block.columns[1].weight / totalWeight - pt(6);
        }
        for (const bom::PinoutRow &r : table.rows) {
            std::vector<Cell> row;
            if (r.wireId.isEmpty()) {
                row = {textCell(r.pin), textCell(r.circuit), Cell(), textCell(QStringLiteral("—")), Cell(), Cell(),
                                      Cell(), textCell(!r.cavityPlug ? Tr::tr("Empty")
                                               : r.plugPartNumber.isEmpty()
                                                   ? Tr::tr("Cavity plug")
                                                   : Tr::tr("Cavity plug %1").arg(r.plugPartNumber))};
            } else {
                row = {textCell(r.pin), textCell(r.circuit), textCell(r.circuitId), textCell(r.wireName),
                       colorCell(r.baseColor, r.stripeColor),
                       textCell(gaugeText(r.gauge)),
                       textCell(r.shield && !r.cables.isEmpty() ? Tr::tr("%1 shield").arg(r.cables.front())
                               : r.cables.join(QStringLiteral(", "))),
                       textCell(r.otherEnd)};
            }
            if (!hasFactoryFunctions) {
                block.rows.push_back(std::move(row));
                continue;
            }
            // Retain full factory names in the printed pinout, including names
            // too long for one fixed-height table row.
            QStringList lines;
            for (const auto &hardLine : r.baseFunction.split(u'\n', Qt::KeepEmptyParts)) {
                if (hardLine.isEmpty()) {
                    lines.append(QString());
                    continue;
                }
                QTextLayout layout(hardLine, font(8), device);
                QTextOption option(Qt::AlignLeft | Qt::AlignAbsolute);
                option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
                layout.setTextOption(option);
                layout.beginLayout();
                while (true) {
                    auto line = layout.createLine();
                    if (!line.isValid()) break;
                    line.setLineWidth(std::max<qreal>(1, functionWidth));
                    lines.append(hardLine.mid(line.textStart(), line.textLength()));
                }
                layout.endLayout();
            }
            auto first = textCell(lines.takeFirst());
            first.literalLabel = true;
            row.insert(row.begin() + 1, std::move(first));
            block.rows.push_back(std::move(row));
            for (const auto &line : lines) {
                std::vector<Cell> continuation(block.columns.size());
                continuation[0] = textCell(r.pin);
                continuation[1] = textCell(line);
                continuation[1].literalLabel = true;
                block.rows.push_back(std::move(continuation));
            }
        }
        blocks.push_back(std::move(block));
    }
    return blocks;
}

QString unitsName(Units units)
{
    switch (units) {
    case Units::Inches:
        return Tr::tr("Inches");
    case Units::Millimeters:
        return Tr::tr("Millimeters");
    case Units::Centimeters:
        return Tr::tr("Centimeters");
    }
    return {};
}

std::vector<TableBlock> protectionBlocks(const Harness &harness, const Library &library,
                                        const QPaintDevice *device, qreal width, const PdfExportOptions &options)
{
    const QFontMetricsF metrics(font(8), device);
    const bool hasLayers = std::any_of(harness.layoutSegments.begin(), harness.layoutSegments.end(),
        [](const auto &s) { return !s.protectionLayers.empty(); });
    const bool hasSizedLabels = std::any_of(harness.accessories.begin(), harness.accessories.end(),
        [](const auto &a) { return a.kind == AccessoryKind::Label && a.extra.value(u"labelSizing").isObject(); });
    if (!hasLayers && !hasSizedLabels && !options.includeLengthAndSleeveReviews) return {}; // preserve layout of legacy print packages
    std::vector<TableBlock> blocks;
    const auto usage = calc::wiresBySegment(harness, calc::LayoutGraph(harness));
    const auto number = [](const QJsonValue &value) {
        return value.isDouble() ? QString::number(value.toDouble(), 'g', 10) : value.toString();
    };
    const auto unknown = Tr::tr("Unknown / not documented");
    const auto add = [&](TableBlock &block, const QString &label, QString text) {
        if (text.isEmpty()) text = unknown;
        // Split long source URLs, qualifiers and conditions into rows before pagination;
        // never elide a technical qualification or silently truncate a source reference.
        QString caption = label;
        while (!text.isEmpty()) {
            int n = int(text.size());
            const qreal usable = width * 0.79 - pt(8);
            while (n > 1 && metrics.horizontalAdvance(text.left(n)) > usable) n = std::max(1, n * 3 / 4);
            if (n < text.size()) {
                const int space = text.lastIndexOf(u' ', n);
                if (space > n / 2) n = space;
            }
            block.rows.push_back({textCell(caption), textCell(text.left(n))});
            caption.clear();
            text.remove(0, n);
            text = text.trimmed();
        }
    };
    const auto evidence = [&](TableBlock &block, const QString &id) {
        const auto record = std::find_if(library.catalogParts.begin(), library.catalogParts.end(),
            [&](const auto &p) { return catalogReference(p) == id; });
        if (record == library.catalogParts.end()) { add(block, Tr::tr("Thermal evidence"), unknown); return; }
        add(block, Tr::tr("Manufacturer / P/N"), record->value(u"manufacturer").toString() + u' ' + record->value(u"partNumber").toString());
        for (const auto &[key, caption] : {std::pair{QStringView(u"material"), Tr::tr("Material")},
                std::pair{QStringView(u"verification"), Tr::tr("Verification")},
                std::pair{QStringView(u"temperatureQualifier"), Tr::tr("Rating qualifier")}})
            add(block, caption, record->value(key).toString());
        add(block, Tr::tr("Service min / max (°C)"),
            (number(record->value(u"serviceMinC")).isEmpty() ? unknown : number(record->value(u"serviceMinC")))
                + QStringLiteral(" / ") + (number(record->value(u"serviceMaxC")).isEmpty() ? unknown : number(record->value(u"serviceMaxC"))));
        const auto tests = record->value(u"thermalTests").toArray();
        if (tests.isEmpty()) add(block, Tr::tr("Measured reduction"), unknown);
        for (const auto &v : tests) {
            const auto test = v.toObject();
            add(block, Tr::tr("Measured test"), Tr::tr("Signed reduction (°C): %1; source record index: %2")
                .arg(test.value(u"deltaC").isDouble() ? number(test.value(u"deltaC")) : unknown, number(test.value(u"sourceIndex"))));
            for (auto i = test.constBegin(); i != test.constEnd(); ++i)
                if (i.key() != u"deltaC" && i.key() != u"sourceIndex") add(block, i.key(), number(i.value()));
        }
        const auto sources = record->value(u"sources").toArray();
        for (int i = 0; i < sources.size(); ++i) {
            const auto s = sources.at(i).toObject();
            add(block, Tr::tr("Source index %1").arg(i), s.value(u"title").toString());
            for (const auto key : {QStringView(u"documentNumber"), QStringView(u"revision"), QStringView(u"publicationDate"),
                    QStringView(u"locator"), QStringView(u"url"), QStringView(u"currentUrl"), QStringView(u"status"), QStringView(u"notes")})
                if (s.value(key).isString()) add(block, key.toString(), s.value(key).toString());
            for (const auto &url : s.value(u"alternateUrls").toArray()) add(block, Tr::tr("Alternate source"), url.toString());
        }
    };
    const auto make = [&](const QString &heading) {
        TableBlock block; block.heading = heading; block.columns = {{Tr::tr("Field"), 1}, {Tr::tr("Design and source evidence"), 4}};
        return block;
    };
    for (const auto &segment : harness.layoutSegments) {
        const auto branch = layoutBranchLabel(harness, segment);
        const auto stack = calc::evaluateProtection(segment, library, calc::protectionBundleDiameter(harness, library, segment, usage.value(segment.id)),
                                                   harness.settings.sleevingDiameterMarginPercent,true);
        if (!segment.sleevingId.isEmpty()) {
            auto block = make(branch + Tr::tr(" — primary protection"));
            if (const auto *part = library.sleeving(segment.sleevingId)) add(block, Tr::tr("Assigned part"), part->family + u' ' + part->sizeLabel);
            add(block, Tr::tr("Installed coverage"), formatLength(segment.lengthMm, harness.info.units));
            if (options.includeLengthAndSleeveReviews) {
                const auto basis = calc::protectionBundleDiameter(harness,library,segment,usage.value(segment.id));
                add(block, basis.acceptedConstruction ? Tr::tr("Accepted layered estimate") : Tr::tr("Packed-area estimate only"),
                    QString::number(basis.diameterMm,'f',4) + QStringLiteral(" mm"));
                for (const auto &line : calc::constructionSleeveReview(segment,library,basis.diameterMm,basis.wireCount,
                    harness.settings.sleevingDiameterMarginPercent,harness.info.units).split(u'\n'))
                    add(block,Tr::tr("Assigned protection"),line);
                if (const auto *plan=options.constructionPreview; plan && plan->fingerprint==calc::constructionFingerprint(harness,library))
                    for (const auto &run : plan->runs) if (run.segmentIds.contains(segment.id)) {
                        add(block,Tr::tr("Current layered preview"),calc::constructionRunState(harness,library,*plan,run));
                        for (const auto &line : calc::constructionSleeveReview(segment,library,run.bareOdMm,int(run.wireIds.size()),
                            harness.settings.sleevingDiameterMarginPercent,harness.info.units).split(u'\n'))
                            add(block,Tr::tr("Proposed geometry"),line);
                    }
            }
            evidence(block, segment.sleevingId);
            blocks.push_back(std::move(block));
        }
        for (size_t i = 0; i < segment.protectionLayers.size(); ++i) {
            const auto &layer = segment.protectionLayers[i];
            const auto &fit = stack.layers[i];
            auto block = make(branch + Tr::tr(" — protection layer %1").arg(i + 1));
            add(block, Tr::tr("Coverage from A"), formatLength(fit.interval.startMm, harness.info.units) + QStringLiteral(" – ") + formatLength(fit.interval.endMm, harness.info.units));
            add(block, Tr::tr("Cut before waste"), fit.tapeQuantityUnknown && !layer.cutLengthOverrideMm ? unknown : formatLength(fit.cutLengthMm, harness.info.units));
            if (layer.cutLengthOverrideMm) add(block, Tr::tr("Manual cut reason"), layer.cutLengthReason);
            if (layer.tapeOverlapPercent) add(block, Tr::tr("Tape installation"), Tr::tr("%1% overlap; %2 / %3 anchor turns; %4 from measured end; %5 waste; ideal cylindrical estimate")
                .arg(*layer.tapeOverlapPercent).arg(layer.tapeStartTurns).arg(layer.tapeEndTurns)
                .arg(layer.tapeClockwise ? Tr::tr("clockwise") : Tr::tr("counterclockwise"),
                    layer.tapeWastePercent ? QString::number(*layer.tapeWastePercent) + u'%' : Tr::tr("project")));
            add(block, Tr::tr("Sizing guidance"), fit.sizingGuidance);
            if (const auto *part = library.sleeving(layer.sleevingId)) add(block, Tr::tr("Assigned part"), part->family + u' ' + part->sizeLabel);
            evidence(block, layer.sleevingId);
            blocks.push_back(std::move(block));
        }
    }
    for (const auto &a : harness.accessories) {
        if (a.kind != AccessoryKind::Label || !a.extra.value(u"labelSizing").isObject()) continue;
        // A fixed one-line heading cannot contain multiline text. Keep the
        // short heading and put each literal hard line on its own report row;
        // long lines continue into additional rows solely for page readability.
        auto block = make(Tr::tr("Label — %1").arg(a.partNumber.isEmpty()?Tr::tr("custom stock"):a.partNumber));
        QString caption=Tr::tr("Label text");
        const auto appendLine=[&](const QString &line){
            Cell cell=textCell(line);cell.literalLabel=true;
            block.rows.push_back({textCell(caption),std::move(cell)});
            caption.clear();
        };
        for(const auto &hardLine:normalizeLabelText(a.text).split(u'\n',Qt::KeepEmptyParts)){
            if(hardLine.isEmpty()){appendLine({});continue;}
            QTextLayout layout(hardLine,font(8),device);
            QTextOption option(Qt::AlignLeft|Qt::AlignAbsolute);
            option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
            option.setFlags(QTextOption::IncludeTrailingSpaces);
            option.setTabStopDistance(metrics.horizontalAdvance(QStringLiteral("    ")));
            layout.setTextOption(option);layout.beginLayout();
            while(true){
                auto line=layout.createLine();if(!line.isValid())break;
                line.setLineWidth(std::max<qreal>(1,width*0.8-pt(8)));
                appendLine(hardLine.mid(line.textStart(),line.textLength()));
            }
            layout.endLayout();
        }
        const auto sizing=a.extra.value(u"labelSizing").toObject();
        add(block, Tr::tr("Finished label"), formatLength(sizing.value(u"labelMm").toDouble(), harness.info.units));
        if(auto anchor=calc::storedLabelAnchor(a)){
            const auto connector=std::find_if(harness.connectors.begin(),harness.connectors.end(),[&](const auto &c){return c.id==anchor->connectorId;});
            add(block,Tr::tr("Connector reference"),connector!=harness.connectors.end()?connector->label:anchor->connectorId);
            add(block,Tr::tr("Nearest label edge"),formatLength(anchor->gapMm,harness.info.units));
            add(block,Tr::tr("Datum"),anchor->datumOffsetMm!=0?Tr::tr("Measured offset from layout endpoint %1").arg(formatLength(anchor->datumOffsetMm,harness.info.units)):Tr::tr("Layout endpoint; physical wire-exit reference unverified"));
        }
        if (!a.coverSleevingId.isEmpty()) {
            const bool reviewed=sizing.value(u"labelFitVersion").toInt()==1;
            add(block, reviewed?Tr::tr("Cover target coverage"):Tr::tr("Finished cover"), formatLength(a.coverLengthMm, harness.info.units));
            add(block, Tr::tr("Cover cut before waste"), formatLength(calc::labelCoverCutLength(a, library), harness.info.units));
            if(reviewed)if(const auto *r=catalogPartByReference(library,a.coverSleevingId)){
                const auto bounds=calc::labelCoverLengths(*r,a.coverLengthMm,sizing);
                if(bounds.installedMinimumMm&&bounds.installedMaximumMm)
                    add(block,bounds.conditional?Tr::tr("Conditional installed range"):Tr::tr("Reviewed installed range"),
                        formatLength(*bounds.installedMinimumMm,harness.info.units)+QStringLiteral(" - ")+formatLength(*bounds.installedMaximumMm,harness.info.units));
                else add(block,Tr::tr("Installed length range"),Tr::tr("Unknown; verify recovery and placement."));
            }
            evidence(block, a.coverSleevingId);
        }
        blocks.push_back(std::move(block));
    }
    return blocks;
}

struct Sheet
{
    QString title;
    QString subtitle;
    std::function<void(QPainter &, const QRectF &)> paint;
};

// The drawing is fitted to its actual contents, independent of the virtual grid.
QRectF visibleItemsRect(const QGraphicsScene &scene)
{
    return drawingContentBounds(scene);
}

qreal sceneScale(const QRectF &source, const QRectF &area)
{
    return std::min(area.width() / source.width(), area.height() / source.height());
}

void drawSceneRegion(QPainter &p, QGraphicsScene &scene, const QRectF &area, const QRectF &source)
{
    const qreal scale = sceneScale(source, area);
    const QSizeF size = source.size() * scale;
    const QRectF target(area.center() - QPointF(size.width() / 2, size.height() / 2), size);
    p.save();
    p.setClipRect(area);
    scene.render(&p, target, source, Qt::KeepAspectRatio);
    p.restore();
}

void drawScene(QPainter &p, QGraphicsScene &scene, const QRectF &area, const QString &emptyText)
{
    const QRectF items = visibleItemsRect(scene);
    if (items.isEmpty()) {
        p.setFont(font(10));
        p.setPen(kCaption);
        p.drawText(area, Qt::AlignCenter, emptyText);
        return;
    }
    drawSceneRegion(p, scene, area, items.adjusted(-10, -10, 10, 10));
}

// Use the same scene geometry on overlapping detail sheets at an 8 pt minimum
// for the smallest essential 10-scene-pixel text. Empty tiles are omitted.
std::vector<QRectF> detailRegions(const QGraphicsScene &scene, const QRectF &area)
{
    const QRectF bounds = visibleItemsRect(scene).adjusted(-10, -10, 10, 10);
    if (bounds.width() <= 20 || bounds.height() <= 20) return {};
    constexpr qreal minimumScale = pt(8) / 10;
    if (sceneScale(bounds, area) >= minimumScale) return {};
    const QSizeF tile(area.width() / minimumScale, area.height() / minimumScale);
    const qreal dx = tile.width() * 0.85, dy = tile.height() * 0.85;
    std::vector<QRectF> details;
    const int columns = std::max(1, int(std::ceil((bounds.width() - tile.width()) / dx)) + 1);
    const int rows = std::max(1, int(std::ceil((bounds.height() - tile.height()) / dy)) + 1);
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column) {
            const qreal x = std::min(bounds.left() + column * dx, std::max(bounds.left(), bounds.right() - tile.width()));
            const qreal y = std::min(bounds.top() + row * dy, std::max(bounds.top(), bounds.bottom() - tile.height()));
            const QRectF region(QPointF(x, y), tile);
            if (!scene.items(region, Qt::IntersectsItemShape).isEmpty())
                details.push_back(region);
        }
    }
    // If the overlap is narrower than a dimension, ensure a complete copy on
    // a detail at the same scale. A partial duplicate can then be safely omitted.
    for (auto *item : scene.items()) {
        if (!item->isVisible() || item->type() != LayoutSegmentItemType) continue;
        const auto *segment = static_cast<LayoutSegmentItem *>(item);
        const auto label = segment->mapRectToScene(segment->labelRect()).adjusted(-1,-1,1,1);
        if (label.width() > tile.width() || label.height() > tile.height()) continue;
        if (std::none_of(details.begin(),details.end(),[&](const auto &region) { return region.contains(label); })) {
            QRectF extra(QPointF(),tile);
            extra.moveCenter(label.center());
            details.push_back(extra);
        }
    }
    return details;
}

void drawDetail(QPainter &p, QGraphicsScene &scene, const QRectF &area, const QRectF &region,
                const std::vector<QRectF> &details)
{
    std::vector<LayoutSegmentItem *> hidden;
    for (auto *item : scene.items(region)) {
        if (item->type() != LayoutSegmentItemType) continue;
        auto *segment = static_cast<LayoutSegmentItem *>(item);
        const auto label = segment->mapRectToScene(segment->labelRect()).adjusted(-1,-1,1,1);
        if (region.contains(label)) continue;
        if (std::any_of(details.begin(),details.end(),[&](const auto &other) { return other.contains(label); })) {
            segment->setCaptionVisible(false);
            hidden.push_back(segment);
        }
    }
    drawSceneRegion(p,scene,area,region);
    for (auto *segment : hidden) segment->setCaptionVisible(true);
}

// Move dimension captions off a node or previously positioned caption. The
// displacement is confined to the print scene and does not change any length.
void separateLayoutCaptions(LayoutScene &scene)
{
    std::vector<QRectF> occupied;
    std::vector<LayoutSegmentItem *> segments;
    for (auto *item : scene.items()) {
        if (item->type() == LayoutSegmentItemType) {
            auto *segment = static_cast<LayoutSegmentItem *>(item);
            segment->setCaptionOffset(0);
            segments.push_back(segment);
        } else if (item->isVisible()) {
            occupied.push_back(item->sceneBoundingRect());
        }
    }
    std::sort(segments.begin(), segments.end(), [](auto *a, auto *b) { return a->id() < b->id(); });
    for (auto *segment : segments) {
        if (!segment->isVisible()) continue;
        auto intersects = [&](const QRectF &r) {
            return std::any_of(occupied.begin(), occupied.end(), [&](const QRectF &other) {
                return other.intersects(r.adjusted(-2, -2, 2, 2));
            });
        };
        qreal offset = 0;
        while (intersects(segment->labelRect())) {
            offset = offset <= 0 ? -offset + 23 : -offset;
            segment->setCaptionOffset(offset);
        }
        occupied.push_back(segment->labelRect());
    }
}

// Every schematic sheet in a row, at one scale, each under its name and in a thin frame.
void drawSheetsSideBySide(QPainter &p, SchematicScene &scene, const QRectF &area)
{
    struct Part
    {
        QString id;
        QString name;
        QRectF rect; // scene rect of the sheet's items
    };
    const Schematic &schematic = scene.model()->harness().schematic;
    std::vector<Part> parts;
    for (int i = 0; i < int(schematic.sheets.size()); ++i) {
        scene.setCurrentSheet(schematic.sheets[size_t(i)].id);
        const QRectF rect = visibleItemsRect(scene);
        if (!rect.isEmpty())
            parts.push_back({schematic.sheets[size_t(i)].id, sheetDisplayName(schematic, i), rect.adjusted(-10, -10, 10, 10)});
    }
    if (parts.empty()) {
        p.setFont(font(10));
        p.setPen(kCaption);
        p.drawText(area, Qt::AlignCenter, Tr::tr("Nothing is placed on the schematic yet."));
        return;
    }
    constexpr qreal kGap = 120; // scene units between sheets
    const qreal labelHeight = pt(14);
    qreal width = kGap * qreal(parts.size() - 1);
    qreal height = 0;
    for (const Part &part : parts) {
        width += part.rect.width();
        height = std::max(height, part.rect.height());
    }
    const qreal scale = std::min(area.width() / width, (area.height() - labelHeight) / height);
    qreal x = area.left() + (area.width() - width * scale) / 2;
    const qreal y = area.top() + labelHeight;
    for (const Part &part : parts) {
        const QRectF target(x, y, part.rect.width() * scale, part.rect.height() * scale);
        scene.setCurrentSheet(part.id);
        scene.render(&p, target, part.rect, Qt::KeepAspectRatio);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(kCaption, pt(0.5)));
        p.drawRect(target);
        p.setFont(font(8, true));
        p.setPen(kInk);
        p.drawText(QRectF(target.left(), area.top(), std::max(target.width(), pt(120)), labelHeight),
                   Qt::AlignLeft | Qt::AlignVCenter, part.name);
        x += (part.rect.width() + kGap) * scale;
    }
}

// Bottom-right title block. Returns its rectangle.
QRectF drawTitleBlock(QPainter &p, const QRectF &frame, const HarnessInfo &info, int sheet, int sheets)
{
    const qreal width = std::min(pt(320), frame.width() * 0.6);
    const qreal nameHeight = kTitleNameHeight;
    const qreal rowHeight = kTitleRowHeight;
    const QRectF box(frame.right() - width, frame.bottom() - nameHeight - 3 * rowHeight, width,
                     nameHeight + 3 * rowHeight);
    p.setBrush(Qt::white);
    p.setPen(QPen(kInk, pt(0.8)));
    p.drawRect(box);

    auto field = [&](const QRectF &cell, const QString &caption, const QString &value, qreal size, bool bold) {
        p.setPen(QPen(kInk, pt(0.5)));
        p.setBrush(Qt::NoBrush);
        p.drawRect(cell);
        const QRectF inner = cell.adjusted(pt(3), pt(1.5), -pt(3), -pt(2));
        p.setFont(font(5.5));
        p.setPen(kCaption);
        p.drawText(inner, Qt::AlignLeft | Qt::AlignTop, caption);
        p.setFont(font(size, bold));
        p.setPen(kInk);
        const QFontMetricsF metrics(p.font(), p.device());
        p.drawText(inner, Qt::AlignLeft | Qt::AlignBottom, metrics.elidedText(value, Qt::ElideRight, inner.width()));
    };
    const qreal half = width / 2;
    field(QRectF(box.left(), box.top(), width, nameHeight), Tr::tr("Harness"), info.name, 11, true);
    const QString rows[3][4] = {
        {Tr::tr("Part number"), info.partNumber, Tr::tr("Revision"), info.revision},
        {Tr::tr("Drawn by"), info.author, Tr::tr("Date"), QLocale().toString(QDate::currentDate(), QLocale::ShortFormat)},
        {Tr::tr("Units"), unitsName(info.units), Tr::tr("Sheet"), Tr::tr("%1 of %2").arg(sheet).arg(sheets)},
    };
    for (int r = 0; r < 3; ++r) {
        const qreal top = box.top() + nameHeight + r * rowHeight;
        field(QRectF(box.left(), top, half, rowHeight), rows[r][0], rows[r][1], 8, false);
        field(QRectF(box.left() + half, top, half, rowHeight), rows[r][2], rows[r][3], 8, false);
    }
    return box;
}

} // namespace

int exportBuildPackage(const HarnessModel &source, const QString &path, const PdfExportOptions &options,
                       QString *error)
{
    diagnostics::Span operation(u"pdf.export");
    // Fresh scenes on a copy of the model: nothing selected or dimmed, light colors.
    HarnessModel model;
    model.setUserLibrary(source.userLibrary());
    model.reset(source.harness());
    const Harness &harness = model.harness();
    SelectionModel selection(&model);
    PrintLayoutScene layout(&model, &selection);
    PrintSchematicScene schematic(&model, &selection);
    for (QGraphicsScene *scene : {static_cast<QGraphicsScene *>(&layout), static_cast<QGraphicsScene *>(&schematic)})
        scene->setPalette(lightThemePalette());
    layout.setShowBundleDiameters(options.showBundleDiameters);
    layout.refreshCaptions();

    QPdfWriter writer(path);
    writer.setResolution(kResolution);
    writer.setTitle(harness.info.name);
    writer.setCreator(QCoreApplication::applicationName());
    writer.setPageLayout(QPageLayout(options.pageSize, QPageLayout::Landscape, QMarginsF(10, 10, 10, 10),
                                     QPageLayout::Millimeter));

    QPainter painter;
    if (!painter.begin(&writer)) {
        if (error)
            *error = Tr::tr("Could not write “%1”.").arg(path);
        return 0;
    }
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF frame(QPointF(0, 0), QSizeF(writer.width(), writer.height()));
    // Content sits inside the frame, below the sheet heading and above the title block.
    const qreal inset = pt(10);
    const qreal headingHeight = pt(26);
    const QRectF content(frame.left() + inset, frame.top() + inset + headingHeight, frame.width() - 2 * inset,
                         frame.height() - 2 * inset - headingHeight - kTitleBlockHeight - pt(8));

    std::vector<Sheet> sheets;
    const auto appendDrawing = [&](QGraphicsScene &scene, const QString &title, const QString &subtitle,
                                   const QString &empty, std::function<void()> setup) {
        setup();
        const auto details = std::make_shared<const std::vector<QRectF>>(detailRegions(scene, content));
        QString caption = subtitle;
        if (!details->empty()) caption += Tr::tr("  Enlarged details follow (%1).").arg(details->size());
        auto *drawing = &scene;
        sheets.push_back({title, caption, [drawing, setup, empty](QPainter &p, const QRectF &area) {
            setup();
            drawScene(p, *drawing, area, empty);
        }});
        for (size_t i = 0; i < details->size(); ++i) {
            const QRectF region = (*details)[i];
            const auto grid = sceneWorkspaceGrid(scene);
            const QString location = grid ? grid->location(region.topLeft()) + QStringLiteral(" - ")
                + grid->location(region.bottomRight()) : QString();
            sheets.push_back({Tr::tr("%1 - Detail %2 of %3").arg(title).arg(i+1).arg(details->size()),
                Tr::tr("Overview reference %1. Adjacent details overlap. %2").arg(title, location),
                [drawing, setup, region, details](QPainter &p, const QRectF &area) {
                    setup();
                    drawDetail(p,*drawing,area,region,*details);
                }});
        }
    };
    // The full and add-on views use their own visible content bounds.
    const auto factory = calc::factoryOnlyParts(harness, calc::wiresBySegment(harness, calc::LayoutGraph(harness)));
    const auto setupLayout = [&](bool showFactory) {
        layout.setShowFactoryHarness(showFactory);
        separateLayoutCaptions(layout);
    };
    const QString layoutSubtitle = Tr::tr("Not to scale: build to the lengths shown. %1").arg(workspaceGridKey(harness.info.units));
    if (factory.segmentIds.isEmpty() && factory.nodeIds.isEmpty()) {
        appendDrawing(layout, Tr::tr("Layout"), layoutSubtitle,
            Tr::tr("Nothing is placed in the layout yet."), [&] { setupLayout(true); });
    } else {
        appendDrawing(layout, Tr::tr("Layout - With Factory Harness"), layoutSubtitle,
            Tr::tr("Nothing is placed in the layout yet."), [&] { setupLayout(true); });
        appendDrawing(layout, Tr::tr("Layout - Add-on Only"),
            Tr::tr("Factory harness omitted; cuts are measured from the named factory connector. %1").arg(workspaceGridKey(harness.info.units)),
            Tr::tr("The layout has only factory parts."), [&] { setupLayout(false); });
    }
    const auto &schematicSheets = harness.schematic.sheets;
    if (schematicSheets.size() > 1)
        sheets.push_back({Tr::tr("Schematic - All Sheets"), Tr::tr("Individual sheets and enlarged details follow."),
            [&](QPainter &p, const QRectF &area) { drawSheetsSideBySide(p, schematic, area); }});
    for (int i = 0; i < int(schematicSheets.size()); ++i) {
        const QString id = schematicSheets[size_t(i)].id;
        const QString title = schematicSheets.size() == 1 ? Tr::tr("Schematic")
            : Tr::tr("Schematic - %1").arg(sheetDisplayName(harness.schematic, i));
        appendDrawing(schematic, title, workspaceGridKey(harness.info.units),
            Tr::tr("Nothing is placed on this sheet yet."), [&, id] { schematic.setCurrentSheet(id); });
    }

    std::vector<TableBlock> cutList{cutListBlock(harness, model.library())};
    for (TableBlock &block : cableBlocks(harness))
        cutList.push_back(std::move(block));
    if (options.includeLengthAndSleeveReviews)
        for (auto &block : lengthReviewBlocks(harness,model.library())) cutList.push_back(std::move(block));
    const std::vector<TableBlock> pinouts = pinoutBlocks(harness, &writer, content.width());
    const auto protection = protectionBlocks(harness, model.library(), &writer, content.width(), options);
    auto addTableSheets = [&](const QString &title, const QString &subtitle, const std::vector<TableBlock> &blocks) {
        for (const std::vector<BlockSlice> &slices : paginate(blocks, content.height())) {
            sheets.push_back({title, subtitle, [slices](QPainter &p, const QRectF &area) {
                                  qreal y = area.top();
                                  for (const BlockSlice &slice : slices) {
                                      if (y > area.top())
                                          y += kBlockGap;
                                      y += drawSlice(p, slice, QRectF(area.left(), y, area.width(), area.bottom() - y));
                                  }
                              }});
        }
    };
    addTableSheets(Tr::tr("Wire Cut List"),
                   Tr::tr("Sorted for cutting: by gauge, then color. Lengths include end allowances and service loop."),
                   cutList);
    if (!pinouts.empty())
        addTableSheets(Tr::tr("Connector Pinouts"), QString(), pinouts);
    if (!protection.empty())
        addTableSheets(Tr::tr("Protection & Thermal Evidence"),
            Tr::tr("Source-specific tests only; no additive rating or predicted conductor temperature."), protection);

    const int count = int(sheets.size());
    for (int i = 0; i < count; ++i) {
        if (i > 0)
            writer.newPage();
        const Sheet &sheet = sheets[size_t(i)];
        painter.setPen(QPen(kInk, pt(1.2)));
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(frame.adjusted(pt(0.6), pt(0.6), -pt(0.6), -pt(0.6)));

        const QRectF heading(content.left(), frame.top() + inset, content.width(), headingHeight);
        painter.setFont(font(14, true));
        painter.setPen(kInk);
        painter.drawText(heading, Qt::AlignLeft | Qt::AlignTop, sheet.title);
        if (!sheet.subtitle.isEmpty()) {
            painter.setFont(font(8));
            painter.setPen(kCaption);
            painter.drawText(heading, Qt::AlignRight | Qt::AlignTop, sheet.subtitle);
        }

        painter.save();
        painter.setClipRect(content);
        sheet.paint(painter, content);
        painter.restore();
        drawTitleBlock(painter, frame, harness.info, i + 1, count);
    }
    painter.end();
    return count;
}

} // namespace tbh::app
