// SPDX-License-Identifier: GPL-3.0-or-later
#include "io/ReleaseUpdate.h"
#include "io/CatalogCsv.h"
#include "io/CatalogManifest.h"
#include "io/FileFormat.h"
#include <monocypher-ed25519.h>

#include <algorithm>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QLockFile>
#include <QRegularExpression>
#include <QSaveFile>

namespace tbh::io::updates {
namespace {
using namespace Qt::StringLiterals;
class Tr { Q_DECLARE_TR_FUNCTIONS(tbh::io::updates) };
constexpr auto repository = "intuitivetuningllc-cmd/Twisted_Builds_Harness_Designer";

QString prefix(Kind kind)
{
    return kind == Kind::Catalog ? u"catalog-v"_s : u"v"_s;
}

QVersionNumber version(const QString &input)
{
    static const QRegularExpression numeric(u"\\A(0|[1-9][0-9]{0,8})(\\.(0|[1-9][0-9]{0,8})){2}\\z"_s);
    return numeric.match(input).hasMatch() ? QVersionNumber::fromString(input) : QVersionNumber{};
}

QVersionNumber tagVersion(Kind kind, const QString &tag)
{
    return tag.startsWith(prefix(kind)) ? version(tag.mid(prefix(kind).size())) : QVersionNumber{};
}

QByteArray hash(const QByteArray &bytes)
{
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
}
}

QByteArray trustedKey()
{
    return QByteArray::fromHex(TBH_UPDATE_PUBLIC_KEY);
}

QString platform()
{
#if defined(Q_OS_WIN) && defined(Q_PROCESSOR_X86_64)
    return u"windows-x64"_s;
#elif defined(Q_OS_LINUX) && defined(Q_PROCESSOR_X86_64)
    return u"linux-x64"_s;
#elif defined(Q_OS_MACOS)
    return u"macos"_s;
#else
    return {};
#endif
}

QString assetName(Kind kind, const QString &number)
{
    if (kind == Kind::Catalog) return u"catalog-"_s + number + u".json"_s;
    const auto base = u"TwistedHarnessDesigner-"_s + number;
    if (platform() == u"windows-x64") return base + u"-windows-x64.zip"_s;
    if (platform() == u"linux-x64") return base + u"-x86_64.AppImage"_s;
    if (platform() == u"macos") return base + u"-macos.dmg"_s;
    return {};
}

QString manifestName(Kind kind)
{
    return kind == Kind::Catalog ? u"catalog-manifest.json"_s : platform() + u"-manifest.json"_s;
}

QUrl repositoryApi()
{
    return QUrl(u"https://api.github.com/repos/"_s + QString::fromLatin1(repository) + u"/releases?per_page=100"_s);
}

QUrl downloadUrl(const QString &tag, const QString &name)
{
    return QUrl(u"https://github.com/"_s + QString::fromLatin1(repository) + u"/releases/download/"_s + tag + u'/' + name);
}

QVersionNumber installedVersion(Kind kind, const Library &library)
{
    if (kind == Kind::Application) return version(QString::fromLatin1(TBH_APP_VERSION));
    // The bundled review predates numeric catalog tags. Never offer older packs.
    auto current = QVersionNumber::fromString(QString::fromLatin1(TBH_CATALOG_REVISION) + u".0"_s);
    for (const auto &item : library.catalogVersions)
        current = std::max(current, tagVersion(Kind::Catalog, item));
    for (const auto &record : library.catalogParts)
        current = std::max(current, tagVersion(Kind::Catalog, record.value(u"packVersion").toString()));
    return current;
}

QString newestTag(const QByteArray &listing, Kind kind, const Library &library, QString *error)
{
    error->clear();
    const auto releases = QJsonDocument::fromJson(listing);
    if (!releases.isArray()) {
        *error = Tr::tr("Invalid response from GitHub.");
        return {};
    }
    auto newest = installedVersion(kind, library);
    QString tag;
    for (const auto &entry : releases.array()) {
        const auto row = entry.toObject();
        if (row.value(u"draft") != QJsonValue(false) || row.value(u"prerelease") != QJsonValue(false)) continue;
        const auto name = row.value(u"tag_name").toString();
        const auto candidate = tagVersion(kind, name);
        if (candidate > newest) {
            newest = candidate;
            tag = name;
        }
    }
    return tag;
}

std::optional<Release> authenticate(const QByteArray &manifest, const QByteArray &signature,
    const QByteArray &key, Kind kind, const QString &tag, const Library &library, QString *error)
{
    const auto bytes = [](const QByteArray &data) { return reinterpret_cast<const uint8_t *>(data.constData()); };
    if (key.size() != 32 || signature.size() != 64 || manifest.isEmpty() || manifest.size() > 16384
        || crypto_ed25519_check(bytes(signature), bytes(key), bytes(manifest), size_t(manifest.size())) != 0
        || !catalog::hasUniqueJsonFields(manifest)) {
        *error = Tr::tr("The release manifest could not be authenticated.");
        return {};
    }
    const auto row = QJsonDocument::fromJson(manifest).object();
    const auto number = tagVersion(kind, tag);
    const auto minApp = version(row.value(u"minimumApp").toString());
    const auto asset = assetName(kind, number.toString());
    const auto digest = row.value(u"sha256").toString().toLatin1();
    const auto size = row.value(u"size").toInteger(-1);
    const bool app = kind == Kind::Application;
    if (number.isNull() || row.size() != 11 || row.value(u"schema").toInt() != 1 || row.value(u"repository").toString() != QLatin1StringView(repository)
        || row.value(u"kind").toString() != (app ? u"application"_s : u"catalog"_s)
        || row.value(u"platform").toString() != (app ? platform() : u"all"_s)
        || row.value(u"version").toString() != number.toString() || number <= installedVersion(kind, library)
        || minApp.isNull() || minApp > version(QString::fromLatin1(TBH_APP_VERSION))
        || row.value(u"projectSchema").toInt() != kSchemaVersion || row.value(u"catalogSchema").toInt() != catalog::schemaVersion
        || asset.isEmpty() || row.value(u"asset").toString() != asset || size < 1 || size > (app ? 512 : 64) * 1024 * 1024
        || digest.size() != 64 || QByteArray::fromHex(digest).toHex() != digest) {
        *error = Tr::tr("The signed release is incompatible, obsolete or invalid.");
        return {};
    }
    error->clear();
    return Release{kind, tag, asset, QByteArray::fromHex(digest), size};
}

bool verifyPayload(const Release &release, const QByteArray &bytes)
{
    return bytes.size() == release.size && hash(bytes) == release.sha256;
}

std::optional<Library> stageCatalog(const Release &release, const QByteArray &bytes,
                                   const Library &current, QString *error)
{
    if (release.kind != Kind::Catalog || !verifyPayload(release, bytes) || !catalog::hasUniqueJsonFields(bytes)
        || tagVersion(Kind::Catalog, release.tag) <= installedVersion(Kind::Catalog, current)) {
        *error = Tr::tr("Invalid or outdated catalog download.");
        return {};
    }
    const auto preview = catalog::previewPack(bytes, current);
    if (!preview.error.isEmpty() || preview.packVersion != release.tag || preview.rows.empty() || preview.rejected
        || std::any_of(preview.rows.begin(), preview.rows.end(), [](const auto &row) {
            return row.change != catalog::Change::Add && row.change != catalog::Change::Duplicate;
        })) {
        *error = Tr::tr("The catalog contains incompatible records, conflicts or locked entries. Review the pack manually.");
        return {};
    }
    return catalog::apply(current, preview);
}

bool stageApplication(const Release &release, const QByteArray &bytes, const QString &directory, QString *error)
{
    if (release.kind != Kind::Application || !verifyPayload(release, bytes)
        || release.asset != assetName(release.kind, tagVersion(release.kind, release.tag).toString())
        || !QDir().mkpath(directory)) {
        *error = Tr::tr("The application download failed verification or the staging directory is unavailable.");
        return false;
    }
    const QString path = QDir(directory).filePath(release.asset);
    QLockFile lock(path + u".lock"_s);
    if (!lock.tryLock(0)) {
        *error = Tr::tr("Another update is in progress.");
        return false;
    }
    QFile existing(path);
    if (existing.exists()) {
        if (existing.open(QIODevice::ReadOnly) && existing.size() == release.size && verifyPayload(release, existing.readAll()))
            return true;
        *error = Tr::tr("A different file already exists at %1.").arg(path);
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        *error = file.errorString();
        return false;
    }
    return true;
}

} // namespace tbh::io::updates
