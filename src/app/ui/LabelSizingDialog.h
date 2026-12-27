// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QString>
class QWidget;
namespace tbh::app {
class Document;
void sizeLabelAndCover(Document *document, const QString &accessoryId, QWidget *parent);
// Returns the newly committed ID, or empty on Cancel/Escape. No temporary
// entity or undo command is inserted before confirmation.
QString addLabelAndCover(Document *document, const QString &segmentId, double offsetMm, QWidget *parent);
}
