// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

class QWidget;

namespace tbh::app {
class Document;

void showConnectorPreview(Document *document, const QString &connectorId, QWidget *parent);
QString connectorPreviewTooltip(Document *document, const QString &connectorId, int imageSize = 260);
}
