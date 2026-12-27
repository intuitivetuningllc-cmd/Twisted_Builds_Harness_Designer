// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/Harness.h"
#include <QUrl>
#include <QVersionNumber>

namespace tbh::io::updates {

enum class Kind { Application, Catalog };
struct Release {
    Kind kind;
    QString tag, asset;
    QByteArray sha256;
    qint64 size;
};

QByteArray trustedKey();
QString platform();
QString assetName(Kind kind, const QString &version);
QString manifestName(Kind kind);
QUrl repositoryApi();
QUrl downloadUrl(const QString &tag, const QString &name);
QVersionNumber installedVersion(Kind kind, const Library &library);
QString newestTag(const QByteArray &listing, Kind kind, const Library &library, QString *error);
std::optional<Release> authenticate(const QByteArray &manifest, const QByteArray &signature,
    const QByteArray &trustedPublicKey, Kind kind, const QString &tag, const Library &library, QString *error);
bool verifyPayload(const Release &release, const QByteArray &bytes);
std::optional<Library> stageCatalog(const Release &release, const QByteArray &bytes,
                                   const Library &current, QString *error);
bool stageApplication(const Release &release, const QByteArray &bytes, const QString &directory, QString *error);

} // namespace tbh::io::updates
