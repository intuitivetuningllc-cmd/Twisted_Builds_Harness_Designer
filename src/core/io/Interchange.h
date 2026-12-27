// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/Harness.h"
#include <optional>

namespace tbh::io::interchange {

// JSON interchange has its own version. Native .tbh files keep their own schema.
inline constexpr int schemaVersion = 3;
QByteArray exportProject(const Harness &harness);
std::optional<Harness> importProject(const QByteArray &data, QString *error);
QByteArray exportLibrary(const Library &library);
std::optional<Library> importLibrary(const QByteArray &data, QString *error);
bool write(const QString &path, const QByteArray &data, QString *error);
QByteArray read(const QString &path, QString *error);

} // namespace tbh::io::interchange
