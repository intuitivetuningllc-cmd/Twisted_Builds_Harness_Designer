// SPDX-License-Identifier: GPL-3.0-or-later
#include "diagnostics/LocalDiagnostics.h"
#include "LibraryStore.h"
#include "DevelopmentProfile.h"

#include "io/CatalogCsv.h"
#include "io/CatalogManifest.h"
#include "io/HarnessJson.h"
#include "model/DiagnosticCode.h"
#include "model/Library.h"
#include "model/ConnectorCatalog.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QLockFile>
#include <QSaveFile>
#include <QSet>
#include <algorithm>
#include <QStandardPaths>

namespace tbh::app::libraryStore {

using namespace Qt::StringLiterals;

namespace {
// Translation context for this file (picked up by lupdate).
class Tr
{
    Q_DECLARE_TR_FUNCTIONS(tbh::app::LibraryStore)
};

} // namespace

QString userLibraryPath()
{
    return profileDataDirectory()
           + (developmentProfileActive() ? QStringLiteral("/library-catalog-review-1.6.json")
                                         : QStringLiteral("/library.json"));
}

QString userLibraryBackupPath()
{
    return QFileInfo(userLibraryPath()).dir().filePath(developmentProfileActive()
        ? QStringLiteral("library-catalog-review-1.6.previous.json") : QStringLiteral("library.previous.json"));
}

QStringList historicalLibraryPaths()
{
    const QDir current = QFileInfo(userLibraryPath()).dir();
    QStringList roots{current.absolutePath()};
    // Qt uses the organization and application components under the platform's
    // app-data root. Use the same root for the historical sibling profile.
    const QDir parent(QDir::cleanPath(current.absolutePath() + u"/../.."_s));
    roots << parent.filePath(u"Twisted Builds Development/Harness Designer Boot Library"_s);
    if (isolatedProfileDirectory().isEmpty()) {
        const QDir generic(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation));
        roots << generic.filePath(u"Twisted Builds Development/Harness Designer Boot Library"_s)
              << generic.filePath(u"Harness Designer Boot Library"_s);
    }
    QStringList paths;
    for (const auto &root : roots) {
        const QDir directory(root);
        for (const auto &name : directory.entryList({u"library*.json"_s}, QDir::Files | QDir::Readable)) {
            const auto candidate = directory.absoluteFilePath(name);
            if (candidate != userLibraryPath() && !paths.contains(candidate)) paths << candidate;
        }
    }
    return paths;
}

static std::optional<QByteArray> readResource(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
    return file.readAll();
}

static QJsonArray manifestEntries()
{
    const auto data = readResource(u":/catalog/manifest.json"_s);
    if (!data) return {};
    return QJsonDocument::fromJson(*data).object().value(u"packs").toArray();
}

static const io::catalog::FactoryCatalog &factoryCatalog()
{
    // Cache only a completely successful result. A failed optional pack leaves
    // independent records available and allows a subsequent call to retry.
    static io::catalog::FactoryCatalog catalog;
    if (!catalog.hasBase || !catalog.errors.isEmpty()) {
        const auto data = readResource(u":/catalog/manifest.json"_s);
        catalog = io::catalog::loadFactoryCatalog(data.value_or(QByteArray{}), readResource);
    }
    return catalog;
}

Library defaultLibrary(QString *warning)
{
    diagnostics::Span operation(u"catalog.load");
    const auto &catalog = factoryCatalog();
    if (warning && !catalog.errors.isEmpty())
        *warning = withDiagnostic(DiagnosticCode::BundledCatalogValidation, catalog.errors.join(u'\n'));
    return catalog.library;
}

const QJsonArray &bundledSupplierReferences()
{
    static const auto rows = [] {
        QFile file(QStringLiteral(":/catalog/supplier-references-2026-12.json"));
        if (!file.open(QIODevice::ReadOnly)) return QJsonArray{};
        return QJsonDocument::fromJson(file.readAll()).array();
    }();
    return rows;
}

QStringList bundledCatalogPaths()
{
    QStringList paths;
    for (const auto &entry : manifestEntries()) {
        if (entry.toObject().value(u"base").toBool()) paths << entry.toObject().value(u"path").toString();
    }
    return paths;
}

QString bundledLabelMaterialsPath()
{
    return QStringLiteral(":/catalog/updates/label-materials-2026-12.json");
}

QString bundledDr25Path()
{
    return QStringLiteral(":/catalog/updates/dr25-2026-12.json");
}

QString bundledDr25ExpandedPath()
{
    return QStringLiteral(":/catalog/updates/dr25-expanded-2026-12.json");
}

QString bundledPro8UpdatePath()
{
    return QStringLiteral(":/catalog/updates/te-pro8-abc-termination-2026-12.json");
}

QString bundledLacingPath()
{
    return QStringLiteral(":/catalog/updates/lacing-materials-2026-12.json");
}

QString bundledDtmKeyDPath()
{
    return QStringLiteral(":/catalog/updates/te-dtm-12-key-d-2026-12.json");
}

QString bundledCatalogReview124Path()
{
    return QStringLiteral(":/catalog/updates/catalog-review-1-24-2026-12.json");
}

QStringList bundledCatalogReview125Paths()
{
    return {QStringLiteral(":/catalog/updates/hd30-hdp20-reviewed-2026-12.json"),
            QStringLiteral(":/catalog/updates/solid-jiffy-ecumaster-reviewed-2026-12.json")};
}

QString bundledDtmBootOptionsPath()
{
    return QStringLiteral(":/catalog/updates/dtm-boot-options-2026-12.json");
}

QStringList bundledCatalogReview128Paths()
{
    return {QStringLiteral(":/catalog/updates/dt-family-variants-and-locks-2026-12.json"),
            QStringLiteral(":/catalog/updates/superseal-autosport-hdp20-2026-12.json")};
}

QStringList bundledReviewPaths()
{
    QStringList paths;
    for (const auto &entry : manifestEntries()) paths << entry.toObject().value(u"path").toString();
    return paths;
}

QList<QJsonObject> factoryRecordHistory(const QJsonObject &record)
{
    static const auto history = [] {
        QHash<QString, QList<QJsonObject>> byIdentity;
        for (const auto &path : bundledReviewPaths()) {
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly)) continue;
            const auto pack = io::catalog::previewPack(file.readAll(), {});
            if (!pack.error.isEmpty()) continue;
            for (const auto &row : pack.rows) {
                if (row.change == io::catalog::Change::Add)
                    byIdentity[io::catalog::identity(row.incoming)].append(row.incoming);
            }
        }
        return byIdentity;
    }();
    return history.value(io::catalog::identity(record));
}

QJsonObject currentFactoryRecord(const QJsonObject &record)
{
    const auto &factory = factoryCatalog();
    const auto key = io::catalog::identity(record);
    if (factory.errors.isEmpty()) {
        static const auto definitions = [&] {
            QHash<QString, QJsonObject> byIdentity;
            for (const auto &part : factory.library.catalogParts) byIdentity.insert(io::catalog::identity(part), part);
            return byIdentity;
        }();
        return definitions.value(key);
    }
    const auto &current = factory.library;
    const auto found = std::find_if(current.catalogParts.begin(), current.catalogParts.end(), [&](const auto &part) {
        return io::catalog::identity(part) == key;
    });
    return found == current.catalogParts.end() ? QJsonObject{} : *found;
}

Library loadUserLibrary(QString *warning)
{
    QFile file(userLibraryPath());
    // A new profile uses factory records in memory until the user saves the library.
    if (!file.exists()) return defaultLibrary(warning);
    QString error;
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
    } else if (const auto data = file.readAll(); !io::catalog::hasUniqueJsonFields(data)) {
        error = Tr::tr("Invalid JSON or duplicate JSON fields.");
    } else if (auto library = io::deserializeLibrary(data, &error)) {
        file.close();
        // Retain the 1.7 evidence recovery for the exact 1.6 record in memory.
        // The original bytes and backup remain intact until an explicit save.
        QFile priorFile(QStringLiteral(":/catalog/dtm04-12pd-accepted-1.6.json"));
        if (priorFile.open(QIODevice::ReadOnly)) {
            const auto prior = QJsonDocument::fromJson(priorFile.readAll()).object();
            const auto at = std::find(library->catalogParts.begin(), library->catalogParts.end(), prior);
            if (!prior.isEmpty() && at != library->catalogParts.end()) {
                QFile originalPack(u":/catalog/te-connectors-2026-12.json"_s);
                const auto originalRows = originalPack.open(QIODevice::ReadOnly)
                    ? io::catalog::previewPack(originalPack.readAll(), {}) : io::catalog::Preview{};
                const auto revised = std::find_if(originalRows.rows.begin(), originalRows.rows.end(),
                    [&](const auto &row) { return io::catalog::identity(row.incoming) == io::catalog::identity(prior); });
                if (originalRows.error.isEmpty() && revised != originalRows.rows.end() && revised->incoming != prior)
                    *at = revised->incoming;
            }
        }
        // Recover the known legacy import defect in memory, even when the old
        // production profile has not yet accepted its bundled catalog update.
        // An explicit Library save uses the normal atomic backup transaction.
        if (std::any_of(library->connectorParts.begin(), library->connectorParts.end(), [](const ConnectorPart &part) {
            return part.cavityLabels.size() == 1;
        })) repairLegacyConnectorCavities(*library, defaultLibrary());
        return *library;
    }
    if (warning)
        *warning = Tr::tr("Your parts library (%1) could not be read: %2. Using the default library for now; "
                      "the file was not changed.")
                       .arg(QDir::toNativeSeparators(file.fileName()), error);
    return defaultLibrary();
}

bool saveUserLibrary(const Library &library, QString *error, const Library *expected)
{
    const QString path = userLibraryPath();
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        if (error) *error = Tr::tr("Could not create the parts library directory: %1").arg(path);
        return false;
    }
    QLockFile lock(path + u".lock"_s);
    if (!lock.tryLock(0)) {
        if (error) *error = Tr::tr("Another process is editing the parts library, or the library directory is not writable. Try again after it is available.");
        return false;
    }
    QFile existing(path);
    const bool hadExisting = existing.exists();
    if (!hadExisting && !factoryCatalog().hasBase) {
        if (error) *error = Tr::tr("The factory catalog needs recovery before a new parts library can be saved.");
        return false;
    }
    QByteArray previous;
    if (hadExisting && (!existing.open(QIODevice::ReadOnly)
                              || !io::catalog::hasUniqueJsonFields(previous = existing.readAll())
                              || !io::deserializeLibrary(previous, nullptr))) {
        if (error)
            *error = Tr::tr("Could not save the parts library because the existing file at %1 could not be read. "
                            "Keep a backup of that file before recovering or replacing it.")
                         .arg(QDir::toNativeSeparators(path));
        return false;
    }
    existing.close();
    if (expected) {
        QString warning;
        const auto current = loadUserLibrary(&warning);
        if (!warning.isEmpty() || current != *expected) {
            if (error) *error = Tr::tr("The library changed since it was opened. Reopen the library before saving your edits.") + u'\n' + warning;
            return false;
        }
    }
    const QByteArray data = io::serializeLibrary(library);
    QString validationError;
    if (!io::deserializeLibrary(data, &validationError)) {
        if (error) *error = Tr::tr("The edited library failed validation: %1").arg(validationError);
        return false;
    }
    if (hadExisting && data == previous) return true;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size()) {
        if (error) *error = Tr::tr("Could not stage the parts library at %1: %2").arg(QDir::toNativeSeparators(path), file.errorString());
        return false;
    }
    if (hadExisting) {
        const auto backupPath = userLibraryBackupPath();
        QFile priorBackup(backupPath);
        QByteArray backupBytes;
        const bool hadBackup = priorBackup.exists();
        if (hadBackup) {
            if (!priorBackup.open(QIODevice::ReadOnly)) {
                if (error) *error = Tr::tr("Could not read the previous library backup: %1").arg(priorBackup.errorString());
                return false;
            }
            backupBytes = priorBackup.readAll();
            priorBackup.close();
            // Preserve older generations before updating the convenience snapshot.
            const auto archivePath = QFileInfo(backupPath).dir().filePath(u"library.previous."_s
                + QString::fromLatin1(QCryptographicHash::hash(backupBytes, QCryptographicHash::Sha256).toHex()) + u".json"_s);
            QFile archived(archivePath);
            if (archived.exists()) {
                if (!archived.open(QIODevice::ReadOnly) || archived.readAll() != backupBytes) {
                    if (error) *error = Tr::tr("A retained library backup could not be verified. The active library was not replaced.");
                    return false;
                }
            } else {
                QSaveFile archive(archivePath);
                if (!archive.open(QIODevice::WriteOnly) || archive.write(backupBytes) != backupBytes.size() || !archive.commit()) {
                    if (error) *error = Tr::tr("Could not preserve the earlier library backup. The active library was not replaced.");
                    return false;
                }
            }
        }
        QSaveFile backup(backupPath);
        if (!backup.open(QIODevice::WriteOnly) || backup.write(previous) != previous.size() || !backup.commit()) {
            if (error) *error = Tr::tr("Could not write the previous library snapshot to %1: %2. The active library was not replaced.")
                .arg(QDir::toNativeSeparators(userLibraryBackupPath()), backup.errorString());
            return false;
        }
    }
    if (!file.commit()) {
        if (error)
            *error = Tr::tr("Could not save the parts library to %1: %2")
                         .arg(QDir::toNativeSeparators(path), file.errorString());
        return false;
    }
    return true;
}

} // namespace tbh::app::libraryStore
