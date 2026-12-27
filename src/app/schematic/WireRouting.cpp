// SPDX-License-Identifier: GPL-3.0-or-later
#include "diagnostics/LocalDiagnostics.h"
#include "schematic/WireRouting.h"

#include <QLineF>
#include <QPolygonF>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <iterator>
#include <limits>
#include <queue>

namespace tbh::app {
namespace {

using Points = std::vector<QPointF>;
constexpr qreal kStub = 16;
constexpr qreal kEdgeTolerance = 0.001;

bool crosses(QPointF a, QPointF b, const QRectF &rect)
{
    // Clip the segment against the interior. Its edges remain passable waypoints.
    const QRectF inside = rect.adjusted(kEdgeTolerance, kEdgeTolerance, -kEdgeTolerance, -kEdgeTolerance);
    qreal first = 0;
    qreal last = 1;
    const auto clip = [&](qreal origin, qreal delta, qreal low, qreal high) {
        if (delta == 0)
            return origin >= low && origin <= high;
        const qreal near = (low - origin) / delta;
        const qreal far = (high - origin) / delta;
        const auto [enter, leave] = std::minmax(near, far);
        first = std::max(first, enter);
        last = std::min(last, leave);
        return first <= last;
    };
    return clip(a.x(), b.x() - a.x(), inside.left(), inside.right())
           && clip(a.y(), b.y() - a.y(), inside.top(), inside.bottom());
}

bool clear(QPointF a, QPointF b, const std::vector<QRectF> &obstacles)
{
    return std::none_of(obstacles.begin(), obstacles.end(), [&](const QRectF &rect) { return crosses(a, b, rect); });
}

bool clear(const Points &points, const std::vector<QRectF> &obstacles)
{
    for (size_t i = 1; i < points.size(); ++i) {
        if (!clear(points[i - 1], points[i], obstacles))
            return false;
    }
    return true;
}

QPainterPath polyline(const Points &points)
{
    QPainterPath path(points.front());
    for (size_t i = 1; i < points.size(); ++i)
        path.lineTo(points[i]);
    return path;
}

Points compact(Points points)
{
    Points result;
    for (const QPointF &p : points) {
        if (!result.empty() && result.back() == p)
            continue;
        if (result.size() >= 2) {
            const QPointF u = result.back() - result[result.size() - 2];
            const QPointF v = p - result.back();
            if (std::abs(u.x() * v.y() - u.y() * v.x()) < kEdgeTolerance && QPointF::dotProduct(u, v) > 0)
                result.pop_back();
        }
        result.push_back(p);
    }
    return result;
}

Points orthogonalDetour(QPointF a, QPointF b, const std::vector<QRectF> &obstacles)
{
    if (!clear(a, a, obstacles) || !clear(b, b, obstacles))
        return {};
    std::vector<qreal> xs{a.x(), b.x()};
    std::vector<qreal> ys{a.y(), b.y()};
    for (const QRectF &rect : obstacles) {
        xs.insert(xs.end(), {rect.left(), rect.right()});
        ys.insert(ys.end(), {rect.top(), rect.bottom()});
    }
    for (auto *axis : {&xs, &ys}) {
        std::sort(axis->begin(), axis->end());
        axis->erase(std::unique(axis->begin(), axis->end()), axis->end());
    }
    const size_t width = xs.size();
    const size_t count = width * ys.size();
    const auto index = [&](QPointF p) {
        return size_t(std::lower_bound(ys.begin(), ys.end(), p.y()) - ys.begin()) * width
               + size_t(std::lower_bound(xs.begin(), xs.end(), p.x()) - xs.begin());
    };
    const auto point = [&](size_t i) { return QPointF(xs[i % width], ys[i / width]); };
    const size_t start = index(a);
    const size_t finish = index(b);
    std::vector<qreal> distance(count, std::numeric_limits<qreal>::infinity());
    std::vector<size_t> previous(count, count);
    using Visit = std::pair<qreal, size_t>;
    std::priority_queue<Visit, std::vector<Visit>, std::greater<Visit>> pending;
    distance[start] = 0;
    pending.emplace((b - a).manhattanLength(), start);
    while (!pending.empty()) {
        const auto [estimate, current] = pending.top();
        pending.pop();
        const QPointF from = point(current);
        if (estimate > distance[current] + (b - from).manhattanLength())
            continue;
        if (current == finish) {
            Points points;
            for (size_t i = finish; i != count; i = previous[i])
                points.push_back(point(i));
            std::reverse(points.begin(), points.end());
            return compact(std::move(points));
        }
        const size_t x = current % width;
        const std::array<size_t, 4> neighbors{x > 0 ? current - 1 : count, x + 1 < width ? current + 1 : count,
                                               current >= width ? current - width : count,
                                               current + width < count ? current + width : count};
        for (const size_t next : neighbors) {
            if (next == count)
                continue;
            const QPointF to = point(next);
            const qreal cost = distance[current] + (to - from).manhattanLength();
            if (cost >= distance[next] || !clear(from, to, obstacles))
                continue;
            distance[next] = cost;
            previous[next] = current;
            pending.emplace(cost + (b - to).manhattanLength(), next);
        }
    }
    return {};
}

Points leg(QPointF a, QPointF b, SchematicRouteStyle style, const std::vector<QRectF> &obstacles,
           std::optional<qreal> preferredRun)
{
    if (style == SchematicRouteStyle::Direct && clear(a, b, obstacles))
        return {a, b};
    if (style == SchematicRouteStyle::Angle45) {
        const QPointF delta = b - a;
        const qreal d = std::min(std::abs(delta.x()), std::abs(delta.y()));
        const QPointF diagonal(std::copysign(d, delta.x()), std::copysign(d, delta.y()));
        for (const QPointF corner : {a + diagonal, b - diagonal}) {
            if (clear({a, corner, b}, obstacles))
                return compact({a, corner, b});
        }
    }
    const qreal mid = preferredRun.value_or((a.x() + b.x()) / 2);
    const Points normal{a, {mid, a.y()}, {mid, b.y()}, b};
    if (clear(normal, obstacles))
        return compact(normal);
    const Points detour = orthogonalDetour(a, b, obstacles);
    if (style != SchematicRouteStyle::Angle45 || detour.size() < 3)
        return detour;
    Points chamfered{detour.front()};
    for (size_t i = 1; i + 1 < detour.size(); ++i) {
        const QPointF p = detour[i];
        const QPointF before = detour[i - 1] - p;
        const QPointF after = detour[i + 1] - p;
        const qreal d = std::min({qreal(24), before.manhattanLength() / 2, after.manhattanLength() / 2});
        const QPointF entry = p + before * (d / before.manhattanLength());
        const QPointF exit = p + after * (d / after.manhattanLength());
        if (clear(entry, exit, obstacles))
            chamfered.insert(chamfered.end(), {entry, exit});
        else
            chamfered.push_back(p);
    }
    chamfered.push_back(detour.back());
    return chamfered;
}

} // namespace

bool crossesSchematicObstacle(const QPainterPath &path, const std::vector<QRectF> &obstacles)
{
    for (const QPolygonF &polygon : path.toSubpathPolygons()) {
        for (qsizetype i = 1; i < polygon.size(); ++i) {
            if (!clear(polygon[i - 1], polygon[i], obstacles))
                return true;
        }
    }
    return false;
}

SchematicRoute routeSchematicWire(const Anchor &a, const Anchor &b, SchematicRouteStyle style,
                                  const std::vector<QRectF> &obstacles, std::optional<qreal> legacyRun,
                                  const std::vector<QPointF> &bends)
{
    diagnostics::Span operation(u"routing.schematic", true);
    struct Lead { QPointF tip; bool allowed; };
    const auto leadEnd = [&](const Anchor &anchor) -> Lead {
        auto other = obstacles;
        qreal minimum = 4;
        const QPointF direction = anchor.outward();
        if (anchor.connectorBody && !direction.isNull()) {
            const auto &body = *anchor.connectorBody;
            const bool outward = QPointF::dotProduct(anchor.point - body.center(), direction) > 0;
            if (outward) {
                const auto own = std::find_if(other.begin(), other.end(), [&](const auto &r) {
                    return (r.center() - body.center()).manhattanLength() < 0.001 && r.contains(body);
                });
                if (own != other.end()) {
                    qreal exit = std::numeric_limits<qreal>::infinity();
                    if (std::abs(direction.x()) > 1e-6)
                        exit = std::min(exit, ((direction.x() > 0 ? own->right() : own->left()) - anchor.point.x()) / direction.x());
                    if (std::abs(direction.y()) > 1e-6)
                        exit = std::min(exit, ((direction.y() > 0 ? own->bottom() : own->top()) - anchor.point.y()) / direction.y());
                    minimum = std::max(minimum, exit + 0.01);
                    other.erase(own);
                }
            }
        }
        for (const qreal requested : {kStub, qreal(12), qreal(8), qreal(4)}) {
            const qreal length = std::max(minimum, requested);
            const QPointF tip = anchor.point + direction * length;
            if (clear(anchor.point, tip, other) && clear(tip, tip, obstacles))
                return {tip, true};
        }
        return {anchor.point + direction * std::max(minimum, kStub), false};
    };
    const auto leadA = leadEnd(a), leadB = leadEnd(b);
    const QPointF start = leadA.tip;
    const QPointF end = leadB.tip;
    const qreal mid = legacyRun.value_or((start.x() + end.x()) / 2);
    const Points normal{a.point, start, {mid, start.y()}, {mid, end.y()}, end, b.point};
    if (style == SchematicRouteStyle::Legacy && bends.empty() && clear(normal, obstacles)) {
        const auto rounded = WireItem::roundedPath(normal, WireItem::kCornerRadius);
        if (!crossesSchematicObstacle(rounded, obstacles))
            return {rounded};
    }
    Points between{start};
    bool bendUnavailable = false;
    for (const QPointF &bend : bends) {
        const Points section = leg(between.back(), bend, style, obstacles, {});
        if (section.empty()) {
            bendUnavailable = true;
            continue;
        }
        between.insert(between.end(), std::next(section.begin()), section.end());
    }
    const Points tail = leg(between.back(), end, style, obstacles, bends.empty() ? legacyRun : std::nullopt);
    if (tail.empty()) {
        bendUnavailable |= !bends.empty();
        between = leg(start, end, style, obstacles, legacyRun);
    } else {
        between.insert(between.end(), std::next(tail.begin()), tail.end());
    }
    const bool blocked = between.empty() || !leadA.allowed || !leadB.allowed;
    if (between.empty())
        return {polyline(normal), true, bendUnavailable};
    if (style == SchematicRouteStyle::Legacy && !blocked && between.size() >= 2) {
        const auto rounded = WireItem::roundedPath(between, WireItem::kCornerRadius);
        if (!crossesSchematicObstacle(rounded, obstacles)) {
            QPainterPath path(a.point);
            path.lineTo(start);
            path.connectPath(rounded);
            path.lineTo(b.point);
            return {path, false, bendUnavailable};
        }
    }
    between.insert(between.begin(), a.point);
    between.push_back(b.point);
    return {polyline(between), blocked, bendUnavailable};
}

} // namespace tbh::app
