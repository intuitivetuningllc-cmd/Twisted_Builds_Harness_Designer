// SPDX-License-Identifier: GPL-3.0-or-later
#include "model/DrawingZones.h"

#include <algorithm>
#include <cmath>

namespace tbh {

QString schematicZoneKey(const QString &sheetId)
{
    return QStringLiteral("schematic:") + sheetId;
}

std::optional<DrawingFrame> drawingFrame(const Settings &settings, const QString &key)
{
    const auto o = settings.extra.value(u"drawingZones").toObject().value(key).toObject();
    for (const auto field : {QStringView(u"x"), QStringView(u"y"), QStringView(u"width"), QStringView(u"height"),
                             QStringView(u"rows"), QStringView(u"columns")}) {
        if (!o.value(field).isDouble() || !std::isfinite(o.value(field).toDouble()))
            return {};
    }
    const QRectF rect(o.value(u"x").toDouble(), o.value(u"y").toDouble(),
                      o.value(u"width").toDouble(), o.value(u"height").toDouble());
    const int rows = o.value(u"rows").toInt();
    const int columns = o.value(u"columns").toInt();
    if (rect.width() <= 0 || rect.height() <= 0 || rows < 1 || rows > 100 || columns < 1 || columns > 100)
        return {};
    return DrawingFrame{rect, rows, columns, o.value(u"internalLines").toBool(true)};
}

void setDrawingFrame(Settings &settings, const QString &key, const std::optional<DrawingFrame> &frame)
{
    auto frames = settings.extra.value(u"drawingZones").toObject();
    if (frame) {
        frames[key] = QJsonObject{{QStringLiteral("x"), frame->rect.x()}, {QStringLiteral("y"), frame->rect.y()},
            {QStringLiteral("width"), frame->rect.width()}, {QStringLiteral("height"), frame->rect.height()},
            {QStringLiteral("rows"), frame->rows}, {QStringLiteral("columns"), frame->columns},
            {QStringLiteral("internalLines"), frame->internalLines}};
    } else {
        frames.remove(key);
    }
    if (frames.isEmpty())
        settings.extra.remove(u"drawingZones");
    else
        settings.extra[u"drawingZones"] = frames;
}

QString zoneRowName(int row)
{
    QString name;
    for (int n = row + 1; n > 0; n = (n - 1) / 26)
        name.prepend(QChar(uchar('A' + (n - 1) % 26)));
    return name;
}

QString zoneAt(const DrawingFrame &frame, QPointF point)
{
    if (!frame.rect.contains(point))
        return {};
    const int row = std::clamp(int((point.y() - frame.rect.top()) / frame.rect.height() * frame.rows), 0, frame.rows - 1);
    const int column = std::clamp(int((point.x() - frame.rect.left()) / frame.rect.width() * frame.columns), 0, frame.columns - 1);
    return zoneRowName(row) + QString::number(column + 1);
}

QStringList layoutBranchZones(const Harness &harness, const LayoutSegment &segment, const DrawingFrame &frame)
{
    const auto node = [&](const QString &id) {
        return std::find_if(harness.layoutNodes.begin(), harness.layoutNodes.end(), [&](const auto &n) { return n.id == id; });
    };
    const auto first = node(segment.nodeA);
    const auto last = node(segment.nodeB);
    if (first == harness.layoutNodes.end() || last == harness.layoutNodes.end())
        return {};
    const QPointF a = first->position;
    const QPointF b = last->position;
    const QPointF delta = b - a;
    const QPointF c = segment.bend ? a + delta * segment.bend->x()
        + QPointF(-delta.y(), delta.x()) * segment.bend->y() : (a + b) / 2;
    // Intersect the quadratic drawing with every frame/grid boundary. Evaluate each
    // interval, so curves crossing out of a zone and back in are retained.
    std::vector<double> parameters{0, 1};
    const auto boundary = [&](double p0, double p1, double p2, double edge) {
        const double q = p0 - 2 * p1 + p2;
        const double l = 2 * (p1 - p0);
        const double k = p0 - edge;
        const auto append = [&](double t) {
            if (std::isfinite(t) && t > 0 && t < 1)
                parameters.push_back(t);
        };
        if (std::abs(q) < 1e-10) {
            if (std::abs(l) > 1e-10)
                append(-k / l);
        } else if (const double discriminant = l * l - 4 * q * k; discriminant >= 0) {
            append((-l - std::sqrt(discriminant)) / (2 * q));
            append((-l + std::sqrt(discriminant)) / (2 * q));
        }
    };
    for (int col = 0; col <= frame.columns; ++col)
        boundary(a.x(), c.x(), b.x(), frame.rect.left() + frame.rect.width() * col / frame.columns);
    for (int row = 0; row <= frame.rows; ++row)
        boundary(a.y(), c.y(), b.y(), frame.rect.top() + frame.rect.height() * row / frame.rows);
    std::sort(parameters.begin(), parameters.end());
    QStringList zones;
    const auto visit = [&](double t) {
        const QPointF p = (1 - t) * (1 - t) * a + 2 * t * (1 - t) * c + t * t * b;
        const QString zone = zoneAt(frame, p);
        if (!zone.isEmpty() && !zones.contains(zone))
            zones.append(zone);
    };
    for (size_t i = 0; i < parameters.size(); ++i) {
        visit(parameters[i]);
        if (i)
            visit((parameters[i - 1] + parameters[i]) / 2);
    }
    return zones;
}
} // namespace tbh
