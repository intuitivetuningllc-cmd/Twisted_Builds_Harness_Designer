// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/DrawingZones.h"

class QPainter;
class QWidget;

namespace tbh::app {
class Document;

void paintDrawingFrame(QPainter *painter, const DrawingFrame &frame);
void editDrawingFrame(Document *document, const QString &key, const QRectF &items, QWidget *parent);
}
