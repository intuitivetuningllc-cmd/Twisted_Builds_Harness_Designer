// SPDX-License-Identifier: GPL-3.0-or-later
#include "model/ConnectorCatalog.h"
#include "model/Library.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace tbh {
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
    const QString status = part.value(u"verification").toString();
    return status == u"reviewed" || status == u"source-backed";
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

const QJsonObject *documentedConnector(const Library &library, const QString &manufacturer,
                                       const QString &partNumber)
{
    if (partNumber.trimmed().isEmpty())
        return nullptr;
    const QJsonObject *result = nullptr;
    for (const auto &record : library.catalogParts) {
        if (record.value(u"category").toString() != u"connectors" || !trusted(record)
            || !same(partNumber, record.value(u"partNumber").toString())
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
    const auto ref = connector.extra.value(u"catalogRef").toString();
    if (ref.isEmpty())
        return documentedConnector(library, connector.manufacturer, connector.partNumber);
    const auto *record = catalogPartByReference(library, ref);
    if (!record || record->value(u"category").toString() != u"connectors"
        || !same(record->value(u"partNumber").toString(), connector.partNumber)
        || !manufacturerMatches(*record, connector.manufacturer)) return nullptr;
    return record; // explicit identity, even if its evidence is not yet trusted
}

const QJsonObject *documentedConnector(const Library &library, const Connector &connector)
{
    const auto *record = catalogConnectorRecord(library, connector);
    return record && trusted(*record) ? record : nullptr;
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
