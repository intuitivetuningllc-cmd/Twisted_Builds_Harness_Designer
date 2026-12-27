// SPDX-License-Identifier: GPL-3.0-or-later
#include "calc/LayoutGeometry.h"

#include <QHash>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace tbh::calc {
namespace {

double magnitude(QPointF point)
{
    return std::hypot(point.x(), point.y());
}

template <typename Speed>
double integrate(const Speed &speed, double a, double b, double first, double mid, double last,
                 double estimate, double tolerance, int depth)
{
    const double center = (a + b) / 2;
    const double left = speed((a + center) / 2);
    const double right = speed((center + b) / 2);
    const double leftArea = (center - a) * (first + 4 * left + mid) / 6;
    const double rightArea = (b - center) * (mid + 4 * right + last) / 6;
    const double difference = leftArea + rightArea - estimate;
    if (depth == 0 || std::abs(difference) <= 15 * tolerance)
        return leftArea + rightArea + difference / 15;
    return integrate(speed, a, center, first, left, mid, leftArea, tolerance / 2, depth - 1)
        + integrate(speed, center, b, mid, right, last, rightArea, tolerance / 2, depth - 1);
}

} // namespace

QPointF layoutControlPoint(QPointF a, QPointF b, const std::optional<QPointF> &bend)
{
    if (!bend)
        return (a + b) / 2;
    const QPointF d = b - a;
    return a + bend->x() * d + bend->y() * QPointF(-d.y(), d.x());
}

std::optional<QPointF> layoutBendFromControl(QPointF a, QPointF b, QPointF control)
{
    const QPointF direction = b - a;
    const double squared = QPointF::dotProduct(direction, direction);
    if (squared < 1e-10)
        return std::nullopt;
    const QPointF delta = control - a;
    const QPointF perpendicular(-direction.y(), direction.x());
    const QPointF bend(QPointF::dotProduct(delta, direction) / squared,
                       QPointF::dotProduct(delta, perpendicular) / squared);
    if (std::abs(bend.x() - 0.5) < 1e-8 && std::abs(bend.y()) < 1e-8)
        return std::nullopt;
    return bend;
}

double layoutLength(QPointF a, QPointF b, const std::optional<QPointF> &bend, double parameter)
{
    const double t = std::clamp(parameter, 0.0, 1.0);
    if (!bend || t == 0)
        return magnitude(b - a) * t;
    const QPointF first = layoutControlPoint({}, b - a, bend);
    const QPointF second = b - a - first;
    const auto speed = [&](double u) { return 2 * magnitude((1 - u) * first + u * second); };
    const double start = speed(0);
    const double mid = speed(t / 2);
    const double end = speed(t);
    const double estimate = t * (start + 4 * mid + end) / 6;
    if (!std::isfinite(estimate))
        return estimate;
    return integrate(speed, 0, t, start, mid, end, estimate, 1e-7, 24);
}

double layoutParameter(QPointF a, QPointF b, const std::optional<QPointF> &bend, double fraction)
{
    if (!bend || fraction <= 0 || fraction >= 1)
        return std::clamp(fraction, 0.0, 1.0);
    const double target = layoutLength(a, b, bend) * fraction;
    double lower = 0;
    double upper = 1;
    for (int i = 0; i < 40; ++i) {
        const double mid = (lower + upper) / 2;
        if (layoutLength(a, b, bend, mid) < target)
            lower = mid;
        else
            upper = mid;
    }
    return (lower + upper) / 2;
}

bool layoutPositionLocked(const LayoutNode &node)
{
    return node.extra.value(QStringLiteral("geometryLocked")).toBool();
}

LayoutResize resizeLayout(const Harness &harness, const LayoutSegment &segment, double targetMm)
{
    QHash<QString, const LayoutNode *> nodes;
    for (const LayoutNode &node : harness.layoutNodes)
        nodes.insert(node.id, &node);
    const auto *a = nodes.value(segment.nodeA);
    const auto *b = nodes.value(segment.nodeB);
    const double factor = layoutLength({}, {1, 0}, segment.bend);
    if (!a || !b || a == b || targetMm <= 0 || !std::isfinite(targetMm)
        || factor <= 0 || !std::isfinite(factor))
        return {LayoutResizeError::InvalidGeometry, {}};
    const QPointF chord = b->position - a->position;
    const double chordMm = magnitude(chord);
    if (!std::isfinite(chordMm))
        return {LayoutResizeError::InvalidGeometry, {}};
    const QPointF direction = chordMm > 0 ? chord / chordMm : QPointF(1, 0);
    const QPointF offset = (targetMm / factor - chordMm) * direction;
    if (magnitude(offset) * factor < 1e-7)
        return {};

    QMultiHash<QString, QString> neighbors;
    for (const LayoutSegment &edge : harness.layoutSegments) {
        if (edge.id != segment.id) {
            neighbors.insert(edge.nodeA, edge.nodeB);
            neighbors.insert(edge.nodeB, edge.nodeA);
        }
    }
    const auto component = [&](const QString &root) {
        QSet<QString> visited{root};
        std::vector<QString> pending{root};
        while (!pending.empty()) {
            const QString current = std::move(pending.back());
            pending.pop_back();
            for (const QString &neighbor : neighbors.values(current)) {
                if (!visited.contains(neighbor)) {
                    visited.insert(neighbor);
                    pending.push_back(neighbor);
                }
            }
        }
        return visited;
    };
    const auto locked = [&](const QSet<QString> &side) {
        return std::any_of(side.begin(), side.end(), [&](const QString &id) {
            const LayoutNode *node = nodes.value(id);
            return node && layoutPositionLocked(*node);
        });
    };
    QSet<QString> moving = component(segment.nodeB);
    if (moving.contains(segment.nodeA))
        return {LayoutResizeError::Cycle, {}};
    const bool reverse = locked(moving);
    if (reverse) {
        moving = component(segment.nodeA);
        if (locked(moving))
            return {LayoutResizeError::Locked, {}};
    }
    LayoutResize result;
    for (const LayoutNode &node : harness.layoutNodes) {
        if (moving.contains(node.id)) {
            LayoutNode moved = node;
            moved.position += reverse ? -offset : offset;
            if (!std::isfinite(moved.position.x()) || !std::isfinite(moved.position.y()))
                return {LayoutResizeError::InvalidGeometry, {}};
            result.moved.push_back(std::move(moved));
        }
    }
    return result;
}

} // namespace tbh::calc
