// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QImage>
#include <QJsonObject>
#include <QString>

namespace tbh::app {

enum class IllustrationKind { Unavailable, Representative, ExactDrawing };

struct CatalogIllustration {
    IllustrationKind kind = IllustrationKind::Unavailable;
    QImage image;
    QString caption;
    QString sourceUrl;
};

// Offline original artwork. A representative is a product-type recognition
// aid, never a substitute for an exact drawing, dimensions or cavity map.
CatalogIllustration catalogIllustration(const QJsonObject &record);

} // namespace tbh::app
