// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QImage>
#include <QJsonObject>

class QWidget;

namespace tbh::app {
class Document;

void showConnectorPreview(Document *document, const QString &connectorId, QWidget *parent);
QImage catalogConnectorFaceIllustration(const QJsonObject &record);
QString connectorPreviewTooltip(Document *document, const QString &connectorId, int imageSize = 260);
}
