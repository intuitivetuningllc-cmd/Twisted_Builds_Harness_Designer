// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/ConnectorPreview.h"
#include "ui/PinoutReference.h"
#include "ui/CatalogPhoto.h"

#include "Document.h"
#include "LibraryStore.h"
#include "calc/Protection.h"
#include "calc/WireLength.h"
#include "io/CatalogCsv.h"
#include "io/DeviceDefinition.h"
#include "io/DeviceApplications.h"
#include "model/ConnectorCatalog.h"
#include "model/DiagnosticCode.h"
#include "model/Library.h"
#include "model/Queries.h"
#include "ui/WireColors.h"

#include <QBuffer>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFont>
#include "io/PrivateResources.h"
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QGraphicsItem>
#include <QJsonArray>
#include <QImage>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QResizeEvent>
#include <QRegularExpression>
#include <QSet>
#include <QSignalBlocker>
#include <QTextBrowser>
#include <QTransform>
#include <QVBoxLayout>
#include <QUrl>

#include <algorithm>
#include <array>
#include <optional>
#include <tuple>

namespace tbh::app {
namespace {
class Tr {
    Q_DECLARE_TR_FUNCTIONS(tbh::app::ConnectorPreview)
};

QString htmlLink(const QString &url, const QString &title)
{
    if (!isCatalogPublicLink(url))
        return title.toHtmlEscaped();
    return QStringLiteral("<a href=\"%1\">%2</a>").arg(url.toHtmlEscaped(), title.toHtmlEscaped());
}

const QJsonObject *exactMate(const Library &library, const QJsonObject &relation)
{
    const QJsonObject identity{{QStringLiteral("category"), QStringLiteral("connectors")},
        {QStringLiteral("type"), relation.value(u"kind")}, {QStringLiteral("manufacturer"), relation.value(u"manufacturer")},
        {QStringLiteral("partNumber"), relation.value(u"partNumber")}};
    return catalogPartByReference(library, catalogReference(identity));
}

void showMatePreview(const Library &library, const QJsonObject &record, QWidget *parent)
{
    QDialog dialog(parent);
    const auto title = record.value(u"manufacturer").toString() + u' ' + record.value(u"partNumber").toString();
    dialog.setWindowTitle(Tr::tr("Mating connector — %1").arg(title));
    dialog.setWindowFlag(Qt::WindowMaximizeButtonHint, true);
    auto *layout = new QVBoxLayout(&dialog);
    auto *name = new QLabel(title, &dialog);
    name->setTextFormat(Qt::PlainText);
    name->setWordWrap(true);
    layout->addWidget(name);
    auto *pinout = new QWidget(&dialog);
    pinout->setAccessibleName(Tr::tr("Pinout pane"));
    auto *pinLayout = new QVBoxLayout(pinout);
    pinLayout->setContentsMargins(0, 0, 0, 0);
    pinLayout->addWidget(new QLabel(Tr::tr("Pinout"), pinout));
    const auto picture = catalogPinoutIllustration(record);
    if (!picture.isNull()) {
        auto *open = new PictureButton(pinout);
        open->setText(pinoutActionLabel(pinoutReference(record).kind));
        open->setAccessibleName(open->text());
        open->setPicture(picture);
        pinLayout->addWidget(open, 1);
        QObject::connect(open, &QPushButton::clicked, &dialog, [&] { showCatalogConnectorFace(record, &dialog); });
    }
    auto *caption = new QLabel(catalogPinoutCaption(record), pinout);
    caption->setAccessibleName(Tr::tr("Pinout status"));
    caption->setTextFormat(Qt::PlainText);
    caption->setWordWrap(true);
    pinLayout->addWidget(caption);
    layout->addWidget(pinout, picture.isNull() ? 0 : 3);
    auto *details = new QTextBrowser(&dialog);
    details->setAccessibleName(Tr::tr("Mating connector sources"));
    details->setOpenLinks(false);
    QString html = catalogDescriptionLinks(library, record);
    html += QStringLiteral("<h4>%1</h4>").arg(Tr::tr("Technical references").toHtmlEscaped());
    const auto productUrl = record.value(u"productUrl").toString();
    if (isCatalogPublicLink(productUrl))
        html += QStringLiteral("<p>%1</p>").arg(htmlLink(productUrl, Tr::tr("Manufacturer product page")));
    const auto sources = record.value(u"sources").toArray();
    for (const auto &entry : sources) {
        const auto source = entry.toObject();
        const auto link = source.value(u"currentUrl").toString(source.value(u"url").toString());
        html += QStringLiteral("<p>%1 · %2 · %3</p>").arg(htmlLink(link, source.value(u"title").toString(Tr::tr("Source"))),
            source.value(u"revision").toString().toHtmlEscaped(), source.value(u"locator").toString().toHtmlEscaped());
    }
    details->setHtml(html);
    QObject::connect(details, &QTextBrowser::anchorClicked, &dialog, [&](const QUrl &url) {
        if (!openCatalogMateLink(url, library, record, &dialog)) openCatalogPublicLink(url, &dialog);
    });
    layout->addWidget(details, 1);
    auto *back = new QPushButton(Tr::tr("Back"), &dialog);
    back->setAutoDefault(false);
    layout->addWidget(back, 0, Qt::AlignRight);
    QObject::connect(back, &QPushButton::clicked, &dialog, &QDialog::reject);
    dialog.resize(780, 600);
    dialog.exec();
}

QPointF pos(const QJsonObject &p)
{
    return {p.value(u"x").toDouble() * 280, p.value(u"y").toDouble() * 280};
}

void drawFace(QGraphicsScene &scene, const Harness &harness, const Connector &connector, const QJsonObject &face)
{
    scene.clear();
    scene.setSceneRect(-12, -8, 304, 300);
    scene.setBackgroundBrush(Qt::white);
    const auto polygon = [&](QStringView key, const QColor &color) {
        QPolygonF points;
        for (const auto &p : face.value(key).toArray())
            points << pos(p.toObject());
        if (!points.isEmpty()) scene.addPolygon(points, QPen(QColor(52, 59, 66), 1.5), color);
    };
    polygon(u"outline", QColor(198, 204, 210));
    polygon(u"insertOutline", QColor(237, 239, 241));
    polygon(u"keyOutline", QColor(141, 149, 157));
    const auto cavities = face.value(u"cavities").toArray();
    if (cavities.isEmpty()) return;
    // Fit contact symbols as a group so tightening the drawing cannot change the size ratios.
    std::vector<qreal> relativeRadii;
    relativeRadii.reserve(size_t(cavities.size()));
    for (const auto &value : cavities) {
        const auto radius = value.toObject().value(u"displayRadius").toDouble(1.0);
        relativeRadii.push_back(radius > 0 && radius < 100 ? radius : 1.0);
    }
    qreal scaleToFit = 19.0 / *std::max_element(relativeRadii.cbegin(), relativeRadii.cend());
    for (qsizetype i = 0; i < cavities.size(); ++i) {
        const QPointF a = pos(cavities.at(i).toObject());
        const qreal relativeRadius = relativeRadii[size_t(i)];
        scaleToFit = std::min(scaleToFit, std::min({a.x(), a.y(), 280-a.x(), 280-a.y()}) / relativeRadius);
        for (qsizetype j = 0; j < i; ++j) {
            const QPointF b = pos(cavities.at(j).toObject());
            scaleToFit = std::min(scaleToFit, QLineF(a, b).length() * 0.86 / (relativeRadius + relativeRadii[size_t(j)]));
        }
    }
    if (!face.contains(u"contactSizingSource")) scaleToFit = std::max(scaleToFit, 2.0);
    for (qsizetype index = 0; index < cavities.size(); ++index) {
        const qreal radius = scaleToFit * relativeRadii[size_t(index)];
        const bool dense = radius < 11.0;
        const qreal bandInset = radius * 0.09;
        const qreal tracerInset = radius * 0.24;
        const auto cavity = cavities.at(index).toObject();
        const auto label = cavity.value(u"label").toString();
        const QPointF at = pos(cavity);
        const Pin *pin = nullptr;
        bool ambiguous = false;
        for (const Pin &p : connector.pins) {
            if (p.label == label) {
                if (pin)
                    ambiguous = true;
                pin = &p;
            }
        }
        std::vector<const Wire *> wires;
        if (pin && !ambiguous) {
            for (const Wire &w : harness.wires) {
                const auto matches = [&](const WireEnd &end) {
                    const auto *p = std::get_if<PinRef>(&end);
                    return p && p->connectorId == connector.id && p->pinId == pin->id;
                };
                if (matches(w.endA) || matches(w.endB))
                    wires.push_back(&w);
            }
        }
        QStringList text{Tr::tr("Cavity %1").arg(label)};
        const auto referenceColor=pin&&!ambiguous?wireColor(pin->extra.value(u"deviceWireColor").toString()):QColor{};
        if(pin&&!ambiguous&&!pin->baseFunction.isEmpty())text<<pin->baseFunction;
        if(referenceColor.isValid())text<<Tr::tr("Standard device wire color: %1").arg(wireColorName(pin->extra.value(u"deviceWireColor").toString()));
        const auto size = cavity.value(u"contactSize").toString();
        if (!size.isEmpty()) {
            const auto width = cavity.value(u"contactWidthMm");
            if (width.isDouble()) text << Tr::tr("Terminal width %1 mm").arg(width.toDouble());
            else text << Tr::tr("Contact size #%1").arg(size);
            const auto diameter = cavity.value(u"contactDiameterMaxMm");
            if (diameter.isDouble()) text << Tr::tr("Published contact diameter up to %1 mm").arg(diameter.toDouble());
            const auto amps = cavity.value(u"contactMaxA");
            if (amps.isDouble()) text << Tr::tr("Maximum individual contact current %1 A").arg(amps.toDouble());
        }
        if (!pin || ambiguous)
            text << Tr::tr("Cavity label absent or ambiguous in this design");
        else if (wires.empty())
            text << (pin->isCavityPlug ? Tr::tr("Plugged cavity") : Tr::tr("No assigned wire"));
        const QRectF circle(at - QPointF(radius, radius), QSizeF(radius * 2, radius * 2));
        auto *background = scene.addEllipse(circle, QPen(Qt::darkGray, 1.5),
            ambiguous || !pin ? QColor(247, 209, 136) : QColor(248, 248, 248));
        background->setData(0, label);
        if(wires.empty()&&referenceColor.isValid())
            scene.addEllipse(circle.adjusted(bandInset,bandInset,-bandInset,-bandInset),Qt::NoPen,referenceColor)->setToolTip(text.join(u'\n'));
        const int count = int(wires.size());
        for (int i = 0; i < count; ++i) {
            const Wire &w = *wires[size_t(i)];
            QColor base = wireColor(w.baseColor);
            if (!base.isValid())
                base = Qt::lightGray;
            const QRectF band = circle.adjusted(bandInset, bandInset, -bandInset, -bandInset);
            QPainterPath sector;
            sector.moveTo(at);
            sector.arcTo(band, 90.0 + 360.0 * i / count, 360.0 / count);
            sector.closeSubpath();
            auto *shape = scene.addPath(sector, Qt::NoPen, base);
            const QColor tracer = wireColor(w.stripeColor);
            if (tracer.isValid()) {
                QPainterPath stripe;
                const auto stripeBand = band.adjusted(tracerInset, tracerInset, -tracerInset, -tracerInset);
                stripe.arcMoveTo(stripeBand, 90.0 + 360.0 * i / count);
                stripe.arcTo(stripeBand, 90.0 + 360.0 * i / count, 360.0 / count);
                auto *stripeItem = scene.addPath(stripe, QPen(tracer, dense ? 1.5 : 4.0));
                stripeItem->setToolTip(describeWire(harness, w));
            }
            const QString description = describeWire(harness, w)
                + QStringLiteral(" (%1 / %2)").arg(w.baseColor, w.stripeColor);
            shape->setToolTip(description);
            text << description;
        }
        const QString detail = text.join(u'\n');
        background->setToolTip(detail);
        if (wires.empty() && pin && pin->isCavityPlug) {
            scene.addLine(at.x() - radius * 0.45, at.y() + radius * 0.7, at.x() + radius * 0.45, at.y() + radius * 0.7, QPen(Qt::darkGray, 3))->setToolTip(detail);
        }
        auto *number = scene.addSimpleText(label);
        QFont font = number->font();
        font.setPixelSize(20);
        font.setBold(true);
        number->setFont(font);
        number->setBrush(QColor(19, 39, 56));
        const auto box = number->boundingRect();
        const auto scale = std::min(radius * 1.50 / std::max(1.0, box.width()),
                                    radius * 1.55 / std::max(1.0, box.height()));
        number->setScale(scale);
        number->setPos(at - box.center() * scale);
        if (!wires.empty() || referenceColor.isValid()) {
            const auto inner = radius * 0.64;
            scene.addEllipse(at.x() - inner, at.y() - inner, 2*inner, 2*inner,
                             Qt::NoPen, Qt::white)->setToolTip(detail);
            number->setZValue(1);
        }
        number->setToolTip(detail);
    }
}

QString faceCaption(const QJsonObject &record, const QJsonObject &face)
{
    const auto source = record.value(u"sources").toArray().at(face.value(u"sourceIndex").toInt()).toObject();
    const auto direction = face.value(u"view").toString() == u"mating" ? Tr::tr("Mating face") : Tr::tr("Wire-entry face");
    return Tr::tr("%1 · %2 · Drawing %3 rev %4 · normalized identification view")
        .arg(direction, face.value(u"keying").toString(), source.value(u"documentNumber").toString(), source.value(u"revision").toString());
}

QJsonArray verifiedCatalogFaces(const QJsonObject &record)
{
    const auto verification = record.value(u"verification").toString();
    if (record.value(u"category").toString() != u"connectors"
        || (verification != u"source-backed" && verification != u"reviewed")
        || !connectorCatalogError(record).isEmpty()) return {};
    return record.value(u"physicalFaces").toArray();
}

// Only the exact, reviewed 4-position wire-entry arrangement gets the more
// detailed identification treatment. A modified/imported face with different
// geometry must not inherit details from this drawing or a different variant.
bool reviewedDtm04Face(const QJsonObject &record, const QJsonObject &face)
{
    const auto source = record.value(u"sources").toArray().at(face.value(u"sourceIndex").toInt()).toObject();
    if (record.value(u"manufacturer").toString() != u"TE Connectivity"
        || record.value(u"partNumber").toString() != u"DTM04-4P"
        || face.value(u"view").toString() != u"wire-entry"
        || face.value(u"keying").toString() != u"Latch / retainer at top in drawing"
        || source.value(u"authority").toString() != u"manufacturer"
        || source.value(u"documentNumber").toString() != u"DTM04-4P"
        || source.value(u"revision").toString() != u"A") return false;
    const auto cavities = face.value(u"cavities").toArray();
    if (cavities.size() != 4) return false;
    for (const auto &value : cavities) {
        const auto c = value.toObject();
        const auto label = c.value(u"label").toString();
        const double x = c.value(u"x").toDouble();
        const double y = c.value(u"y").toDouble();
        if (!((label == u"1" && x == 0.315 && y == 0.45) || (label == u"4" && x == 0.685 && y == 0.45)
            || (label == u"2" && x == 0.315 && y == 0.66) || (label == u"3" && x == 0.685 && y == 0.66))) return false;
    }
    return true;
}

// Original normalized identification art based on the DTM04-4P rev A numbered
// wire-entry drawing. Keep the catalog positions and contours. Rounded outlines,
// concentric grommet openings and the segmented upper latch are visible in that
// drawing; stroke widths and callouts are presentation only, not dimensions.
void drawCatalogFace(QGraphicsScene &scene, const QJsonObject &record, const QJsonObject &face)
{
    if (!reviewedDtm04Face(record, face)) {
        Connector connector;
        connector.partNumber = record.value(u"partNumber").toString();
        for (const auto &label : record.value(u"cavities").toArray()) {
            Pin pin;
            pin.label = label.toString();
            connector.pins.push_back(pin);
        }
        drawFace(scene, Harness{}, connector, face);
        return;
    }
    scene.clear();
    scene.setSceneRect(-73, -12, 426, 304);
    scene.setBackgroundBrush(Qt::white);
    const QColor ink(35, 49, 61), rim(119, 139, 155), body(213, 222, 229), insert(245, 248, 250);
    const auto points = [&](QStringView key) {
        QPolygonF polygon;
        for (const auto &p : face.value(key).toArray()) polygon << pos(p.toObject());
        return polygon;
    };
    const auto rounded = [](const QPolygonF &p) {
        QPainterPath path;
        path.moveTo((p.last() + p.first()) / 2);
        for (qsizetype i = 0; i < p.size(); ++i)
            path.quadTo(p.at(i), (p.at(i) + p.at((i + 1) % p.size())) / 2);
        path.closeSubpath();
        return path;
    };
    const QPen edge(ink, 2.5);
    scene.addPath(rounded(points(u"outline")), edge, body);
    const auto insertPoints = points(u"insertOutline");
    auto border = rounded(insertPoints);
    // The drawing has nested rounded surrounds. This rim is a visual contour,
    // not a measurement or a new physical feature in the catalog schema.
    const auto center = insertPoints.boundingRect().center();
    QTransform outward;
    outward.translate(center.x(), center.y());
    outward.scale(1.12, 1.12);
    outward.translate(-center.x(), -center.y());
    scene.addPath(outward.map(border), edge, rim);
    scene.addPath(border, edge, insert);
    const QRectF latch = points(u"keyOutline").boundingRect();
    scene.addRect(latch, edge, rim);
    const QRectF inside = latch.adjusted(6, 4, -6, -4);
    scene.addRect(inside, QPen(ink, 1.8), body);
    for (const double fraction : {0.24, 0.76}) {
        const qreal x = inside.left() + inside.width() * fraction;
        scene.addLine(x, inside.top(), x, inside.bottom(), QPen(ink, 2));
    }
    QFont numberFont;
    numberFont.setPixelSize(26);
    numberFont.setBold(true);
    for (const auto &value : face.value(u"cavities").toArray()) {
        const auto cavity = value.toObject();
        const QPointF at = pos(cavity);
        const auto label = cavity.value(u"label").toString();
        const bool left = at.x() < 140;
        const QPointF badge(left ? -43 : 323, at.y());
        // Exact label is read from the record; leaders keep text outside the
        // housing/other cavities and preserve the verified relative position.
        scene.addLine(QLineF(badge + QPointF(left ? 18 : -18, 0), at + QPointF(left ? -21 : 21, 0)), QPen(ink, 1.8));
        auto *opening = scene.addEllipse(QRectF(at - QPointF(20, 20), QSizeF(40, 40)), edge, Qt::white);
        opening->setToolTip(Tr::tr("Cavity %1").arg(label));
        scene.addEllipse(QRectF(at - QPointF(7, 7), QSizeF(14, 14)), QPen(ink, 2), body);
        scene.addEllipse(QRectF(badge - QPointF(18, 18), QSizeF(36, 36)), QPen(ink, 2), Qt::white);
        auto *number = scene.addSimpleText(label, numberFont);
        number->setData(0, label); // exact label, available to focused tests
        number->setBrush(ink);
        number->setPos(badge - number->boundingRect().center());
        number->setToolTip(Tr::tr("Cavity %1").arg(label));
    }
}

QString sourceDescription(const QJsonObject &source)
{
    QStringList parts;
    const auto doc = source.value(u"documentNumber").toString();
    parts << (doc.isEmpty() ? source.value(u"title").toString() : Tr::tr("Drawing %1").arg(doc));
    const auto rev = source.value(u"revision").toString();
    if (!rev.isEmpty()) parts << Tr::tr("revision %1").arg(rev);
    parts << source.value(u"locator").toString();
    return parts.join(QStringLiteral(" · "));
}

QString contactSizingCaption(const QJsonObject &record, const QJsonObject &face)
{
    if (face.contains(u"contactSizingSource")) {
        const auto cavities = face.value(u"cavities").toArray();
        const bool proportional = std::all_of(cavities.cbegin(), cavities.cend(), [](const auto &value) {
            return value.toObject().value(u"contactDiameterMaxMm").isDouble();
        });
        return proportional ? Tr::tr("Proportional to published contact diameters")
                            : Tr::tr("Contact symbols sized by class");
    }
    const auto details = record.value(u"details").toObject();
    if (details.value(u"publishedCountsByContactSize").toObject().size() > 1
        || details.value(u"contactSizeCounts").toObject().size() > 1)
        return Tr::tr("Contact sizes at individual positions unverified");
    return {};
}

QString referenceCaption(const QJsonObject &record, const PinoutReference &ref, int index)
{
    if (ref.kind == PinoutKind::Logical)
        return Tr::tr("Logical positions only. Physical cavity labels, geometry and orientation are unverified.");
    if (ref.kind == PinoutKind::Device && ref.views.at(index).toObject().contains(u"cavities")) {
        const auto face=ref.views.at(index).toObject();
        if(face.contains(u"sourceIndex")&&!record.value(u"sources").toArray().isEmpty())
            return faceCaption(record,face)+Tr::tr(" · Standard device wiring reference. Confirm actual wiring before termination.");
        return Tr::tr("%1 · Latch up · standard device wiring reference. Confirm actual wiring before termination.")
            .arg(face.value(u"view").toString()==u"mating"?Tr::tr("Mating face"):Tr::tr("Wire-entry face"));
    }
    if (ref.kind == PinoutKind::Device)
        return Tr::tr("Manufacturer device view — %1, page %2. Confirm the mating connector orientation before termination.")
            .arg(ref.source.value(u"title").toString()).arg(ref.views.first().toObject().value(u"page").toInt());
    if (ref.kind == PinoutKind::Pole)
        return Tr::tr("One electrical path. No molded number or polarity assigned.");
    if (ref.kind == PinoutKind::Labels)
        return Tr::tr("Documented labels only. Physical positions are unverified.");
    const auto face = ref.views.at(index).toObject();
    const auto direction = face.value(u"view").toString() == u"mating" ? Tr::tr("Mating face") : Tr::tr("Wire-entry face");
    auto text = face.contains(u"sourceIndex") ? faceCaption(record, face)
        : QStringLiteral("%1 · %2").arg(direction, face.value(u"keying").toString());
    const auto sizing = contactSizingCaption(record, face);
    if (!sizing.isEmpty()) text += QStringLiteral(" · ") + sizing;
    return ref.kind == PinoutKind::Insert ? Tr::tr("Insert only · %1").arg(text) : text;
}

PinoutReference previewReference(const QJsonObject &record, const Connector *connector = nullptr)
{
    PinoutReference ref;
    if (connector && connector->deviceMember && connector->deviceMember->extra.value(u"side").toString()!=u"mate") {
        const auto &saved = *connector->deviceMember;
        for (const auto &definition : io::deviceDefinitions()) {
            if (definition.id != saved.definitionId || definition.definitionVersion != saved.definitionVersion
                || definition.source.revision != saved.sourceRevision || definition.source.url.toString() != saved.sourceUrl) continue;
            for (const auto &member : definition.connectors) {
                if (member.role != saved.role || member.deviceFace.isEmpty() || member.pins.size() != connector->pins.size()) continue;
                bool matches = true;
                for (size_t i = 0; i < member.pins.size(); ++i)
                    matches &= member.pins[i].label == connector->pins[i].label && member.pins[i].baseFunction == connector->pins[i].baseFunction;
                if (!matches) continue;
                ref.kind = PinoutKind::Device;
                ref.views = QJsonArray{member.deviceFace};
                if(connector->extra.value(u"deviceProvidedHousing").toBool()) {
                    const auto physical=verifiedCatalogFaces(record);
                    if(!physical.isEmpty())ref.views=physical;
                }
                ref.source = QJsonObject{{QStringLiteral("title"), definition.source.title}, {QStringLiteral("url"), definition.source.url.toString()}};
                return ref;
            }
        }
    } else ref = pinoutReference(record);
    if (ref.kind != PinoutKind::Unverified) return ref;
    if (connector) {
        for (const auto &pin : connector->pins) ref.labels.append(pin.label);
    } else if (record.value(u"category").toString() == u"connectors") {
        ref.labels = record.value(u"cavities").toArray();
        const int count = std::clamp(record.value(u"cavityCount").toInt(), 0, 999);
        if (ref.labels.isEmpty())
            for (int i = 1; i <= count; ++i) ref.labels.append(QString::number(i));
    }
    if (!ref.labels.isEmpty()) ref.kind = PinoutKind::Logical;
    return ref;
}

bool canOverlayWires(const QJsonObject &record, const PinoutReference &ref, const Connector &connector)
{
    if (ref.kind != PinoutKind::Physical || connector.extra.value(u"cavityLabelsUnverified").toBool())
        return false;
    // A free-text MPN can locate a diagram, but does not confirm a mapping.
    return !record.value(u"physicalFaces").toArray().isEmpty()
        || connector.extra.value(u"catalogRef").toString() == catalogReference(record);
}

QString projectCaption(const QJsonObject &record, const PinoutReference &ref, int index, const Connector &connector)
{
    auto text = referenceCaption(record, ref, index);
    if (ref.kind == PinoutKind::Insert || (ref.kind == PinoutKind::Physical
        && !canOverlayWires(record, ref, connector)))
        text += Tr::tr(" Reference only. Schematic wires are not mapped to this view.");
    return text;
}

void drawReference(QGraphicsScene &scene, const QJsonObject &record, const PinoutReference &ref,
                   int index, const Harness *harness = nullptr, const Connector *connector = nullptr)
{
    if (ref.kind == PinoutKind::Device && connector && harness) {
        const auto face=ref.views.at(index).toObject();
        if(face.contains(u"cavities")) {
            drawFace(scene,*harness,*connector,face);
            return;
        }
        scene.clear();
        scene.setBackgroundBrush(Qt::white);
        const QColor ink(31, 52, 69);
        const auto positions = ref.views.first().toObject().value(u"positions").toArray();
        const qreal width = std::max(440.0, positions.size() / 3.0 * 44);
        scene.setSceneRect(0, 0, width + 68, 192);
        scene.addRect(10, 14, width + 48, 164, QPen(ink, 2), QColor(240, 244, 246));
        for (const auto &entry : positions) {
            const auto p = entry.toObject();
            const auto label = p.value(u"label").toString();
            const auto pin = std::find_if(connector->pins.begin(), connector->pins.end(), [&](const Pin &v) { return v.label == label; });
            if (pin == connector->pins.end()) continue;
            const QPointF center(34 + width * p.value(u"x").toDouble(), 42 + 100 * p.value(u"y").toDouble());
            const double span = p.value(u"widthClass").toDouble(1.5) * 8;
            const QRectF rect(center.x() - span / 2, center.y() - 6, span, 12);
            QStringList detail{label + QStringLiteral(" — ") + pin->baseFunction};
            const auto documentedColor=pin->extra.value(u"deviceWireColor").toString();
            if (!documentedColor.isEmpty()) detail << Tr::tr("Standard device wire color: %1").arg(wireColorName(documentedColor));
            if (!pin->circuitText.isEmpty()) detail << pin->circuitText;
            if (p.contains(u"contactWidthMm")) detail << Tr::tr("Terminal width class: %1 mm").arg(p.value(u"contactWidthMm").toDouble());
            std::vector<const Wire *> wires;
            const PinRef id{connector->id, pin->id};
            for (const auto &wire : harness->wires) {
                const auto *a = std::get_if<PinRef>(&wire.endA), *b = std::get_if<PinRef>(&wire.endB);
                if ((a && *a == id) || (b && *b == id)) wires.push_back(&wire);
            }
            if (wires.empty()) detail << Tr::tr("Unused");
            else for (const auto *wire : wires) detail << describeWire(*harness, *wire);
            const auto referenceColor=wireColor(documentedColor);
            auto *marker = scene.addRect(rect, QPen(ink, 1.5), referenceColor.isValid()?QBrush(referenceColor):QBrush(Qt::white));
            marker->setToolTip(detail.join(u'\n'));
            for (size_t i = 0; i < wires.size(); ++i) {
                const auto *wire = wires[i];
                const qreal slice = rect.width() / wires.size();
                auto *fill = scene.addRect(rect.x() + i*slice, rect.y(), slice, rect.height(), Qt::NoPen, wireColor(wire->baseColor));
                fill->setToolTip(marker->toolTip());
                const auto stripe = wireColor(wire->stripeColor);
                if (stripe.isValid()) scene.addRect(rect.x()+i*slice, rect.center().y()-1, slice, 2, Qt::NoPen, stripe)->setToolTip(marker->toolTip());
            }
            auto *number = scene.addSimpleText(label);
            number->setBrush(ink);
            number->setPos(center.x() - number->boundingRect().width()/2, center.y()+7);
            number->setToolTip(marker->toolTip());
        }
        return;
    }
    if (ref.kind == PinoutKind::Physical || ref.kind == PinoutKind::Insert) {
        const auto face = ref.views.at(index).toObject();
        if (connector && harness && canOverlayWires(record, ref, *connector)) {
            drawFace(scene, *harness, *connector, face);
        } else {
            auto display = record;
            display[QStringLiteral("cavities")] = ref.labels;
            drawCatalogFace(scene, display, face);
        }
        return;
    }
    scene.clear();
    scene.setBackgroundBrush(Qt::white);
    scene.setSceneRect(0, 0, 440, 158);
    const QColor ink(31, 52, 69);
    const auto text = [&](const QString &label, qreal x, qreal y, qreal width, int size) {
        auto *item = scene.addSimpleText(label);
        auto font = item->font();
        font.setBold(true);
        font.setPixelSize(size);
        item->setFont(font);
        item->setBrush(ink);
        const auto rect = item->boundingRect();
        const auto scale = std::min(1.0, width / std::max(rect.width(), 1.0));
        item->setScale(scale);
        item->setPos(QPointF(x, y) - rect.center() * scale);
    };
    if (ref.kind == PinoutKind::Logical && connector && harness) {
        text(Tr::tr("Logical pin list — physical positions unverified"), 220, 22, 420, 16);
        int row = 0;
        for (const auto &pin : connector->pins) {
            std::vector<const Wire *> wires;
            const PinRef pinRef{connector->id, pin.id};
            for (const auto &wire : harness->wires) {
                const auto *a = std::get_if<PinRef>(&wire.endA), *b = std::get_if<PinRef>(&wire.endB);
                if ((a && *a == pinRef) || (b && *b == pinRef)) wires.push_back(&wire);
            }
            const qreal y = 48 + 26 * row++;
            QString label = pin.label + QStringLiteral("   ") + pin.baseFunction;
            if (!pin.circuitText.isEmpty()) label += QStringLiteral("   ") + pin.circuitText;
            if (wires.empty()) label += QStringLiteral("   ") + Tr::tr("Unused");
            text(label, 243, y, 372, 15);
            qreal x = 8;
            for (const auto *wire : wires) {
                scene.addRect(x, y - 7, 12, 14, QPen(ink), wireColor(wire->baseColor));
                if (!wire->stripeColor.isEmpty()) scene.addRect(x, y - 1, 12, 3, Qt::NoPen, wireColor(wire->stripeColor));
                x += 13;
            }
        }
        scene.setSceneRect(0, 0, 440, 62 + 26 * row);
        return;
    }
    if (ref.kind == PinoutKind::Labels || ref.kind == PinoutKind::Logical) {
        text(ref.kind == PinoutKind::Logical ? Tr::tr("Logical labels · physical face unverified") : Tr::tr("Cavity labels · no position information"), 220, 38, 400, 18);
        QStringList labels;
        for (const auto &label : ref.labels) labels << label.toString();
        for (qsizetype i = 0; i < labels.size(); i += 12)
            text(labels.mid(i, 12).join(QStringLiteral("   ·   ")), 220, 89 + 30*(i/12), 398, 21);
        scene.setSceneRect(0, 0, 440, 131 + 30*((labels.size()-1)/12));
        return;
    }
    if (ref.kind != PinoutKind::Pole) return;
    const bool socket = record.value(u"contacts").toString() == u"female";
    const auto right = poleTerminationLabel(ref.termination);
    const QColor copper(177, 90, 33);
    text(Tr::tr("Single pole"), 220, 22, 400, 17);
    scene.addLine(84, 77, 356, 77, QPen(copper, 5));
    scene.addEllipse(69, 62, 30, 30, QPen(ink, 4), socket ? QColor(Qt::white) : copper);
    if (ref.termination == u"Pin-to-pin")
        scene.addEllipse(341, 62, 30, 30, QPen(ink, 4), copper);
    else
        scene.addRect(341, 62, 30, 30, QPen(ink, 4), QColor(235, 241, 245));
    text(socket ? Tr::tr("Socket") : Tr::tr("Pin"), 84, 126, 155, 19);
    text(right, 356, 126, 158, 19);
}

class CatalogFaceView final : public QGraphicsView {
public:
    CatalogFaceView(QGraphicsScene *scene, QWidget *parent) : QGraphicsView(scene, parent)
    {
        setAccessibleName(Tr::tr("Documented bare-housing pinout"));
        setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setMinimumHeight(285);
    }
    void fitFace() { fitInView(scene()->sceneRect(), Qt::KeepAspectRatio); }
protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QGraphicsView::resizeEvent(event);
        fitFace();
    }
};

const io::DeviceConnectorDefinition *pro8Member(const Connector &connector)
{
    static const auto definition = [] {
        const auto data = io::readResource(QStringLiteral(":/device-library/ecumaster-emu-pro-8-v1.json"));
        return data ? io::readDeviceDefinition(*data) : std::optional<io::DeviceDefinition>{};
    }();
    if (!definition || !connector.deviceMember)
        return nullptr;
    const auto &saved = *connector.deviceMember;
    if (saved.instanceId.isEmpty() || saved.definitionId != definition->id ||
        saved.definitionVersion != definition->definitionVersion || saved.sourceRevision != definition->source.revision ||
        saved.sourceUrl != definition->source.url.toString())
        return nullptr;
    const auto &members = definition->connectors;
    const auto member = std::find_if(members.begin(), members.end(), [&](const auto &candidate) {
        return candidate.role == saved.role && candidate.housingPartNumber == connector.partNumber &&
               candidate.housingManufacturer == connector.manufacturer && candidate.functionPage == saved.functionPage;
    });
    if (member == members.end() || connector.pins.size() != member->pins.size())
        return nullptr;
    for (size_t i = 0; i < connector.pins.size(); ++i) {
        const auto &pin = connector.pins[i];
        const auto &definitionPin = member->pins[i];
        if (pin.id.isEmpty() || pin.label != saved.role + QString::number(definitionPin.position) ||
            pin.baseFunction != definitionPin.baseFunction)
            return nullptr;
    }
    return &*member;
}

QString pro8PinDetails(const Harness &harness, const Connector &connector, const Pin &pin)
{
    const PinRef ref{connector.id, pin.id};
    const QString none = Tr::tr("None");
    QStringList detail{
        connector.label + QStringLiteral(" · ") + connector.partNumber,
        Tr::tr("Device pin %1 · ECU instance %2").arg(pin.label, connector.deviceMember->instanceId),
        Tr::tr("Base Function: %1").arg(pin.baseFunction),
        Tr::tr("Circuit / User Label: %1").arg(pin.circuitText.isEmpty() ? none : pin.circuitText),
    };
    int wires = 0;
    for (const auto &wire : harness.wires) {
        const auto *a = std::get_if<PinRef>(&wire.endA);
        const auto *b = std::get_if<PinRef>(&wire.endB);
        if ((!a || *a != ref) && (!b || *b != ref))
            continue;
        const auto &destination = a && *a == ref ? wire.endB : wire.endA;
        detail << Tr::tr("Wired to: %1 · Wire color: %2 · Tracer: %3")
                    .arg(describeWireEnd(harness, destination), wire.baseColor.isEmpty() ? none : wireColorName(wire.baseColor),
                         wire.stripeColor.isEmpty() ? none : wireColorName(wire.stripeColor));
        ++wires;
    }
    if (wires == 0)
        detail << (pin.isCavityPlug ? Tr::tr("Plugged cavity · Wired to: None")
                                   : Tr::tr("Empty cavity · Wired to: None"));
    return detail.join(u'\n');
}

// ECUMaster pinout v1.0, pp. 4–6. Each middle row is centered between
// the pins above it. This artwork uses logical positions and normalized spacing.
// No molded location is inferred for B from the generic 34-way TE drawing.
void drawPro8Face(QGraphicsScene &scene, const Harness &harness,
                  const Connector &connector, const QJsonArray &moldedPositions = {})
{
    const bool shortHousing = connector.deviceMember->role == u"B";
    const std::array<int, 4> rows = shortHousing ? std::array{7, 6, 6, 7} : std::array{9, 8, 8, 9};
    const QColor ink(36, 56, 68), body(211, 221, 227), liner(244, 248, 250);
    const qreal width = 64 + 43 * rows.front();
    scene.clear();
    scene.setSceneRect(0, 0, width, 264);
    scene.setBackgroundBrush(Qt::white);
    const auto rounded = [&](const QRectF &rect, qreal radius, const QColor &color) {
        QPainterPath path;
        path.addRoundedRect(rect, radius, radius);
        scene.addPath(path, QPen(ink, 2), color);
    };
    rounded(QRectF(width / 2 - 48, 14, 96, 54), 9, body);
    rounded(QRectF(5, 43, width - 10, 201), 25, body);
    rounded(QRectF(18, 56, width - 36, 175), 18, liner);
    const auto identity = QStringLiteral("%1  ·  %2").arg(connector.deviceMember->role, connector.partNumber);
    auto *header = scene.addSimpleText(identity);
    header->setBrush(ink);
    header->setPos(width / 2 - header->boundingRect().width() / 2, 19);
    size_t index = 0;
    for (size_t row = 0; row < rows.size(); ++row) {
        for (int column = 0; column < rows[row]; ++column, ++index) {
            const Pin &pin = connector.pins[index];
            const auto cavity = moldedPositions.isEmpty() ? QJsonObject{} : moldedPositions.at(qsizetype(index)).toObject();
            const QPointF at = cavity.isEmpty()
                ? QPointF(width / 2 + (column - (rows[row] - 1) / 2.0) * 43, 78 + row * 42)
                : QPointF(width / 2 + (cavity.value(u"x").toDouble() - 0.5) * 558,
                          78 + (cavity.value(u"y").toDouble() - 0.41) * 450);
            const QRectF circle(at - QPointF(13, 13), QSizeF(26, 26));
            auto *marker = scene.addEllipse(circle, QPen(ink, 1.7), pin.isCavityPlug ? body : QColor(Qt::white));
            marker->setFlag(QGraphicsItem::ItemIsSelectable);
            marker->setData(0, pin.id);
            const auto detail = pro8PinDetails(harness, connector, pin);
            marker->setToolTip(detail);

            std::vector<const Wire *> wires;
            const PinRef ref{connector.id, pin.id};
            for (const auto &wire : harness.wires) {
                const auto *a = std::get_if<PinRef>(&wire.endA);
                const auto *b = std::get_if<PinRef>(&wire.endB);
                if ((a && *a == ref) || (b && *b == ref))
                    wires.push_back(&wire);
            }
            const auto decorate = [&](QGraphicsItem *item) {
                item->setAcceptedMouseButtons(Qt::NoButton);
                item->setToolTip(detail);
            };
            const auto band = circle.adjusted(3, 3, -3, -3);
            for (size_t i = 0; i < wires.size(); ++i) {
                const qreal span = 360.0 / wires.size();
                const qreal start = 90.0 + i * span;
                QPainterPath sector;
                sector.moveTo(at);
                sector.arcTo(band, start, span);
                sector.closeSubpath();
                const QColor fill = wireColor(wires[i]->baseColor);
                decorate(scene.addPath(sector, Qt::NoPen, fill.isValid() ? fill : QColor(Qt::lightGray)));
                const QColor tracer = wireColor(wires[i]->stripeColor);
                if (tracer.isValid()) {
                    const QRectF stripeBand = band.adjusted(3, 3, -3, -3);
                    QPainterPath stripe;
                    stripe.arcMoveTo(stripeBand, start);
                    stripe.arcTo(stripeBand, start, span);
                    decorate(scene.addPath(stripe, QPen(tracer, 3)));
                }
            }
            if (pin.isCavityPlug && wires.empty())
                decorate(scene.addLine(at.x() - 7, at.y(), at.x() + 7, at.y(), QPen(ink, 2)));
            auto *label = scene.addSimpleText(cavity.isEmpty() ? pin.label : cavity.value(u"label").toString());
            label->setBrush(ink);
            label->setPos(at.x() - label->boundingRect().width() / 2, at.y() + 12);
            decorate(label);
        }
    }
}

QJsonArray reviewedPro8WireEntry(const Connector &connector)
{
    // The immutable drawing evidence can supplement old project snapshots
    // without replacing their embedded entries or writing to the user library.
    // The keyed B housing uses the 26-way sheet only. pro8Member has already
    // checked the device role, source, base functions, labels and exact MPN.
    if (connector.partNumber == u"1473416-1") {
        if (!pro8Member(connector) || connector.deviceMember->role != u"B") return {};
        static const auto b = [] {
            const auto stock = libraryStore::defaultLibrary();
            const auto *p = documentedConnector(stock, QStringLiteral("TE Connectivity"), QStringLiteral("1473416-1"));
            return p ? pinoutReference(*p) : PinoutReference{};
        }();
        if (b.kind != PinoutKind::Physical || b.source.value(u"documentNumber").toString() != u"1473416"
            || b.source.value(u"revision").toString() != u"P") return {};
        const auto face = b.views.first().toObject();
        const auto contacts = face.value(u"cavities").toArray();
        if (face.value(u"view").toString() != u"wire-entry" || contacts.size() != 26) return {};
        for (qsizetype i = 0; i < contacts.size(); ++i)
            if (contacts.at(i).toObject().value(u"label").toString() != QString::number(i + 1)) return {};
        return contacts;
    }
    static const auto reviewed = [] {
        const auto data = io::readResource(libraryStore::bundledCatalogReview124Path());
        return data ? io::catalog::previewPack(*data, {}) : io::catalog::Preview{};
    }();
    if (!reviewed.error.isEmpty())
        return {};
    for (const auto &row : reviewed.rows) {
        const auto &part = row.incoming;
        if (part.value(u"partNumber").toString() != connector.partNumber)
            continue;
        for (const auto &value : verifiedCatalogFaces(part)) {
            const auto face = value.toObject();
            const auto source = part.value(u"sources").toArray().at(face.value(u"sourceIndex").toInt()).toObject();
            const auto positions = face.value(u"cavities").toArray();
            if (face.value(u"view").toString() != u"wire-entry" ||
                source.value(u"documentNumber").toString() != u"2-1437285-3" ||
                source.value(u"revision").toString() != u"P" || positions.size() != qsizetype(connector.pins.size()))
                continue;
            for (qsizetype i = 0; i < positions.size(); ++i)
                if (positions.at(i).toObject().value(u"label").toString() != QString::number(i + 1))
                    return {};
            return positions;
        }
    }
    return {};
}

QImage faceThumbnail(QGraphicsScene &scene, int imageSize)
{
    const QRectF rect = scene.sceneRect();
    const qreal width = std::max(imageSize, 1);
    const qreal height = width * rect.height() / std::max(rect.width(), 1.0);
    QImage image(qRound(width * 2), std::max(1, qRound(height * 2)), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    QPainter painter(&image);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    scene.render(&painter);
    return image;
}

QString imageDataUrl(const QImage &image)
{
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return QStringLiteral("data:image/png;base64,%1").arg(QString::fromLatin1(bytes.toBase64()));
}

QString availableParts(const Harness &harness, const Library &library, const Connector &c, const QJsonObject *record)
{
    const QJsonObject description = record ? *record : QJsonObject{
        {QStringLiteral("category"), QStringLiteral("connectors")},
        {QStringLiteral("type"), QStringLiteral("connector")}, {QStringLiteral("description"), c.description}};
    const ConnectorBootIndex boots(library);
    QString html = catalogDescriptionLinks(library, description, &boots);
    html += QStringLiteral("<h4>%1</h4>").arg(Tr::tr("Technical references").toHtmlEscaped());
    if (record) {
        const auto drawing = record->value(u"datasheetUrl").toString();
        if (isCatalogPublicLink(drawing))
            html += QStringLiteral("<p>%1</p>").arg(htmlLink(drawing, Tr::tr("Datasheet")));
        for (const auto &entry : record->value(u"sources").toArray()) {
            const auto source = entry.toObject();
            const auto url = source.value(u"currentUrl").toString(source.value(u"url").toString());
            if (isCatalogPublicLink(url))
                html += QStringLiteral("<p>%1</p>").arg(htmlLink(url, source.value(u"title").toString(Tr::tr("Source"))));
        }
    }
    const auto heading = [&](const QString &name) { html += QStringLiteral("<h3>%1</h3>").arg(name.toHtmlEscaped()); };
    const auto none = Tr::tr("No exact documented options in this library.");
    const auto outlets = calc::connectorBootOutlets(harness, library, c);
    const auto local = outlets.size() == 1 ? outlets.front().diameter : calc::LocalDiameter{};
    heading(Tr::tr("Protection-driven endpoint diameter"));
    html += local.minimumMm && local.maximumMm ? Tr::tr("Local outer OD %1–%2 mm%3. Housing clearance, mounting and installation path must be checked separately.")
        .arg(*local.minimumMm, 0, 'g', 5).arg(*local.maximumMm, 0, 'g', 5).arg(local.estimated ? Tr::tr(" (estimated)") : QString()).toHtmlEscaped()
        : Tr::tr("Unknown: a single attached layout branch with documented layer diameters or measured underlay is required.").toHtmlEscaped();
    const auto fitText = [](calc::SleevingFit fit) {
        switch (fit) {
        case calc::SleevingFit::Fits: return Tr::tr("Documented diameter check passes; not installation approval");
        case calc::SleevingFit::TooSmall: return Tr::tr("Too small for the local protection OD");
        case calc::SleevingFit::ShrinkTooLoose: return Tr::tr("Recovered opening too large");
        case calc::SleevingFit::BelowApplicationRange: return Tr::tr("Below documented application range");
        case calc::SleevingFit::Unknown: return Tr::tr("Fit unknown — exact opening/range or OD evidence is missing");
        }
        return QString();
    };
    for (const auto &[type, title] : {std::pair{QStringView(u"connector-boot"), Tr::tr("Compatible molded boots")},
                                     std::pair{QStringView(u"backshell"), Tr::tr("Compatible backshells")}}) {
        heading(title);
        const auto parts = !record ? std::vector<const QJsonObject *>{}
            : type == u"connector-boot" ? boots.assignable(*record, c)
            : compatibleConnectorAccessories(library, *record, type);
        for (const auto *part : parts) {
            html += QStringLiteral("<p>%1 — %2</p>").arg(htmlLink(part->value(u"productUrl").toString(),
                type == u"connector-boot" ? catalogOrderingDisplay(*part) : part->value(u"partNumber").toString()), part->value(u"description").toString().toHtmlEscaped());
            if (type == u"connector-boot") {
                const auto *adapter = catalogPartByReference(library, c.extra.value(u"backshellCatalogRef").toString());
                const auto fit = calc::evaluateInstalledBoot(calc::connectorBootHousing(*record, c, harness, library), adapter, *part, outlets,
                    harness.settings.sleevingDiameterMarginPercent);
                html += QStringLiteral("<p>%1 %2</p>").arg(installedBootFitText(fit).toHtmlEscaped(),
                    htmlLink(fit.drawingUrl, Tr::tr("Fit drawing")));
            }
        }
        if (parts.empty())
            html += none.toHtmlEscaped();
    }
    heading(Tr::tr("Boot installation evidence"));
    if (record && boots.status(*record) == ConnectorBootStatus::Inapplicable) {
        html += Tr::tr("Not applicable. This part has no cable-side boot interface.").toHtmlEscaped();
    } else if (record) {
        QSet<QString> reported;
        const auto append = [&](const QJsonObject &boot, const QString &outcome, const QString &reason, const QString &source) {
            const QString id = catalogReference(boot);
            if (reported.contains(id))
                return;
            reported.insert(id);
            html += QStringLiteral("<p><b>%1</b> · %2. %3 %4</p>").arg(
                catalogOrderingDisplay(boot).toHtmlEscaped(), outcome.toHtmlEscaped(),
                reason.toHtmlEscaped(), htmlLink(source, Tr::tr("Source")));
        };
        const auto assess = [&](const QJsonObject &boot, const QJsonObject *adapter) {
            using Status = calc::InstalledBootStatus;
            const auto fit = calc::evaluateInstalledBoot(calc::connectorBootHousing(*record, c, harness, library), adapter, boot, outlets,
                                                         harness.settings.sleevingDiameterMarginPercent);
            QString outcome;
            switch (fit.status) {
            case Status::Fits: outcome = adapter ? Tr::tr("Verified fit with required adapter") : Tr::tr("Verified direct fit"); break;
            case Status::Conditional: outcome = Tr::tr("Dimensional candidate requiring confirmation"); break;
            case Status::DoesNotFit: outcome = Tr::tr("Does not fit"); break;
            case Status::NotApplicable: outcome = Tr::tr("Not applicable"); break;
            case Status::Unknown: outcome = Tr::tr("Manufacturer application candidate"); break;
            }
            const QString source = fit.drawingUrl.isEmpty() ? boot.value(u"productUrl").toString() : fit.drawingUrl;
            append(boot, outcome, fit.condition, source);
        };
        for (const auto *boot : boots.exact(*record))
            assess(*boot, nullptr);
        for (const auto &route : boots.adapted(*record))
            assess(*route.boot, route.backshell);
        for (const auto &app : boots.applications(*record)) {
            const auto sources = app.boot->value(u"sources").toArray();
            const int index = app.evidence.value(u"sourceIndex").toInt(-1);
            const auto source = index < 0 || index >= sources.size() ? QJsonObject{} : sources.at(index).toObject();
            const bool manufacturer = app.evidence.value(u"basis").toString() == u"manufacturer";
            append(*app.boot, manufacturer ? Tr::tr("Manufacturer application candidate")
                                           : Tr::tr("Insufficient dimensional evidence"),
                   app.evidence.value(u"notes").toString(), source.value(u"url").toString());
        }
        const auto measured = calc::connectorBootHousing(*record, c, harness, library);
        if (measured.value(u"details").toObject().contains(u"rearBootGeometry")) {
            for (const QJsonObject &boot : library.catalogParts) {
                if (boot.value(u"type").toString() != u"connector-boot") continue;
                const auto screened = calc::screenBootGeometry(measured, boot, harness.settings.sleevingDiameterMarginPercent);
                if (screened.status == calc::InstalledBootStatus::Conditional || screened.status == calc::InstalledBootStatus::DoesNotFit)
                    append(boot, screened.status == calc::InstalledBootStatus::Conditional
                               ? Tr::tr("Dimensional candidate requiring confirmation") : Tr::tr("Does not fit"),
                           screened.condition, screened.drawingUrl);
            }
        }
        if (reported.isEmpty())
            html += Tr::tr("Insufficient dimensional evidence. Obtain the rear profile, assembly path, retention features, usable seat and outlet dimensions.").toHtmlEscaped();
    } else {
        html += Tr::tr("Insufficient dimensional evidence. Identify the exact manufacturer, part number, rear suffix and revision.").toHtmlEscaped();
    }
    heading(Tr::tr("Clamp diameter candidates (not connector-specific compatibility)"));
    bool anyClamp = false;
    for (const auto &part : library.catalogParts) {
        if (part.value(u"type").toString() != u"clamp") continue;
        anyClamp = true;
        html += QStringLiteral("<p>%1 — %2</p>").arg(htmlLink(part.value(u"productUrl").toString(),
            part.value(u"manufacturer").toString() + u' ' + part.value(u"partNumber").toString()),
            fitText(calc::clampDiameterFit(part, local, {})).toHtmlEscaped());
    }
    if (!anyClamp) html += none.toHtmlEscaped();
    const auto *native = library.connectorPart(c.partNumber);
    const auto ref = c.extra.value(u"catalogRef").toString();
    if (native && !ref.isEmpty() && native->extra.value(u"catalogRef").toString() != ref)
        native = nullptr;
    for (const auto &[key, title, kind] : {std::tuple{QStringView(u"terminals"), Tr::tr("Terminals"), PinPartKind::Terminal},
                                          std::tuple{QStringView(u"seals"), Tr::tr("Seals"), PinPartKind::Seal},
                                          std::tuple{QStringView(u"plugs"), Tr::tr("Cavity plugs"), PinPartKind::Plug}}) {
        heading(title);
        QStringList numbers;
        if (record) {
            for (const auto &number : record->value(key).toArray())
                numbers << number.toString();
        }
        const QStringView type = kind == PinPartKind::Terminal ? QStringView(u"contact") : kind == PinPartKind::Seal ? QStringView(u"connector-seal") : QStringView(u"cavity-plug");
        const auto exact = record ? compatibleConnectorAccessories(library, *record, type) : std::vector<const QJsonObject *>{};
        for (const auto *part : exact) {
            const auto pn = part->value(u"partNumber").toString();
            numbers.removeAll(pn);
            html += QStringLiteral("<p>%1 — %2</p>").arg(htmlLink(part->value(u"productUrl").toString(), pn), part->value(u"description").toString().toHtmlEscaped());
        }
        if (!numbers.isEmpty()) html += numbers.join(QStringLiteral(", ")).toHtmlEscaped();
        else if (exact.empty()) {
            html += none.toHtmlEscaped();
            if (native && !native->parts(kind).isEmpty())
                html += QStringLiteral("<p>%1: %2</p>").arg(Tr::tr("Existing library references (check manufacturer data)").toHtmlEscaped(),
                    native->parts(kind).join(QStringLiteral(", ")).toHtmlEscaped());
        }
    }
    return html;
}
} // namespace

QString catalogMateLinks(const Library &library, const QJsonObject &record)
{
    if (!connectorCatalogError(record).isEmpty()) return {};
    const auto mates = record.value(u"compatibleMates").toArray();
    const auto sources = record.value(u"sources").toArray();
    QString html;
    for (qsizetype i = 0; i < mates.size(); ++i) {
        const auto relation = mates.at(i).toObject();
        QString name = relation.value(u"manufacturer").toString() + u' ' + relation.value(u"partNumber").toString();
        const auto source = sources.at(relation.value(u"sourceIndex").toInt()).toObject();
        const auto *targetRecord = exactMate(library, relation);
        const auto key = targetRecord ? targetRecord->value(u"keyCode").toString() : QString();
        if (!key.isEmpty() && key != u"unlettered") name += Tr::tr(" (key %1)").arg(key);
        const auto target = targetRecord
            ? QStringLiteral("<a href=\"tbh:mate/%1\">%2</a>").arg(i).arg(name.toHtmlEscaped())
            : Tr::tr("%1 — catalog preview unavailable").arg(name).toHtmlEscaped();
        const auto url = source.value(u"currentUrl").toString(source.value(u"url").toString());
        const auto evidence = isCatalogPublicLink(url) ? htmlLink(url, Tr::tr("Mating evidence")) : QString();
        if (!html.isEmpty()) html += QStringLiteral("<br>");
        html += target;
        if (!evidence.isEmpty()) html += QStringLiteral(" · ") + evidence;
        if (source.value(u"status").toString() == u"conflict" || record.value(u"verification").toString() == u"conflict"
            || (targetRecord && targetRecord->value(u"verification").toString() == u"conflict"))
            html += QStringLiteral(" · <strong>%1</strong>").arg(Tr::tr("Conflicting evidence").toHtmlEscaped());
        const auto notes = relation.value(u"notes").toString();
        if (!notes.isEmpty()) html += QStringLiteral("<br>") + notes.toHtmlEscaped();
    }
    return html;
}

bool isCatalogPublicLink(const QString &text)
{
    const QUrl url(text, QUrl::StrictMode);
    if (!io::catalog::isWebUrl(text) || url.scheme() != u"https" || url.port(443) != 443
        || url.authority().contains(u'@')) return false;
    const auto host = url.host().toLower();
    static const QRegularExpression publicName(QStringLiteral(R"(^(?:[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?\.)+[a-z][a-z0-9-]{1,62}$)"));
    return publicName.match(host).hasMatch() && host != u"buydeutsch.com" && !host.endsWith(u".buydeutsch.com")
        && !host.endsWith(u".localhost") && !host.endsWith(u".local") && !host.endsWith(u".internal")
        && !host.endsWith(u".example") && !host.endsWith(u".invalid") && !host.endsWith(u".test")
        && !host.endsWith(u".onion") && !host.endsWith(u".arpa");
}

bool openCatalogPublicLink(const QUrl &url, QWidget *parent)
{
    if (!isCatalogPublicLink(url.toString(QUrl::FullyEncoded))) return false;
    const bool opened = QDesktopServices::openUrl(url);
    if (!opened && parent)
        QMessageBox::information(parent, Tr::tr("Open source"), Tr::tr("The browser could not open this link. Use Copy Link Location to open it manually."));
    return opened;
}

QString catalogBootStatusLabel(ConnectorBootStatus status)
{
    using Status = ConnectorBootStatus;
    switch (status) {
    case Status::Exact: return Tr::tr("Yes");
    case Status::ViaAdapter: return Tr::tr("Via adapter");
    case Status::Unverified: return Tr::tr("Unverified");
    case Status::Excluded: return Tr::tr("No");
    case Status::Inapplicable: return Tr::tr("N/A");
    }
    return {};
}

QString installedBootFitText(const calc::InstalledBootFit &fit)
{
    using Status = calc::InstalledBootStatus;
    QString status;
    switch (fit.status) {
    case Status::Fits: status = Tr::tr("Fits"); break;
    case Status::Conditional: status = Tr::tr("Conditional"); break;
    case Status::DoesNotFit: status = Tr::tr("Does not fit"); break;
    case Status::Unknown: status = Tr::tr("Unknown"); break;
    case Status::NotApplicable: status = Tr::tr("Not applicable"); break;
    }
    return Tr::tr("Installed fit: %1. %2").arg(status, fit.condition);
}

QString catalogDescriptionLinks(const Library &library, const QJsonObject &record, const ConnectorBootIndex *index)
{
    QString html;
    const auto description = record.value(u"description").toString();
    if (!description.isEmpty())
        html = QStringLiteral("<h4>%1</h4><p>%2</p>").arg(Tr::tr("Description"), description.toHtmlEscaped());
    const auto line = [&](const QString &label, const QString &body) {
        html += QStringLiteral("<p><strong>%1</strong> &nbsp; %2</p>").arg(label.toHtmlEscaped(), body);
    };
    const auto details = record.value(u"details").toObject();
    if (record.value(u"category").toString() == u"connectors") {
        const auto mates = catalogMateLinks(library, record);
        line(Tr::tr("Mates with"), mates.isEmpty() ? Tr::tr("No documented relationship.").toHtmlEscaped() : mates);
        const auto localIndex = index ? std::optional<ConnectorBootIndex>{} : std::optional{ConnectorBootIndex(library)};
        const auto &boots = index ? *index : *localIndex;
        QStringList options;
        const auto bootOption = [](const QJsonObject &boot) {
            const auto pn = boot.value(u"manufacturer").toString() + u' ' + catalogOrderingDisplay(boot);
            const auto kind = boot.value(u"bootKind").toString();
            const auto material = boot.value(u"material").toString();
            const auto data = boot.value(u"details").toObject();
            const auto direction = data.value(u"exitDirection").toString(kind);
            const auto side = data.value(u"connectionSide").toString();
            QString result = htmlLink(boot.value(u"productUrl").toString(), pn);
            if (result.isEmpty()) result = pn.toHtmlEscaped();
            if (!direction.isEmpty()) result += QStringLiteral(" · ") + direction.toHtmlEscaped();
            if (!side.isEmpty()) result += QStringLiteral(" · ") + side.toHtmlEscaped();
            if (!material.isEmpty()) result += QStringLiteral(" · ") + material.toHtmlEscaped();
            if (data.value(u"nominalCableExitMm").isDouble())
                result += Tr::tr(" · %1 mm nominal tail opening")
                    .arg(data.value(u"nominalCableExitMm").toDouble()).toHtmlEscaped();
            for (const auto &entry : boot.value(u"openings").toArray()) {
                const auto opening = entry.toObject();
                if (opening.value(u"expandedIdMm").isDouble() && opening.value(u"recoveredIdMm").isDouble())
                    result += Tr::tr(" · %1 %2 mm supplied / %3 mm recovered")
                        .arg(opening.value(u"label").toString()).arg(opening.value(u"expandedIdMm").toDouble())
                        .arg(opening.value(u"recoveredIdMm").toDouble()).toHtmlEscaped();
            }
            if (boot.value(u"serviceMinC").isDouble() && boot.value(u"serviceMaxC").isDouble())
                result += Tr::tr(" · %1 to %2 °C").arg(boot.value(u"serviceMinC").toDouble())
                    .arg(boot.value(u"serviceMaxC").toDouble()).toHtmlEscaped();
            for (const auto &entry : boot.value(u"sources").toArray()) {
                const auto drawing = entry.toObject();
                if (drawing.value(u"kind").toString() != u"drawing") continue;
                const auto url = drawing.value(u"currentUrl").toString(drawing.value(u"url").toString());
                if (!isCatalogPublicLink(url)) continue;
                result += QStringLiteral(" · ") + htmlLink(url, Tr::tr("Boot drawing"));
                break;
            }
            result += QStringLiteral("<br>") + Tr::tr("Installed fit pending. Confirm the housing seat and finished cable outlet.").toHtmlEscaped();
            if (const auto note = boot.value(u"notes").toString(); !note.isEmpty()) result += QStringLiteral("<br>") + note.toHtmlEscaped();
            return result;
        };
        for (const auto *boot : boots.exact(record)) options << bootOption(*boot);
        for (const auto &route : boots.adapted(record)) {
            const auto back = route.backshell->value(u"manufacturer").toString() + u' '
                + route.backshell->value(u"partNumber").toString();
            options << Tr::tr("Via separately selected backshell %1")
                .arg(htmlLink(route.backshell->value(u"productUrl").toString(), back))
                + QStringLiteral(" · ") + bootOption(*route.boot);
        }
        for (const auto *variant : boots.variants(record)) {
            for (const auto *boot : boots.exact(*variant))
                options << Tr::tr("Via separately selected housing %1").arg(variant->value(u"partNumber").toString()).toHtmlEscaped()
                    + QStringLiteral(" · ") + bootOption(*boot);
        }
        for (const auto &route : boots.applications(record)) {
            const auto data = route.evidence;
            const auto bootDetails = route.boot->value(u"details").toObject();
            const auto number = catalogOrderingDisplay(*route.boot);
            const auto sources = route.boot->value(u"sources").toArray();
            const int sourceIndex = data.value(u"sourceIndex").toInt(-1);
            const auto source = sourceIndex >= 0 && sourceIndex < sources.size() ? sources.at(sourceIndex).toObject() : QJsonObject{};
            const auto url = source.value(u"currentUrl").toString(source.value(u"url").toString());
            auto text = Tr::tr("%1 · %2 mounting · %3 evidence").arg(number, data.value(u"mount").toString(), data.value(u"basis").toString());
            const auto hardware = data.value(u"hardware").toString();
            if (!hardware.isEmpty()) text += Tr::tr(" · requires %1").arg(hardware);
            const auto note = data.value(u"notes").toString();
            options << (isCatalogPublicLink(url) ? htmlLink(url, text) : text.toHtmlEscaped())
                + QStringLiteral("<br>") + note.toHtmlEscaped();
        }
        if (const auto hold = details.value(u"bootApplicationHold").toString(); !hold.isEmpty())
            options << hold.toHtmlEscaped();
        if (options.isEmpty()) {
            using Status = ConnectorBootStatus;
            const auto status = boots.status(record);
            options << (status == Status::Excluded ? Tr::tr("Manufacturer excludes a boot for this interface.")
                : status == Status::Inapplicable ? Tr::tr("No cable-side boot application.")
                : details.value(u"connectorModification").toString().contains(u"boot adapter", Qt::CaseInsensitive)
                    ? Tr::tr("Adapter documented · boot unverified.")
                    : Tr::tr("No exact boot fit is verified.")).toHtmlEscaped();
        }
        line(Tr::tr("Boot options"), options.join(QStringLiteral("<br>")));
    }
    for (const auto &entry : details.value(u"bootApplications").toArray()) {
        const auto data = entry.toObject();
        const auto sources = record.value(u"sources").toArray();
        const int sourceIndex = data.value(u"sourceIndex").toInt(-1);
        const auto evidence = sourceIndex >= 0 && sourceIndex < sources.size() ? sources.at(sourceIndex).toObject() : QJsonObject{};
        auto text = Tr::tr("%1 %2 · %3 mounting · %4 evidence").arg(data.value(u"manufacturer").toString(),
            data.value(u"connector").toString(), data.value(u"mount").toString(), data.value(u"basis").toString());
        if (const auto hardware = data.value(u"hardware").toString(); !hardware.isEmpty())
            text += Tr::tr(" · requires %1").arg(hardware);
        const auto url = evidence.value(u"currentUrl").toString(evidence.value(u"url").toString());
        line(Tr::tr("Connector application"), (isCatalogPublicLink(url) ? htmlLink(url, text) : text.toHtmlEscaped())
            + QStringLiteral("<br>") + data.value(u"notes").toString().toHtmlEscaped());
    }

    QStringList images, references;
    QSet<QString> seen;
    const auto link = [&](QStringList &group, const QString &url, const QString &label) {
        if (isCatalogPublicLink(url) && !seen.contains(url)) {
            seen.insert(url);
            group << htmlLink(url, label);
        }
    };
    const auto sources = record.value(u"sources").toArray();
    for (const auto &value : details.value(u"imageLinks").toArray()) {
        const auto image = value.toObject();
        if (image.value(u"version").toInt() != 1) continue;
        const int sourceIndex = image.value(u"sourceIndex").toInt(-1);
        if (sourceIndex < 0 || sourceIndex >= sources.size()) continue;
        const auto source = sources.at(sourceIndex).toObject();
        const auto scope = source.value(u"applicableVariants").toArray();
        const auto status = source.value(u"status").toString();
        if (!scope.contains(record.value(u"partNumber")) || status == u"blocked" || status == u"broken"
            || status == u"conflict" || status == u"superseded") continue;
        const auto state = image.value(u"evidence").toString();
        const auto kind = image.value(u"kind").toString();
        const auto view = image.value(u"view").toString();
        QString caption;
        if (state == u"exact" && kind == u"product-page") caption = Tr::tr("Product page");
        else if (state == u"exact" && kind == u"photo") caption = view.isEmpty() ? Tr::tr("Photo") : Tr::tr("Photo · %1").arg(view);
        else if (state == u"representative" && kind == u"illustrative") caption = Tr::tr("Illustrative image");
        else if (state == u"exact" && kind == u"drawing") caption = Tr::tr("Drawing");
        else if (state == u"exact" && kind == u"cad") caption = Tr::tr("CAD");
        else continue;
        auto label = image.value(u"label").toString();
        if (!label.isEmpty()) caption += QStringLiteral(" · ") + label;
        auto &group = kind == u"drawing" || kind == u"cad" ? references : images;
        link(group, image.value(u"url").toString(), caption);
    }
    link(images, record.value(u"productUrl").toString(), Tr::tr("Manufacturer product page"));
    const auto ref = pinoutReference(record);
    if (ref.kind != PinoutKind::Unverified && !record.contains(u"physicalFaces")) {
        const auto url = ref.source.value(u"url").toString();
        if (isCatalogPublicLink(url))
            line(Tr::tr("Pinout reference"), htmlLink(url, ref.source.value(u"title").toString()));
    }
    if (!images.isEmpty())
        line(Tr::tr("Product images"), images.join(QStringLiteral(" · ")));
    if (!references.isEmpty()) line(Tr::tr("Drawings and models"), references.join(QStringLiteral(" · ")));
    return html;
}

bool openCatalogMateLink(const QUrl &url, const Library &library, const QJsonObject &record, QWidget *parent)
{
    const auto link = url.toString();
    if (!link.startsWith(u"tbh:mate/")) return false;
    bool ok = false;
    const auto i = link.sliced(9).toLongLong(&ok);
    const auto mates = record.value(u"compatibleMates").toArray();
    if (ok && i >= 0 && i < mates.size() && connectorCatalogError(record).isEmpty()) {
        if (const auto *target = exactMate(library, mates.at(i).toObject())) {
            const auto copy = *target;
            showMatePreview(library, copy, parent);
        }
    }
    return true;
}

QString connectorUnavailable(const Library &library, const Connector &c, const QJsonObject *record)
{
    if (record) {
        const auto labels = record->value(u"cavities").toArray();
        const int count = record->value(u"cavityCount").toInt(int(labels.size()));
        const auto key = record->value(u"keyCode").toString();
        QString status = Tr::tr("%1 — exact catalog record found.").arg(c.partNumber);
        if (count == 1) status += Tr::tr(" 1 position documented.");
        else if (count > 1) status += Tr::tr(" %1 positions documented.").arg(count);
        if (!key.isEmpty() && key != u"unlettered") status += Tr::tr(" Key %1.").arg(key);
        if (count == 1 && labels.isEmpty())
            status += Tr::tr(" The molded cavity label is unverified. The schematic position is logical only.");
        else
            status += labels.isEmpty()
                ? Tr::tr(" Molded cavity labels are not verified; schematic positions are logical only.")
                : Tr::tr(" Cavity labels are recorded, but their physical arrangement is not verified.");
        status += Tr::tr(" Documented physical face unavailable.");
        return status;
    }
    if (const auto *candidate = documentedConnector(library, {}, c.partNumber))
        return Tr::tr("%1 — catalog manufacturer is %2, different from the selected %3. Verify the exact variant and correct the manufacturer explicitly.")
            .arg(c.partNumber, candidate->value(u"manufacturer").toString(), c.manufacturer);
    return Tr::tr("%1 — no unambiguous source-backed catalog record. Use Parts Library > Update Library > Review All Missing Library Updates; apply and save, then check the exact manufacturer and SKU.").arg(c.partNumber);
}

QImage catalogConnectorFaceIllustration(const QJsonObject &record)
{
    const auto faces = verifiedCatalogFaces(record);
    if (faces.isEmpty()) return {};
    QGraphicsScene scene;
    drawCatalogFace(scene, record, faces.first().toObject());
    const auto rect = scene.sceneRect();
    // Render a high-resolution thumbnail at its own aspect ratio. The separate
    // enlargement below remains a live vector scene rather than an upscaled PNG.
    QImage image(qRound(rect.width() * 2), qRound(rect.height() * 2), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    QPainter painter(&image);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    scene.render(&painter);
    painter.end();
    return image;
}

QImage catalogPinoutIllustration(const QJsonObject &record)
{
    const auto ref = previewReference(record);
    if (ref.kind == PinoutKind::Unverified) return {};
    QGraphicsScene scene;
    drawReference(scene, record, ref, 0);
    return faceThumbnail(scene, 510);
}

QString catalogPinoutCaption(const QJsonObject &record)
{
    const auto ref = previewReference(record);
    if (ref.kind != PinoutKind::Unverified) return referenceCaption(record, ref, 0);
    const int count = record.value(u"cavityCount").toInt(int(record.value(u"cavities").toArray().size()));
    if (record.value(u"type").toString() == u"header" && record.value(u"family").toString() == u"AMP SUPERSEAL 1.0"
        && count > 0 && !record.value(u"compatibleMates").toArray().isEmpty())
        return Tr::tr("%1 positions. Header numbering unverified. See Mates with for the plug’s own view.").arg(count);
    if (count == 1) return Tr::tr("1 position documented. Physical pinout unverified.");
    return count > 0 ? Tr::tr("%1 positions documented. Physical pinout unverified.").arg(count)
                     : Tr::tr("Verified physical pinout unavailable.");
}

void showCatalogConnectorFace(const QJsonObject &record, QWidget *parent)
{
    const auto ref = previewReference(record);
    if (ref.kind == PinoutKind::Unverified) return;
    const auto faces = ref.views;
    QDialog dialog(parent);
    dialog.setWindowTitle(Tr::tr("Documented connector pinout — %1").arg(record.value(u"partNumber").toString()));
    dialog.setWindowFlag(Qt::WindowMaximizeButtonHint, true);
    dialog.resize(860, 690);
    auto *layout = new QVBoxLayout(&dialog);
    auto *title = new QLabel(Tr::tr("%1 — %2").arg(record.value(u"manufacturer").toString(), record.value(u"partNumber").toString()), &dialog);
    title->setTextFormat(Qt::PlainText);
    title->setWordWrap(true);
    QFont heading = title->font();
    heading.setPointSize(std::max(14, heading.pointSize() + 4));
    heading.setBold(true);
    title->setFont(heading);
    layout->addWidget(title);
    auto *selector = new QComboBox(&dialog);
    selector->setAccessibleName(Tr::tr("Documented view direction"));
    for (const auto &entry : faces)
        selector->addItem(entry.toObject().value(u"view").toString() == u"mating" ? Tr::tr("Mating view") : Tr::tr("Wire-entry view"));
    if (faces.size() > 1) layout->addWidget(selector);
    else selector->hide();
    auto *caption = new QLabel(&dialog);
    caption->setObjectName(QStringLiteral("catalogPinoutOrientation"));
    caption->setTextFormat(Qt::PlainText);
    caption->setWordWrap(true);
    QFont emphasized = caption->font();
    emphasized.setBold(true);
    caption->setFont(emphasized);
    layout->addWidget(caption);
    auto *scene = new QGraphicsScene(&dialog);
    auto *view = new CatalogFaceView(scene, &dialog);
    layout->addWidget(view, 1);
    auto *detail = new QLabel(&dialog);
    detail->setObjectName(QStringLiteral("catalogPinoutSources"));
    detail->setTextFormat(Qt::RichText);
    detail->setWordWrap(true);
    detail->setTextInteractionFlags(Qt::TextBrowserInteraction);
    // Only explicit, validated hyperlinks open the user's external browser.
    detail->setOpenExternalLinks(false);
    QObject::connect(detail, &QLabel::linkActivated, &dialog, [&](const QString &url) {
        openCatalogPublicLink(QUrl(url, QUrl::StrictMode), &dialog);
    });
    layout->addWidget(detail);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    const auto refresh = [&] {
        const int index = std::max(0, selector->currentIndex());
        const auto face = faces.at(index).toObject();
        const bool wireEntry = face.value(u"view").toString() == u"wire-entry";
        if (ref.kind != PinoutKind::Physical) caption->setText(referenceCaption(record, ref, index));
        else {
            QStringList description{wireEntry ? Tr::tr("Wire-entry view (not mating face)")
                                              : Tr::tr("Mating view (not wire-entry face)"),
                                    face.value(u"keying").toString()};
            const auto sizing = contactSizingCaption(record, face);
            if (!sizing.isEmpty()) description << sizing;
            caption->setText(description.join(QStringLiteral(" • ")));
        }
        const auto source = face.contains(u"sourceIndex")
            ? record.value(u"sources").toArray().at(face.value(u"sourceIndex").toInt()).toObject() : ref.source;
        QStringList links;
        QSet<QString> linked;
        const auto addLink = [&](const QString &url, const QString &text) {
            if (isCatalogPublicLink(url) && !linked.contains(url)) {
                links << htmlLink(url, text);
                linked.insert(url);
            }
        };
        addLink(source.value(u"currentUrl").toString(source.value(u"url").toString()), Tr::tr("Manufacturer drawing"));
        for (const auto &url : source.value(u"alternateUrls").toArray())
            addLink(url.toString(), Tr::tr("Alternate drawing source"));
        for (const auto &entry : source.value(u"corroboratingSources").toArray()) {
            const auto citation = entry.toObject();
            addLink(citation.value(u"url").toString(), citation.value(u"locator").toString(Tr::tr("Corroborating drawing")));
        }
        addLink(face.value(u"contactSizingSource").toString(), Tr::tr("Contact sizing source"));
        addLink(record.value(u"productUrl").toString(), Tr::tr("Manufacturer product page"));
        detail->setText(QStringLiteral("<b>%1</b><br>%2<br>%3").arg(
            sourceDescription(source).toHtmlEscaped(),
            links.join(QStringLiteral(" &nbsp; | &nbsp; ")),
            Tr::tr("Normalized identification geometry, not a dimensional drawing or device wiring assignment. Only source-documented views are shown. Resize or maximize to enlarge the live pinout.").toHtmlEscaped()));
        drawReference(*scene, record, ref, index);
        view->fitFace();
    };
    QObject::connect(selector, &QComboBox::currentIndexChanged, &dialog, refresh);
    refresh();
    dialog.exec();
}

QString connectorPreviewTooltip(Document *document, const QString &connectorId, int imageSize)
{
    const auto *model = document->model();
    const auto *c = model->find<Connector>(connectorId);
    if (!c)
        return {};
    if (pro8Member(*c)) {
        QGraphicsScene scene;
        drawPro8Face(scene, model->harness(), *c);
        const int width = std::max(imageSize, 255);
        return QStringLiteral("<p>%1</p><a href='show-face'><img width='%2' src='%3'></a><p>%4</p>")
            .arg(c->partNumber.toHtmlEscaped()).arg(width)
            .arg(imageDataUrl(faceThumbnail(scene, width)),
                 Tr::tr("ECUMaster reference view — latch up").toHtmlEscaped());
    }
    const auto *record = documentedConnector(model->library(), *c);
    const QJsonObject displayRecord = record ? *record : QJsonObject{};
    QString application;
    if(!c->deviceMember && record) {
        const auto applications=io::connectorApplications(*record,model->library());
        if(!applications.empty()) {
            QStringList names;
            for(const auto &entry:applications) {
                const auto name=io::deviceApplicationName(*entry.device)+(entry.device->reviewOnly?Tr::tr(" (held)"):QString());
                if(!names.contains(name))names<<name;
            }
            application=QStringLiteral("<p>%1</p>").arg(Tr::tr("Generic housing — no application pin assignment. Review device references in Parts Library: %1.").arg(names.join(QStringLiteral(", "))).toHtmlEscaped());
        }
    }
    const auto ref = previewReference(displayRecord, c);
    if (ref.kind == PinoutKind::Unverified)
        return Tr::tr("%1 — physical pinout unavailable. %2")
            .arg(c->partNumber, connectorUnavailable(model->library(), *c, record)).toHtmlEscaped()+application;
    QGraphicsScene scene;
    drawReference(scene, displayRecord, ref, 0, &model->harness(), c);
    auto caption = projectCaption(displayRecord, ref, 0, *c);
    if (ref.kind == PinoutKind::Logical) caption += u' ' + connectorUnavailable(model->library(), *c, record);
    return QStringLiteral("<p>%1</p><a href='show-face'><img width='%2' src='%3'></a><p>%4</p>")
        .arg(c->partNumber.toHtmlEscaped()).arg(imageSize)
        .arg(imageDataUrl(faceThumbnail(scene, imageSize)), caption.toHtmlEscaped())+application;
}

void showConnectorPreview(Document *document, const QString &connectorId, QWidget *parent)
{
    const auto *model = document->model();
    const auto *c = model->find<Connector>(connectorId);
    if (!c)
        return;
    const auto *record = documentedConnector(model->library(), *c);
    QDialog dialog(parent);
    dialog.setWindowTitle(Tr::tr("Physical connector and compatible parts — %1").arg(c->label));
    dialog.resize(930, 745);
    dialog.setWindowFlag(Qt::WindowMaximizeButtonHint, true);
    auto *layout = new QVBoxLayout(&dialog);
    auto *title = new QLabel(Tr::tr("%1 — %2").arg(c->manufacturer, c->partNumber), &dialog);
    title->setTextFormat(Qt::PlainText);
    title->setWordWrap(true);
    layout->addWidget(title);
    auto *pinout = new QWidget(&dialog);
    pinout->setAccessibleName(Tr::tr("Pinout pane"));
    auto *pinoutLayout = new QVBoxLayout(pinout);
    pinoutLayout->setContentsMargins(0,0,0,0);
    pinoutLayout->addWidget(new QLabel(Tr::tr("Pinout"), pinout));
    auto *viewer = new QWidget(pinout);
    auto *viewerLayout = new QVBoxLayout(viewer);
    viewerLayout->setContentsMargins(0,0,0,0);
    pinoutLayout->addWidget(viewer, 1);
    auto *enlarge = new QPushButton(Tr::tr("Enlarge pinout…"), pinout);
    enlarge->setAutoDefault(false);
    enlarge->setAccessibleName(enlarge->text());
    pinoutLayout->addWidget(enlarge);
    QObject::connect(enlarge, &QPushButton::clicked, &dialog, [&] {
        QDialog expanded(&dialog);
        expanded.setWindowTitle(Tr::tr("Pinout — %1").arg(c->partNumber));
        expanded.setWindowFlag(Qt::WindowMaximizeButtonHint, true);
        auto *expandedLayout = new QVBoxLayout(&expanded);
        pinoutLayout->removeWidget(viewer);
        expandedLayout->addWidget(viewer, 1);
        viewer->show();
        auto *close = new QDialogButtonBox(QDialogButtonBox::Close, &expanded);
        QObject::connect(close, &QDialogButtonBox::rejected, &expanded, &QDialog::reject);
        expandedLayout->addWidget(close);
        expanded.resize(800, 680);
        expanded.exec();
        expandedLayout->removeWidget(viewer);
        pinoutLayout->insertWidget(1, viewer, 1);
        viewer->show();
    });
    layout->addWidget(pinout, 4);
    auto *caption = new QLabel(viewer);
    caption->setTextFormat(Qt::PlainText);
    caption->setWordWrap(true);
    viewerLayout->addWidget(caption);
    QMetaObject::Connection pinSelection;
    const QJsonObject displayRecord = record ? *record : QJsonObject{};
    const auto ref = previewReference(displayRecord, c);
    const auto &faces = ref.views;
    if (pro8Member(*c)) {
        auto *side = new QComboBox(viewer);
        side->setAccessibleName(Tr::tr("PRO 8 view direction"));
        side->addItem(Tr::tr("ECUMaster reference view — latch up"));
        const auto moldedPositions = reviewedPro8WireEntry(*c);
        if (!moldedPositions.isEmpty())
            side->addItem(Tr::tr("TE wire-entry view — latch up"));
        viewerLayout->addWidget(side);
        auto *scene = new QGraphicsScene(&dialog);
        auto *view = new CatalogFaceView(scene, viewer);
        view->setAccessibleName(Tr::tr("PRO 8 connector pin picture"));
        viewerLayout->addWidget(view, 2);
        auto *pinPicker = new QComboBox(viewer);
        pinPicker->setAccessibleName(Tr::tr("PRO 8 device pin"));
        for (const auto &pin : c->pins)
            pinPicker->addItem(pin.label + QStringLiteral(" · ") + pin.baseFunction, pin.id);
        viewerLayout->addWidget(pinPicker);
        auto *pinDetails = new QTextBrowser(viewer);
        pinDetails->setAccessibleName(Tr::tr("PRO 8 selected pin details"));
        pinDetails->setMinimumHeight(102);
        viewerLayout->addWidget(pinDetails, 1);
        const auto showPin = [=](int index) {
            const auto *connector = model->find<Connector>(connectorId);
            if (!connector || index < 0 || index >= int(connector->pins.size()))
                return;
            const auto &pin = connector->pins[size_t(index)];
            QString detail = pro8PinDetails(model->harness(), *connector, pin);
            if (side->currentIndex() == 1)
                detail.prepend(Tr::tr("Molded cavity %1 (wire-entry view)\n")
                    .arg(moldedPositions.at(index).toObject().value(u"label").toString()));
            pinDetails->setPlainText(detail);
            const QSignalBlocker blocker(scene);
            for (auto *item : scene->items())
                if (item->flags().testFlag(QGraphicsItem::ItemIsSelectable))
                    item->setSelected(item->data(0).toString() == pin.id);
        };
        const auto redraw = [=] {
            const auto *connector = model->find<Connector>(connectorId);
            if (!connector || !pro8Member(*connector))
                return;
            const bool wireEntry = side->currentIndex() == 1;
            caption->setText(wireEntry
                ? Tr::tr("%1 · TE 2-1437285-3 rev P, sheet %2 · wire-entry view, latch up")
                    .arg(connector->partNumber).arg(connector->deviceMember->role == u"B" ? 4 : 3)
                : Tr::tr("%1 · ECUMaster Pinout v1.0 p. %2 · latch up\n%3")
                    .arg(connector->partNumber).arg(connector->deviceMember->functionPage)
                    .arg(withDiagnostic(DiagnosticCode::DeviceReferenceOrientation,
                         Tr::tr("ECUMaster reference view. Confirm the physical side for this housing."))));
            drawPro8Face(*scene, model->harness(), *connector, wireEntry ? moldedPositions : QJsonArray{});
            showPin(pinPicker->currentIndex());
            view->fitFace();
        };
        QObject::connect(side, &QComboBox::currentIndexChanged, &dialog, redraw);
        QObject::connect(pinPicker, &QComboBox::currentIndexChanged, &dialog, showPin);
        pinSelection = QObject::connect(scene, &QGraphicsScene::selectionChanged, pinPicker, [=] {
            const auto selected = scene->selectedItems();
            if (selected.isEmpty())
                return;
            const int index = pinPicker->findData(selected.back()->data(0));
            if (index >= 0)
                pinPicker->setCurrentIndex(index);
        });
        redraw();
    } else if (ref.kind != PinoutKind::Unverified) {
        if (ref.kind != PinoutKind::Physical) {
            enlarge->setText(pinoutActionLabel(ref.kind));
            enlarge->setAccessibleName(enlarge->text());
        }
        auto *selector = new QComboBox(viewer);
        for (const auto &entry : faces)
            selector->addItem(entry.toObject().value(u"view").toString() == u"mating" ? Tr::tr("Mating face") : Tr::tr("Wire-entry face"));
        viewerLayout->addWidget(selector);
        selector->setVisible(faces.size() > 1);
        auto *scene = new QGraphicsScene(&dialog);
        auto *view = new CatalogFaceView(scene, viewer);
        viewerLayout->addWidget(view, 1);
        const auto refresh = [=] {
            const int index = std::max(0, selector->currentIndex());
            drawReference(*scene, displayRecord, ref, index, &model->harness(), c);
            auto description = projectCaption(displayRecord, ref, index, *c);
            if (ref.kind == PinoutKind::Logical) description += u' ' + connectorUnavailable(model->library(), *c, record);
            caption->setText(description);
            view->fitFace();
        };
        QObject::connect(selector, &QComboBox::currentIndexChanged, &dialog, refresh);
        refresh();
        if (c->deviceMember) {
            const auto warning=c->extra.value(u"deviceWiringWarning").toString();
            if (!warning.isEmpty()) {
                auto *reference=new QTextBrowser(viewer);
                reference->setAccessibleName(Tr::tr("Device wiring warning and documentation"));
                reference->setOpenExternalLinks(true);
                reference->setMaximumHeight(145);
                auto text=QStringLiteral("<p><b>%1</b></p><p>%2</p><p>%3</p>")
                    .arg(warning.toHtmlEscaped(),c->extra.value(u"deviceOrientationNote").toString().toHtmlEscaped(),
                         Tr::tr("Harness mate %1; device wedge %2; mate wedge %3")
                            .arg(c->extra.value(u"deviceMatePartNumber").toString(),
                                 c->extra.value(u"deviceWedgePartNumber").toString(),
                                 c->extra.value(u"deviceMateWedgePartNumber").toString()).toHtmlEscaped());
                for(const auto &value:c->extra.value(u"deviceDocumentation").toArray()) {
                    const auto url=value.toString().toHtmlEscaped();
                    text+=QStringLiteral("<p><a href=\"%1\">%1</a></p>").arg(url);
                }
                reference->setHtml(text);
                viewerLayout->addWidget(reference);
            }
            auto *pinPicker = new QComboBox(viewer);
            pinPicker->setAccessibleName(Tr::tr("Device pin and base function"));
            for (const auto &pin : c->pins)
                pinPicker->addItem(pin.label + QStringLiteral(" — ") + pin.baseFunction, pin.id);
            viewerLayout->addWidget(pinPicker);
            auto *pinDetails = new QTextBrowser(viewer);
            pinDetails->setAccessibleName(Tr::tr("Device selected pin details"));
            pinDetails->setMaximumHeight(140);
            viewerLayout->addWidget(pinDetails);
            const auto showPin = [=](int row) {
                if (row >= 0 && row < int(c->pins.size())) {
                    const auto &pin = c->pins[size_t(row)];
                    auto detail = pro8PinDetails(model->harness(), *c, pin);
                    if (!pin.extra.value(u"deviceWireColor").toString().isEmpty())
                        detail += u'\n' + Tr::tr("Standard device wire color: %1").arg(wireColorName(pin.extra.value(u"deviceWireColor").toString()));
                    if (c->deviceMember->definitionId == u"ecumaster.dual-h-bridge")
                        detail += u'\n' + Tr::tr("Use the manufacturer's A1–C8 pin numbering. Molded connector markings may differ.");
                    pinDetails->setPlainText(detail);
                }
            };
            QObject::connect(pinPicker, &QComboBox::currentIndexChanged, &dialog, showPin);
            showPin(0);
        }
    } else {
        enlarge->hide();
        caption->setText(Tr::tr("Physical pinout unavailable. %1").arg(connectorUnavailable(model->library(), *c, record)));
    }
    auto *details = new QTextBrowser(&dialog);
    details->setAccessibleName(Tr::tr("Connector compatibility and sources"));
    details->setOpenLinks(false);
    details->setHtml(availableParts(model->harness(), model->library(), *c, record));
    QObject::connect(details, &QTextBrowser::anchorClicked, &dialog, [&](const QUrl &url) {
        if (const auto *source = documentedConnector(model->library(), *c)) {
            if (openCatalogMateLink(url, model->library(), *source, &dialog)) return;
        }
        openCatalogPublicLink(url, &dialog);
    });
    layout->addWidget(details, 1);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.exec();
    // Deleting selected scene items emits selectionChanged during teardown.
    QObject::disconnect(pinSelection);
}
} // namespace tbh::app
