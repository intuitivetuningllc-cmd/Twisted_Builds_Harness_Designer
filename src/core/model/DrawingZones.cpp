// SPDX-License-Identifier: GPL-3.0-or-later
#include "model/DrawingZones.h"

#include <QCoreApplication>
#include <algorithm>
#include <cmath>

namespace tbh {
namespace {
class Tr { Q_DECLARE_TR_FUNCTIONS(tbh::WorkspaceGrid) };
// Bounds keep even malformed, extremely large drawing coordinates finite.
qint64 indexAt(double distance, double pitch)
{
    if (!std::isfinite(distance)) return 0;
    return qint64(std::clamp(std::floor(distance / pitch + 1e-10), -1e9, 1e9));
}

// 1.4 frame metadata is retained in schema 7. Treat a valid larger legacy
// rectangle as a minimum workspace bound, not a separate frame or grid pitch.
QRectF includeLegacyExtent(const Settings &settings, const QString &key, const QRectF &contents)
{
    const auto frame = settings.extra.value(u"drawingZones").toObject().value(key).toObject();
    for (const auto field : {QStringView(u"x"), QStringView(u"y"), QStringView(u"width"), QStringView(u"height")}) {
        if (!frame.value(field).isDouble() || !std::isfinite(frame.value(field).toDouble())) return contents;
    }
    const QRectF legacy(frame.value(u"x").toDouble(), frame.value(u"y").toDouble(),
        frame.value(u"width").toDouble(), frame.value(u"height").toDouble());
    if (!legacy.isValid() || !std::isfinite(legacy.right()) || !std::isfinite(legacy.bottom())) return contents;
    return contents.isNull() ? legacy : contents.united(legacy);
}
}

double workspaceGridStep(Units units) { return units == Units::Inches ? 152.4 : 250.0; }
QString workspaceGridKey(Units units)
{
    return units == Units::Inches ? Tr::tr("Grid: 6 in × 6 in") : Tr::tr("Grid: 25 cm × 25 cm");
}

QString gridColumnName(qint64 column)
{
    QString name;
    const bool negative = column < 0;
    for (qint64 n = negative ? -column : column + 1; n > 0; n = (n - 1) / 26)
        name.prepend(QChar(ushort('A' + (n - 1) % 26)));
    return negative ? QStringLiteral("-") + name : name;
}

QString gridCellName(GridCell cell)
{
    if (cell.column < 0 || cell.row < 0)
        return Tr::tr("Column %1, row %2").arg(gridColumnName(cell.column)).arg(cell.row);
    return gridColumnName(cell.column) + QString::number(cell.row);
}

QRectF WorkspaceGrid::rect() const
{
    return {origin + QPointF(firstColumn * pitch, firstRow * pitch),
            QSizeF((lastColumn - firstColumn + 1) * pitch, (lastRow - firstRow + 1) * pitch)};
}

GridCell WorkspaceGrid::cellAt(QPointF point) const
{
    return {indexAt(point.x() - origin.x(), pitch), indexAt(point.y() - origin.y(), pitch)};
}

QString WorkspaceGrid::location(QPointF point) const { return gridCellName(cellAt(point)); }

WorkspaceGrid workspaceGrid(QPointF origin, Units units, const QRectF &contents)
{
    WorkspaceGrid grid{origin, workspaceGridStep(units)};
    if (!contents.isNull()) {
        const auto low = grid.cellAt(contents.topLeft());
        const auto high = grid.cellAt(contents.bottomRight());
        grid.firstColumn = std::min(grid.firstColumn, low.column);
        grid.firstRow = std::min(grid.firstRow, low.row);
        grid.lastColumn = std::max(grid.lastColumn, high.column);
        grid.lastRow = std::max(grid.lastRow, high.row);
    }
    return grid;
}

WorkspaceGrid layoutWorkspaceGrid(const Harness &h, const QRectF &contents)
{
    return workspaceGrid(h.settings.layoutGridOrigin, h.info.units, includeLegacyExtent(h.settings, QStringLiteral("layout"), contents));
}

WorkspaceGrid schematicWorkspaceGrid(const Harness &h, const QString &sheetId, const QRectF &contents)
{
    const auto &sheet = h.schematic.sheets[size_t(h.schematic.sheetIndex(sheetId))];
    return workspaceGrid(sheet.gridOrigin, h.info.units,
        includeLegacyExtent(h.settings, QStringLiteral("schematic:") + sheet.id, contents));
}

QStringList layoutBranchZones(const Harness &harness, const LayoutSegment &segment, const WorkspaceGrid &grid)
{
    const auto node = [&](const QString &id) {
        return std::find_if(harness.layoutNodes.begin(), harness.layoutNodes.end(), [&](const auto &n) { return n.id == id; });
    };
    const auto first = node(segment.nodeA), last = node(segment.nodeB);
    if (first == harness.layoutNodes.end() || last == harness.layoutNodes.end()) return {};
    const QPointF a = first->position, b = last->position, delta = b - a;
    const QPointF c = segment.bend ? a + delta * segment.bend->x()
        + QPointF(-delta.y(), delta.x()) * segment.bend->y() : (a + b) / 2;
    const auto low = grid.cellAt({std::min({a.x(), b.x(), c.x()}), std::min({a.y(), b.y(), c.y()})});
    const auto high = grid.cellAt({std::max({a.x(), b.x(), c.x()}), std::max({a.y(), b.y(), c.y()})});
    std::vector<double> parameters{0, 1};
    const auto boundary = [&](double p0, double p1, double p2, double edge) {
        const double q = p0 - 2 * p1 + p2, l = 2 * (p1 - p0), k = p0 - edge;
        const auto append = [&](double t) { if (std::isfinite(t) && t > 0 && t < 1) parameters.push_back(t); };
        if (std::abs(q) < 1e-10) {
            if (std::abs(l) > 1e-10) append(-k / l);
        } else if (const double discriminant = l * l - 4 * q * k; discriminant >= 0) {
            append((-l - std::sqrt(discriminant)) / (2 * q));
            append((-l + std::sqrt(discriminant)) / (2 * q));
        }
    };
    // Extremely long drawings use endpoints and representative intermediate locations,
    // avoiding a huge warning string or millions of cells.
    if (high.column - low.column + high.row - low.row <= 512) {
        for (auto col = low.column + 1; col <= high.column; ++col)
            boundary(a.x(), c.x(), b.x(), grid.origin.x() + col * grid.pitch);
        for (auto row = low.row + 1; row <= high.row; ++row)
            boundary(a.y(), c.y(), b.y(), grid.origin.y() + row * grid.pitch);
    } else parameters.insert(parameters.end(), {0.25, 0.5, 0.75});
    std::sort(parameters.begin(), parameters.end());
    QStringList zones;
    const auto visit = [&](double t) {
        const auto name = grid.location((1 - t) * (1 - t) * a + 2 * t * (1 - t) * c + t * t * b);
        if (!zones.contains(name)) zones.append(name);
    };
    visit(0);
    for (size_t i = 1; i < parameters.size(); ++i) {
        visit((parameters[i - 1] + parameters[i]) / 2);
        visit(parameters[i]);
    }
    return zones;
}
} // namespace tbh
