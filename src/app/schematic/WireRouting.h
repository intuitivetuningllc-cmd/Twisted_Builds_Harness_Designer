// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "schematic/SchematicItems.h"

namespace tbh::app {

struct SchematicRoute
{
    QPainterPath path;
    bool blocked = false;
    bool bendUnavailable = false;
};

SchematicRoute routeSchematicWire(const Anchor &a, const Anchor &b, SchematicRouteStyle style,
                                  const std::vector<QRectF> &obstacles, std::optional<qreal> legacyRun = {},
                                  std::optional<QPointF> bend = {});
bool crossesSchematicObstacle(const QPainterPath &path, const std::vector<QRectF> &obstacles);

} // namespace tbh::app
