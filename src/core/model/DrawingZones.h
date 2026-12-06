// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/Harness.h"
#include <QRectF>

namespace tbh {

struct DrawingFrame
{
    QRectF rect;
    int rows = 6;
    int columns = 8;
    bool internalLines = true;
};

QString schematicZoneKey(const QString &sheetId);
std::optional<DrawingFrame> drawingFrame(const Settings &settings, const QString &key);
void setDrawingFrame(Settings &settings, const QString &key, const std::optional<DrawingFrame> &frame);
QString zoneRowName(int row);
QString zoneAt(const DrawingFrame &frame, QPointF point);
QStringList layoutBranchZones(const Harness &harness, const LayoutSegment &segment, const DrawingFrame &frame);

} // namespace tbh
