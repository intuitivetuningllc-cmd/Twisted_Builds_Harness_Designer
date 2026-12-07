// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QString>
class QWidget;
namespace tbh::app {
class Document;
void sizeLabelAndCover(Document *document, const QString &accessoryId, QWidget *parent);
}
