// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

class QWidget;

namespace tbh::app {

class Document;

void manageProtectionLayers(Document *document, const QString &segmentId, QWidget *parent,
                            bool addImmediately = false, const QString &selectedLayerId = {}, bool tapeOnly = false);

} // namespace tbh::app
