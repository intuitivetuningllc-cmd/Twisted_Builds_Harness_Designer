// SPDX-License-Identifier: GPL-3.0-or-later
#include "model/ConnectorCatalog.h"
#include "model/Library.h"
#include "io/CatalogCsv.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace tbh {
BootSelectionMode bootSelectionMode(QStringView token)
{
    if (token == u"locked") return BootSelectionMode::Locked;
    if (token == u"automatic") return BootSelectionMode::Automatic;
    return BootSelectionMode::Manual;
}

QString bootSelectionModeToken(BootSelectionMode mode)
{
    switch (mode) {
    case BootSelectionMode::Manual: return QStringLiteral("manual");
    case BootSelectionMode::Locked: return QStringLiteral("locked");
    case BootSelectionMode::Automatic: return QStringLiteral("automatic");
    }
    return QStringLiteral("manual");
}

ConnectorBootAssignment connectorBootAssignment(const Connector &connector)
{
    return {connector.extra.value(u"bootPartNumber").toString(), connector.extra.value(u"bootCatalogRef").toString(),
            bootSelectionMode(connector.extra.value(u"bootSelectionMode").toString())};
}

void setConnectorBootPart(Connector &connector, const QString &partNumber, const QString &catalogRef)
{
    connector.extra.remove(u"bootConditionalAcceptance");
    if (partNumber.isEmpty()) connector.extra.remove(u"bootPartNumber");
    else connector.extra[u"bootPartNumber"] = partNumber;
    if (catalogRef.isEmpty()) connector.extra.remove(u"bootCatalogRef");
    else connector.extra[u"bootCatalogRef"] = catalogRef;
}

void setConnectorBootMode(Connector &connector, BootSelectionMode mode)
{
    connector.extra[u"bootSelectionMode"] = bootSelectionModeToken(mode);
}

namespace {
class Tr {
    Q_DECLARE_TR_FUNCTIONS(tbh::ConnectorCatalog)
};

bool same(const QString &a, const QString &b)
{
    return a.trimmed().compare(b.trimmed(), Qt::CaseInsensitive) == 0;
}

bool trusted(const QJsonObject &part)
{
    const auto status = io::catalog::verificationStatus(part);
    return status == io::catalog::VerificationStatus::LegacyReviewed || status == io::catalog::VerificationStatus::SourceBacked;
}

QString housingKey(const QString &make, const QString &number)
{
    return make.trimmed().toCaseFolded() + u'\n' + number.trimmed().toCaseFolded();
}

QString baseNumber(const QJsonObject &part)
{
    return part.value(u"details").toObject().value(u"basePartNumber").toString();
}

QString housingKey(const QJsonObject &part)
{
    return housingKey(part.value(u"manufacturer").toString(), part.value(u"partNumber").toString());
}

QString accessoryHousingMaker(const QJsonObject &part)
{
    const auto explicitMaker = part.value(u"details").toObject().value(u"compatibleConnectorManufacturer");
    return (explicitMaker.isUndefined() ? part.value(u"manufacturer") : explicitMaker).toString().trimmed();
}

bool supportsAccessoryField(const QJsonObject &part, const QString &field, const QString &number, bool exactScope)
{
    const auto sources = part.value(u"sources").toArray();
    return std::any_of(sources.begin(), sources.end(), [&](const auto &value) {
        const auto source = value.toObject();
        const auto status = source.value(u"status").toString();
        const auto fields = source.value(u"fields");
        const auto scope = source.value(u"applicableVariants").toArray();
        return source.value(u"authority").toString() == u"manufacturer"
            && ((!exactScope && fields.isUndefined()) || fields.toArray().contains(field))
            && ((!exactScope && scope.isEmpty()) || scope.contains(number))
            && status != u"blocked" && status != u"broken" && status != u"conflict" && status != u"superseded"
            && (!source.value(u"url").toString().trimmed().isEmpty()
                || !source.value(u"currentUrl").toString().trimmed().isEmpty());
    });
}

bool hasWireEntry(const QJsonObject &record)
{
    if (!connectorCatalogError(record).isEmpty() || record.value(u"cavities").toArray().isEmpty()) return false;
    const auto faces = record.value(u"physicalFaces").toArray();
    return std::any_of(faces.begin(), faces.end(), [](const auto &view) {
        return view.toObject().value(u"view").toString() == u"wire-entry";
    });
}

bool manufacturerMatches(const QJsonObject &part, const QString &name)
{
    if (same(part.value(u"manufacturer").toString(), name))
        return true;
    for (const auto &alias : part.value(u"manufacturerAliases").toArray()) {
        if (same(alias.toString(), name))
            return true;
        // The shipped native DTM housing records used the legacy name "TE Deutsch".
        // Match that brand spelling only to source-backed TE records explicitly
        // carrying DEUTSCH as an alias, and still require the exact SKU.
        if (same(part.value(u"manufacturer").toString(), QStringLiteral("TE Connectivity")) &&
            same(alias.toString(), QStringLiteral("DEUTSCH")) &&
            (same(name.simplified(), QStringLiteral("TE Deutsch")) ||
             same(name.simplified(), QStringLiteral("TE Connectivity Deutsch")))) return true;
    }
    return false;
}

bool orderingNumberMatches(const QJsonObject &part, const QString &number, bool allowAlias)
{
    if (same(part.value(u"partNumber").toString(), number)) return true;
    if (!allowAlias || !trusted(part)) return false;
    const auto aliases = part.value(u"details").toObject().value(u"orderingAliases").toArray();
    return std::any_of(aliases.begin(), aliases.end(), [&](const auto &entry) { return same(entry.toString(), number); });
}

bool point(const QJsonObject &p)
{
    const auto valid = [](const QJsonValue &n) {
        return n.isDouble() && std::isfinite(n.toDouble()) && n.toDouble() >= 0 && n.toDouble() <= 1;
    };
    return valid(p.value(u"x")) && valid(p.value(u"y"));
}

bool outline(const QJsonValue &value)
{
    const QJsonArray points = value.toArray();
    return points.size() >= 3 && points.size() <= 256 && std::all_of(points.begin(), points.end(),
        [](const auto &v) { return point(v.toObject()); });
}
} // namespace

int documentedContactCount(const Library &library, const QJsonObject &record, const QString &size)
{
    if (size.trimmed().isEmpty()) return 0;
    const auto details=record.value(u"details").toObject();
    const auto key=size.trimmed().toUpper();
    for (const auto field:{QStringView(u"contactSizeCounts"),QStringView(u"publishedCountsByContactSize")}) {
        const auto groups=details.value(field).toObject();
        if(!groups.isEmpty()) return groups.value(key).toInt();
    }
    const auto sizeText=[](const QJsonValue &v){return v.isDouble()?QString::number(v.toInt()):v.toString().toUpper();};
    auto known=sizeText(details.value(u"contactSize"));
    if(known.isEmpty()){
        const auto contacts=compatibleConnectorAccessories(library,record,u"contact");
        for(const auto *contact:contacts){
            const auto current=sizeText(contact->value(u"details").toObject().value(u"contactSize"));
            if(current.isEmpty()||(!known.isEmpty()&&known!=current))return 0;
            known=current;
        }
    }
    return known==key?record.value(u"cavityCount").toInt():0;
}

bool catalogManufacturerMatches(const QJsonObject &record, const QString &manufacturer)
{
    return manufacturerMatches(record, manufacturer);
}

const QJsonObject *documentedConnector(const Library &library, const QString &manufacturer,
                                       const QString &partNumber)
{
    if (partNumber.trimmed().isEmpty())
        return nullptr;
    const QJsonObject *result = nullptr;
    for (const auto &record : library.catalogParts) {
        if (record.value(u"category").toString() != u"connectors" || !trusted(record)
            || !orderingNumberMatches(record, partNumber, !manufacturer.trimmed().isEmpty())
            || (!manufacturer.trimmed().isEmpty() && !manufacturerMatches(record, manufacturer)))
            continue;
        if (result)
            return nullptr;
        result = &record;
    }
    return result;
}

const QJsonObject *catalogConnectorRecord(const Library &library, const Connector &connector)
{
    if (connector.extra.value(u"customConnector").toBool()) return nullptr;
    const auto ref = connector.extra.value(u"catalogRef").toString();
    if (ref.isEmpty())
        return documentedConnector(library, connector.manufacturer, connector.partNumber);
    const auto *record = catalogPartByReference(library, ref);
    if (!record || record->value(u"category").toString() != u"connectors"
        || !orderingNumberMatches(*record, connector.partNumber, !connector.manufacturer.trimmed().isEmpty())
        || !manufacturerMatches(*record, connector.manufacturer)) return nullptr;
    return record; // explicit identity, even if its evidence is not yet trusted
}

const QJsonObject *documentedConnector(const Library &library, const Connector &connector)
{
    const auto *record = catalogConnectorRecord(library, connector);
    return record && trusted(*record) ? record : nullptr;
}

bool validCavityLabels(const QStringList &labels)
{
    QSet<QString> unique;
    if (labels.isEmpty() || labels.size() > kMaxPins) return false;
    for (const auto &label : labels) {
        if (label.trimmed().isEmpty() || label != label.trimmed() || unique.contains(label)) return false;
        unique.insert(label);
    }
    return true;
}

ConnectorCavityDefinition connectorCavities(const QJsonObject &record)
{
    ConnectorCavityDefinition result;
    const auto values = record.value(u"cavities");
    if (!values.isUndefined() && !values.isArray()) return {};
    const auto countValue = record.value(u"cavityCount");
    const int count = countValue.toInt();
    if (!countValue.isUndefined() && (count < 1 || count > kMaxPins || countValue.toDouble() != count)) return {};
    for (const auto &value : values.toArray()) {
        if (!value.isString()) return {};
        result.labels << value.toString();
    }
    if (!result.labels.isEmpty()) {
        if (!validCavityLabels(result.labels) || (!countValue.isUndefined() && result.labels.size() != count)) return {};
    } else {
        if (count < 1 || count > kMaxPins) return {};
        result.logicalOnly = true;
        for (int i = 1; i <= count; ++i) result.labels << QString::number(i);
    }
    return result;
}

void repairLegacyConnectorCavities(Library &library, const Library &evidence)
{
    // Exact legacy native identities absent from the factory catalog. The
    // reviewed references establish position counts, not physical face maps.
    struct LegacyCount { const char *manufacturer; const char *part; int count; const char *source; };
    static constexpr LegacyCount reviewed[] = {
        {"TE Connectivity", "770680-1", 23, "https://www.te.com/en/product-770680-1.html"},
        {"TE Connectivity", "776164-1", 35, "https://www.te.com/en/product-776164-1.html"},
        {"Bosch", "1 928 405 111", 6, "https://gs-gsconnector-us.resource.bosch.com/media/1928A00380-DEENW01B01%20%281%29.pdf"},
        {"Bosch", "1 928 404 669", 6, "https://www.corsa-technic.com/item.php?item_id=1296"},
        {"MoTeC / MilSpecWiring", "M 12-5111K", 6, "https://www.milspecwiring.com/Bosch-LSU-49-Lambda-Sensor-Replacement-Connector-Kit-_p_2670.html"},
        {"MoTeC / MilSpecWiring", "M 12-4669K", 6, "https://www.milspecwiring.com/Bosch-LSU-49-Lambda-Sensor-Connector-Kit_p_497.html"},
        {"Bosch", "1 986 280 016", 6, "https://www.boschoffhighway.com/xc/media/ledi/news/general_news/download_pdf/sensors_i-business_20-09-2023.pdf#page=33"},
    };
    for (auto &native : library.connectorParts) {
        if (native.cavityLabels.size() != 1 || native.extra.value(u"customConnector").toBool()) continue;
        bool numeric = false;
        const int count = native.cavityLabels.front().toInt(&numeric);
        if (!numeric || count < 2 || count > kMaxPins || native.cavityLabels.front() != QString::number(count)) continue;
        ConnectorCavityDefinition definition;
        QString source;
        if (const auto *record = documentedConnector(evidence, native.manufacturer, native.partNumber)) {
            definition = connectorCavities(*record);
            source = catalogReference(*record);
        } else {
            for (const auto &entry : reviewed) {
                if (same(native.manufacturer, QString::fromLatin1(entry.manufacturer)) &&
                    same(native.partNumber, QString::fromLatin1(entry.part)) && count == entry.count) {
                    definition.logicalOnly = true;
                    for (int i = 1; i <= count; ++i) definition.labels << QString::number(i);
                    source = QString::fromLatin1(entry.source);
                    break;
                }
            }
        }
        if (!definition.valid() || definition.labels.size() != count) continue;
        native.extra[u"cavityCountMigration"] = QJsonObject{{QStringLiteral("version"), 1},
            {QStringLiteral("originalLabel"), native.cavityLabels.front()}, {QStringLiteral("source"), source}};
        native.cavityLabels = definition.labels;
        native.extra[u"fixedCavityCount"] = count;
        if (definition.logicalOnly) native.extra[u"cavityLabelsUnverified"] = true;
    }
}

bool fixedConnectorCavities(const Library &library, const Connector &connector)
{
    if (connector.deviceMember) return true;
    if (connector.extra.value(u"customConnector").toBool()) return false;
    if (connector.extra.value(u"fixedCavityCount").toInt() > 0) return true;
    if (const auto *record = catalogConnectorRecord(library, connector))
        return connectorCavities(*record).valid();
    const auto *native = library.connectorPart(connector.partNumber);
    return native && same(native->manufacturer, connector.manufacturer)
        && native->extra.value(u"fixedCavityCount").toInt() > 0;
}

bool linkedConnectorHousings(const QJsonObject &a, const QJsonObject &b)
{
    return a.value(u"manufacturer") == b.value(u"manufacturer")
        && a.value(u"type").toString() == u"connector" && b.value(u"type").toString() == u"connector"
        && (baseNumber(a) == b.value(u"partNumber").toString()
            || baseNumber(b) == a.value(u"partNumber").toString());
}

bool mappedConnectorHousings(const QJsonObject &a, const QJsonObject &b)
{
    if (!linkedConnectorHousings(a, b) || !hasWireEntry(a) || !hasWireEntry(b)
        || a.value(u"cavities") != b.value(u"cavities")
        || a.value(u"keyCode") != b.value(u"keyCode")
        || a.value(u"contacts") != b.value(u"contacts")
        || a.value(u"family") != b.value(u"family")) return false;
    const auto lock = a.value(u"details").toObject().value(u"secondaryLock").toString();
    if (lock.isEmpty() || lock != b.value(u"details").toObject().value(u"secondaryLock").toString())
        return false;
    for (const auto &left : a.value(u"compatibleMates").toArray()) {
        const auto mate = left.toObject();
        for (const auto &right : b.value(u"compatibleMates").toArray()) {
            const auto candidate = right.toObject();
            if (mate.value(u"manufacturer") == candidate.value(u"manufacturer")
                && mate.value(u"partNumber") == candidate.value(u"partNumber")
                && mate.value(u"kind") == candidate.value(u"kind")) return true;
        }
    }
    return false;
}

ConnectorBootIndex::ConnectorBootIndex(const Library &library)
{
    QHash<QString, int> identities;
    QHash<QString, const QJsonObject *> backshells;
    for (const auto &part : library.catalogParts) {
        const auto ref = catalogReference(part);
        ++identities[ref];
        if (part.value(u"category").toString() == u"boots-backshells"
            && part.value(u"type").toString() == u"backshell" && trusted(part))
            backshells.insert(ref, &part);
        if (part.value(u"category").toString() != u"connectors" || !trusted(part)) continue;
        const auto key = housingKey(part);
        if (m_housings.contains(key)) m_housings[key] = nullptr;
        else m_housings.insert(key, &part);
    }
    for (const auto &part : library.catalogParts) {
        const auto base = baseNumber(part);
        if (part.value(u"category").toString() == u"connectors" && !base.isEmpty()
            && m_housings.value(housingKey(part)) == &part) {
            const auto key = housingKey(part.value(u"manufacturer").toString(), base);
            if (const auto *other = m_housings.value(key); other && mappedConnectorHousings(part, *other)) {
                m_variants[key].push_back(&part);
                m_variants[housingKey(part)].push_back(other);
            }
        }
        if (part.value(u"category").toString() != u"boots-backshells"
            || part.value(u"type").toString() != u"connector-boot"
            || identities.value(catalogReference(part)) != 1)
            continue;
        m_candidates.push_back(&part);
        const auto kind = part.value(u"bootKind").toString();
        if (kind != u"straight" && kind != u"45-degree" && kind != u"70-degree" && kind != u"90-degree")
            continue;
        const auto details = part.value(u"details").toObject();
        const auto article = part.value(u"partNumber").toString();
        const bool held = !trusted(part) || !details.value(u"applicationHold").toString().isEmpty()
            || (same(part.value(u"manufacturer").toString(), QStringLiteral("TE Connectivity"))
                && (article == u"DTP2P-BT" || article == u"DTP4P-BT"));
        const auto sources = part.value(u"sources").toArray();
        for (const auto &entry : details.value(u"bootApplications").toArray()) {
            const auto application = entry.toObject();
            const auto connector = application.value(u"connector").toString();
            const auto key = housingKey(application.value(u"manufacturer").toString(), connector);
            const auto *housing = m_housings.value(key);
            if (!housing || housing->value(u"type").toString() != u"connector") continue;
            m_applications[key].push_back({&part, application});
            if (held || application.value(u"mount").toString() != u"direct"
                || application.value(u"basis").toString() != u"manufacturer"
                || !application.value(u"hardware").toString().isEmpty()
                || housing->value(u"details").toObject().value(u"integralContact").toBool()) continue;
            const auto sourceIndex = application.value(u"sourceIndex").toInt(-1);
            const auto source = sourceIndex >= 0 && sourceIndex < sources.size() ? sources.at(sourceIndex).toObject() : QJsonObject{};
            if (source.value(u"authority").toString() == u"manufacturer"
                && source.value(u"kind").toString() == u"application"
                && source.value(u"status").toString().isEmpty()
                && !source.value(u"url").toString().isEmpty()
                && source.value(u"applicableVariants").toArray().contains(connector)
                && source.value(u"applicableVariants").toArray().contains(article))
                m_boots[key].push_back(&part);
        }
        // The Rev A1 application notes disagree with the two article titles.
        // Older project snapshots can predate the hold, so apply it at selection time.
        if (held) continue;
        // Accessory supplier and housing maker can differ. In that case the
        // actual housing maker must be named explicitly, without alias guessing.
        const auto maker = accessoryHousingMaker(part);
        if (part.value(u"manufacturer").toString().trimmed().isEmpty() || maker.isEmpty()
            || part.value(u"partNumber").toString().trimmed().isEmpty())
            continue;
        const auto requiresBackshell = part.value(u"details").toObject().value(u"requiredBackshells");
        QSet<QString> processed;
        for (const auto &pn : part.value(u"compatibleConnectors").toArray()) {
            const auto number = pn.toString();
            const auto key = housingKey(maker, number);
            if (processed.contains(key)) continue;
            processed.insert(key);
            const auto *housing = m_housings.value(key);
            if (!housing || housing->value(u"type").toString() != u"connector"
                || !supportsAccessoryField(part, QStringLiteral("compatibleConnectors"), number, !requiresBackshell.isUndefined()))
                continue;
            if (requiresBackshell.isUndefined()) {
                auto &choices = m_boots[key];
                if (std::find(choices.begin(), choices.end(), &part) == choices.end()) choices.push_back(&part);
                continue;
            }
            QSet<QString> required;
            for (const auto &value : requiresBackshell.toArray()) {
                const auto ref = value.toString();
                const auto *backshell = backshells.value(ref);
                if (!backshell || identities.value(ref) != 1 || required.contains(ref)
                    || !same(accessoryHousingMaker(*backshell), maker)
                    || !backshell->value(u"compatibleConnectors").toArray().contains(number)
                    || !supportsAccessoryField(*backshell, QStringLiteral("compatibleConnectors"), number, true)
                    || !supportsAccessoryField(part, QStringLiteral("details.requiredBackshells"),
                                               backshell->value(u"partNumber").toString(), true))
                    continue;
                required.insert(ref);
                m_adapted[key].push_back({&part, backshell});
            }
        }
    }
}

std::vector<const QJsonObject *> ConnectorBootIndex::exact(const QJsonObject &housing) const
{
    const auto key = housingKey(housing);
    const auto *stock = m_housings.value(key);
    if (!stock || !trusted(housing) || housing.value(u"type").toString() != u"connector"
        || catalogReference(*stock) != catalogReference(housing)) return {};
    return m_boots.value(key);
}

std::vector<const QJsonObject *> ConnectorBootIndex::variants(const QJsonObject &housing) const
{
    const auto found = m_variants.value(housingKey(housing));
    std::vector<const QJsonObject *> compatible;
    for (const auto *other : found)
        if (mappedConnectorHousings(housing, *other)) compatible.push_back(other);
    return compatible;
}

std::vector<ConnectorBootRoute> ConnectorBootIndex::adapted(const QJsonObject &housing) const
{
    const auto key = housingKey(housing);
    const auto *stock = m_housings.value(key);
    if (!stock || !trusted(housing) || catalogReference(*stock) != catalogReference(housing)) return {};
    return m_adapted.value(key);
}

std::vector<ConnectorBootApplication> ConnectorBootIndex::applications(const QJsonObject &housing) const
{
    const auto key = housingKey(housing);
    const auto *stock = m_housings.value(key);
    if (!stock || !trusted(housing) || catalogReference(*stock) != catalogReference(housing))
        return {};
    return m_applications.value(key);
}

std::vector<const QJsonObject *> ConnectorBootIndex::assignable(const QJsonObject &housing, const Connector &connector) const
{
    auto choices = exact(housing);
    const auto ref = connector.extra.value(u"backshellCatalogRef").toString();
    if (ref.isEmpty()) return choices;
    for (const auto &route : adapted(housing)) {
        if (catalogReference(*route.backshell) == ref && route.backshell->value(u"partNumber").toString() == connector.backshellPartNumber)
            choices.push_back(route.boot);
    }
    return choices;
}

std::vector<const QJsonObject *> ConnectorBootIndex::candidates(const QJsonObject &housing) const
{
    if (housing.value(u"type").toString() != u"connector"
        || housing.value(u"details").toObject().value(u"integralContact").toBool()) return {};
    return m_candidates;
}

ConnectorBootStatus ConnectorBootIndex::status(const QJsonObject &housing) const
{
    using Status = ConnectorBootStatus;
    if (housing.value(u"category").toString() != u"connectors") return Status::Inapplicable;
    if (!exact(housing).empty()) return Status::Exact;
    if (!adapted(housing).empty()) return Status::ViaAdapter;
    for (const auto *variant : variants(housing))
        if (!exact(*variant).empty()) return Status::ViaAdapter;
    const auto details = housing.value(u"details").toObject();
    if (trusted(housing) && details.value(u"bootFitExcluded").toBool()) {
        for (const auto &value : housing.value(u"sources").toArray()) {
            const auto source = value.toObject();
            const auto sourceStatus = source.value(u"status").toString();
            if (source.value(u"authority").toString() == u"manufacturer"
                && source.value(u"fields").toArray().contains(QStringLiteral("details.bootFitExcluded"))
                && source.value(u"applicableVariants").toArray().contains(housing.value(u"partNumber"))
                && sourceStatus != u"blocked" && sourceStatus != u"broken" && sourceStatus != u"conflict"
                && sourceStatus != u"superseded" && (!source.value(u"currentUrl").toString().isEmpty()
                    || !source.value(u"url").toString().isEmpty()))
                return Status::Excluded;
        }
    }
    return housing.value(u"type").toString() == u"connector" ? Status::Unverified : Status::Inapplicable;
}

std::vector<const QJsonObject *> assignableConnectorBoots(const Library &library,
                                                        const QJsonObject &housing)
{
    return ConnectorBootIndex(library).exact(housing);
}

std::vector<const QJsonObject *> compatibleConnectorAccessories(const Library &library,
                                                                const QJsonObject &connector,
                                                                QStringView type)
{
    if (type == u"connector-boot")
        return assignableConnectorBoots(library, connector);
    std::vector<const QJsonObject *> found;
    for (const auto &part : library.catalogParts) {
        if (part.value(u"type").toString() != type || !trusted(part))
            continue;
        const auto maker = connector.value(u"manufacturer").toString();
        const auto explicitMaker = part.value(u"details").toObject().value(u"compatibleConnectorManufacturer");
        if (explicitMaker.isUndefined() ? !manufacturerMatches(part, maker)
            : !same(explicitMaker.toString(), maker))
            continue;
        const auto numbers = part.value(u"compatibleConnectors").toArray();
        if (std::any_of(numbers.begin(), numbers.end(), [&](const auto &number) {
                return same(number.toString(), connector.value(u"partNumber").toString());
            }))
            found.push_back(&part);
    }
    return found;
}

QString connectorCatalogError(const QJsonObject &record)
{
    const auto sources = record.value(u"sources").toArray();
    const auto validSource = [&](const QJsonValue &index, bool drawing) {
        const double n = index.toDouble(-1);
        if (!index.isDouble() || n < 0 || n >= sources.size() || std::floor(n) != n)
            return false;
        const auto source = sources[int(n)].toObject();
        const QString status = source.value(u"status").toString();
        return (!drawing || (source.value(u"kind").toString() == u"drawing"
                && status != u"blocked" && status != u"broken" && status != u"conflict"
                && !source.value(u"documentNumber").toString().isEmpty()
                && !source.value(u"revision").toString().isEmpty()))
            && (!source.value(u"url").toString().isEmpty() || !source.value(u"currentUrl").toString().isEmpty());
    };
    for (const auto key : {QStringView(u"manufacturerAliases"), QStringView(u"applicationAliases")}) {
        for (const auto &alias : record.value(key).toArray()) {
            if (!alias.isString() || alias.toString().trimmed().isEmpty())
                return Tr::tr("Aliases must be nonempty strings.");
        }
    }
    for (const auto &value : record.value(u"compatibleMates").toArray()) {
        const auto mate = value.toObject();
        const QString kind = mate.value(u"kind").toString();
        if (mate.value(u"manufacturer").toString().trimmed().isEmpty() || mate.value(u"partNumber").toString().trimmed().isEmpty()
            || (kind != u"connector" && kind != u"header") || !validSource(mate.value(u"sourceIndex"), false))
            return Tr::tr("A mating option needs an exact manufacturer, part number, kind and source reference.");
    }
    QSet<QString> views;
    for (const auto &value : record.value(u"physicalFaces").toArray()) {
        const auto face = value.toObject();
        const QString view = face.value(u"view").toString();
        if ((view != u"mating" && view != u"wire-entry") || views.contains(view)
            || !validSource(face.value(u"sourceIndex"), true)
            || !outline(face.value(u"outline")) || !outline(face.value(u"insertOutline"))
            || !outline(face.value(u"keyOutline")) || face.value(u"keying").toString().trimmed().isEmpty())
            return Tr::tr("A physical face needs a unique viewing direction, documented keying, normalized geometry and a drawing revision.");
        views.insert(view);
        QSet<QString> labels;
        for (const auto &c : face.value(u"cavities").toArray()) {
            const auto cavity = c.toObject();
            const QString label = cavity.value(u"label").toString();
            if (label.isEmpty() || labels.contains(label) || !point(cavity))
                return Tr::tr("Face cavity labels must be exact, unique and have normalized coordinates.");
            labels.insert(label);
        }
        QSet<QString> expected;
        for (const auto &c : record.value(u"cavities").toArray())
            expected.insert(c.toString());
        if (labels.isEmpty() || labels != expected || expected.size() != record.value(u"cavities").toArray().size())
            return Tr::tr("Physical face cavity labels must match the catalog cavity list.");
    }
    return {};
}
} // namespace tbh
