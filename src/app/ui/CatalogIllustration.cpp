// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/CatalogIllustration.h"

#include "io/CatalogCsv.h"
#include "model/ConnectorCatalog.h"
#include "ui/ConnectorPreview.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QBrush>

#include <algorithm>

namespace tbh::app {
namespace {
using namespace Qt::StringLiterals;
class Tr { Q_DECLARE_TR_FUNCTIONS(tbh::app::CatalogIllustration) };

// Deliberately stylized, original component-recognition illustrations. No
// third-party photographs or drawing scans are redistributed. Shapes use
// illustrative proportions, neutral colors and no undocumented pin markings.
const QColor ink(47, 65, 81), shell(72, 93, 108), light(208, 221, 229),
    shade(133, 156, 173), metal(204, 188, 142), copper(186, 119, 63), accent(39, 119, 143);

void outline(QPainter &p, const QColor &color = ink, qreal width = 2.5)
{
    p.setPen(QPen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
}

void tube(QPainter &p, QRectF box, QColor color, bool clear = false, bool braid = false)
{
    // Side wall and open end, not a cross-section measurement.
    const qreal cap = box.height() * 0.32;
    const QRectF body(box.x() + cap / 2, box.y(), box.width() - cap, box.height());
    QLinearGradient fill(body.topLeft(), body.bottomLeft());
    fill.setColorAt(0, color.lighter(155));
    fill.setColorAt(0.55, color);
    fill.setColorAt(1, color.darker(140));
    outline(p);
    p.setBrush(QBrush(fill));
    p.drawRoundedRect(body, cap * 0.45, cap * 0.45);
    p.setBrush(color.darker(125));
    p.drawEllipse(QRectF(box.left(), box.top(), cap, box.height()));
    p.setBrush(clear ? QColor(226, 239, 243) : ink);
    p.drawEllipse(QRectF(box.right() - cap, box.top(), cap, box.height()));
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(color.lighter(180), 3));
    p.drawEllipse(QRectF(box.right() - cap + 4, box.top() + 9, cap - 8, box.height() - 18));
    if (braid) {
        p.save();
        p.setClipRect(body.adjusted(1, 3, -cap/2, -3));
        outline(p, QColor(218, 230, 232, 175), 2);
        for (qreal x = body.left() - box.height(); x < body.right(); x += 13) {
            p.drawLine(QPointF(x, body.top()), QPointF(x + box.height(), body.bottom()));
            p.drawLine(QPointF(x, body.bottom()), QPointF(x + box.height(), body.top()));
        }
        p.restore();
    }
}

void housing(QPainter &p, bool header, bool circular)
{
    outline(p);
    if (circular) {
        tube(p, QRectF(130, 70, 230, 115), shade);
        // The simplified exterior has no visible terminal arrangement.
        p.setBrush(light);
        p.drawEllipse(QRectF(315, 76, 48, 102));
        return;
    }
    const QPolygonF side = QPolygonF() << QPointF(99,96) << QPointF(148,63) << QPointF(370,82)
        << QPointF(370,157) << QPointF(323,197) << QPointF(99,177);
    p.setBrush(shell);
    p.drawPolygon(side);
    p.setBrush(shade);
    p.drawPolygon(QPolygonF() << QPointF(99,96) << QPointF(148,63) << QPointF(370,82) << QPointF(323,115));
    p.setBrush(light);
    p.drawPolygon(QPolygonF() << QPointF(323,115) << QPointF(370,82) << QPointF(370,157) << QPointF(323,197));
    p.setBrush(shell.darker(120));
    p.drawRoundedRect(QRectF(148,106,116,44), 7, 7);
    p.setBrush(light);
    p.drawRoundedRect(QRectF(190,52,92,20), 5, 5);
    // No guessed cavity pattern or terminal count in a representative view.
    if (header) {
        p.setBrush(metal);
        p.drawRoundedRect(QRectF(83,168,246,20), 3, 3);
        p.drawRoundedRect(QRectF(116,185,174,15), 3, 3);
    }
}

void wire(QPainter &p, bool cable)
{
    const qreal size = cable ? 86 : 54;
    tube(p, QRectF(65, 128-size/2, 275, size), accent);
    outline(p, copper, 5);
    for (int i = 0; i < 5; ++i)
        p.drawLine(QPointF(327, 116 + i*6), QPointF(410, 111 + i*8));
}

void ring(QPainter &p, bool fork)
{
    outline(p);
    p.setBrush(metal);
    if (fork) {
        QPainterPath shape;
        shape.moveTo(75,80); shape.lineTo(145,80); shape.lineTo(145,113);
        shape.lineTo(190,113); shape.lineTo(190,80); shape.lineTo(260,80);
        shape.lineTo(260,160); shape.lineTo(75,160); shape.closeSubpath();
        p.drawPath(shape);
    } else {
        p.drawEllipse(QRectF(79,58,142,142));
        p.setBrush(QColor(244,247,250));
        p.drawEllipse(QRectF(120,99,60,60));
    }
    p.setBrush(metal.darker(105));
    p.drawRoundedRect(QRectF(202,103,78,52), 7, 7);
    tube(p, QRectF(268,94,142,70), metal);
}

void tape(QPainter &p)
{
    outline(p);
    p.setBrush(shell);
    p.drawRoundedRect(QRectF(95,65,164,142), 14, 14);
    p.setBrush(shade);
    p.drawEllipse(QRectF(74,65,164,142));
    p.setBrush(QColor(244,247,250));
    p.drawEllipse(QRectF(125,105,64,62));
    p.setBrush(shell.lighter(125));
    p.drawPolygon(QPolygonF() << QPointF(233,170) << QPointF(398,162)
        << QPointF(407,190) << QPointF(239,205));
}

void clamp(QPainter &p)
{
    outline(p, ink, 32);
    p.setBrush(Qt::NoBrush);
    p.drawArc(QRectF(126,39,162,162), 36*16, 288*16);
    outline(p, shade, 23);
    p.drawArc(QRectF(126,39,162,162), 36*16, 288*16);
    outline(p);
    p.setBrush(shell);
    p.drawRoundedRect(QRectF(256,148,131,51), 6, 6);
    p.setBrush(QColor(244,247,250));
    p.drawEllipse(QRectF(340,160,28,28));
}

void boot(QPainter &p, const QString &kind)
{
    outline(p, ink, 48);
    p.setBrush(Qt::NoBrush);
    QPainterPath path;
    path.moveTo(100,130); path.lineTo(224,130);
    if (kind == u"45-degree") path.lineTo(348,58);
    else if (kind == u"90-degree") { path.quadTo(335,130,335,50); }
    else if (kind.contains(u"breakout") || kind == u"multi-leg") {
        path.lineTo(365,70); path.moveTo(224,130); path.lineTo(365,190);
    } else path.lineTo(374,130);
    p.drawPath(path);
    outline(p, shell, 40);
    p.drawPath(path);
    tube(p, QRectF(65,82,105,96), shell);
}

QString sourceLink(const QJsonObject &record)
{
    for (const auto key : {QStringView(u"productUrl"), QStringView(u"datasheetUrl")}) {
        const auto url = record.value(key).toString();
        if (io::catalog::isWebUrl(url)) return url;
    }
    for (const auto &value : record.value(u"sources").toArray()) {
        const auto source = value.toObject();
        for (const auto key : {QStringView(u"currentUrl"), QStringView(u"url")}) {
            const auto url = source.value(key).toString();
            if (io::catalog::isWebUrl(url)) return url;
        }
    }
    return {};
}
}

CatalogIllustration catalogIllustration(const QJsonObject &record)
{
    const auto category = record.value(u"category").toString();
    const auto type = record.value(u"type").toString();
    if (record.isEmpty()) return {};
    const bool known = std::any_of(io::catalog::types().begin(), io::catalog::types().end(),
        [&](const auto &entry) { return category == QLatin1StringView(entry.category) && type == QLatin1StringView(entry.name); });
    if (!known || type == u"hardware" || type == u"mount") return {IllustrationKind::Unavailable, {}, Tr::tr("Item illustration unavailable."), sourceLink(record)};

    // Physical geometry is provided only by the existing validated exact-part
    // face model, never inferred from a generic illustration.
    const auto face = catalogConnectorFaceIllustration(record);
    if (!face.isNull()) {
        const auto faces = record.value(u"physicalFaces").toArray();
        const auto source = record.value(u"sources").toArray().at(faces.first().toObject().value(u"sourceIndex").toInt()).toObject();
        return {IllustrationKind::ExactDrawing, face,
            Tr::tr("Exact part — original drawing-derived identification illustration (%1, drawing %2 rev %3). Not a dimensional drawing.")
                .arg(faces.first().toObject().value(u"view").toString(), source.value(u"documentNumber").toString(), source.value(u"revision").toString()),
            source.value(u"currentUrl").toString(source.value(u"url").toString())};
    }

    QImage image(480, 260, QImage::Format_ARGB32_Premultiplied);
    image.fill(QColor(244,247,250));
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(216,225,232), 1));
    p.drawRoundedRect(QRectF(3,3,474,254), 12, 12);
    if (category == u"wires-cables") wire(p, type == u"cable");
    else if (category == u"connectors") housing(p, type == u"header", record.value(u"family").toString().contains(u"AS Standard", Qt::CaseInsensitive));
    else if (category == u"sleeving") tube(p, QRectF(76,82,330,96), shell, false, true);
    else if (category == u"heat-shrink") tube(p, QRectF(76,82,330,96), record.value(u"optical").toString() == u"clear" ? light : shell, record.value(u"optical").toString() == u"clear");
    else if (category == u"boots-backshells") boot(p, record.value(u"bootKind").toString());
    else if (category == u"tape-wrap") tape(p);
    else if (category == u"contacts-seals-plugs") {
        if (type == u"contact" || type == u"terminal") {
            tube(p, QRectF(75,102,182,57), metal);
            tube(p, QRectF(248,116,155,30), metal);
        } else tube(p, QRectF(142,67,193,126), shade);
    } else if (category == u"labels-markers") {
        tube(p, QRectF(76,91,330,78), light, true);
        outline(p); p.setBrush(Qt::white); p.drawRoundedRect(QRectF(142,103,182,54), 4, 4);
        p.setPen(QPen(ink, 2)); p.drawLine(158,120,305,120); p.drawLine(158,137,255,137);
    } else if (category == u"lacing-ties") {
        outline(p, accent, 12); p.setBrush(Qt::NoBrush); p.drawEllipse(QRectF(108,39,221,171));
        p.drawLine(QPointF(318,156),QPointF(412,202)); outline(p); p.setBrush(shell); p.drawRoundedRect(QRectF(307,139,35,36),5,5);
    } else if (category == u"crimp-terminations") {
        if (type == u"ring" || type == u"fork") ring(p,type == u"fork");
        else tube(p,QRectF(91,91,303,78),metal);
    } else if (category == u"splices-shield-terminations") {
        const bool clear = type == u"solder-sleeve" || type == u"shield-termination" || type == u"solder-splice";
        tube(p,QRectF(73,87,336,86),clear ? light : metal,clear);
        outline(p, copper, 8); p.drawLine(200,95,200,165); p.drawLine(258,95,258,165);
    } else if (category == u"adhesives") {
        outline(p); p.setBrush(light); p.drawRoundedRect(QRectF(100,85,250,90),10,10);
        p.setBrush(shell); p.drawRoundedRect(QRectF(65,95,45,70),4,4);
        p.setBrush(shade); p.drawPolygon(QPolygonF() << QPointF(350,103) << QPointF(423,124) << QPointF(423,136) << QPointF(350,157));
        p.setBrush(Qt::white); p.drawRect(QRectF(150,105,140,49));
    } else if (category == u"mounting-hardware") clamp(p);
    else return {IllustrationKind::Unavailable, {}, Tr::tr("Item illustration unavailable."), sourceLink(record)};
    p.end();
    const QString text = category == u"connectors"
        ? Tr::tr("Representative housing illustration — original TBH artwork, not the exact product or a cavity map.")
        : Tr::tr("Representative component-type illustration — original TBH artwork, not an exact product photo or dimensional drawing.");
    return {IllustrationKind::Representative, image, text, sourceLink(record)};
}

} // namespace tbh::app
