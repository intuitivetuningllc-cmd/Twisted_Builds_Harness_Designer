// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QImage>
#include <QJsonObject>

class QWidget;
class QUrl;
namespace tbh { struct Library; class ConnectorBootIndex; enum class ConnectorBootStatus; }
namespace tbh::calc { struct InstalledBootFit; }

namespace tbh::app {
class Document;

void showConnectorPreview(Document *document, const QString &connectorId, QWidget *parent);
QImage catalogConnectorFaceIllustration(const QJsonObject &record);
QImage catalogPinoutIllustration(const QJsonObject &record);
QString catalogPinoutCaption(const QJsonObject &record);
// Read-only, source-documented bare-housing view; never assigns project pins.
void showCatalogConnectorFace(const QJsonObject &record, QWidget *parent);
QString catalogMateLinks(const Library &library, const QJsonObject &record);
QString catalogBootStatusLabel(ConnectorBootStatus status);
QString installedBootFitText(const calc::InstalledBootFit &fit);
QString catalogDescriptionLinks(const Library &library, const QJsonObject &record,
                                const ConnectorBootIndex *boots = nullptr);
bool isCatalogPublicLink(const QString &url);
bool openCatalogPublicLink(const QUrl &url, QWidget *parent = nullptr);
bool openCatalogMateLink(const QUrl &url, const Library &library, const QJsonObject &record, QWidget *parent);
QString connectorPreviewTooltip(Document *document, const QString &connectorId, int imageSize = 260);
}
