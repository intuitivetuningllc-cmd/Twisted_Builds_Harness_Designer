// SPDX-License-Identifier: GPL-3.0-or-later
#include "model/Library.h"

#include <QCoreApplication>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace tbh {

namespace {
class Tr
{
    Q_DECLARE_TR_FUNCTIONS(tbh::BootPart)
};
}

const BootPart *Library::bootPart(const QString &manufacturer, const QString &partNumber) const
{
    for (const BootPart &part : bootParts) {
        if (part.manufacturer.compare(manufacturer.trimmed(), Qt::CaseInsensitive) == 0
            && part.partNumber.compare(partNumber.trimmed(), Qt::CaseInsensitive) == 0)
            return &part;
    }
    return nullptr;
}

bool sameBootPart(const BootPart &a, const BootPart &b)
{
    return a.manufacturer.trimmed().compare(b.manufacturer.trimmed(), Qt::CaseInsensitive) == 0
           && a.partNumber.trimmed().compare(b.partNumber.trimmed(), Qt::CaseInsensitive) == 0;
}

size_t minimumBootOpenings(BootKind kind)
{
    switch (kind) {
    case BootKind::TBreakout:
    case BootKind::YBreakout:
        return 3;
    case BootKind::MultiLeg:
        return 4;
    default:
        return 2;
    }
}

QString bootPartError(const BootPart &part)
{
    if (part.manufacturer.trimmed().isEmpty() || part.partNumber.trimmed().isEmpty())
        return Tr::tr("Enter a manufacturer and part number.");
    if (part.verified && std::none_of(part.datasheets.begin(), part.datasheets.end(),
                                      [](const QString &ref) { return !ref.trimmed().isEmpty(); }))
        return Tr::tr("A verified boot needs a datasheet or drawing reference.");
    const auto finite = [](const std::optional<double> &value) { return !value || std::isfinite(*value); };
    const auto positive = [&](const std::optional<double> &value) { return finite(value) && (!value || *value > 0); };
    if (!finite(part.minTemperatureC) || !finite(part.maxTemperatureC)
        || (part.minTemperatureC && part.maxTemperatureC && *part.minTemperatureC > *part.maxTemperatureC))
        return Tr::tr("Temperature limits must be finite, with minimum at or below maximum.");
    if (!positive(part.lengthMm) || !positive(part.widthMm) || !positive(part.heightMm))
        return Tr::tr("Overall dimensions must be positive numbers.");
    const size_t count = part.openings.size();
    const size_t minimum = minimumBootOpenings(part.kind);
    if (count < minimum || (part.kind != BootKind::MultiLeg && count > minimum))
        return Tr::tr("Specify two openings for connector boots and transitions, three for T or Y breakouts, or at least four for multi-leg breakouts.");
    QSet<QString> labels;
    for (const BootOpening &opening : part.openings) {
        const QString label = opening.label.trimmed().toCaseFolded();
        if (label.isEmpty() || labels.contains(label))
            return Tr::tr("Give each opening a distinct label.");
        labels.insert(label);
        if (!positive(opening.expandedIdMm) || !positive(opening.recoveredIdMm)
            || (opening.expandedIdMm && opening.recoveredIdMm && *opening.recoveredIdMm > *opening.expandedIdMm))
            return Tr::tr("Opening diameters must be positive, with recovered diameter at or below expanded diameter.");
    }
    return {};
}

std::optional<double> WireType::outerDiameterMm(const Gauge &gauge) const
{
    for (const WireOuterDiameter &od : outerDiameters) {
        if (od.gauge == gauge)
            return od.odMm;
    }
    return std::nullopt;
}

const WireType *Library::wireType(const QString &id) const
{
    for (const WireType &t : wireTypes) {
        if (t.id == id)
            return &t;
    }
    return nullptr;
}

const Sleeving *Library::sleeving(const QString &id) const
{
    for (const Sleeving &s : sleevings) {
        if (s.id == id)
            return &s;
    }
    return nullptr;
}

const QStringList &ConnectorPart::parts(PinPartKind kind) const
{
    switch (kind) {
    case PinPartKind::Seal:
        return seals;
    case PinPartKind::Plug:
        return plugs;
    case PinPartKind::Terminal:
        break;
    }
    return terminals;
}

const ConnectorPart *Library::connectorPart(const QString &partNumber) const
{
    if (partNumber.trimmed().isEmpty())
        return nullptr;
    for (const ConnectorPart &p : connectorParts) {
        if (p.partNumber == partNumber.trimmed())
            return &p;
    }
    return nullptr;
}

const PinPart *Library::pinPart(PinPartKind kind, const QString &partNumber) const
{
    if (partNumber.trimmed().isEmpty())
        return nullptr;
    for (const PinPart &p : pinParts) {
        if (p.kind == kind && p.partNumber == partNumber.trimmed())
            return &p;
    }
    return nullptr;
}

QStringList Library::sleevingFamilies() const
{
    QStringList families;
    for (const Sleeving &s : sleevings) {
        if (!families.contains(s.family))
            families.append(s.family);
    }
    return families;
}

Library mergeLibraries(const Library &user, const Library &embedded)
{
    Library merged = user;
    for (const WireType &t : embedded.wireTypes) {
        if (!user.wireType(t.id))
            merged.wireTypes.push_back(t);
    }
    for (const Sleeving &s : embedded.sleevings) {
        if (!user.sleeving(s.id))
            merged.sleevings.push_back(s);
    }
    for (const ConnectorPart &p : embedded.connectorParts) {
        if (!user.connectorPart(p.partNumber))
            merged.connectorParts.push_back(p);
    }
    for (const PinPart &p : embedded.pinParts) {
        if (!user.pinPart(p.kind, p.partNumber))
            merged.pinParts.push_back(p);
    }
    for (const BootPart &p : embedded.bootParts) {
        if (!merged.bootPart(p.manufacturer, p.partNumber))
            merged.bootParts.push_back(p);
    }
    return merged;
}

std::vector<PartChoice> pinPartChoices(const Library &library, const QString &housingPartNumber,
                                       PinPartKind kind)
{
    std::vector<PartChoice> choices;
    QSet<QString> listed;
    if (const ConnectorPart *housing = library.connectorPart(housingPartNumber)) {
        for (const QString &number : housing->parts(kind)) {
            if (listed.contains(number))
                continue;
            listed.insert(number);
            choices.push_back({number, library.pinPart(kind, number), true});
        }
    }
    for (const PinPart &p : library.pinParts) {
        if (p.kind == kind && !listed.contains(p.partNumber))
            choices.push_back({p.partNumber, &p, false});
    }
    return choices;
}

Library usedLibraryEntries(const Harness &harness, const Library &library)
{
    QSet<QString> wireTypes;
    for (const Wire &w : harness.wires)
        wireTypes.insert(w.wireTypeId);
    QSet<QString> sleevings;
    for (const LayoutSegment &s : harness.layoutSegments)
        sleevings.insert(s.sleevingId);
    for (const LayoutAccessory &a : harness.accessories)
        sleevings.insert(a.coverSleevingId);
    QSet<QString> connectors;
    QSet<QString> terminals, seals, plugs;
    for (const Connector &c : harness.connectors) {
        connectors.insert(c.partNumber.trimmed());
        for (const Pin &p : c.pins) {
            terminals.insert(p.terminalPartNumber.trimmed());
            seals.insert(p.sealPartNumber.trimmed());
            plugs.insert(p.plugPartNumber.trimmed());
        }
    }
    for (const FreeEnd &f : harness.freeEnds)
        terminals.insert(f.terminalPartNumber.trimmed());
    Library used;
    for (const ConnectorPart &p : library.connectorParts) {
        if (connectors.contains(p.partNumber))
            used.connectorParts.push_back(p);
    }
    for (const PinPart &p : library.pinParts) {
        const QSet<QString> &numbers = p.kind == PinPartKind::Terminal ? terminals
                                       : p.kind == PinPartKind::Seal   ? seals
                                                                       : plugs;
        if (numbers.contains(p.partNumber))
            used.pinParts.push_back(p);
    }
    for (const WireType &t : library.wireTypes) {
        if (wireTypes.contains(t.id))
            used.wireTypes.push_back(t);
    }
    for (const Sleeving &s : library.sleevings) {
        if (sleevings.contains(s.id))
            used.sleevings.push_back(s);
    }
    return used;
}

} // namespace tbh
