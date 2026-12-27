// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "io/ReleaseUpdate.h"
class QWidget;
class QProgressDialog;
class QNetworkAccessManager;

namespace tbh {
class HarnessModel;
namespace app {
QByteArray downloadReleaseAsset(QNetworkAccessManager &manager, QProgressDialog &progress, const QUrl &url,
                                qint64 maximum, QString *error);
void checkForUpdates(QWidget *parent, HarnessModel &model, io::updates::Kind kind);
}
}
