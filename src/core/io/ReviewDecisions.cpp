// SPDX-License-Identifier: GPL-3.0-or-later
#include "io/Review151.h"
#include "model/Library.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QUuid>
#include <algorithm>

namespace tbh::io::review {
namespace {
using namespace Qt::StringLiterals;
class Tr { Q_DECLARE_TR_FUNCTIONS(tbh::io::review::Decisions) };

QString digest(const QJsonObject &object)
{
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(object).toJson(QJsonDocument::Compact),
                                                        QCryptographicHash::Sha256).toHex());
}

QString userId()
{
    return u"user-"_s+QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QString orderKey(const QJsonObject &record)
{
    return record.value(u"brand").toString().trimmed().toCaseFolded()+u'\n'+record.value(u"part").toString().trimmed();
}

bool permanentHold(const QJsonObject &record)
{
    const auto id = record.value(u"id").toString();
    const auto maker = record.value(u"brand").toString();
    const auto order = record.value(u"part").toString();
    if (retired(id,maker,order) || retiredOrder(maker,order)) return true;
    return maker==u"Pectel" && (id==u"S0026" || id==u"S0027" || id==u"S0028" || id==u"S0029");
}

QJsonObject byOrder(const QJsonObject &record)
{
    const auto all = index().value(u"sensors").toObject();
    const auto key = orderKey(record);
    for (const auto &value : all)
        if (orderKey(value.toObject())==key) return value.toObject();
    return {};
}

QJsonObject customView(const QJsonObject &record)
{
    auto data = record;
    data[u"origin"] = u"user"_s;
    data[u"status"] = u"hold"_s;
    data[u"auto_select"] = u"No"_s;
    data[u"installed_approved"] = u"No"_s;
    data.remove(u"points");
    data.remove(u"budget_upper_mA");
    data.remove(u"SensorPressure");
    data.remove(u"SensorEstimates");
    data[u"budgetMode"] = u"blocked"_s;
    data[u"current_basis"] = Tr::tr("Owner record. Confirm exact operating evidence before using a current allowance.");
    const auto maximum = record.value(u"ownerMaximumMa").toDouble();
    const auto low = record.value(u"ownerMinV").toDouble(), high = record.value(u"ownerMaxV").toDouble();
    if (maximum>0 && low>0 && high>=low && !record.value(u"source").toString().trimmed().isEmpty()) {
        data[u"budgetMode"] = u"owner"_s;
        data[u"budget_upper_mA"]=QString::number(maximum,'g',12);
        data[u"supplyMin"]=low;
        data[u"supplyMax"]=high;
    }
    return data;
}

QString scopeKey(QStringView section,QStringView identity)
{
    return section.toString()+u'/' +identity.toString();
}

QJsonObject inputFields(const Library &library,QStringView section,QStringView identity,QString &part,QString &source,bool &locked)
{
    const auto bundle = index().value(section).toObject();
    auto record = bundle.value(identity).toObject();
    if (section==u"connectors" || section==u"boots") {
        const auto *stock = catalogPartByReference(library,identity.toString());
        if (!stock) return {};
        part = stock->value(u"partNumber").toString();
        locked = stock->value(u"locked").toBool();
        if (section==u"connectors") {
            record=mechanical(*stock);
            source=record.value(u"index").toObject().value(u"prior_url").toString();
        } else {
            const auto limits=bootEvidence(*stock);
            if (limits.isEmpty()) return {};
            record={{u"openings"_s,limits}};
        }
    } else if (section==u"carryover") {
        const auto ref=record.value(u"articleRef").toString();
        if (ref.isEmpty()) return {};
        const auto *stock=catalogPartByReference(library,ref);
        if (!stock || stock->value(u"manufacturer")!=record.value(u"maker")
            || stock->value(u"partNumber")!=record.value(u"article")) return {};
        part=stock->value(u"partNumber").toString();
        source=record.value(u"source").toString();
        locked=stock->value(u"locked").toBool();
        for (const auto key : {u"record_id"_s,u"articleRef"_s,u"maker"_s,u"article"_s,u"auto_select"_s,u"installed_approved"_s})
            record.remove(key);
    } else if (section==u"sensors") {
        // Never stage evidence for a displaced or unresolved reference identity.
        if (record.isEmpty() || sensor(library,identity)!=record) return {};
        part=record.value(u"part").toString();
        source=record.value(u"source").toString();
        const auto records = library.libraryExtra.value(u"sensorRecords").toArray();
        locked=std::any_of(records.begin(),records.end(),[&](const auto &v) {
                return v.toObject().value(u"id").toString()==identity && v.toObject().value(u"locked").toBool();
            });
    } else if (section==u"ratings") {
        part=record.value(u"device").toString()+u' '+record.value(u"label").toString();
        source=record.value(u"source").toString();
        if (record.value(u"match").toString()!=u"Matched") {
            record.remove(u"limit_A");
            record.remove(u"peak_A");
            record.remove(u"peak_seconds");
        }
    } else return {};
    return record;
}
}

std::vector<SensorConflict> conflicts(const Library &library)
{
    const auto records=library.libraryExtra.value(u"sensorRecords").toArray();
    const auto choices=library.libraryExtra.value(u"sensorDecisions151").toObject();
    std::vector<SensorConflict> output;
    QSet<QString> ids, orders;
    for (int i=0;i<records.size();++i) {
        const auto record=records[i].toObject();
        const auto id=record.value(u"id").toString();
        const auto key=orderKey(record);
        const auto exact=sensor(id);
        const auto reference=exact.isEmpty() ? byOrder(record) : exact;
        QString reason;
        if (id.isEmpty() || record.value(u"brand").toString().trimmed().isEmpty() || record.value(u"part").toString().trimmed().isEmpty())
            reason=Tr::tr("Incomplete identity");
        else if (ids.contains(id) || (orders.contains(key) && choices.value(id).toString()!=digest(record)))
            reason=Tr::tr("Duplicate local identity");
        else if (permanentHold(record)) reason=Tr::tr("Retired reference");
        else if (!exact.isEmpty() && orderKey(exact)!=key) reason=Tr::tr("ID belongs to a different order");
        else if (!reference.isEmpty() && record!=reference && choices.value(id).toString()!=digest(record))
            reason=Tr::tr("Local and reference fields differ");
        else if (reference.isEmpty() && record.value(u"origin").toString()==u"bundled") reason=Tr::tr("No exact bundled match");
        if (!reason.isEmpty()) output.push_back({i,record,reference,reason});
        ids.insert(id);
        orders.insert(key);
    }
    return output;
}

bool saveCustomSensor(Library &library,const QJsonObject &record,const QJsonObject &expected)
{
    auto records=library.libraryExtra.value(u"sensorRecords").toArray();
    auto next=record;
    const auto id=next.value(u"id").toString();
    const auto maker=next.value(u"brand").toString().trimmed(), order=next.value(u"part").toString().trimmed();
    if (maker.isEmpty() || order.isEmpty() || order.contains(u'|') || id.isEmpty()
        || !id.startsWith(u"user-") || permanentHold(next) || (!expected.isEmpty() && expected.value(u"id")!=id)) return false;
    if (retiredOrder(maker,order)) return false;
    next[u"brand"]=maker;
    next[u"part"]=order;
    next[u"origin"]=u"user"_s;
    next[u"status"]=u"hold"_s;
    next[u"auto_select"]=u"No"_s;
    next[u"installed_approved"]=u"No"_s;
    int row=-1;
    for (int i=0;i<records.size();++i)
        if (records[i].toObject().value(u"id").toString()==id) {
            if (row!=-1 || records[i].toObject()!=expected || expected.value(u"locked").toBool()) return false;
            row=i;
        }
    if ((row<0)!=expected.isEmpty()) return false;
    if (row<0) records.append(next);
    else records[row]=next;
    library.libraryExtra[u"sensorRecords"]=records;
    return true;
}

bool resolveSensor(Library &library,const SensorConflict &conflict,SensorDecision decision)
{
    auto records=library.libraryExtra.value(u"sensorRecords").toArray();
    if (conflict.row<0 || conflict.row>=records.size() || records[conflict.row].toObject()!=conflict.saved
        || conflict.saved.value(u"locked").toBool()) return false;
    auto saved=conflict.saved;
    if (decision!=SensorDecision::KeepReference && (permanentHold(saved)
        || saved.value(u"brand").toString().trimmed().isEmpty() || saved.value(u"part").toString().trimmed().isEmpty())) return false;
    auto history=library.libraryExtra.value(u"legacySensorSnapshots").toArray();
    if (!history.contains(saved)) history.append(saved);
    if (decision==SensorDecision::KeepReference) records.removeAt(conflict.row);
    else {
        saved[u"origin"]=u"user"_s;
        const auto originalId=saved.value(u"id").toString();
        if (!originalId.startsWith(u"user-") || std::count_if(records.begin(),records.end(),[&](const auto &v) {
                return v.toObject().value(u"id").toString()==originalId;
            })>1) {
            saved[u"previousId"]=originalId;
            saved[u"id"]=userId();
        }
        const auto id=saved.value(u"id").toString();
        records[conflict.row]=saved;
        auto choices=library.libraryExtra.value(u"sensorDecisions151").toObject();
        choices[id]=digest(saved);
        library.libraryExtra[u"sensorDecisions151"]=choices;
        if (decision==SensorDecision::KeepLocal && !conflict.reference.isEmpty() && orderKey(saved)==orderKey(conflict.reference)) {
            auto preferred=library.libraryExtra.value(u"sensorPreferred151").toObject();
            preferred[conflict.reference.value(u"id").toString()]=id;
            library.libraryExtra[u"sensorPreferred151"]=preferred;
        }
    }
    library.libraryExtra[u"sensorRecords"]=records;
    library.libraryExtra[u"legacySensorSnapshots"]=history;
    return true;
}

QJsonObject sensor(const Library &library,QStringView id)
{
    const auto records=library.libraryExtra.value(u"sensorRecords").toArray();
    const auto reference=sensor(id);
    if (records.isEmpty()) return reference;
    for (const auto &conflict : conflicts(library)) {
        if (conflict.saved.value(u"id").toString()==id || conflict.reference.value(u"id").toString()==id) return {};
    }
    const auto preferred=library.libraryExtra.value(u"sensorPreferred151").toObject().value(id).toString();
    for (const auto &v : records) {
        const auto record=v.toObject();
        if (record.value(u"id").toString()==id) return record==reference ? reference : customView(record);
        if (!preferred.isEmpty() && preferred==record.value(u"id").toString() && orderKey(record)==orderKey(reference))
            return {};
    }
    return reference;
}

QStringList sensorSearch(const Library &library,QStringView input)
{
    auto matches=sensorSearch(input);
    const auto records=library.libraryExtra.value(u"sensorRecords").toArray();
    if (records.isEmpty()) return matches;
    for (const auto &conflict : conflicts(library)) {
        matches.removeAll(conflict.saved.value(u"id").toString());
        matches.removeAll(conflict.reference.value(u"id").toString());
    }
    const auto preferences = library.libraryExtra.value(u"sensorPreferred151").toObject();
    const auto terms = input.toString().replace(u',',u' ').simplified().split(u' ',Qt::SkipEmptyParts);
    for (const auto &value : records) {
        const auto record=value.toObject();
        const auto id=record.value(u"id").toString();
        if (id.isEmpty() || sensor(library,id).isEmpty()) continue;
        for (auto it=preferences.begin();it!=preferences.end();++it)
            if (it.value().toString()==id && orderKey(record)==orderKey(sensor(it.key()))) matches.removeAll(it.key());
        const auto order=record.value(u"part").toString();
        QString text=order+u' '+record.value(u"brand").toString()+u' '+record.value(u"kind").toString()+u' '+id;
        for (const auto &alias : record.value(u"aliases").toArray()) text+=u' '+alias.toString();
        if (!matches.contains(id) && std::all_of(terms.cbegin(),terms.cend(),[&](const QString &term) {
                return text.contains(term,Qt::CaseInsensitive);
            })) matches.prepend(id);
    }
    return matches;
}

std::vector<EvidenceField> evidenceFields(const Library &library,QStringView section,QStringView identity)
{
    QString part,source;
    bool locked=false;
    const auto incoming=inputFields(library,section,identity,part,source,locked);
    const auto history=library.libraryExtra.value(u"supplement151").toObject().value(scopeKey(section,identity)).toObject();
    std::vector<EvidenceField> result;
    for (auto it=incoming.begin();it!=incoming.end();++it) {
        const auto prior=history.value(it.key()).toObject();
        const auto signature=digest(QJsonObject{{u"section"_s,section.toString()},{u"identity"_s,identity.toString()},
            {u"revision"_s,index().value(u"revision")},{u"field"_s,it.key()},{u"source"_s,source},{u"value"_s,it.value()}});
        if (prior.value(u"signature").toString()==signature && prior.value(u"value")==it.value()) continue;
        result.push_back({section.toString(),identity.toString(),it.key(),part,source,it.value(),prior.value(u"value"),signature,locked});
    }
    return result;
}

bool acceptEvidence(Library &library,const std::vector<EvidenceField> &fields)
{
    auto staged=library.libraryExtra.value(u"supplement151").toObject();
    QHash<QString,std::vector<EvidenceField>> expected;
    for (const auto &field : fields) {
        const auto key=scopeKey(field.section,field.identity);
        if (!expected.contains(key)) expected[key]=evidenceFields(library,field.section,field.identity);
        const auto &rows=expected[key];
        const auto found=std::find_if(rows.begin(),rows.end(),[&](const auto &current) {
            return current.field==field.field && current.fingerprint==field.fingerprint && !current.locked
                && current.incoming==field.incoming && current.existing==field.existing;
        });
        if (found==rows.end()) return false;
        auto entry=staged.value(key).toObject();
        entry[field.field]=QJsonObject{{u"value"_s,found->incoming},{u"signature"_s,found->fingerprint},
            {u"source"_s,found->source},{u"revision"_s,index().value(u"revision")}};
        staged[key]=entry;
    }
    if (!fields.empty()) library.libraryExtra[u"supplement151"]=staged;
    return true;
}

QJsonObject acceptedEvidence(const Library &library,QStringView section,QStringView identity)
{
    auto approved = library.libraryExtra.value(u"supplement151").toObject().value(scopeKey(section,identity)).toObject();
    if (approved.isEmpty()) return {};
    for (const auto &row : evidenceFields(library,section,identity)) approved.remove(row.field);
    QString part, source;
    bool locked=false;
    const auto available=inputFields(library,section,identity,part,source,locked);
    QJsonObject result;
    for (auto it=approved.begin();it!=approved.end();++it)
        if (available.contains(it.key())) result[it.key()]=it.value().toObject().value(u"value");
    return result;
}

} // namespace tbh::io::review
