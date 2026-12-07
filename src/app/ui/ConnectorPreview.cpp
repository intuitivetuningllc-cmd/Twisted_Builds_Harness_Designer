// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/ConnectorPreview.h"

#include "Document.h"
#include "calc/Protection.h"
#include "calc/WireLength.h"
#include "io/CatalogCsv.h"
#include "model/ConnectorCatalog.h"
#include "model/Queries.h"
#include "ui/WireColors.h"

#include <QBuffer>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QGraphicsItem>
#include <QJsonArray>
#include <QImage>
#include <QLabel>
#include <QPainter>
#include <QPolygonF>
#include <QTextBrowser>
#include <QVBoxLayout>
#include <QUrl>

#include <algorithm>
#include <tuple>

namespace tbh::app {
namespace {
class Tr {
    Q_DECLARE_TR_FUNCTIONS(tbh::app::ConnectorPreview)
};

QString htmlLink(const QString &url, const QString &title)
{
    if (!io::catalog::isWebUrl(url))
        return title.toHtmlEscaped();
    return QStringLiteral("<a href=\"%1\">%2</a>").arg(url.toHtmlEscaped(), title.toHtmlEscaped());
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
        scene.addPolygon(points, QPen(QColor(52, 59, 66), 1.5), color);
    };
    polygon(u"outline", QColor(198, 204, 210));
    polygon(u"insertOutline", QColor(237, 239, 241));
    polygon(u"keyOutline", QColor(141, 149, 157));
    for (const auto &value : face.value(u"cavities").toArray()) {
        const auto cavity = value.toObject();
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
        if (!pin || ambiguous)
            text << Tr::tr("Cavity label absent or ambiguous in this design");
        else if (wires.empty())
            text << (pin->isCavityPlug ? Tr::tr("Plugged cavity") : Tr::tr("No assigned wire"));
        const QRectF circle(at - QPointF(20, 20), QSizeF(40, 40));
        auto *background = scene.addEllipse(circle, QPen(Qt::darkGray, 1.5),
            ambiguous || !pin ? QColor(247, 209, 136) : QColor(248, 248, 248));
        const int count = int(wires.size());
        for (int i = 0; i < count; ++i) {
            const Wire &w = *wires[size_t(i)];
            QColor base = wireColor(w.baseColor);
            if (!base.isValid())
                base = Qt::lightGray;
            const QRectF band = circle.adjusted(2, 2, -2, -2);
            QPainterPath sector;
            sector.moveTo(at);
            sector.arcTo(band, 90.0 + 360.0 * i / count, 360.0 / count);
            sector.closeSubpath();
            auto *shape = scene.addPath(sector, Qt::NoPen, base);
            const QColor tracer = wireColor(w.stripeColor);
            if (tracer.isValid()) {
                QPainterPath stripe;
                stripe.arcMoveTo(band.adjusted(6, 6, -6, -6), 90.0 + 360.0 * i / count);
                stripe.arcTo(band.adjusted(6, 6, -6, -6), 90.0 + 360.0 * i / count, 360.0 / count);
                auto *stripeItem = scene.addPath(stripe, QPen(tracer, 4));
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
            scene.addLine(circle.left() + 6, at.y(), circle.right() - 6, at.y(), QPen(Qt::darkGray, 3))->setToolTip(detail);
        }
        auto *number = scene.addSimpleText(label);
        number->setBrush(Qt::black);
        number->setPos(at.x() - number->boundingRect().width() / 2, at.y() + 20);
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

QString availableParts(const Harness &harness, const Library &library, const Connector &c, const QJsonObject *record)
{
    QString html;
    const auto heading = [&](const QString &name) { html += QStringLiteral("<h3>%1</h3>").arg(name.toHtmlEscaped()); };
    const auto none = Tr::tr("No exact documented options in this library.");
    calc::LocalDiameter local;
    const auto node = std::find_if(harness.layoutNodes.begin(), harness.layoutNodes.end(), [&](const auto &n) {
        return n.type == LayoutNodeType::Connector && n.refId == c.id;
    });
    if (node != harness.layoutNodes.end()) {
        std::vector<const LayoutSegment *> branches;
        for (const auto &s : harness.layoutSegments) if (s.nodeA == node->id || s.nodeB == node->id) branches.push_back(&s);
        if (branches.size() == 1) {
            const auto &s = *branches.front();
            const auto usage = calc::wiresBySegment(harness, calc::LayoutGraph(harness));
            const auto stack = calc::evaluateProtection(s, library, calc::bundleDiameter(harness, library, usage.value(s.id)),
                                                        harness.settings.sleevingDiameterMarginPercent);
            const double end = s.nodeA == node->id ? 0 : s.lengthMm;
            local = calc::localProtectionDiameter(stack, end, end);
        }
    }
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
    heading(Tr::tr("Compatible mating connectors and headers"));
    if (record && connectorCatalogError(*record).isEmpty()) {
        const auto mates = record->value(u"compatibleMates").toArray();
        const auto sources = record->value(u"sources").toArray();
        for (const auto &value : mates) {
            const auto item = value.toObject();
            const auto source = sources.at(item.value(u"sourceIndex").toInt(-1)).toObject();
            const QString part = item.value(u"partNumber").toString();
            const QString name = item.value(u"manufacturer").toString() + u' ' + part;
            html += QStringLiteral("<p>%1 — %2</p>").arg(htmlLink(source.value(u"url").toString(), name),
                                                         item.value(u"notes").toString().toHtmlEscaped());
        }
        if (mates.isEmpty())
            html += none.toHtmlEscaped();
    } else {
        html += none.toHtmlEscaped();
    }
    for (const auto &[type, title] : {std::pair{QStringView(u"connector-boot"), Tr::tr("Compatible molded boots")},
                                     std::pair{QStringView(u"backshell"), Tr::tr("Compatible backshells")}}) {
        heading(title);
        const auto parts = record ? compatibleConnectorAccessories(library, *record, type) : std::vector<const QJsonObject *>{};
        for (const auto *part : parts) {
            html += QStringLiteral("<p>%1 — %2</p>").arg(htmlLink(part->value(u"productUrl").toString(),
                part->value(u"partNumber").toString()), part->value(u"description").toString().toHtmlEscaped());
            if (type == u"connector-boot") html += QStringLiteral("<p>%1</p>").arg(fitText(calc::bootBundleOpeningFit(*part, local,
                harness.settings.sleevingDiameterMarginPercent)).toHtmlEscaped());
        }
        if (parts.empty())
            html += none.toHtmlEscaped();
    }
    heading(Tr::tr("Clamp diameter candidates (not connector-specific compatibility)"));
    bool anyClamp = false;
    for (const auto &part : library.catalogParts) {
        if (part.value(u"type").toString() != u"clamp") continue;
        anyClamp = true;
        html += QStringLiteral("<p>%1 — %2</p>").arg(htmlLink(part.value(u"productUrl").toString(),
            part.value(u"manufacturer").toString() + u' ' + part.value(u"partNumber").toString()),
            fitText(calc::applicationDiameterFit(part, local)).toHtmlEscaped());
    }
    if (!anyClamp) html += none.toHtmlEscaped();
    const auto *native = library.connectorPart(c.partNumber);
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

QString connectorUnavailable(const Library &library, const Connector &c, const QJsonObject *record)
{
    if (record) {
        const auto labels = record->value(u"cavities").toArray();
        const int count = record->value(u"cavityCount").toInt(int(labels.size()));
        const auto key = record->value(u"keyCode").toString();
        QString status = Tr::tr("%1 — exact catalog record found.").arg(c.partNumber);
        if (count > 0) status += Tr::tr(" %1 positions documented.").arg(count);
        if (!key.isEmpty() && key != u"unlettered") status += Tr::tr(" Key %1.").arg(key);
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
    const auto verification = record.value(u"verification").toString();
    if ((verification != u"source-backed" && verification != u"reviewed")
        || !connectorCatalogError(record).isEmpty()) return {};
    const auto faces = record.value(u"physicalFaces").toArray();
    if (faces.isEmpty()) return {};
    Connector connector;
    connector.partNumber = record.value(u"partNumber").toString();
    for (const auto &label : record.value(u"cavities").toArray()) {
        Pin pin;
        pin.label = label.toString();
        connector.pins.push_back(pin);
    }
    QGraphicsScene scene;
    drawFace(scene, Harness{}, connector, faces.first().toObject());
    QImage image(440, 440, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    scene.render(&painter);
    painter.end();
    return image;
}

QString connectorPreviewTooltip(Document *document, const QString &connectorId, int imageSize)
{
    const auto *model = document->model();
    const auto *c = model->find<Connector>(connectorId);
    if (!c)
        return {};
    const auto *record = documentedConnector(model->library(), c->manufacturer, c->partNumber);
    auto faces = record && connectorCatalogError(*record).isEmpty() ? record->value(u"physicalFaces").toArray() : QJsonArray{};
    if (faces.isEmpty())
        return Tr::tr("%1 — physical pinout unavailable. %2").arg(c->partNumber, connectorUnavailable(model->library(), *c, record));
    const auto face = faces.first().toObject();
    QGraphicsScene scene;
    drawFace(scene, model->harness(), *c, face);
    QImage image(imageSize, imageSize, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    QPainter painter(&image);
    scene.render(&painter);
    painter.end();
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return QStringLiteral("<p>%1</p><img src=\"data:image/png;base64,%2\"><p>%3</p>")
        .arg(c->partNumber.toHtmlEscaped(), QString::fromLatin1(bytes.toBase64()), faceCaption(*record, face).toHtmlEscaped());
}

void showConnectorPreview(Document *document, const QString &connectorId, QWidget *parent)
{
    const auto *model = document->model();
    const auto *c = model->find<Connector>(connectorId);
    if (!c)
        return;
    const auto *record = documentedConnector(model->library(), c->manufacturer, c->partNumber);
    QDialog dialog(parent);
    dialog.setWindowTitle(Tr::tr("Physical connector and compatible parts — %1").arg(c->label));
    dialog.resize(650, 720);
    auto *layout = new QVBoxLayout(&dialog);
    auto *caption = new QLabel(c->partNumber, &dialog);
    caption->setWordWrap(true);
    layout->addWidget(caption);
    const auto faces = record && connectorCatalogError(*record).isEmpty() ? record->value(u"physicalFaces").toArray() : QJsonArray{};
    if (!faces.isEmpty()) {
        auto *selector = new QComboBox(&dialog);
        for (const auto &entry : faces)
            selector->addItem(entry.toObject().value(u"view").toString() == u"mating" ? Tr::tr("Mating face") : Tr::tr("Wire-entry face"));
        layout->addWidget(selector);
        auto *scene = new QGraphicsScene(&dialog);
        auto *view = new QGraphicsView(scene, &dialog);
        view->setMinimumHeight(305);
        view->setRenderHint(QPainter::Antialiasing);
        layout->addWidget(view);
        const auto refresh = [=] {
            const auto face = faces.at(selector->currentIndex()).toObject();
            drawFace(*scene, model->harness(), *c, face);
            caption->setText(faceCaption(*record, face));
        };
        QObject::connect(selector, &QComboBox::currentIndexChanged, &dialog, refresh);
        refresh();
    } else {
        caption->setText(Tr::tr("Physical pinout unavailable. %1").arg(connectorUnavailable(model->library(), *c, record)));
    }
    auto *details = new QTextBrowser(&dialog);
    details->setOpenExternalLinks(true);
    details->setHtml(availableParts(model->harness(), model->library(), *c, record));
    layout->addWidget(details, 1);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.exec();
}
} // namespace tbh::app
