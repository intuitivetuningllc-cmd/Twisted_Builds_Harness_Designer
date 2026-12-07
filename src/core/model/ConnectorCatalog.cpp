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

std::vector<const QJsonObject *> compatibleConnectorAccessories(const Library &library,
                                                                const QJsonObject &connector,
                                                                QStringView type)
{
    std::vector<const QJsonObject *> found;
    for (const auto &part : library.catalogParts) {
        if (part.value(u"type").toString() != type || !trusted(part)
            || !manufacturerMatches(part, connector.value(u"manufacturer").toString()))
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
