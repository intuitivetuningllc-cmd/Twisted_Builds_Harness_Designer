// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/Harness.h"

namespace tbh::calc {

QPointF layoutControlPoint(QPointF a, QPointF b, const std::optional<QPointF> &bend);
std::optional<QPointF> layoutBendFromControl(QPointF a, QPointF b, QPointF control);
double layoutLength(QPointF a, QPointF b, const std::optional<QPointF> &bend, double parameter = 1.0);
double layoutParameter(QPointF a, QPointF b, const std::optional<QPointF> &bend, double fraction);
bool layoutPositionLocked(const LayoutNode &node);

enum class LayoutResizeError { None, InvalidGeometry, Locked, Cycle };

struct LayoutResize {
    LayoutResizeError error = LayoutResizeError::None;
    std::vector<LayoutNode> moved;
};

// Move the component on the B side of the resized edge, or the A side if B is fixed.
LayoutResize resizeLayout(const Harness &harness, const LayoutSegment &segment, double targetMm);

} // namespace tbh::calc
