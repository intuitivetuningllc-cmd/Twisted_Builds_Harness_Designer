// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/Harness.h"
#include <QRectF>

namespace tbh {

// Stable, presentation-only drawing coordinates. Bounds are derived, not stored;
// origin is persisted independently for each canvas and never moves with growth.
struct GridCell {
    qint64 column = 0;
    qint64 row = 0;
    bool operator==(const GridCell &) const = default;
};

struct WorkspaceGrid {
    QPointF origin;
    double pitch = 152.4;
    qint64 firstColumn = 0, lastColumn = 25;
    qint64 firstRow = 0, lastRow = 25;
    QRectF rect() const;
    GridCell cellAt(QPointF point) const;
    QString location(QPointF point) const;
};

double workspaceGridStep(Units units);
QString workspaceGridKey(Units units);
QString gridColumnName(qint64 column);
QString gridCellName(GridCell cell);
WorkspaceGrid workspaceGrid(QPointF origin, Units units, const QRectF &contents = {});
WorkspaceGrid layoutWorkspaceGrid(const Harness &h, const QRectF &contents = {});
WorkspaceGrid schematicWorkspaceGrid(const Harness &h, const QString &sheetId, const QRectF &contents = {});
QStringList layoutBranchZones(const Harness &harness, const LayoutSegment &segment, const WorkspaceGrid &grid);

} // namespace tbh
