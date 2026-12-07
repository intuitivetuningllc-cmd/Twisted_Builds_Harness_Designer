// SPDX-License-Identifier: GPL-3.0-or-later
#include "LibraryStore.h"

#include "io/CatalogCsv.h"
#include "io/HarnessJson.h"
#include "model/Library.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <algorithm>
#include <QStandardPaths>

namespace tbh::app::libraryStore {

namespace {
// Translation context for this file (picked up by lupdate).
class Tr
{
    Q_DECLARE_TR_FUNCTIONS(tbh::app::LibraryStore)
};
} // namespace

QString userLibraryPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
           + QStringLiteral("/library-catalog-review-1.6.json");
}

QString userLibraryBackupPath()
{
    return QFileInfo(userLibraryPath()).dir().filePath(QStringLiteral("library-catalog-review-1.6.previous.json"));
}

Library defaultLibrary(QString *warning)
{
    Library library;
    for (const QString &path : bundledCatalogPaths()) {
        QFile pack(path);
        if (!pack.open(QIODevice::ReadOnly)) {
            if (warning) *warning = Tr::tr("Bundled catalog could not be opened: %1").arg(path);
            return {};
        }
        const auto preview = io::catalog::previewPack(pack.readAll(), library);
        if (!preview.error.isEmpty() || preview.rows.empty()
            || std::any_of(preview.rows.begin(), preview.rows.end(), [](const auto &row) {
                return row.change != io::catalog::Change::Add;
            })) {
            if (warning) *warning = Tr::tr("Bundled catalog validation failed: %1 (%2)").arg(path, preview.error);
            return {};
        }
        const auto next = io::catalog::apply(library, preview);
        if (next.catalogParts.size() != library.catalogParts.size() + preview.rows.size()) {
            if (warning) *warning = Tr::tr("Bundled catalog could not be applied: %1").arg(path);
            return {};
        }
        library = next;
    }
    return library;
}

QStringList bundledCatalogPaths()
{
    return {QStringLiteral(":/catalog/nomex-2026-12.json"), QStringLiteral(":/catalog/te-components-2026-12.json"),
            QStringLiteral(":/catalog/te-connectors-2026-12.json"), QStringLiteral(":/catalog/tesa-tape-2026-12.json"),
            QStringLiteral(":/catalog/hardware-2026-12.json"), QStringLiteral(":/catalog/reviewed-starter-2026-12.json")};
}

Library loadUserLibrary(QString *warning)
{
    QFile file(userLibraryPath());
    // A deliberately separate preview file is initialized only once. Older
    // review files and stable application data are never read or removed.
    if (!file.exists()) {
        QString error;
        const Library baseline = defaultLibrary(&error);
        if (error.isEmpty()) saveUserLibrary(baseline, &error);
        if (warning && !error.isEmpty()) *warning = error;
        return baseline;
    }
    QString error;
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
    } else if (auto library = io::deserializeLibrary(file.readAll(), &error)) {
        file.close();
        return *library;
    }
    if (warning)
        *warning = Tr::tr("Your parts library (%1) could not be read: %2. Using the default library for now; "
                      "the file was not changed.")
                       .arg(QDir::toNativeSeparators(file.fileName()), error);
    return defaultLibrary();
}

bool saveUserLibrary(const Library &library, QString *error)
{
    const QString path = userLibraryPath();
    QFile existing(path);
    const bool hadExisting = existing.exists();
    QByteArray previous;
    if (hadExisting && (!existing.open(QIODevice::ReadOnly)
                              || !io::deserializeLibrary(previous = existing.readAll(), nullptr))) {
        if (error)
            *error = Tr::tr("Could not save the parts library because the existing file at %1 could not be read. "
                            "Keep a backup of that file before recovering or replacing it.")
                         .arg(QDir::toNativeSeparators(path));
        return false;
    }
    existing.close();
    QDir().mkpath(QFileInfo(path).absolutePath());
    const QByteArray data = io::serializeLibrary(library);
    if (hadExisting && data == previous) return true;
    if (hadExisting) {
        QSaveFile backup(userLibraryBackupPath());
        if (!backup.open(QIODevice::WriteOnly) || backup.write(previous) != previous.size() || !backup.commit()) {
            if (error) *error = Tr::tr("Could not write the previous library snapshot to %1: %2. The active library was not replaced.")
                .arg(QDir::toNativeSeparators(userLibraryBackupPath()), backup.errorString());
            return false;
        }
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        if (error)
            *error = Tr::tr("Could not save the parts library to %1: %2")
                         .arg(QDir::toNativeSeparators(path), file.errorString());
        return false;
    }
    return true;
}

} // namespace tbh::app::libraryStore
