// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/Harness.h"
#include <QHash>

namespace tbh {

const QJsonObject *documentedConnector(const Library &library, const QString &manufacturer,
                                       const QString &partNumber);
const QJsonObject *catalogConnectorRecord(const Library &library, const Connector &connector);
const QJsonObject *documentedConnector(const Library &library, const Connector &connector);
enum class ConnectorBootStatus { Inapplicable, Unverified, Excluded, ViaAdapter, Exact };

bool linkedConnectorHousings(const QJsonObject &a, const QJsonObject &b);
bool mappedConnectorHousings(const QJsonObject &a, const QJsonObject &b);

struct ConnectorBootRoute {
    const QJsonObject *boot;
    const QJsonObject *backshell;
};

struct ConnectorBootApplication {
    const QJsonObject *boot;
    QJsonObject evidence;
};

// The backing library must stay alive and unchanged for the lifetime of the index.
class ConnectorBootIndex
{
public:
    explicit ConnectorBootIndex(const Library &library);
    std::vector<const QJsonObject *> exact(const QJsonObject &housing) const;
    std::vector<ConnectorBootRoute> adapted(const QJsonObject &housing) const;
    std::vector<const QJsonObject *> assignable(const QJsonObject &housing, const Connector &connector) const;
    std::vector<const QJsonObject *> variants(const QJsonObject &housing) const;
    std::vector<ConnectorBootApplication> applications(const QJsonObject &housing) const;
    ConnectorBootStatus status(const QJsonObject &housing) const;

private:
    QHash<QString, const QJsonObject *> m_housings;
    QHash<QString, std::vector<const QJsonObject *>> m_variants;
    QHash<QString, std::vector<const QJsonObject *>> m_boots;
    QHash<QString, std::vector<ConnectorBootRoute>> m_adapted;
    QHash<QString, std::vector<ConnectorBootApplication>> m_applications;
};

// Exact documented product pairings only. This does not certify installed bundle fit.
std::vector<const QJsonObject *> assignableConnectorBoots(const Library &library,
                                                        const QJsonObject &housing);
std::vector<const QJsonObject *> compatibleConnectorAccessories(const Library &library,
                                                                const QJsonObject &connector,
                                                                QStringView type);
QString connectorCatalogError(const QJsonObject &record);

} // namespace tbh
