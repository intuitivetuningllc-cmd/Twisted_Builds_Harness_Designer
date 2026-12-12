// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/Harness.h"

namespace tbh {

const QJsonObject *documentedConnector(const Library &library, const QString &manufacturer,
                                       const QString &partNumber);
const QJsonObject *catalogConnectorRecord(const Library &library, const Connector &connector);
const QJsonObject *documentedConnector(const Library &library, const Connector &connector);
// Exact documented product pairings only. This does not certify installed bundle fit.
std::vector<const QJsonObject *> assignableConnectorBoots(const Library &library,
                                                        const QJsonObject &housing);
std::vector<const QJsonObject *> compatibleConnectorAccessories(const Library &library,
                                                                const QJsonObject &connector,
                                                                QStringView type);
QString connectorCatalogError(const QJsonObject &record);

} // namespace tbh
