// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QCoreApplication>

namespace tbh::app {

// Set before any settings, library or recovery paths are accessed. A distinct
// organization also isolates QSettings' organization-wide fallback.
inline void configureDevelopmentProfile()
{
    QCoreApplication::setOrganizationName(QStringLiteral("Twisted Builds Development"));
    QCoreApplication::setApplicationName(QStringLiteral("Harness Designer Boot Library"));
}

} // namespace tbh::app
