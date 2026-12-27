// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QCoreApplication>
#include <QDir>
#include <QSettings>
#include <QStandardPaths>

namespace tbh::app {

inline void configureProductionProfile()
{
    QCoreApplication::setOrganizationName(QStringLiteral("Twisted Builds"));
    QCoreApplication::setApplicationName(QStringLiteral("Harness Designer"));
}

// The owner can open a local test executable directly without touching an installed profile.
inline void configureAcceptanceProfile(QStringView revision, QStringView suffix = {})
{
    QCoreApplication::setOrganizationName(QStringLiteral("Twisted Builds Test"));
    auto name = QStringLiteral("Harness Designer CatalogReview%1").arg(revision.toString());
    if (!suffix.isEmpty()) name += QLatin1Char(' ') + suffix.toString();
    QCoreApplication::setApplicationName(name);
}

inline bool developmentProfileActive()
{
    return QCoreApplication::organizationName() == QStringLiteral("Twisted Builds Development")
        && QCoreApplication::applicationName() == QStringLiteral("Harness Designer Boot Library");
}

inline QString &isolatedProfileDirectory()
{
    static QString directory;
    return directory;
}

// Explicit local testing: both settings and writable data use the selected root.
// Production and preview identities remain distinct under that root.
inline bool configureIsolatedProfile(const QString &path)
{
    if (path.trimmed().isEmpty()) return false;
    const QDir dir(QDir(path).absolutePath());
    if (!QDir().mkpath(dir.absolutePath())) return false;
    isolatedProfileDirectory() = dir.absolutePath();
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.filePath(QStringLiteral("settings")));
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, dir.filePath(QStringLiteral("system-settings")));
    return true;
}

inline QString profileDataDirectory()
{
    if (isolatedProfileDirectory().isEmpty()) return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return QDir(isolatedProfileDirectory()).filePath(QStringLiteral("data/") + QCoreApplication::organizationName()
        + QLatin1Char('/') + QCoreApplication::applicationName());
}

// Set before any settings, library or recovery paths are accessed. A distinct
// organization also isolates QSettings' organization-wide fallback.
inline void configureDevelopmentProfile()
{
    QCoreApplication::setOrganizationName(QStringLiteral("Twisted Builds Development"));
    QCoreApplication::setApplicationName(QStringLiteral("Harness Designer Boot Library"));
}

} // namespace tbh::app
