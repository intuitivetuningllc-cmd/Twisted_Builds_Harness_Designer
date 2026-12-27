// SPDX-License-Identifier: GPL-3.0-or-later
#include "io/Review151.h"
#include "io/PrivateResources.h"
#include "model/Library.h"

#include <algorithm>
#include <QCoreApplication>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>

namespace tbh::io::review {
namespace {
using namespace Qt::StringLiterals;
class Tr { Q_DECLARE_TR_FUNCTIONS(tbh::io::review) };

// Migration keys only. These entries never enter search, the factory index or
// the calculator. Retain the snapshot if its manufacturer or order differs.
struct Retirement { QStringView id, order; };
constexpr Retirement retiredVdo[] = {
    {u"S0222", u"323-801-012-013 N"},

    {u"S0229", u"323-804-004-009 N"},

    {u"S0246", u"323-808-002-003 D"},

    {u"S0248", u"320.003"},

    {u"S0253", u"320.011"},

    {u"S0257", u"320.024"},

    {u"S0260", u"320.032"},

    {u"S0261", u"320.033"},

    {u"S0271", u"320.060"},

    {u"S0273", u"320.065"},

    {u"S0277", u"320.082"},

    {u"S0278", u"320.083"},

    {u"S0279", u"320.084"},

    {u"S0281", u"320.086"},

    {u"S0282", u"320.087"},

    {u"S0283", u"320.088"},

    {u"S0284", u"320.089"},

    {u"S0285", u"320.090"},

    {u"S0288", u"323804015001D"},
};

bool pectel(QStringView id)
{
    return id == u"S0026" || id == u"S0027" || id == u"S0028" || id == u"S0029";
}

QString normalized(QString text)
{
    text.remove(QRegularExpression(u"[\\s,]+"_s));
    return text.toCaseFolded();
}
}

const QJsonObject &index()
{
    static const QJsonObject data = [] {
        const auto content = readResource(u":/catalog/review-1-51-private.json"_s);
        if (!content) return QJsonObject{};
        const auto json = QJsonDocument::fromJson(*content).object();
        if (json.value(u"schema").toInt() != 1 || json.value(u"revision").toString() != u"1.51")
            return QJsonObject{};
        return json;
    }();
    return data;
}

QJsonObject mechanical(const QJsonObject &part)
{
    const auto entry = index().value(u"connectors").toObject().value(catalogReference(part)).toObject();
    const auto identity = entry.value(u"index").toObject();
    if (part.value(u"partNumber") != identity.value(u"part") || part.value(u"manufacturer") != identity.value(u"maker")
        || part.value(u"family").toString() != identity.value(u"family").toString()
        || part.value(u"keyCode").toString() != identity.value(u"key").toString()) return {};
    return entry;
}

QJsonArray bootEvidence(const QJsonObject &boot)
{
    return index().value(u"boots").toObject().value(catalogReference(boot)).toArray();
}

std::vector<QStringList> componentPairs(const QJsonObject &housing)
{
    const auto review=mechanical(housing);
    QSet<QString> components;
    for (const auto &value : review.value(u"Accessories").toArray()) {
        const auto entry=value.toObject();
        if (entry.value(u"kind").toString()==u"DTP backshell component"
            && entry.value(u"evidence").toString()==u"table application"
            && entry.value(u"hold").toString().isEmpty())
            components.insert(entry.value(u"accessory").toString());
    }
    auto names=components.values();
    names.sort();
    std::vector<QStringList> result;
    for (const auto &name : names) {
        if (name.startsWith(u"180-DTP")) result.push_back({name,name});
        if (name.startsWith(u"A90-DTP")) {
            const auto other=u"B"_s+name.sliced(1);
            if (components.contains(other)) result.push_back({name,other});
        }
    }
    return result;
}

QJsonObject sensor(QStringView id)
{
    return index().value(u"sensors").toObject().value(id).toObject();
}

QJsonObject rating(const DeviceMembership &device, QStringView label, QStringView function)
{
    if (device.extra.value(u"side").toString() == u"mate") return {};
    const auto key = device.definitionId + u'|' + QString::number(device.definitionVersion) + u'|' + device.role + u'|' + label.toString();
    auto result = index().value(u"ratings").toObject().value(key).toObject();
    if (result.isEmpty()) return {};
    if (result.value(u"revision").toString() != device.sourceRevision || result.value(u"localSource").toString() != device.sourceUrl
        || result.value(u"function").toString() != function || result.value(u"match").toString() != u"Matched") {
        result.remove(u"limit_A");
        result.remove(u"peak_A");
        result.remove(u"peak_seconds");
        result[u"match"] = u"Verify exact revision, port and function"_s;
    }
    return result;
}

QString ratingText(const QJsonObject &entry)
{
    if (entry.isEmpty()) return {};
    QStringList details;
    const auto scope = entry.value(u"scope").toString();
    const auto limit = entry.value(u"limit_A").toString();
    const auto peak = entry.value(u"peak_A").toString();
    const auto group = entry.value(u"group_key").toString();
    if (entry.value(u"match").toString() != u"Matched")
        details << Tr::tr("Unresolved pin rating. Check the exact revision, port and function.");
    else if (scope == u"conflict")
        details << Tr::tr("Conflicting current references. Confirm the hardware revision.");
    else if (limit.isEmpty())
        details << (scope == u"signal or unused" ? Tr::tr("Signal or unused position") : Tr::tr("Current limit unknown"));
    else
        details << Tr::tr("%1 A · %2").arg(limit, scope);
    if (!group.isEmpty()) details << group;
    if (!peak.isEmpty()) {
        const auto duration = entry.value(u"peak_seconds").toString();
        details << (duration.isEmpty() ? Tr::tr("Peak %1 A, duration unknown").arg(peak)
                                      : Tr::tr("Peak %1 A for %2 s").arg(peak, duration));
    }
    const auto condition = entry.value(u"condition").toString();
    if (!condition.isEmpty()) details << condition;
    details << entry.value(u"source").toString(entry.value(u"localSource").toString());
    return details.join(u" · "_s);
}

QStringList sensorSearch(QStringView input)
{
    const QString search = normalized(input.toString());
    const auto terms = input.toString().split(QRegularExpression(u"[\\s,]+"_s), Qt::SkipEmptyParts);
    QStringList matches;
    const auto sensors = index().value(u"sensors").toObject();
    for (auto it = sensors.begin(); it != sensors.end(); ++it) {
        const auto record = it.value().toObject();
        const auto order = record.value(u"part").toString();
        QString text = order + u' ' + record.value(u"brand").toString() + u' ' + record.value(u"kind").toString()
            + u' ' + it.key();
        for (const auto &alias : record.value(u"aliases").toArray()) text += u' ' + alias.toString();
        for (const auto &alias : record.value(u"SensorCrosswalk").toArray())
            text += u' ' + alias.toObject().value(u"reference").toString();
        if (!search.isEmpty() && normalized(order) == search) matches.prepend(it.key());
        else if (normalized(text).contains(search) || std::all_of(terms.begin(), terms.end(), [&](const QString &term) {
            return text.contains(term, Qt::CaseInsensitive);
        })) matches.append(it.key());
    }
    return matches;
}

bool retired(QStringView id, QStringView maker, QStringView order)
{
    if (maker == u"Pectel") return pectel(id) && !order.isEmpty();
    if (maker != u"VDO") return false;
    return std::any_of(std::begin(retiredVdo), std::end(retiredVdo), [&](const Retirement &entry) {
        return entry.id == id && entry.order == order;
    });
}

bool retiredOrder(QStringView maker,QStringView order)
{
    return maker==u"VDO" && std::any_of(std::begin(retiredVdo),std::end(retiredVdo),
        [&](const Retirement &entry) { return entry.order==order; });
}

void migrateSensorRecords(Library &library)
{
    const auto records = library.libraryExtra.value(u"sensorRecords").toArray();
    if (records.isEmpty()) return;
    QJsonArray active, legacy = library.libraryExtra.value(u"legacySensorSnapshots").toArray();
    for (const auto &value : records) {
        const auto record = value.toObject();
        if (record.value(u"origin").toString() == u"bundled" && retired(record.value(u"id").toString(),
            record.value(u"brand").toString(), record.value(u"part").toString())) {
            if (!legacy.contains(value)) legacy.append(value);
        } else active.append(value);
    }
    if (active != records) {
        library.libraryExtra[u"sensorRecords"] = active;
        library.libraryExtra[u"legacySensorSnapshots"] = legacy;
    }
}

QStringList sensorConflicts(const Library &library)
{
    QStringList messages;
    for (const auto &conflict : conflicts(library))
        messages << Tr::tr("%1 ? %2 %3 ? %4").arg(conflict.saved.value(u"id").toString(),
            conflict.saved.value(u"brand").toString(),conflict.saved.value(u"part").toString(),conflict.reason);
    return messages;
}

} // namespace tbh::io::review
