// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "model/DrawingZones.h"

class QGraphicsScene;
class QPainter;
class QColor;

namespace tbh::app {
std::optional<WorkspaceGrid> sceneWorkspaceGrid(const QGraphicsScene &scene);
QRectF gridPrintBounds(const WorkspaceGrid &grid);
void paintWorkspaceGridLines(QPainter *painter, const WorkspaceGrid &grid, const QRectF &visible, const QColor &color);
void paintWorkspaceGridPrintLabels(QPainter *painter, const WorkspaceGrid &grid, Units units);
}
