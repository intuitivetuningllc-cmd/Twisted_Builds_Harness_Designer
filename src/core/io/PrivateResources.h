// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QStringList>
#include <optional>

namespace tbh::io {

// Select a complete, read-only snapshot once, before the factory or device caches are used.
bool loadPrivateResources(const QString &directory, QString *error);
std::optional<QByteArray> readResource(const QString &path);
QStringList deviceResourcePaths();

} // namespace tbh::io
