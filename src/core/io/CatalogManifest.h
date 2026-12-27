// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/Harness.h"
#include <functional>

namespace tbh::io::catalog {

struct FactoryCatalog {
    Library library;
    QStringList errors;
    QStringList loaded;
    bool hasBase = false;
};

using PackReader = std::function<std::optional<QByteArray>(const QString &path)>;

// Each resource is verified and applied against a private staged copy. The reader
// may supply embedded files or an isolated in-memory fault-injection fixture.
FactoryCatalog loadFactoryCatalog(const QByteArray &manifest, const PackReader &read);
bool hasUniqueJsonFields(const QByteArray &bytes);

} // namespace tbh::io::catalog
