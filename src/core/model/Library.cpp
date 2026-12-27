// SPDX-License-Identifier: GPL-3.0-or-later
#include "model/Library.h"
#include "model/ConnectorCatalog.h"
#include "io/CatalogCsv.h"
#include "model/Queries.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QHash>
#include <QRegularExpression>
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
    QSet<QString> ids;
    for (const auto &part : merged.catalogParts)
        ids.insert(catalogReference(part));
    for (const auto &part : embedded.catalogParts) {
        if (!ids.contains(catalogReference(part)))
            merged.catalogParts.push_back(part);
    }
    return merged;
}

QString catalogReference(const QJsonObject &part)
{
    return QStringLiteral("catalog:") + QString::fromLatin1(QCryptographicHash::hash(
        io::catalog::identity(part).toUtf8(), QCryptographicHash::Sha256).toHex());
}

QString wireOrderingDesignation(const QJsonObject &part)
{
    const auto designation = part.value(u"details").toObject().value(u"orderingDesignation").toString();
    if (!designation.isEmpty())
        return designation;
    static const QRegularExpression exact(QStringLiteral("^M22759/(18|32)-[0-9]{2}-[0-9]{1,2}$"));
    for (const auto &alias : part.value(u"applicationAliases").toArray()) {
        if (exact.match(alias.toString()).hasMatch())
            return alias.toString();
    }
    return {};
}

QString catalogOrderingDisplay(const QJsonObject &part)
{
    const auto number = part.value(u"partNumber").toString();
    const auto designation = part.value(u"details").toObject().value(u"orderingDesignation").toString();
    if (designation.isEmpty() || designation == number) return number;
    return QStringLiteral("%1 (%2)").arg(designation, number);
}

namespace {
QString catalogWireColor(QString color)
{
    color = color.simplified().toCaseFolded();
    static const QHash<QString, QString> names{
        {QStringLiteral("blk"), QStringLiteral("black")}, {QStringLiteral("brn"), QStringLiteral("brown")},
        {QStringLiteral("red"), QStringLiteral("red")}, {QStringLiteral("orn"), QStringLiteral("orange")},
        {QStringLiteral("yel"), QStringLiteral("yellow")}, {QStringLiteral("grn"), QStringLiteral("green")},
        {QStringLiteral("blu"), QStringLiteral("blue")}, {QStringLiteral("vio"), QStringLiteral("violet")},
        {QStringLiteral("gry"), QStringLiteral("gray")}, {QStringLiteral("grey"), QStringLiteral("gray")},
        {QStringLiteral("wht"), QStringLiteral("white")}, {QStringLiteral("pnk"), QStringLiteral("pink")},
        {QStringLiteral("lt grn"), QStringLiteral("light green")}, {QStringLiteral("dk grn"), QStringLiteral("dark green")},
        {QStringLiteral("lt blu"), QStringLiteral("light blue")}, {QStringLiteral("dk blu"), QStringLiteral("dark blue")}};
    return names.value(color, color);
}

QStringList partStrings(const QJsonObject &part, QStringView key)
{
    QStringList strings;
    for (const auto &value : part.value(key).toArray()) {
        const QString label = value.toString().trimmed();
        if (label.isEmpty() || strings.contains(label))
            return {};
        strings.append(label);
    }
    return strings;
}

std::optional<double> positiveCatalogNumber(const QJsonObject &part, QStringView key)
{
    const double value = part.value(key).toDouble();
    return value > 0 ? std::optional(value) : std::nullopt;
}

std::optional<PinPartKind> cavityKind(const QString &type)
{
    if (type == u"contact") return PinPartKind::Terminal;
    if (type == u"connector-seal") return PinPartKind::Seal;
    if (type == u"cavity-plug") return PinPartKind::Plug;
    return std::nullopt;
}

QString partNumber(const QJsonObject &part) { return part.value(u"partNumber").toString().trimmed(); }
QString partType(const QJsonObject &part) { return part.value(u"type").toString(); }
bool connectorTarget(const QJsonObject &p)
{
    return p.value(u"category").toString() == u"connectors" && (partType(p) == u"connector" || partType(p) == u"header");
}
bool explicitIdentity(const QJsonObject &p)
{
    return !partNumber(p).isEmpty() && !p.value(u"manufacturer").toString().trimmed().isEmpty();
}

template<class Predicate>
std::vector<const QJsonObject *> exactChoices(const Library &library, Predicate eligible)
{
    QHash<QString, int> counts;
    for (const auto &part : library.catalogParts)
        if (eligible(part) && explicitIdentity(part)) ++counts[catalogReference(part)];
    std::vector<const QJsonObject *> result;
    for (const auto &part : library.catalogParts)
        if (eligible(part) && explicitIdentity(part) && counts.value(catalogReference(part)) == 1)
            result.push_back(&part);
    return result;
}
}

void addCatalogSelectorParts(Library &library)
{
    repairLegacyConnectorCavities(library, library);
    for (auto &sleeving : library.sleevings) {
        if (sleeving.extra.value(u"planningModel").toString() == u"DR25-annular-area-nominal-v1")
            sleeving.extra[u"planningModel"] = QStringLiteral("annular-area-nominal-v1");
    }
    QHash<QString, int> numbers;
    QSet<QString> heldWires;
    // Both housing types share a P/N-keyed legacy selector. Do not let a
    // header shadow a connector or a different maker on that shared target.
    const auto countKey = [](const QJsonObject &p) {
        return (connectorTarget(p) ? QStringLiteral("connector-target") : partType(p)) + u':' + partNumber(p).toCaseFolded();
    };
    for (const auto &p : library.catalogParts) {
        ++numbers[countKey(p)];
        if (partType(p) == u"wire" && p.value(u"verification").toString() == u"conflict")
            heldWires.insert(catalogReference(p));
    }
    std::erase_if(library.wireTypes, [&](const WireType &wire) {
        return heldWires.contains(wire.extra.value(u"catalogRef").toString());
    });
    // The effective library may include a previously embedded projection.
    // Suppress ambiguous projected rows, not independently entered native
    // rows or the project-owned raw snapshots.
    QSet<QString> nativeHousingNumbers;
    for (const auto &p : library.connectorParts)
        if (p.extra.value(u"catalogRef").toString().isEmpty())
            nativeHousingNumbers.insert(p.partNumber.trimmed().toCaseFolded());
    std::erase_if(library.connectorParts, [&](const ConnectorPart &p) {
        const auto target = p.partNumber.trimmed().toCaseFolded();
        return !p.extra.value(u"catalogRef").toString().isEmpty()
            && (numbers.value(QStringLiteral("connector-target:") + target) > 1 || nativeHousingNumbers.contains(target));
    });
    for (const auto &part : library.catalogParts) {
        const QString category = part.value(u"category").toString();
        const QString type = partType(part);
        const QString pn = partNumber(part);
        const QString brand = part.value(u"manufacturer").toString().trimmed();
        const QString family = part.value(u"family").toString().trimmed();
        const QString name = family.isEmpty() ? brand : brand + u' ' + family;
        const QString id = catalogReference(part);
        const bool approximate = part.value(u"verification").toString() != u"reviewed";
        QJsonObject info{{QStringLiteral("catalogRef"), id}};
        if (category == u"sleeving" || type == u"shrink-tubing") {
            const bool shrink = type == u"shrink-tubing";
            const auto diameter = positiveCatalogNumber(part, shrink ? QStringView(u"expandedMm") : QStringView(u"nominalDiameterMm"));
            const auto low = positiveCatalogNumber(part, u"applicationMinMm");
            const auto high = positiveCatalogNumber(part, u"applicationMaxMm");
            if (shrink && !diameter)
                continue;
            if (low || high || diameter) {
                if (low) info[u"applicationMinMm"] = *low;
                if (high) info[u"applicationMaxMm"] = *high;
                info[u"catalogConstruction"] = type;
                for (const auto key : {QStringView(u"wallMm"), QStringView(u"axialChange"), QStringView(u"construction"),
                                       QStringView(u"material"), QStringView(u"adhesive"), QStringView(u"verification")}) {
                    if (part.contains(key))
                        info[key.toString()] = part.value(key);
                }
                const auto wallBasis = part.value(u"details").toObject().value(u"wallThicknessBasis");
                if (wallBasis.isString())
                    info[u"wallThicknessBasis"] = wallBasis;
                const auto planning = part.value(u"details").toObject().value(u"planningModel");
                if (planning.isString()) info[u"planningModel"] = planning.toString() == u"DR25-annular-area-nominal-v1"
                    ? QJsonValue(QStringLiteral("annular-area-nominal-v1")) : planning;
                const auto sizingPolicy = part.value(u"details").toObject().value(u"sizingPolicy");
                if (sizingPolicy.isObject()) info[u"sizingPolicy"] = sizingPolicy;
                const auto substratePolicy = part.value(u"details").toObject().value(u"substratePolicy");
                if (substratePolicy.isObject()) info[u"substratePolicy"] = substratePolicy;
                const Sleeving projected{id, name, shrink ? SleevingKind::HeatShrink : SleevingKind::Other,
                    pn, diameter.value_or(0), shrink ? positiveCatalogNumber(part, u"recoveredMm") : std::nullopt,
                    approximate, info};
                const auto found = std::find_if(library.sleevings.begin(), library.sleevings.end(),
                    [&](const Sleeving &s) { return s.id == id; });
                if (found == library.sleevings.end())
                    library.sleevings.push_back(projected);
                else if (found->extra.value(u"catalogRef").toString() == id)
                    *found = projected;
            }
        } else if (type == u"wire") {
            if (heldWires.contains(id))
                continue;
            const auto details = part.value(u"details").toObject();
            const auto gauge = parseGauge(details.value(u"gauge").toString());
            const auto diameter = positiveCatalogNumber(details, u"insulatedOdMm");
            if (!gauge || !diameter)
                continue;
            const auto basis = details.value(u"odBasis").toString();
            const bool estimatedOd = details.value(u"familyOdEstimate").toBool();
            const bool documentedOd = part.value(u"verification").toString() == u"source-backed"
                && !basis.isEmpty() && !estimatedOd;
            const auto designation = wireOrderingDesignation(part);
            auto wireFamily = designation.isEmpty() ? family : designation.section(u'-', 0, 0);
            if (wireFamily == u"SAE TXL" || wireFamily == u"SAE GXL" || wireFamily == u"SAE SXL")
                wireFamily.remove(0, 4);
            info[u"wireFamily"] = wireFamily.isEmpty() ? brand : wireFamily;
            info[u"orderingDesignation"] = designation.isEmpty() ? pn : designation;
            info[u"manufacturerPartNumber"] = pn;
            info[u"primaryColor"] = catalogWireColor(details.value(u"primaryColor").toString(part.value(u"color").toString()));
            info[u"stripeColor"] = catalogWireColor(details.value(u"stripeColor").toString());
            if (details.contains(u"conductorMaterial")) info[u"conductorMaterial"] = details.value(u"conductorMaterial");
            if (estimatedOd) info[u"familyOdEstimate"] = true;
            if (!basis.isEmpty()) info[u"odBasis"] = basis;
            QString label = designation.isEmpty() ? name + u' ' + pn : designation;
            if (!designation.isEmpty() && pn != designation)
                label += QStringLiteral(" (%1 %2)").arg(brand, pn);
            const WireType projected{id, label, {{*gauge, *diameter}}, approximate && !documentedOd, info};
            const auto found = std::find_if(library.wireTypes.begin(), library.wireTypes.end(),
                [&](const WireType &w) { return w.id == id; });
            if (found == library.wireTypes.end())
                library.wireTypes.push_back(projected);
            else if (found->extra.value(u"catalogRef").toString() == id)
                *found = projected;
        } else if (numbers.value(countKey(part)) == 1) {
            const QString description = part.value(u"description").toString();
            if (connectorTarget(part)) {
                if (!explicitIdentity(part)) continue;
                const auto definition = connectorCavities(part);
                if (!definition.valid()) continue;
                const auto &cavities = definition.labels;
                if (definition.logicalOnly)
                    info[u"cavityLabelsUnverified"] = true;
                info[u"fixedCavityCount"] = int(cavities.size());
                const QString contacts = part.value(u"contacts").toString();
                const Gender gender = contacts == u"male" ? Gender::Male
                    : contacts == u"female" ? Gender::Female : Gender::None;
                info[u"catalogType"] = type;
                const auto found = std::find_if(library.connectorParts.begin(), library.connectorParts.end(),
                    [&](const ConnectorPart &c) { return c.partNumber.compare(pn, Qt::CaseInsensitive) == 0; });
                const ConnectorPart projected{pn, brand, family, description, gender, cavities,
                    partStrings(part, u"terminals"), partStrings(part, u"seals"), partStrings(part, u"plugs"),
                    approximate, info};
                if (found == library.connectorParts.end())
                    library.connectorParts.push_back(projected);
                else if (found->extra.value(u"catalogRef").toString() == id)
                    *found = projected;
                else if (!found->extra.value(u"customConnector").toBool() &&
                         documentedConnector(library, found->manufacturer, found->partNumber) == &part) {
                    // A known native alias is still the same housing. Keep the
                    // raw native library intact; attach the exact projection to
                    // the effective selector only when the logical definitions agree.
                    if (found->cavityLabels == cavities) {
                        found->extra[u"catalogRef"] = id;
                        found->extra[u"catalogType"] = type;
                        found->extra[u"fixedCavityCount"] = int(cavities.size());
                        if (definition.logicalOnly) found->extra[u"cavityLabelsUnverified"] = true;
                        else found->extra.remove(u"cavityLabelsUnverified");
                        if (found->gender == Gender::None) found->gender = projected.gender;
                        if (found->description.isEmpty()) found->description = projected.description;
                        if (found->family.isEmpty()) found->family = projected.family;
                        if (found->terminals.isEmpty()) found->terminals = projected.terminals;
                        if (found->seals.isEmpty()) found->seals = projected.seals;
                        if (found->plugs.isEmpty()) found->plugs = projected.plugs;
                    } else {
                        found->extra[u"cavityDefinitionConflict"] = true;
                    }
                }
            } else if (const auto kind = cavityKind(type)) {
                const auto found = std::find_if(library.pinParts.begin(), library.pinParts.end(), [&](const PinPart &p) {
                    return p.kind == *kind && p.partNumber.compare(pn, Qt::CaseInsensitive) == 0;
                });
                const PinPart projected{*kind, pn, brand, description, parseGauge(part.value(u"wireFrom").toString()),
                    parseGauge(part.value(u"wireTo").toString()), positiveCatalogNumber(part, u"insulationMinMm"),
                    positiveCatalogNumber(part, u"insulationMaxMm"), approximate, info};
                if (found == library.pinParts.end())
                    library.pinParts.push_back(projected);
                else if (found->extra.value(u"catalogRef").toString() == id)
                    *found = projected;
            }
        }
    }
}

QString selectedWireFamily(const Library &library, const Wire &wire)
{
    auto family = wire.extra.value(u"wireFamily").toString();
    if (family.isEmpty()) {
        if (const auto *type = library.wireType(wire.wireTypeId))
            family = type->extra.value(u"wireFamily").toString();
    }
    return family;
}

std::vector<const WireType *> matchingWireArticles(const Library &library, const Wire &wire)
{
    const auto family = selectedWireFamily(library, wire);
    if (family.isEmpty())
        return {};
    const auto base = catalogWireColor(wire.baseColor);
    const auto stripe = catalogWireColor(wire.stripeColor);
    std::vector<const WireType *> matches;
    for (const auto &type : library.wireTypes) {
        if (type.extra.value(u"wireFamily").toString() == family
            && type.extra.value(u"primaryColor").toString() == base
            && type.extra.value(u"stripeColor").toString() == stripe
            && type.outerDiameterMm(wire.gauge)) {
            matches.push_back(&type);
        }
    }
    return matches;
}

void resolveWireArticle(const Library &library, Wire &wire)
{
    const auto family = selectedWireFamily(library, wire);
    if (family.isEmpty())
        return;
    wire.extra[u"wireFamily"] = family;
    const auto matches = matchingWireArticles(library, wire);
    if (std::any_of(matches.begin(), matches.end(), [&](const WireType *type) { return type->id == wire.wireTypeId; }))
        return;
    wire.wireTypeId = matches.size() == 1 ? matches.front()->id : QString();
}

std::vector<const QJsonObject *> catalogCables(const Library &library, size_t conductors)
{
    if (conductors == 0) return {};
    QHash<QString, int> counts;
    for (const auto &part : library.catalogParts) {
        if (partType(part) == u"cable")
            ++counts[partNumber(part).toCaseFolded()];
    }
    std::vector<const QJsonObject *> choices;
    for (const auto &part : library.catalogParts) {
        if (partType(part) == u"cable" && counts.value(partNumber(part).toCaseFolded()) == 1
            && (positiveCatalogNumber(part, u"jacketMm") || part.value(u"details").toObject().value(u"shielded").isBool())
            && part.value(u"conductorCount").toDouble() == double(conductors))
            choices.push_back(&part);
    }
    return choices;
}

std::vector<const QJsonObject *> catalogRingTerminals(const Library &library)
{
    QHash<QString, int> counts;
    for (const auto &part : library.catalogParts) {
        if (partType(part) == u"ring")
            ++counts[partNumber(part).toCaseFolded()];
    }
    for (const PinPart &p : library.pinParts) {
        if (p.kind == PinPartKind::Terminal)
            ++counts[p.partNumber.toCaseFolded()];
    }
    std::vector<const QJsonObject *> choices;
    for (const auto &part : library.catalogParts) {
        if (partType(part) == u"ring" && counts.value(partNumber(part).toCaseFolded()) == 1)
            choices.push_back(&part);
    }
    return choices;
}

const QJsonObject *catalogPartByReference(const Library &library, const QString &reference)
{
    if (reference.isEmpty()) return nullptr;
    const QJsonObject *result = nullptr;
    for (const auto &part : library.catalogParts) {
        if (catalogReference(part) != reference) continue;
        if (result) return nullptr;
        result = &part;
    }
    return result;
}

std::vector<const QJsonObject *> catalogTapeParts(const Library &library)
{
    return exactChoices(library, [](const auto &p) { return p.value(u"category").toString() == u"tape-wrap"; });
}

std::vector<const QJsonObject *> catalogClampParts(const Library &library)
{
    return exactChoices(library, [](const auto &p) {
        return p.value(u"category").toString() == u"mounting-hardware" && partType(p) == u"clamp"
            && !p.value(u"details").toObject().value(u"hardwareReviewOnly").toBool();
    });
}

std::vector<const QJsonObject *> catalogSpliceParts(const Library &library)
{
    return exactChoices(library, [](const auto &part) {
        const auto verification = part.value(u"verification").toString();
        return (verification == u"source-backed" || verification == u"reviewed")
            && part.value(u"category").toString() == u"splices-shield-terminations"
            && partType(part) == u"splice";
    });
}

std::vector<const QJsonObject *> catalogAdhesives(const Library &library)
{
    return exactChoices(library, [](const auto &part) {
        const auto verification = part.value(u"verification").toString();
        return (verification == u"source-backed" || verification == u"reviewed")
            && part.value(u"category").toString() == u"adhesives" && partType(part) == u"adhesive";
    });
}

std::vector<const QJsonObject *> catalogAccessoryParts(const Library &library, AccessoryKind kind)
{
    return exactChoices(library, [kind](const auto &p) {
        const auto category = p.value(u"category").toString();
        const auto type = partType(p);
        if (kind == AccessoryKind::Tie) return category == u"lacing-ties" && type == u"tie"
            && !p.value(u"details").toObject().value(u"hardwareReviewOnly").toBool();
        return category == u"labels-markers" && (type == u"marker" || type == u"continuous-label" || type == u"fixed-label");
    });
}

QStringList breakoutOpeningLabels(const QJsonObject &part)
{
    const auto kind = part.value(u"bootKind").toString();
    if (partType(part) != u"breakout-boot" || (kind != u"t-breakout" && kind != u"y-breakout" && kind != u"multi-leg"))
        return {};
    const auto state = part.value(u"verification").toString();
    if (state != u"reviewed" && state != u"source-backed")
        return {};
    QStringList labels;
    for (const auto &entry : part.value(u"openings").toArray()) {
        const auto opening = entry.toObject();
        const auto label = opening.value(u"label").toString().trimmed();
        if (label.isEmpty() || labels.contains(label, Qt::CaseInsensitive))
            return {};
        labels << label;
    }
    return (kind == u"multi-leg" ? labels.size() >= 4 : labels.size() == 3) ? labels : QStringList{};
}

std::vector<const QJsonObject *> catalogBreakoutBoots(const Library &library, qsizetype openings)
{
    std::vector<const QJsonObject *> result;
    if (openings < 3)
        return result;
    for (const auto &part : library.catalogParts) {
        if (breakoutOpeningLabels(part).size() == openings && catalogPartByReference(library, catalogReference(part)) == &part)
            result.push_back(&part);
    }
    return result;
}

bool breakoutAssignmentMatches(const Harness &harness, const LayoutNode &node, const QJsonObject &part)
{
    const auto labels = breakoutOpeningLabels(part);
    const auto mapping = node.extra.value(u"breakoutOpenings").toObject();
    if (node.type != LayoutNodeType::Branch || labels.isEmpty() || mapping.size() != labels.size())
        return false;
    QSet<QString> used;
    for (const auto &segment : harness.layoutSegments) {
        if (segment.nodeA != node.id && segment.nodeB != node.id)
            continue;
        const auto label = mapping.value(segment.id).toString();
        if (!labels.contains(label) || used.contains(label))
            return false;
        used.insert(label);
    }
    return used.size() == labels.size();
}

CatalogSelection catalogSelection(const Library &library, const QJsonObject &part)
{
    using Path = CatalogSelectionPath;
    if (partNumber(part).startsWith(u"TB-REF-", Qt::CaseInsensitive)
        || part.value(u"details").toObject().value(u"hardwareReviewOnly").toBool()) return {};
    const QString ref = catalogReference(part);
    const auto projected = [&](const auto &entries) {
        return std::any_of(entries.begin(), entries.end(), [&](const auto &entry) {
            return entry.extra.value(u"catalogRef").toString() == ref;
        });
    };
    const auto chosen = [&](const auto &entries) {
        return std::any_of(entries.begin(), entries.end(), [&](const auto *entry) { return catalogReference(*entry) == ref; });
    };
    if (projected(library.sleevings)) return {Path::Sleeving, {}};
    if (projected(library.wireTypes)) return {Path::Wire, {}};
    if (projected(library.connectorParts)) return {Path::Connector, {}};
    if (projected(library.pinParts)) return {Path::PinPart, {}};
    if (partType(part) == u"cable" && chosen(catalogCables(library, size_t(part.value(u"conductorCount").toInt())))) return {Path::Cable, {}};
    if (partType(part) == u"ring" && chosen(catalogRingTerminals(library))) return {Path::Ring, {}};
    if (chosen(catalogSpliceParts(library))) return {Path::Splice, {}};
    if (chosen(catalogAdhesives(library))) return {Path::Adhesive, {}};
    if (!breakoutOpeningLabels(part).isEmpty() && catalogPartByReference(library, ref))
        return {Path::BreakoutBoot, {}};
    if (chosen(catalogTapeParts(library))) return {Path::Tape, {}};
    if (chosen(catalogClampParts(library))) return {Path::Clamp, {}};
    if (chosen(catalogAccessoryParts(library, AccessoryKind::Label))) return {Path::Label, {}};
    if (chosen(catalogAccessoryParts(library, AccessoryKind::Tie))) return {Path::Tie, {}};
    if (part.value(u"category").toString() == u"lacing-ties" && partType(part) == u"lacing"
        && catalogPartByReference(library, ref)) return {Path::Lacing, {}};
    const bool boot = partType(part) == u"connector-boot";
    if (partType(part) == u"backshell" || boot) {
        const auto bootIndex = boot ? std::optional{ConnectorBootIndex(library)} : std::nullopt;
        QStringList contexts;
        const auto targets = partStrings(part, u"compatibleConnectors");
        for (const auto &housing : library.catalogParts) {
            if (boot && !targets.contains(partNumber(housing), Qt::CaseInsensitive))
                continue;
            if (!connectorTarget(housing) || documentedConnector(library, housing.value(u"manufacturer").toString(), partNumber(housing)) != &housing)
                continue;
            const auto routes = bootIndex ? bootIndex->adapted(housing) : std::vector<ConnectorBootRoute>{};
            const bool adapted = std::any_of(routes.begin(), routes.end(), [&](const auto &route) {
                return catalogReference(*route.boot) == ref;
            });
            if (adapted || chosen(bootIndex ? bootIndex->exact(housing) : compatibleConnectorAccessories(library, housing, partType(part))))
                contexts << housing.value(u"manufacturer").toString() + u' ' + partNumber(housing);
        }
        if (!contexts.isEmpty()) return {boot ? Path::ConnectorBoot : Path::Backshell, contexts};
    }
    return {};
}

std::vector<PartChoice> pinPartChoices(const Library &library, const QString &housingPartNumber,
                                       PinPartKind kind, const QString &catalogRef)
{
    std::vector<PartChoice> choices;
    QSet<QString> listed;
    if (const ConnectorPart *housing = library.connectorPart(housingPartNumber);
        housing && (catalogRef.isEmpty() || housing->extra.value(u"catalogRef").toString() == catalogRef)) {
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
    for (const LayoutSegment &s : harness.layoutSegments) {
        sleevings.insert(s.sleevingId);
        for (const ProtectionLayer &layer : s.protectionLayers)
            sleevings.insert(layer.sleevingId);
    }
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
    QSet<QString> refs;
    std::optional<ConnectorBootIndex> bootIndex;
    for (const auto &node : harness.layoutNodes)
        refs.insert(node.extra.value(u"breakoutCatalogRef").toString());
    for (const auto &segment : harness.layoutSegments)
        for (const auto &layer : segment.protectionLayers)
            refs.insert(layer.extra.value(u"installedLacingCatalogRef").toString());
    for (const Connector &c : harness.connectors) {
        refs.insert(c.extra.value(u"catalogRef").toString());
        refs.insert(c.extra.value(u"backshellCatalogRef").toString());
        refs.insert(c.extra.value(u"batteryRingCatalogRef").toString());
        refs.insert(connectorBootAssignment(c).catalogRef);
        if (const auto *record = documentedConnector(library, c)) {
            refs.insert(catalogReference(*record));
            if (!bootIndex) bootIndex.emplace(library);
            for (const auto *boot : bootIndex->assignable(*record, c))
                refs.insert(catalogReference(*boot));
            for (const auto type : {QStringView(u"backshell"), QStringView(u"contact"),
                                    QStringView(u"connector-seal"), QStringView(u"cavity-plug")}) {
                for (const auto *accessory : compatibleConnectorAccessories(library, *record, type))
                    refs.insert(catalogReference(*accessory));
            }
        }
    }
    for (const Cable &c : harness.cables) {
        if (c.source == CableSource::Bought)
            refs.insert(c.extra.value(u"catalogRef").toString());
    }
    for (const LayoutAccessory &a : harness.accessories)
        refs.insert(a.extra.value(u"catalogRef").toString());
    for (const FreeEnd &f : harness.freeEnds)
        refs.insert(f.extra.value(u"catalogRef").toString());
    for (const Splice &splice : harness.splices)
        refs.insert(splice.extra.value(u"catalogRef").toString());
    for (const BomExtra &item : harness.bomExtras)
        refs.insert(item.extra.value(u"catalogRef").toString());
    for (const ConnectorPart &p : library.connectorParts) {
        if (connectors.contains(p.partNumber) && std::any_of(harness.connectors.begin(), harness.connectors.end(), [&](const Connector &c) {
            const auto ref = c.extra.value(u"catalogRef").toString();
            return c.partNumber.trimmed() == p.partNumber && (ref.isEmpty() || p.extra.value(u"catalogRef").toString() == ref);
        })) {
            used.connectorParts.push_back(p);
            refs.insert(p.extra.value(u"catalogRef").toString());
        }
    }
    for (const PinPart &p : library.pinParts) {
        const QSet<QString> &numbers = p.kind == PinPartKind::Terminal ? terminals
                                       : p.kind == PinPartKind::Seal   ? seals
                                                                       : plugs;
        if (numbers.contains(p.partNumber)) {
            used.pinParts.push_back(p);
            refs.insert(p.extra.value(u"catalogRef").toString());
        }
    }
    for (const WireType &t : library.wireTypes) {
        if (wireTypes.contains(t.id)) {
            used.wireTypes.push_back(t);
            refs.insert(t.extra.value(u"catalogRef").toString());
        }
    }
    for (const Sleeving &s : library.sleevings) {
        if (sleevings.contains(s.id)) {
            used.sleevings.push_back(s);
            refs.insert(s.extra.value(u"catalogRef").toString());
        }
    }
    for (const auto &part : library.catalogParts) {
        if (refs.contains(catalogReference(part)) || sleevings.contains(catalogReference(part)))
            used.catalogParts.push_back(part);
    }
    return used;
}

} // namespace tbh
