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
QString catalogPinoutCaption(const QJsonObject &record);
// Read-only, source-documented bare-housing view; never assigns project pins.
void showCatalogConnectorFace(const QJsonObject &record, QWidget *parent);
QString connectorPreviewTooltip(Document *document, const QString &connectorId, int imageSize = 260);
}
