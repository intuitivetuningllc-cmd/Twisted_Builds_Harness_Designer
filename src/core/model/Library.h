// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Library helpers. The Library types live in Harness.h because a harness embeds one.

#include "model/Harness.h"

namespace tbh {

bool sameBootPart(const BootPart &a, const BootPart &b);
size_t minimumBootOpenings(BootKind kind);
QString bootPartError(const BootPart &part);

// The user's entries plus embedded entries whose ids (part numbers for connector parts) the
// user library lacks. The user's
// own (verified) data wins; files from other machines still resolve their parts.
Library mergeLibraries(const Library &user, const Library &embedded);

// In-memory selector adapters. The user catalog remains the authoritative data.
void addCatalogSelectorParts(Library &library);
QString catalogReference(const QJsonObject &part);
QString wireOrderingDesignation(const QJsonObject &part);
QString catalogOrderingDisplay(const QJsonObject &part);
QString selectedWireFamily(const Library &library, const Wire &wire);
std::vector<const WireType *> matchingWireArticles(const Library &library, const Wire &wire);
void resolveWireArticle(const Library &library, Wire &wire);
std::vector<const QJsonObject *> catalogCables(const Library &library, size_t conductors);
std::vector<const QJsonObject *> catalogRingTerminals(const Library &library);
QStringList breakoutOpeningLabels(const QJsonObject &part);
std::vector<const QJsonObject *> catalogBreakoutBoots(const Library &library, qsizetype openings);
bool breakoutAssignmentMatches(const Harness &harness, const LayoutNode &node, const QJsonObject &part);
std::vector<const QJsonObject *> catalogTapeParts(const Library &library);
std::vector<const QJsonObject *> catalogClampParts(const Library &library);
std::vector<const QJsonObject *> catalogAccessoryParts(const Library &library, AccessoryKind kind);
// Resolve an explicitly assigned record; never guess from a part number alone.
const QJsonObject *catalogPartByReference(const Library &library, const QString &reference);
enum class CatalogSelectionPath { None, Wire, Sleeving, Connector, PinPart, Cable, Ring, Tape, Clamp, Backshell, Label, Tie, Lacing, Splice, Adhesive, ConnectorBoot, BreakoutBoot };
std::vector<const QJsonObject *> catalogSpliceParts(const Library &library);
std::vector<const QJsonObject *> catalogAdhesives(const Library &library);
struct CatalogSelection {
    CatalogSelectionPath path = CatalogSelectionPath::None;
    QStringList contexts; // documented compatible housings for backshells and boots
};
// Pass the effective library (with selector parts projected), just as the UI does.
CatalogSelection catalogSelection(const Library &library, const QJsonObject &part);

// Entries of `library` referenced by the harness (wire types of its wires, sleeving of its
// segments, connector parts by the part numbers on its connectors, pins and free ends), for
// embedding on save.
Library usedLibraryEntries(const Harness &harness, const Library &library);

// Part numbers to offer for a cavity of housing `housingPartNumber`: first the parts of
// `kind` the housing lists (in its order, also ones missing from the library), then the
// library's other parts of that kind in library order. `part` is null for listed numbers the
// library lacks.
struct PartChoice
{
    QString partNumber;
    const PinPart *part = nullptr;
    bool madeForHousing = false;
};
std::vector<PartChoice> pinPartChoices(const Library &library, const QString &housingPartNumber,
                                       PinPartKind kind, const QString &catalogRef = {});

} // namespace tbh
