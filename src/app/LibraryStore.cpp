// SPDX-License-Identifier: GPL-3.0-or-later
#include "LibraryStore.h"

#include "io/CatalogCsv.h"
#include "io/HarnessJson.h"
#include "model/DiagnosticCode.h"
#include "model/Library.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QHash>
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

QString radlokPackPath()
{
    return QStringLiteral(":/catalog/updates/amphenol-radlok-2026-12.json");
}

QStringList catalogReview130Paths()
{
    return {QStringLiteral(":/catalog/updates/dtm-product-references-2026-12.json"),
            QStringLiteral(":/catalog/updates/te-dtp-boots-2026-12.json"),
            QStringLiteral(":/catalog/updates/eaton-8sta-public-2026-12.json"),
            QStringLiteral(":/catalog/updates/te-selector-boot-references-2026-12.json"),
            QStringLiteral(":/catalog/updates/te-superseal-flange-backshells-2026-12.json"),
            QStringLiteral(":/catalog/updates/prowire-superseal-references-2026-12.json"),
            QStringLiteral(":/catalog/updates/deutsch-adapter-housings-and-rubber-boots-2026-12.json")};
}

QStringList catalogReview132Paths()
{
    return {QStringLiteral(":/catalog/updates/eaton-8sta-additional-2026-12.json"),
            QStringLiteral(":/catalog/updates/te-autosport-identities-2026-12.json"),
            QStringLiteral(":/catalog/updates/te-cut-length-materials-2026-12.json")};
}

QStringList catalogReview133Paths()
{
    return {QStringLiteral(":/catalog/updates/bmw-e30-connectors-2026-12.json"),
            QStringLiteral(":/catalog/updates/verified-wires-cables-2026-12.json")};
}

QString m22759WirePackPath()
{
    return QStringLiteral(":/catalog/updates/m22759-wire-designations-2026-12.json");
}

QString catalogReview135PackPath()
{
    return QStringLiteral(":/catalog/updates/catalog-review-1-35-2026-12.json");
}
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

static Library composeDefaultLibrary(QString *warning)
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
    library = io::catalog::apply(library, range);
    // These replacements are approved only for the freshly assembled defaults.
    // The existing-profile review uses this same composition with opt-in edits.
    QString failedPack;
    QString packError;
    const auto appendReviewedPack = [&](const QString &path, const QString &version,
                                        QSet<QString> replacedNumbers, int expectedAdds) {
        failedPack = version;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            packError = file.errorString();
            return false;
        }
        const auto pack = io::catalog::previewPack(file.readAll(), library);
        packError = pack.error.isEmpty() ? Tr::tr("Unexpected bundled catalog identities or record counts.") : pack.error;
        if (!pack.error.isEmpty() || pack.packVersion != version)
            return false;
        int additions = 0;
        QList<int> replacements;
        for (const auto &row : pack.rows) {
            if (row.change == io::catalog::Change::Add) {
                ++additions;
            } else if (row.change == io::catalog::Change::Conflict
                       && replacedNumbers.remove(row.incoming.value(u"partNumber").toString())) {
                replacements.append(row.line);
            } else {
                return false;
            }
        }
        if (additions != expectedAdds || !replacedNumbers.isEmpty())
            return false;
        const auto next = io::catalog::apply(library, pack, replacements);
        if (next.catalogParts.size() != library.catalogParts.size() + size_t(additions))
            return false;
        library = next;
        return true;
    };
    if (!appendReviewedPack(bundledDtmKeyDPath(), QStringLiteral("te-dtm-12-key-d-2026-12.1"),
            {QStringLiteral("DTM04-12PD"), QStringLiteral("DTM06-12SD"), QStringLiteral("0413-204-2005")}, 4)
        || !appendReviewedPack(bundledLacingPath(), QStringLiteral("lacing-materials-2026-12.1"), {}, 1)
        || !appendReviewedPack(bundledCatalogReview124Path(), QStringLiteral("catalog-review-1-24-2026-12.1"),
            {QStringLiteral("4-1437290-1"), QStringLiteral("4-1437290-0"),
             QStringLiteral("DTM04-12PD"), QStringLiteral("DTM06-4S")}, 14)
        || !appendReviewedPack(bundledCatalogReview125Paths().at(0),
            QStringLiteral("hd30-hdp20-reviewed-2026-12.1"), {}, 211)
        || !appendReviewedPack(bundledCatalogReview125Paths().at(1),
            QStringLiteral("solid-jiffy-ecumaster-reviewed-2026-12.1"), {}, 20)
        || !appendReviewedPack(bundledDtmBootOptionsPath(),
            QStringLiteral("dtm-boot-options-2026-12.1"), {}, 2)
        || !appendReviewedPack(bundledCatalogReview128Paths().at(0),
            QStringLiteral("dt-family-variants-and-locks-2026-12.1"),
            {QStringLiteral("DT06-2S"), QStringLiteral("DT06-4S")}, 49)
        || !appendReviewedPack(bundledCatalogReview128Paths().at(1),
            QStringLiteral("superseal-autosport-hdp20-2026-12.1"),
            {QStringLiteral("3-1437290-7"), QStringLiteral("AS612-04SN"),
             QStringLiteral("M902-2243"), QStringLiteral("M902-2244"),
             QStringLiteral("2428-004-2405"), QStringLiteral("2428-008-2405"),
             QStringLiteral("2428-010-2405"), QStringLiteral("2428-011-2405")}, 12)
        || !appendReviewedPack(radlokPackPath(), QStringLiteral("amphenol-radlok-2026-12.1"), {}, 125)
        || !appendReviewedPack(catalogReview130Paths().at(0), QStringLiteral("dtm-product-references-2026-12.1"),
            {QStringLiteral("DTM04-4P"), QStringLiteral("DTM06-4S")}, 0)
        || !appendReviewedPack(catalogReview130Paths().at(1), QStringLiteral("te-dtp-boots-2026-12.1"), {}, 6)
        || !appendReviewedPack(catalogReview130Paths().at(2), QStringLiteral("eaton-8sta-public-2026-12.1"), {}, 9)
        || !appendReviewedPack(catalogReview130Paths().at(3), QStringLiteral("te-selector-boot-references-2026-12.1"), {}, 78)
        || !appendReviewedPack(catalogReview130Paths().at(4), QStringLiteral("te-superseal-flange-backshells-2026-12.1"), {}, 21)
        || !appendReviewedPack(catalogReview130Paths().at(5), QStringLiteral("prowire-superseal-references-2026-12.1"), {}, 11)
        || !appendReviewedPack(catalogReview130Paths().at(6), QStringLiteral("deutsch-adapter-housings-and-rubber-boots-2026-12.1"), {}, 19)
        || !appendReviewedPack(catalogReview132Paths().at(0), QStringLiteral("souriau-8sta-2026-12.1"), {}, 57)
        || !appendReviewedPack(catalogReview132Paths().at(1), QStringLiteral("autosport-review-2026-12.1"), {}, 7)
        || !appendReviewedPack(catalogReview132Paths().at(2), QStringLiteral("te-cut-length-materials-2026-12.1"), {}, 15)
        || !appendReviewedPack(catalogReview133Paths().at(0), QStringLiteral("bmw-e30-connectors-2026-12.1"), {}, 5)
        || !appendReviewedPack(catalogReview133Paths().at(1), QStringLiteral("verified-wires-cables-2026-12.1"),
            {QStringLiteral("2160313004")}, 151)
        || !appendReviewedPack(m22759WirePackPath(), QStringLiteral("m22759-wire-designations-2026-12.1"), {}, 851)
        || !appendReviewedPack(catalogReview135PackPath(), QStringLiteral("catalog-review-1-35-2026-12.1"),
            {QStringLiteral("DTP2P-BT"), QStringLiteral("DTP4P-BT"), QStringLiteral("259472-000"),
             QStringLiteral("975754-000"), QStringLiteral("090186-000"), QStringLiteral("DRC40-BT-GRAY"),
             QStringLiteral("DT12P-BT-YW"), QStringLiteral("DT2S-BT-YW"), QStringLiteral("DT3P-BT-YW"),
             QStringLiteral("DT3S-BT-YW"), QStringLiteral("DT4P-BT-YW"), QStringLiteral("DT4S-BT-YW"),
             QStringLiteral("DT12S-BT-YW"), QStringLiteral("DT12S-BT-EN"), QStringLiteral("DTP4P-BT-EN"),
             QStringLiteral("RBT-DT3"), QStringLiteral("RBT-DT4"), QStringLiteral("RBT-DTP4"),
             QStringLiteral("RBT-DT8"), QStringLiteral("775210-000"), QStringLiteral("346656-000"),
             QStringLiteral("RBT-DTM3"), QStringLiteral("RBT-DTM4"), QStringLiteral("RBT-DTM6"),
             QStringLiteral("RBT-DTM8"), QStringLiteral("RBT-DTM12"), QStringLiteral("RBT-DT6"), QStringLiteral("RBT-DT12"),
             QStringLiteral("8STA61608SE"), QStringLiteral("8STA61620PN"), QStringLiteral("8STA61622SN"),
             QStringLiteral("8STA61818PN"), QStringLiteral("8STA61828PN"), QStringLiteral("8STA61835SN"),
             QStringLiteral("8STA71818PB"), QStringLiteral("SSB-26BS-PA66"), QStringLiteral("SSB-34BS-PA66"),
             QStringLiteral("0462-203-12141")}, 115)
        || !appendReviewedPack(QStringLiteral(":/catalog/updates/keypad15-1-42.json"),
                               QStringLiteral("keypad15-1-42.1"), {}, 2)
        || !appendReviewedPack(QStringLiteral(":/catalog/updates/keypad15-amphenol-1-42.json"),
                               QStringLiteral("keypad15-amphenol-1-42.1"), {}, 4)
        || !appendReviewedPack(QStringLiteral(":/catalog/updates/ecumaster-modules-1-43.json"),
                               QStringLiteral("ecumaster-modules-1-43.1"), {}, 12)) {
        if (warning) *warning = withDiagnostic(DiagnosticCode::BundledCatalogValidation,
            Tr::tr("A bundled catalog update failed validation.\n%1\n%2").arg(failedPack, packError));
        return {};
    }
    // Application reference only. Keep generic DT/DTM cavity assignments unchanged.
    for (auto &part : library.catalogParts) {
        if (part.value(u"manufacturer").toString() != u"TE Connectivity"
            || part.value(u"type").toString() != u"connector")
            continue;
        const auto pn = part.value(u"partNumber").toString();
        const bool can = pn == u"DT04-4P" || pn == u"DT06-4S";
        if (!can && pn != u"DTM04-6P" && pn != u"DTM06-6S")
            continue;
        auto aliases = part.value(u"applicationAliases").toArray();
        const QString label = QStringLiteral("ECUMaster 15 position CAN keyboard rotary keypad PKP-3500-SI-MT");
        aliases.append(label + (can ? QStringLiteral(" CAN power") : QStringLiteral(" B analog inputs")));
        part[u"applicationAliases"] = aliases;
        const auto mapping = can ? QStringLiteral("1 Blue CAN L / 2 White CAN H / 3 Black Battery negative / 4 Red VBAT 12–24 V")
                                 : QStringLiteral("B • 1 Red +5 V / 2 Yellow IN0 / 3 Blue IN1 / 4 Grey IN2 / 5 Green IN3 / 6 Black GND");
        part[u"description"] = part.value(u"description").toString()
            + QStringLiteral(" • ECUMaster 15 rotary by pin number • ") + mapping;
    }
    return library;
}

Library defaultLibrary(QString *warning)
{
    // The resources are immutable. Profile edits operate on a copy of this
    // validated stock, and the revision lookup can reuse it during catalog open.
    static const auto bundled = [] {
        QString error;
        auto stock = composeDefaultLibrary(&error);
        return std::pair{std::move(stock), error};
    }();
    if (warning && !bundled.second.isEmpty()) *warning = bundled.second;
    return bundled.first;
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
    auto paths = bundledCatalogPaths();
    paths << bundledPro8UpdatePath() << bundledLabelMaterialsPath() << bundledDr25Path()
          << bundledDr25ExpandedPath() << bundledDtmKeyDPath() << bundledLacingPath()
          << bundledCatalogReview124Path() << bundledCatalogReview125Paths() << bundledDtmBootOptionsPath()
          << bundledCatalogReview128Paths() << radlokPackPath() << catalogReview130Paths()
          << catalogReview132Paths() << catalogReview133Paths() << m22759WirePackPath() << catalogReview135PackPath();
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
    static const auto definitions = [] {
        QHash<QString, QJsonObject> byIdentity;
        const auto current = defaultLibrary();
        for (const auto &part : current.catalogParts)
            byIdentity.insert(io::catalog::identity(part), part);
        return byIdentity;
    }();
    return definitions.value(io::catalog::identity(record));
}

Library loadUserLibrary(QString *warning)
{
    QFile file(userLibraryPath());
    // A new profile uses factory records in memory until the user saves the library.
    if (!file.exists()) return defaultLibrary(warning);
    QString error;
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
    } else if (auto library = io::deserializeLibrary(file.readAll(), &error)) {
        file.close();
        // Retain the 1.7 evidence recovery for the exact 1.6 record in memory.
        // The original bytes and backup remain intact until an explicit save.
        QFile priorFile(QStringLiteral(":/catalog/dtm04-12pd-accepted-1.6.json"));
        if (priorFile.open(QIODevice::ReadOnly)) {
            const auto prior = QJsonDocument::fromJson(priorFile.readAll()).object();
            const auto at = std::find(library->catalogParts.begin(), library->catalogParts.end(), prior);
            if (!prior.isEmpty() && at != library->catalogParts.end()) {
                QFile originalPack(bundledCatalogPaths().at(2));
                const auto originalRows = originalPack.open(QIODevice::ReadOnly)
                    ? io::catalog::previewPack(originalPack.readAll(), {}) : io::catalog::Preview{};
                const auto revised = std::find_if(originalRows.rows.begin(), originalRows.rows.end(),
                    [&](const auto &row) { return io::catalog::identity(row.incoming) == io::catalog::identity(prior); });
                if (originalRows.error.isEmpty() && revised != originalRows.rows.end() && revised->incoming != prior)
                    *at = revised->incoming;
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
