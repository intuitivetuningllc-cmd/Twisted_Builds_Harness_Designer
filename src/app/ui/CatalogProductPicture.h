// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QImage>
#include <QString>

class QJsonObject;
class QWidget;

namespace tbh::app {

struct CatalogProductPicture {
    QString assetKey;
    QString scope;
    QString referenceUrl;
    QString referenceLocator;
    QImage image;
};

// Original exterior illustrations. The asset lookup does not participate in
// part validation, pinout availability or any mechanical fit decision.
CatalogProductPicture catalogProductPicture(const QJsonObject &part);
void showCatalogProductPicture(const QJsonObject &part, QWidget *parent);

} // namespace tbh::app
