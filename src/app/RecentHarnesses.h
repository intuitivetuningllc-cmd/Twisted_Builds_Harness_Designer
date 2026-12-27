// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "DevelopmentProfile.h"

#include <QFileInfo>
#include <QSet>

namespace tbh::app::recentHarnesses {
inline constexpr auto key = "recentFiles";
inline constexpr auto migrationKey = "recentFilesMigration/previousAcceptanceProfile";
inline constexpr int maximum = 10;

// Preserve the ordering of the first list and keep unavailable absolute paths.
inline QStringList merge(const QStringList &first, const QStringList &second = {})
{
    QStringList result;
    QSet<QString> seen;
    for (const auto &path : first + second) {
        if (path.isEmpty()) continue;
        const auto clean = QDir::cleanPath(QDir::fromNativeSeparators(path));
        if (!QDir::isAbsolutePath(clean)) continue;
        auto identity = clean;
#ifdef Q_OS_WIN
        identity = identity.toCaseFolded();
#endif
        if (seen.contains(identity)) continue;
        seen.insert(identity);
        result.append(clean);
        if (result.size() == maximum) break;
    }
    return result;
}

inline void importPaths(QSettings &destination, const QStringList &paths)
{
    destination.setValue(key, merge(destination.value(key).toStringList(), paths));
    destination.sync();
}

inline void migrateOnce(QSettings &destination, const QStringList &paths)
{
    if (destination.value(migrationKey).toBool()) return;
    importPaths(destination, paths);
    destination.setValue(migrationKey, true);
    destination.sync();
}

inline void clear(QSettings &destination)
{
    destination.setValue(key, QStringList{});
    destination.setValue(migrationKey, true);
    destination.sync();
}

inline QStringList priorAcceptanceProfiles()
{
    return {QStringLiteral("Harness Designer CatalogReview1.47"),
            QStringLiteral("Harness Designer CatalogReview1.46 Followup"), QStringLiteral("Harness Designer CatalogReview1.46"),
            QStringLiteral("Harness Designer CatalogReview1.45")};
}

inline QStringList detectedPriorIniFiles()
{
    // Packaged delivery folders and explicitly supplied profile parent only.
    // Check precise known settings names; never traverse or scan a drive.
    const QDir package(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("..")));
    const QDir deliveries(package.filePath(QStringLiteral("../..")));
    const QStringList deliveryNames{QStringLiteral("CatalogReview1.47_delivery"), QStringLiteral("CatalogReview1.46_Followup_delivery"),
        QStringLiteral("CatalogReview1.46_delivery"), QStringLiteral("CatalogReview1.45_delivery")};
    const QStringList packageNames{QStringLiteral("CatalogReview1.47_Test_Windows_x64"), QStringLiteral("CatalogReview1.46_Followup_Test_Windows_x64"),
        QStringLiteral("CatalogReview1.46_Test_Windows_x64"), QStringLiteral("CatalogReview1.45_Test_Windows_x64")};
    const auto profiles = priorAcceptanceProfiles();
    QStringList paths;
    for (qsizetype i=0; i<profiles.size(); ++i) {
        const QDir root(deliveries.filePath(deliveryNames[i]));
        const auto relative = QStringLiteral("settings/Twisted Builds Test/") + profiles[i] + QStringLiteral(".ini");
        for (const auto &profile : {root.filePath(QStringLiteral("Owner-Test-Profile")),
                                    root.filePath(packageNames[i] + QStringLiteral("/TestProfile")),
                                    isolatedProfileDirectory()}) {
            if (profile.isEmpty()) continue;
            const auto file = QDir::cleanPath(QDir(profile).absoluteFilePath(relative));
            if (QFileInfo(file).isFile() && !paths.contains(file)) paths << file;
        }
    }
    return paths;
}

inline bool equivalent(const QString &first, const QString &second)
{
    return merge({first,second}).size() == 1;
}

inline void removePath(QSettings &destination, const QString &path)
{
    auto files = merge(destination.value(key).toStringList());
    files.removeIf([&](const QString &entry) { return equivalent(path,entry); });
    destination.setValue(key,files);
    destination.sync();
}

inline void migratePriorProfiles(QSettings &destination, QSettings::Format format)
{
    if (destination.value(migrationKey).toBool()) return;
    const auto profiles = priorAcceptanceProfiles();
    const auto destinationIndex = profiles.indexOf(destination.applicationName());
    for (qsizetype index = destinationIndex + 1; index < profiles.size(); ++index) {
        const auto &name = profiles[index];
        if (name.endsWith(QStringLiteral("Followup")) && destination.applicationName().endsWith(QStringLiteral("1.46"))) continue;
        QSettings source(format, QSettings::UserScope, destination.organizationName(), name);
        source.setFallbacksEnabled(false);
        if (source.contains(key) || source.value(migrationKey).toBool()
            || (!name.endsWith(QStringLiteral("Followup")) && !source.allKeys().isEmpty())) {
            migrateOnce(destination, source.value(key).toStringList());
            return;
        }
    }
    migrateOnce(destination, {});
}

inline void migrateOrdinaryUpgrade()
{
    if (!isolatedProfileDirectory().isEmpty()
        || QCoreApplication::organizationName() != QStringLiteral("Twisted Builds Test")) return;
    QSettings destination;
    migratePriorProfiles(destination, QSettings::NativeFormat);
}
} // namespace tbh::app::recentHarnesses
