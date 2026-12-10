// SPDX-License-Identifier: GPL-3.0-or-later
#include "LibraryStore.h"

#include "io/CatalogCsv.h"
#include "io/HarnessJson.h"
#include "model/Library.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>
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
    // Only a newly constructed baseline receives the reviewed cumulative pack
    // automatically. Never run this replacement against loadUserLibrary's
    // existing user records. The three known original housing identities are
    // replaced in memory; all other records must be additions.
    QFile update(bundledPro8UpdatePath());
    const auto rejectUpdate = [&](const QString &reason) {
        if (warning) *warning = Tr::tr("Bundled Pro8 update validation failed: %1").arg(reason);
        return Library{};
    };
    if (!update.open(QIODevice::ReadOnly)) return rejectUpdate(update.errorString());
    const auto preview = io::catalog::previewPack(update.readAll(), library);
    if (!preview.error.isEmpty()) return rejectUpdate(preview.error);
    QSet<QString> expectedHousingNumbers{QStringLiteral("4-1437290-1"), QStringLiteral("1473416-1"),
                                          QStringLiteral("4-1437290-0")};
    QList<int> replacements;
    int additions = 0;
    for (const auto &row : preview.rows) {
        if (row.change == io::catalog::Change::Add) ++additions;
        else if (row.change == io::catalog::Change::Conflict
                 && row.incoming.value(u"category").toString() == u"connectors"
                 && row.incoming.value(u"manufacturer").toString() == u"TE Connectivity"
                 && row.incoming.value(u"type").toString() == u"connector"
                 && expectedHousingNumbers.remove(row.incoming.value(u"partNumber").toString()))
            replacements.append(row.line);
        else return rejectUpdate(Tr::tr("Unexpected record or conflict."));
    }
    if (!expectedHousingNumbers.isEmpty() || additions != 9 || replacements.size() != 3
        || preview.packVersion != u"te-pro8-abc-termination-2026-12.1")
        return rejectUpdate(Tr::tr("Unexpected update identity, version or record count."));
    const auto revised = io::catalog::apply(library, preview, replacements);
    if (revised.catalogParts.size() != library.catalogParts.size() + size_t(additions))
        return rejectUpdate(Tr::tr("The update could not be applied."));
    library = revised;
    // New profiles only. Existing libraries see the pack in deliberate missing-only review.
    QFile materials(bundledLabelMaterialsPath());
    if (!materials.open(QIODevice::ReadOnly)) return rejectUpdate(materials.errorString());
    const auto labelPreview = io::catalog::previewPack(materials.readAll(), library);
    if (!labelPreview.error.isEmpty() || labelPreview.packVersion != u"label-materials-2026-12.1"
        || labelPreview.rows.size() != 14 || std::any_of(labelPreview.rows.begin(), labelPreview.rows.end(),
            [](const auto &row) { return row.change != io::catalog::Change::Add; }))
        return rejectUpdate(Tr::tr("Unexpected label-material pack identity or conflict."));
    library = io::catalog::apply(library, labelPreview);
    QFile dr25(bundledDr25Path());
    if (!dr25.open(QIODevice::ReadOnly)) return rejectUpdate(dr25.errorString());
    const auto dr = io::catalog::previewPack(dr25.readAll(), library);
    QList<int> replace;
    int added = 0;
    for (const auto &row : dr.rows) {
        if (row.change == io::catalog::Change::Add && row.incoming.value(u"partNumber").toString()==u"5039264026") ++added;
        else if (row.change == io::catalog::Change::Conflict && row.incoming.value(u"partNumber").toString()==u"5039274019") replace.append(row.line);
        else return rejectUpdate(Tr::tr("Unexpected DR-25 row."));
    }
    if (!dr.error.isEmpty() || dr.packVersion!=u"dr25-2026-12.1" || added!=1 || replace.size()!=1)
        return rejectUpdate(Tr::tr("Unexpected DR-25 update."));
    library = io::catalog::apply(library, dr, replace);
    QFile expanded(bundledDr25ExpandedPath());
    if (!expanded.open(QIODevice::ReadOnly)) return rejectUpdate(expanded.errorString());
    const auto range = io::catalog::previewPack(expanded.readAll(), library);
    if (!range.error.isEmpty() || range.packVersion != u"dr25-expanded-2026-12.1"
        || range.rows.size() != 9 || std::any_of(range.rows.begin(), range.rows.end(),
            [](const auto &row) { return row.change != io::catalog::Change::Add; }))
        return rejectUpdate(Tr::tr("Unexpected DR-25 expanded range identity or conflict."));
    return io::catalog::apply(library, range);
}

QStringList bundledCatalogPaths()
{
    return {QStringLiteral(":/catalog/nomex-2026-12.json"), QStringLiteral(":/catalog/te-components-2026-12.json"),
            QStringLiteral(":/catalog/te-connectors-2026-12.json"), QStringLiteral(":/catalog/tesa-tape-2026-12.json"),
            QStringLiteral(":/catalog/hardware-2026-12.json"), QStringLiteral(":/catalog/reviewed-starter-2026-12.json")};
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

Library loadUserLibrary(QString *warning)
{
    QFile file(userLibraryPath());
    // Preserve the accepted 1.6/1.7 preview file and initialize only when absent.
    // Older review files and stable application data are never read or removed.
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
        // One bounded 1.7 evidence enrichment of the exact unedited 1.6 record.
        // No default merge, reset, restoration of a deletion or replacement of
        // any user-edited/locked record. Unchanged identities and pack versions
        // retain their accepted CSV behavior.
        QFile priorFile(QStringLiteral(":/catalog/dtm04-12pd-accepted-1.6.json"));
        if (priorFile.open(QIODevice::ReadOnly)) {
            const auto prior = QJsonDocument::fromJson(priorFile.readAll()).object();
            const auto at = std::find(library->catalogParts.begin(), library->catalogParts.end(), prior);
            if (!prior.isEmpty() && at != library->catalogParts.end()) {
                QString updateError;
                const Library defaults = defaultLibrary(&updateError);
                const auto revised = std::find_if(defaults.catalogParts.begin(), defaults.catalogParts.end(),
                    [&](const auto &part) { return io::catalog::identity(part) == io::catalog::identity(prior); });
                if (updateError.isEmpty() && revised != defaults.catalogParts.end() && *revised != prior) {
                    const auto original = *at;
                    *at = *revised;
                    if (!saveUserLibrary(*library, &updateError)) *at = original;
                }
                if (!updateError.isEmpty() && warning) *warning = updateError;
            }
        }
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
