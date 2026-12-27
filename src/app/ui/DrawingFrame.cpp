// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DrawingFrame.h"
#include "layout/LayoutScene.h"
#include "schematic/SchematicScene.h"

#include <QGraphicsScene>
#include <QPainter>
#include <algorithm>
#include <cmath>

namespace tbh::app {

QRectF drawingContentBounds(const QGraphicsScene &scene)
{
    const auto *layout = dynamic_cast<const LayoutScene *>(&scene);
    const auto *schematic = dynamic_cast<const SchematicScene *>(&scene);
    QRectF contents;
    for (const auto *item : scene.items()) {
        if (!item->isVisible()) continue;
        if (layout || schematic) {
            const auto type = item->type();
            if (type != ConnectorItemType && type != SensorItemType && type != SpliceItemType && type != FreeEndItemType
                && type != WireItemType && type != CableItemType && type != NoteItemType
                && type != LayoutNodeItemType && type != LayoutSegmentItemType && type != LayoutAccessoryItemType)
                continue; // temporary rubber bands, handles and decorations are not drawing content
        }
        contents |= item->sceneBoundingRect();
    }
    return contents;
}

std::optional<WorkspaceGrid> sceneWorkspaceGrid(const QGraphicsScene &scene, const QRectF &contents)
{
    const auto *layout = dynamic_cast<const LayoutScene *>(&scene);
    const auto *schematic = dynamic_cast<const SchematicScene *>(&scene);
    if (layout) return layoutWorkspaceGrid(layout->model()->harness(), contents);
    if (schematic) return schematicWorkspaceGrid(schematic->model()->harness(), schematic->currentSheet(), contents);
    return {};
}

std::optional<WorkspaceGrid> sceneWorkspaceGrid(const QGraphicsScene &scene)
{
    return sceneWorkspaceGrid(scene, drawingContentBounds(scene));
}

QRectF gridPrintBounds(const WorkspaceGrid &grid)
{
    const auto p = grid.pitch;
    return grid.rect().adjusted(-0.72 * p, -0.46 * p, 0, 0.52 * p);
}

void paintWorkspaceGridLines(QPainter *painter, const WorkspaceGrid &grid, const QRectF &visible, const QColor &color)
{
    const QRectF rect = visible.intersected(grid.rect());
    if (rect.isEmpty()) return;
    painter->save();
    painter->setPen(QPen(color, 0));
    const auto a = grid.cellAt(rect.topLeft()), b = grid.cellAt(rect.bottomRight());
    // No dense sub-pixel moiré when a very large drawing is fitted. Its full extent
    // and addresses remain unchanged; render individual cells again on zoom-in.
    const double screenPitch = std::abs(painter->worldTransform().m11()) * grid.pitch;
    const qint64 stride = std::max<qint64>(1, qint64(std::ceil(4 / std::max(0.001, screenPitch))));
    const auto firstColumn = std::max(grid.firstColumn, a.column);
    const auto firstRow = std::max(grid.firstRow, a.row);
    for (qint64 col = firstColumn; col <= std::min(grid.lastColumn + 1, b.column + 1); col += stride) {
        const double x = grid.origin.x() + col * grid.pitch;
        painter->drawLine(QLineF(x, rect.top(), x, rect.bottom()));
    }
    for (qint64 row = firstRow; row <= std::min(grid.lastRow + 1, b.row + 1); row += stride) {
        const double y = grid.origin.y() + row * grid.pitch;
        painter->drawLine(QLineF(rect.left(), y, rect.right(), y));
    }
    painter->setBrush(Qt::NoBrush);
    painter->drawRect(grid.rect());
    painter->restore();
}

void paintWorkspaceGridPrintLabels(QPainter *painter, const WorkspaceGrid &grid, Units units)
{
    painter->save();
    const auto rect = grid.rect();
    const auto p = grid.pitch;
    QFont f = painter->font();
    f.setPixelSize(std::max(1, qRound(p * 0.30)));
    painter->setFont(f);
    painter->setPen(QColor(70, 80, 90));
    // Keep very large overview pages legible. Omitted labels repeat on zoomed
    // screen views; the coordinate pitch and location calculation are the same.
    const auto columns = grid.lastColumn - grid.firstColumn + 1;
    const auto rows = grid.lastRow - grid.firstRow + 1;
    const auto columnStride = std::max<qint64>(1, (columns + 63) / 64);
    const auto rowStride = std::max<qint64>(1, (rows + 63) / 64);
    for (auto col = grid.firstColumn; col <= grid.lastColumn; col += columnStride)
        painter->drawText(QRectF(grid.origin.x() + col * p, rect.top() - 0.46*p, p, 0.46*p),
                          Qt::AlignCenter, gridColumnName(col));
    for (auto row = grid.firstRow; row <= grid.lastRow; row += rowStride)
        painter->drawText(QRectF(rect.left() - 0.72*p, grid.origin.y() + row*p, 0.72*p, p),
                          Qt::AlignCenter, QString::number(row));
    painter->drawText(QRectF(rect.left(), rect.bottom(), rect.width(), 0.52*p),
                      Qt::AlignRight | Qt::AlignVCenter, workspaceGridKey(units));
    painter->restore();
}
}
