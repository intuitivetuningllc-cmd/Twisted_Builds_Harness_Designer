// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/CatalogProductPicture.h"
#include "ui/CatalogIllustration.h"

#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QJsonObject>
#include <QLabel>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QVBoxLayout>

#include <utility>

namespace tbh::app {
namespace {
using namespace Qt::StringLiterals;
class Tr { Q_DECLARE_TR_FUNCTIONS(tbh::app::CatalogProductPicture) };

constexpr auto hdCatalog = "https://www.te.com/content/dam/te-com/documents/industrial-and-commercial-transportation/global/ict-hd30-hdp20-cat-a4-en.pdf";
const QColor rim(28, 33, 36);

void surface(QPainter &p, const QPainterPath &path, QColor top, QColor bottom, QColor edge = rim)
{
    const QRectF bounds = path.boundingRect();
    QLinearGradient gradient(bounds.topLeft(), bounds.bottomLeft());
    gradient.setColorAt(0, top);
    gradient.setColorAt(1, bottom);
    p.setPen(QPen(edge, 0.85, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(gradient);
    p.drawPath(path);
}

QPainterPath ellipse(const QRectF &rect)
{
    QPainterPath path;
    path.addEllipse(rect);
    return path;
}

QPainterPath rounded(const QRectF &rect, qreal radius)
{
    QPainterPath path;
    path.addRoundedRect(rect, radius, radius);
    return path;
}

struct ClampVariant {
    const char *partNumber;
    const char *model;
    const char *drawing;
    const char *revision;
    qreal reach;
    qreal radius;
    qreal hole;
};

const ClampVariant clamps[] = {
    {"151-01439", "RCA90LM12", "102", "10.1", 112, 25, 12.95},
    {"151-01457", "RCB90SM8", "101", "13.1", 75, 31, 8.31},
    {"151-01493", "RCC90SM10", "103", "09.1", 87, 47, 10.29},
};

void drawClamp(QPainter &p, const ClampVariant &variant)
{
    // Three-quarter view of the open ratchet. X follows the part from the
    // mounting foot through the hinge. U is depth across the molded body.
    const qreal origin = 128 + (variant.reach - 87) * 0.7;
    const qreal hinge = 44 + 2 * variant.radius;
    const auto floor = [&](qreal z) { return QTransform(1, -0.24, 0.47, 0.61, origin, 179 - z); };
    const auto side = [&](qreal u) { return QTransform(1, -0.24, 0, -1, origin + 0.47*u, 179 + 0.61*u); };

    const qreal left = -variant.reach;
    QPainterPath foot = rounded(QRectF(left, -25, variant.reach + 17, 50), 9);
    foot.setFillRule(Qt::OddEvenFill);
    const qreal holeSize = variant.hole * 1.65;
    foot.addEllipse(QPointF(left + 24, 0), holeSize, holeSize);
    surface(p, floor(-4).map(foot), QColor(140,151,152), QColor(82,92,95), QColor(67,74,77));
    surface(p, floor(0).map(foot), QColor(236,240,237), QColor(152,163,163), QColor(102,114,115));
    QPainterPath shoulder;
    shoulder.moveTo(-29, -25);
    shoulder.lineTo(-16, -25);
    shoulder.lineTo(-16, 25);
    shoulder.lineTo(-29, 25);
    shoulder.closeSubpath();
    surface(p, floor(2).map(shoulder), QColor(179,190,187), QColor(121,137,137), QColor(141,154,155));

    QPainterPath cradle;
    cradle.moveTo(-17, 3);
    cradle.lineTo(hinge - 11, 3);
    cradle.quadTo(hinge + 2, 4, hinge + 7, 19);
    cradle.lineTo(hinge + 13, 39);
    cradle.lineTo(hinge - 7, 42);
    cradle.cubicTo(hinge - 21, 11, 35, 9, 20, 40 + variant.radius * 0.22);
    cradle.lineTo(9, 49 + variant.radius * 0.22);
    cradle.lineTo(-12, 44);
    cradle.closeSubpath();
    const QColor polymerTop(85,90,91), polymerBase(39,43,45);
    surface(p, side(-27).map(cradle), polymerTop, polymerBase);
    QPainterPath cradleBasin;
    cradleBasin.moveTo(20, 40 + variant.radius * 0.22);
    cradleBasin.cubicTo(35, 9, hinge - 21, 11, hinge - 7, 42);
    const QPainterPath farBasin = side(-27).map(cradleBasin);
    QPainterPath basin = farBasin;
    basin.connectPath(side(27).map(cradleBasin.toReversed()));
    basin.closeSubpath();
    surface(p, basin, QColor(62,68,71), QColor(116,122,119));
    for (int u : {-16, -5, 6, 17}) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(40,45,47), 3.2, Qt::SolidLine, Qt::RoundCap));
        p.drawPath(side(u).map(cradleBasin));
        p.setPen(QPen(QColor(148,153,149), 0.8));
        p.drawPath(side(u+1.5).map(cradleBasin));
    }
    surface(p, side(27).map(cradle), QColor(64,70,72), QColor(28,32,35));
    surface(p, floor(8).map(rounded(QRectF(-20,-28,35,56), 3)), QColor(74,79,80), QColor(36,42,45));
    surface(p, side(27).map(rounded(QRectF(hinge/2 - 9, 5, 17, 13), 3)),
        QColor(91,96,96), QColor(40,46,46));

    // The split latch and its release slot sit against the plated foot.
    const qreal latchHeight = variant.radius + 17;
    surface(p, side(-22).map(rounded(QRectF(-8, 8, 25, latchHeight), 4)), polymerTop, polymerBase);
    surface(p, side(22).map(rounded(QRectF(-8, 8, 25, latchHeight), 4)), polymerTop, polymerBase);
    QPainterPath latch = rounded(QRectF(-8,-23,26,46), 4);
    latch.setFillRule(Qt::OddEvenFill);
    latch.addRoundedRect(QRectF(-1,-16,13,32), 3, 3);
    surface(p, floor(latchHeight + 8).map(latch), QColor(132,139,136), QColor(67,73,76));
    for (int u : {-16,-7,2,11}) {
        surface(p, side(u).map(rounded(QRectF(-11, 10, 7, latchHeight-1), 2)),
            QColor(97,105,103), QColor(49,53,54));
    }
    surface(p, floor(latchHeight+12).map(rounded(QRectF(-14,-8,12,16), 2)),
        QColor(155,160,155), QColor(70,76,77));

    // Raised upper jaw with a curved strap and visible ratchet teeth.
    p.save();
    p.translate(origin + hinge + 6, 179 - hinge*0.24 - 35);
    p.rotate(-9);
    QPainterPath jaw;
    jaw.moveTo(-6, -5);
    jaw.cubicTo(11, 12, 53, 12, 72, -8);
    jaw.lineTo(73, 15);
    jaw.quadTo(26, 32, 0, 14);
    jaw.closeSubpath();
    surface(p, QTransform::fromTranslate(-14,-12).map(jaw), QColor(94,101,101), polymerBase);
    surface(p, jaw, QColor(102,111,108), QColor(31,36,38));
    QPainterPath strap;
    strap.moveTo(66, 6);
    strap.cubicTo(81, -10, 84, -40, 73, -64);
    strap.lineTo(91, -74);
    strap.cubicTo(105, -41, 104, -8, 83, 14);
    strap.quadTo(71, 19, 66, 6);
    surface(p, strap, QColor(108,116,113), QColor(35,41,42));
    p.save();
    p.setClipPath(strap);
    for (int y=-65; y<=10; y+=7) {
        p.setPen(QPen(QColor(34,39,42), 4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(71,y), QPointF(106,y-10));
        p.setPen(QPen(QColor(146,152,145), 1.1, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(71,y+1.3), QPointF(106,y-8.7));
    }
    p.restore();
    p.restore();
    surface(p, side(24).map(ellipse(QRectF(hinge-8, 23, 15, 17))), QColor(75,83,84), QColor(23,29,31));
}

void drawCylinder(QPainter &p, qreal x, qreal length, qreal height, QColor material, bool opening)
{
    const qreal y = 120-height/2;
    const qreal cap = height*0.30;
    surface(p, rounded(QRectF(x, y, length, height), cap*0.52), material.lighter(155), material.darker(155));
    surface(p, ellipse(QRectF(x+length-cap, y, cap, height)), material.lighter(110), material.darker(140));
    if (opening)
        surface(p, ellipse(QRectF(x+length-cap+4, y+5, cap-8, height-10)), QColor(23,29,31), QColor(65,70,68));
}

void drawCircularHousing(QPainter &p, bool metal, bool plug)
{
    const QColor body = metal ? QColor(150,161,161) : QColor(52,59,61);
    const qreal collar = plug ? 112 : 89;
    drawCylinder(p, 89, 229, 87, body, false);
    drawCylinder(p, 220, collar, plug ? 123 : 110, body, true);
    for (int x=227; x<220+collar-32; x+=13) {
        QPainterPath knurl;
        knurl.moveTo(x, 63);
        knurl.cubicTo(x-14, 92, x-12, 147, x, 174);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(body.darker(158), 3));
        p.drawPath(knurl);
        p.setPen(QPen(body.lighter(160), 1));
        p.drawPath(knurl.translated(3,0));
    }
    surface(p, ellipse(QRectF(220+collar-30, 79, 24, 82)), QColor(54,69,64), QColor(30,46,44));
}

void drawJiffyHousing(QPainter &p, bool size12)
{
    p.translate(0, 224);
    p.scale(1, -1);
    const QColor rubber(51,64,58);
    const qreal port = size12 ? 62 : 50;
    drawCylinder(p, 75, 69, port, rubber, false);
    drawCylinder(p, 117, 178, port+23, rubber, false);
    drawCylinder(p, 274, 73, port, rubber, true);
    drawCylinder(p, 187, 36, port+35, rubber, false);
    p.setPen(QPen(QColor(155,167,151), 1.4));
    p.drawLine(QPointF(129,135), QPointF(179,135));
    p.drawLine(QPointF(226,135), QPointF(271,135));
}

void drawBoot(QPainter &p, bool elbow, QColor rubber)
{
    QPainterPath profile;
    profile.moveTo(112,63);
    if (elbow) {
        profile.cubicTo(244,41,288,65,290,165);
        profile.lineTo(290,182);
        profile.lineTo(230,182);
        profile.cubicTo(230,106,222,123,112,170);
    } else {
        profile.cubicTo(217,54,220,102,337,97);
        profile.lineTo(337,143);
        profile.cubicTo(225,137,216,188,112,170);
    }
    profile.closeSubpath();
    surface(p, profile, rubber.lighter(174), rubber.darker(155));
    surface(p, ellipse(QRectF(83,63,43,107)), rubber.lighter(160), rubber.darker(160));
    surface(p, ellipse(QRectF(88,70,31,93)), QColor(25,29,31), rubber.darker(152));
    const auto exit = elbow ? QRectF(230,170,60,18) : QRectF(330,97,14,46);
    surface(p, ellipse(exit), rubber.lighter(145), rubber.darker(156));
    surface(p, ellipse(exit.adjusted(3,3,-3,-3)), QColor(20,24,26), QColor(50,56,57));
}

void drawLacing(QPainter &p)
{
    const QColor yarn(53,60,62);
    drawCylinder(p, 98, 160, 108, QColor(153,153,143), false);
    drawCylinder(p, 109, 138, 96, yarn, false);
    for (int x=116; x<231; x+=6) {
        QPainterPath turn;
        turn.moveTo(x,74);
        turn.cubicTo(x+12,86,x+12,147,x,164);
        p.setPen(QPen(QColor(117,123,122), 0.8));
        p.setBrush(Qt::NoBrush);
        p.drawPath(turn);
    }
    drawCylinder(p, 223, 40, 108, QColor(157,155,147), true);
    QPainterPath tail;
    tail.moveTo(208,151);
    tail.cubicTo(239,185,302,187,329,148);
    tail.quadTo(344,128,374,132);
    p.setPen(QPen(yarn, 8, Qt::SolidLine, Qt::RoundCap));
    p.drawPath(tail);
    p.setPen(QPen(yarn.lighter(145), 1.2, Qt::DotLine));
    p.drawPath(tail.translated(0,-1.5));
}

void drawLabelCassette(QPainter &p)
{
    QPainterPath caseShape;
    caseShape.addRoundedRect(QRectF(107,64,204,104), 15, 15);
    surface(p, caseShape.translated(7,12), QColor(168,168,162), QColor(68,70,69));
    surface(p, caseShape, QColor(224,223,213), QColor(130,134,132));
    surface(p, ellipse(QRectF(139,88,61,61)), QColor(80,84,83), QColor(44,46,46));
    surface(p, ellipse(QRectF(153,102,33,33)), QColor(177,52,50), QColor(101,31,35));
    surface(p, rounded(QRectF(211,87,76,42), 4), QColor(196,66,59), QColor(144,36,41));
    surface(p, rounded(QRectF(300,120,63,18), 2), QColor(193,68,58), QColor(156,40,44));
}

void drawAtum(QPainter &p)
{
    p.rotate(-9);
    drawCylinder(p, 80, 258, 89, QColor(48,51,53), false);
    surface(p, ellipse(QRectF(315,81,19,78)), QColor(170,171,151), QColor(90,95,85));
    surface(p, ellipse(QRectF(318,86,13,68)), QColor(26,31,32), QColor(63,66,62));
}

void drawStraightBackshell(QPainter &p)
{
    const QColor nylon(52,57,58);
    drawCylinder(p, 228, 108, 56, nylon, true);
    QPainterPath hood;
    hood.moveTo(98,76);
    hood.quadTo(143,60,188,81);
    hood.lineTo(252,94);
    hood.lineTo(252,146);
    hood.lineTo(188,159);
    hood.quadTo(143,174,98,164);
    hood.closeSubpath();
    surface(p, hood, nylon.lighter(181), nylon.darker(160));
    surface(p, rounded(QRectF(78,74,75,92), 11), nylon.lighter(150), nylon.darker(150));
    surface(p, rounded(QRectF(84,83,55,73), 8), QColor(35,41,43), QColor(72,80,80));
    for (int x=261; x<302; x+=10)
        surface(p, rounded(QRectF(x,93,5,54), 2), nylon.lighter(148), nylon.darker(138));
}

QImage renderPicture(const auto &draw)
{
    QImage image(880, 460, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(2,2);
    QLinearGradient backdrop(0,0,0,230);
    backdrop.setColorAt(0,QColor(240,243,241));
    backdrop.setColorAt(1,QColor(211,220,219));
    painter.setPen(Qt::NoPen);
    painter.setBrush(backdrop);
    painter.drawRoundedRect(QRectF(0,0,440,230), 9, 9);
    painter.save();
    painter.translate(220,180);
    painter.scale(1,0.22);
    QRadialGradient shadow(QPointF(0,0), 185);
    shadow.setColorAt(0, QColor(38,49,48,90));
    shadow.setColorAt(1, QColor(38,49,48,0));
    painter.setBrush(shadow);
    painter.drawEllipse(QPointF(0,0),185,185);
    painter.restore();
    draw(painter);
    painter.end();
    return image;
}

class PictureView final : public QWidget
{
public:
    PictureView(QImage image, QWidget *parent) : QWidget(parent), m_image(std::move(image))
    {
        setAccessibleName(Tr::tr("Product picture"));
        setMinimumHeight(120);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const auto available = rect().adjusted(4,4,-4,-4);
        const QSize size = m_image.size().scaled(available.size(), Qt::KeepAspectRatio);
        QRect frame(QPoint(), size);
        frame.moveCenter(available.center());
        QPainter painter(this);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(frame, m_image);
    }

private:
    QImage m_image;
};
} // namespace

CatalogProductPicture catalogProductPicture(const QJsonObject &part)
{
    const auto pn = part.value(u"partNumber").toString();
    const auto manufacturer = part.value(u"manufacturer").toString();
    const auto type = part.value(u"type").toString();
    if (manufacturer.compare(u"HellermannTyton"_s, Qt::CaseInsensitive) == 0 && type == u"clamp") {
        for (const auto &variant : clamps) {
            if (pn != QLatin1StringView(variant.partNumber)) continue;
            const auto id = QString::fromLatin1(variant.drawing);
            return {u"ratchet-p-clamp-"_s + pn,
                Tr::tr("Original illustration of %1 / %2").arg(pn, QString::fromLatin1(variant.model)),
                u"https://www.hellermanntyton.com/shared/assets/CAD_15-0341-%1-CSU.pdf"_s.arg(id),
                Tr::tr("HellermannTyton drawing 15-0341-%1-CSU, revision %2, sheets 1–2")
                    .arg(id, QString::fromLatin1(variant.revision)),
                renderPicture([&](QPainter &p) { drawClamp(p, variant); })};
        }
    }
    if (manufacturer.compare(u"Alpha Wire"_s, Qt::CaseInsensitive) == 0 && pn == u"805060B" && type == u"lacing") {
        return {u"alpha-fit-805060b"_s, Tr::tr("Representative Alpha Wire FIT lacing tape"),
            u"https://www.alphawire.com/products/accessories/fit-wire-management/lacing-tape/805060b"_s,
            Tr::tr("Alpha Wire 805060B construction and product reference"), renderPicture(drawLacing)};
    }
    if (manufacturer.compare(u"DYMO"_s, Qt::CaseInsensitive) == 0 && pn == u"18438" && type == u"continuous-label") {
        return {u"dymo-rhino-vinyl-18438"_s, Tr::tr("Representative red RHINO vinyl label cartridge"),
            u"https://download.dymo.com/dymo/Sell%20Sheets/Rhino_6000_Product_Sheet_US.pdf#page=2"_s,
            Tr::tr("DYMO RHINO 6000 sell sheet, vinyl ordering table"), renderPicture(drawLabelCassette)};
    }
    if (manufacturer.compare(u"TE Connectivity"_s, Qt::CaseInsensitive) != 0) return {};
    if (pn == u"NB12034001" && type == u"shrink-tubing") {
        return {u"raychem-atum-nb12034001"_s, Tr::tr("Representative RAYCHEM ATUM dual-wall tubing"),
            u"https://www.te.com/en/product-NB12034001.html"_s,
            Tr::tr("TE NB12034001 product reference"), renderPicture(drawAtum)};
    }
    if (pn == u"1011-235-0405" && type == u"backshell") {
        return {u"deutsch-dt-1011-235-0405"_s, Tr::tr("Original illustration of straight DT backshell 1011-235-0405"),
            u"https://www.te.com/en/product-1011-235-0405.html"_s,
            Tr::tr("TE product page and customer drawing 1011-235-0405 revision A4"),
            renderPicture(drawStraightBackshell)};
    }
    const auto family = part.value(u"family").toString();
    const bool metal = family == u"DEUTSCH HD30";
    if (type == u"connector" && (metal || family == u"DEUTSCH HDP20")) {
        const bool plug = pn.startsWith(u"HD36-") || pn.startsWith(u"HDP26-");
        const auto form = plug ? Tr::tr("plug") : Tr::tr("receptacle");
        return {family + (plug ? u"-plug"_s : u"-receptacle"_s),
            Tr::tr("Representative %1 %2 exterior").arg(family, form),
            QString::fromLatin1(hdCatalog) + u"#page=8"_s,
            Tr::tr("TE DEUTSCH HD30 & HDP20 catalog, pages 7–8"),
            renderPicture([&](QPainter &p) { drawCircularHousing(p, metal, plug); })};
    }
    if (type == u"connector-boot" && family == u"DEUTSCH HD30/HDP20") {
        const bool elbow = part.value(u"bootKind").toString() == u"90-degree";
        const auto color = part.value(u"color").toString();
        QColor rubber(50,55,55);
        if (color.compare(u"Yellow"_s, Qt::CaseInsensitive) == 0) rubber = QColor(181,150,54);
        if (color.compare(u"Gray"_s, Qt::CaseInsensitive) == 0) rubber = QColor(111,120,121);
        return {u"deutsch-molded-boot-%1-%2"_s.arg(elbow ? u"90"_s : u"180"_s, color),
            elbow ? Tr::tr("Representative right-angle DEUTSCH molded boot") : Tr::tr("Representative straight DEUTSCH molded boot"),
            QString::fromLatin1(hdCatalog) + u"#page=17"_s,
            Tr::tr("TE DEUTSCH HD30 & HDP20 catalog, boot table and product photographs, page 17"),
            renderPicture([&](QPainter &p) { drawBoot(p, elbow, rubber); })};
    }
    if (type == u"splice" && (pn == u"JS-12-00" || pn == u"JS-16-00")) {
        return {u"deutsch-jiffy-"_s + pn,
            Tr::tr("Representative DEUTSCH Jiffy Splice housing exterior"),
            u"https://www.te.com/content/dam/te-com/documents/industrial-and-commercial-transportation/global/ts-ict-splice-a4.pdf#page=2"_s,
            Tr::tr("TE DEUTSCH Jiffy Splice brief, assembly illustration and ordering table"),
            renderPicture([&](QPainter &p) { drawJiffyHousing(p, pn == u"JS-12-00"); })};
    }
    return {};
}

void showCatalogProductPicture(const QJsonObject &part, QWidget *parent)
{
    auto picture = catalogProductPicture(part);
    if (picture.image.isNull()) {
        const auto fallback = catalogIllustration(part);
        if (fallback.kind != IllustrationKind::Representative) return;
        picture.image = fallback.image;
        picture.scope = fallback.caption;
        picture.referenceUrl = fallback.sourceUrl;
        picture.referenceLocator = Tr::tr("Technical documentation for this part");
    }
    if (picture.image.isNull()) return;
    QDialog dialog(parent);
    dialog.setWindowTitle(Tr::tr("Technical reference illustration — %1").arg(part.value(u"partNumber").toString()));
    auto *layout = new QVBoxLayout(&dialog);
    auto *view = new PictureView(picture.image, &dialog);
    layout->addWidget(view, 1);
    auto *caption = new QLabel(picture.scope, &dialog);
    caption->setWordWrap(true);
    layout->addWidget(caption);
    auto *source = new QLabel(u"<a href=\"%1\">%2</a>"_s.arg(picture.referenceUrl.toHtmlEscaped(),
        picture.referenceLocator.toHtmlEscaped()), &dialog);
    source->setWordWrap(true);
    source->setOpenExternalLinks(true);
    if (!picture.referenceUrl.isEmpty()) layout->addWidget(source);
    else source->hide();
    auto *credit = new QLabel(Tr::tr("Original Twisted Builds artwork (GPL-3.0-or-later). Use the technical source for measurements and fit."), &dialog);
    credit->setWordWrap(true);
    layout->addWidget(credit);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.resize(720, 500);
    dialog.exec();
}

} // namespace tbh::app
