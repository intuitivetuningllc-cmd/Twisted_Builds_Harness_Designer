// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/Harness.h"
#include <QHash>

namespace tbh {

int documentedContactCount(const Library &library, const QJsonObject &record, const QString &size);
bool catalogManufacturerMatches(const QJsonObject &record, const QString &manufacturer);
const QJsonObject *documentedConnector(const Library &library, const QString &manufacturer,
                                       const QString &partNumber);
const QJsonObject *catalogConnectorRecord(const Library &library, const Connector &connector);
const QJsonObject *documentedConnector(const Library &library, const Connector &connector);
// Logical positions and physical face coordinates are separate. Empty labels
// mean a definition is contradictory or has no usable count.
struct ConnectorCavityDefinition {
    QStringList labels;
    bool logicalOnly = false;
    bool valid() const { return !labels.isEmpty(); }
};
ConnectorCavityDefinition connectorCavities(const QJsonObject &record);
bool validCavityLabels(const QStringList &labels);
// Repeat-safe recovery of the historical count-as-a-single-label import error.
// The evidence library may be the bundled reference even before an update.
void repairLegacyConnectorCavities(Library &library, const Library &evidence);
bool fixedConnectorCavities(const Library &library, const Connector &connector);
enum class ConnectorBootStatus { Inapplicable, Unverified, Excluded, ViaAdapter, Exact };

enum class BootSelectionMode { Manual, Locked, Automatic };
struct ConnectorBootAssignment {
    QString partNumber;
    QString catalogRef;
    BootSelectionMode mode = BootSelectionMode::Manual;
    bool assigned() const { return !partNumber.isEmpty() || !catalogRef.isEmpty(); }
};
// Legacy project keys stay the serialized representation. Access only through
// these helpers so an unrelated edit cannot rewrite an unknown future mode.
ConnectorBootAssignment connectorBootAssignment(const Connector &connector);
BootSelectionMode bootSelectionMode(QStringView token);
QString bootSelectionModeToken(BootSelectionMode mode);
void setConnectorBootPart(Connector &connector, const QString &partNumber, const QString &catalogRef);
void setConnectorBootMode(Connector &connector, BootSelectionMode mode);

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
    // All distinct ordinary connector boots, regardless of application links.
    // Each candidate still needs an installation evaluation for the actual housing.
    std::vector<const QJsonObject *> candidates(const QJsonObject &housing) const;
    std::vector<const QJsonObject *> variants(const QJsonObject &housing) const;
    std::vector<ConnectorBootApplication> applications(const QJsonObject &housing) const;
    ConnectorBootStatus status(const QJsonObject &housing) const;

private:
    QHash<QString, const QJsonObject *> m_housings;
    QHash<QString, std::vector<const QJsonObject *>> m_variants;
    QHash<QString, std::vector<const QJsonObject *>> m_boots;
    QHash<QString, std::vector<ConnectorBootRoute>> m_adapted;
    QHash<QString, std::vector<ConnectorBootApplication>> m_applications;
    std::vector<const QJsonObject *> m_candidates;
};

// Exact documented product pairings only. This does not certify installed bundle fit.
std::vector<const QJsonObject *> assignableConnectorBoots(const Library &library,
                                                        const QJsonObject &housing);
std::vector<const QJsonObject *> compatibleConnectorAccessories(const Library &library,
                                                                const QJsonObject &connector,
                                                                QStringView type);
QString connectorCatalogError(const QJsonObject &record);

} // namespace tbh
