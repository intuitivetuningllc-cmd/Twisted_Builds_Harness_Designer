// SPDX-License-Identifier: GPL-3.0-or-later
#include "calc/PartFit.h"
#include "calc/Bundle.h"
#include "model/Queries.h"
#include "model/ConnectorCatalog.h"
#include "model/Library.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QCryptographicHash>
#include <algorithm>
#include <cmath>

namespace tbh::calc {
namespace {
using namespace Qt::StringLiterals;
class Tr { Q_DECLARE_TR_FUNCTIONS(tbh::calc::CavityQualification) };

std::optional<bool> checkInterval(double measured, const QJsonValue &low, const QJsonValue &high)
{
    if (!std::isfinite(measured) || measured<=0) return {};
    if ((low.isDouble() && measured<low.toDouble()) || (high.isDouble() && measured>high.toDouble())) return false;
    if (!low.isDouble() || !high.isDouble()) return {};
    return true;
}

bool matchesTool(const QJsonValue &entry, const QJsonObject &actual, const Wire &wire)
{
    const auto row = entry.toObject();
    const auto tool = entry.isString() ? entry.toString() : row.value(u"tool").toString();
    if (tool.isEmpty() || tool!=actual.value(u"tool").toString()) return false;
    for (const auto key : {QStringView(u"die"),QStringView(u"positioner"),QStringView(u"setting")})
        if (row.contains(key) && row.value(key)!=actual.value(key)) return false;
    if (row.contains(u"awg") && (wire.gauge.system!=GaugeSystem::Awg
        || !row.value(u"awg").toArray().contains(wire.gauge.value))) return false;
    return true;
}

void checkInterface(Qualification &result, const QString &prefix, const QJsonObject &housing,
                    const QJsonObject &contact)
{
    const auto required = housing.value(u"details").toObject();
    const auto supplied = contact.value(u"details").toObject();
    const auto compare = [&](const QString &label, const QJsonValue &expected, const QJsonValue &actual) {
        const auto left = expected.toString().trimmed();
        const auto right = actual.toString().trimmed();
        if (left.isEmpty() && right.isEmpty()) return;
        if (left.isEmpty() || right.isEmpty()) {
            result.check(prefix + label,{});
            return;
        }
        result.check(prefix + label,left.compare(right,Qt::CaseInsensitive)==0);
    };
    // Schema 1 reserves the top-level contacts and keyCode fields for housings.
    // Contact-specific restrictions belong in details. Keep older in-memory
    // records with the same attributes at the top level readable.
    const auto attribute = [&](QStringView name) {
        return supplied.contains(name) ? supplied.value(name) : contact.value(name);
    };
    compare(Tr::tr("pin or socket type"),housing.value(u"contacts"),attribute(u"contacts"));
    // A contact may be shared by multiple keyed variants.
    const auto key = attribute(u"keyCode");
    if (!key.toString().trimmed().isEmpty())
        compare(Tr::tr("variant key"),housing.value(u"keyCode"),key);
    compare(Tr::tr("contact geometry"),required.value(u"contactGeometry"),supplied.value(u"contactGeometry"));
    compare(Tr::tr("insertion side"),required.value(u"insertionSide"),supplied.value(u"insertionSide"));
}
}

QString terminationFingerprint(const Connector &connector,const Pin &pin,const std::vector<const Wire *> &wires)
{
    QJsonArray data{connector.id,connector.manufacturer,connector.partNumber,connector.extra.value(u"catalogRef"),
                    pin.id,pin.label,pin.terminalPartNumber,pin.sealPartNumber,pin.isCavityPlug,pin.plugPartNumber};
    if (connector.extra.contains(u"variantKey"))
        data.append(connector.extra.value(u"variantKey"));
    for (const auto *wire : wires) {
        data.append(QJsonObject{{u"id"_s,wire->id},{u"wireType"_s,wire->wireTypeId},{u"size"_s,wire->gauge.value},
            {u"unit"_s,int(wire->gauge.system)},{u"od"_s,wire->extra.value(u"measuredOdMm")},
            {u"area"_s,wire->extra.value(u"measuredConductorAreaMm2")},{u"source"_s,wire->extra.value(u"odMeasurementSource")}});
    }
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(data).toJson(QJsonDocument::Compact),
                                                         QCryptographicHash::Sha256).toHex());
}

Qualification qualifyCavity(const Library &library, const Connector &connector, const Pin &pin,
                            const std::vector<const Wire *> &wires)
{
    Qualification result;
    const auto *housing = documentedConnector(library,connector);
    const auto *legacy = library.connectorPart(connector.partNumber);
    const auto housingDetails = housing ? housing->value(u"details").toObject() : QJsonObject{};
    const auto labels = housing ? connectorCavities(*housing).labels : legacy ? legacy->cavityLabels : QStringList{};
    result.check(Tr::tr("exact housing and key"),housing ? std::optional(true) : std::nullopt);
    result.check(Tr::tr("cavity %1").arg(pin.label),labels.isEmpty() ? std::nullopt : std::optional(labels.contains(pin.label)));
    const auto &pins = connector.pins;
    if (std::count_if(pins.begin(),pins.end(),[&](const auto &p) {return p.label==pin.label;})>1)
        result.check(Tr::tr("duplicate cavity label"),false);
    if (pin.isCavityPlug && !wires.empty()) result.check(Tr::tr("plugged cavity has a wire"),false);
    if (pin.isCavityPlug && (!pin.terminalPartNumber.isEmpty() || !pin.sealPartNumber.isEmpty()))
        result.check(Tr::tr("plug and termination share a cavity"),false);
    if (pin.isCavityPlug && pin.plugPartNumber.isEmpty()) result.check(Tr::tr("plug order"),{});
    if (!pin.isCavityPlug && !wires.empty() && pin.terminalPartNumber.isEmpty()
        && !housingDetails.value(u"integralContact").toBool())
        result.check(Tr::tr("terminal order"),{});
    const auto sealRange = housingDetails.value(u"housingInsulationRangeMm").toArray();
    const auto housingMin = sealRange.size()==2 ? sealRange[0] : housing ? housing->value(u"insulationMinMm") : QJsonValue{};
    const auto housingMax = sealRange.size()==2 ? sealRange[1] : housing ? housing->value(u"insulationMaxMm") : QJsonValue{};
    for (const auto *wire : wires) {
        const auto od = wireOuterDiameter(library,*wire);
        if (housingMin.isDouble() || housingMax.isDouble())
            result.check(Tr::tr("housing seal OD"),od.estimated ? std::nullopt : checkInterval(od.odMm,housingMin,housingMax));
    }
    if (housing && !wires.empty() && pin.sealPartNumber.isEmpty()
        && !housing->value(u"seals").toArray().isEmpty()) result.check(Tr::tr("individual wire seal"),{});
    auto assembly = pin.extra.value(u"termination151").toObject();
    if (assembly.contains(u"fingerprint") && assembly.value(u"fingerprint").toString()!=terminationFingerprint(connector,pin,wires)) {
        result.check(Tr::tr("changed termination, reconfirm assembly"),{});
        assembly = {};
    }
    for (const auto &[kind,order] : {std::pair{PinPartKind::Terminal,pin.terminalPartNumber},
        std::pair{PinPartKind::Seal,pin.sealPartNumber},std::pair{PinPartKind::Plug,pin.plugPartNumber}}) {
        if (order.isEmpty() || (kind==PinPartKind::Plug && !pin.isCavityPlug)) continue;
        const auto type = kind==PinPartKind::Terminal ? u"contact"_s : kind==PinPartKind::Seal ? u"connector-seal"_s : u"cavity-plug"_s;
        const auto prefix = order+u" · "_s;
        const auto candidates = housing ? compatibleConnectorAccessories(library,*housing,type) : std::vector<const QJsonObject *>{};
        const auto record = std::find_if(candidates.begin(),candidates.end(),[&](const auto *p) {
            return p->value(u"partNumber").toString()==order;
        });
        const auto listed = housing ? housing->value(kind==PinPartKind::Terminal ? QStringView(u"terminals")
            : kind==PinPartKind::Seal ? QStringView(u"seals") : QStringView(u"plugs")).toArray() : QJsonArray{};
        const bool exact = record!=candidates.end();
        if (!exact) {
            if ((!listed.isEmpty() && !listed.contains(order)) ||
                (legacy && !legacy->parts(kind).isEmpty() && !legacy->parts(kind).contains(order)))
                result.check(prefix+Tr::tr("housing compatibility"),false);
            else result.check(prefix+Tr::tr("exact application evidence"),{});
        }
        const auto *native = library.pinPart(kind,order);
        if (!exact && !native) continue;
        const auto part = exact ? **record : QJsonObject{};
        const auto details = part.value(u"details").toObject();
        if (exact) {
            if (kind == PinPartKind::Terminal) checkInterface(result,prefix,*housing,part);
            bool needsEvidence=false;
            const auto issue = cavityRestriction(*housing,part,pin,wires,library,&connector,&needsEvidence);
            if (!issue.isEmpty()) result.check(prefix+issue,needsEvidence ? std::nullopt : std::optional(false));
            if (std::count_if(candidates.begin(),candidates.end(),[&](const auto *p) {
                    return p->value(u"partNumber").toString()==order;
                })>1) result.check(prefix+Tr::tr("resolve manufacturer"),{});
        }
        if (kind==PinPartKind::Plug) continue;
        if (wires.empty()) {
            result.check(prefix+Tr::tr("connected conductor"),{});
            continue;
        }
        const auto count = part.value(u"wireCount").toInt();
        if (wires.size()>1 || count>0)
            result.check(prefix+Tr::tr("wire count"),count>0 ? std::optional(size_t(count)==wires.size()) : std::nullopt);
        const auto low = exact ? part.value(u"insulationMinMm") : native->insulationMinMm ? QJsonValue(*native->insulationMinMm) : QJsonValue{};
        const auto high = exact ? part.value(u"insulationMaxMm") : native->insulationMaxMm ? QJsonValue(*native->insulationMaxMm) : QJsonValue{};
        const auto bands = details.value(u"contactApplicationBands").toArray();
        for (const auto *wire : wires) {
            const auto od = wireOuterDiameter(library,*wire);
            if (od.estimated || (wires.size()>1 && kind==PinPartKind::Seal)) result.check(prefix+Tr::tr("finished insulation OD"),{});
            else if (bands.isEmpty()) result.check(prefix+Tr::tr("insulation OD"),checkInterval(od.odMm,low,high));
        }
        if (kind==PinPartKind::Seal) continue;
        const auto from = exact ? parseGauge(part.value(u"wireFrom").toString()) : native->wireMin;
        const auto to = exact ? parseGauge(part.value(u"wireTo").toString()) : native->wireMax;
        double combined=0;
        bool valid=true;
        for (const auto *wire : wires) {
            const auto area = gaugeAreaMm2(wire->gauge);
            if (!std::isfinite(area) || area<=0) valid=false;
            else combined+=area;
        }
        if (!valid) result.check(prefix+Tr::tr("conductor size"),{});
        else if (from && to) {
            const auto a=gaugeAreaMm2(*from), b=gaugeAreaMm2(*to);
            result.check(prefix+Tr::tr("conductor range"),combined>=std::min(a,b) && combined<=std::max(a,b));
        } else if (bands.isEmpty()) result.check(prefix+Tr::tr("conductor limits"),{});
        if (!bands.isEmpty()) {
            const auto &wire = *wires.front();
            const auto od = wireOuterDiameter(library,wire);
            const auto area = wire.extra.value(u"measuredConductorAreaMm2").toDouble();
            if (wires.size()!=1 || area<=0 || od.estimated) result.check(prefix+Tr::tr("paired conductor and insulation limits"),{});
            else {
                const bool found = std::any_of(bands.begin(),bands.end(),[&](const auto &v) {
                    const auto b=v.toObject();
                    if (b.value(u"conductorAreaMm2").toDouble()!=area) return false;
                    const auto min=b.value(u"insulationMinMm").toDouble(), max=b.value(u"insulationMaxMm").toDouble();
                    return (od.odMm>min || (od.odMm==min && b.value(u"minInclusive").toBool()))
                        && (od.odMm<max || (od.odMm==max && b.value(u"maxInclusive").toBool()));
                });
                result.check(prefix+Tr::tr("paired conductor and insulation limits"),found);
            }
        }
        const auto toolList = part.value(u"tooling").toArray();
        const auto requiredTool = details.value(u"crimpToolPartNumber").toString();
        const auto tool = assembly.value(u"tool").toString();
        if (tool.isEmpty() || (toolList.isEmpty() && requiredTool.isEmpty()))
            result.check(prefix+Tr::tr("tool and die"),{});
        else {
            const bool found = tool==requiredTool || std::any_of(toolList.begin(),toolList.end(),[&](const auto &item) {
                return matchesTool(item,assembly,*wires.front());
            });
            result.check(prefix+Tr::tr("tool and die"),found);
        }
        const auto finish = part.value(u"plating").toString();
        if (!finish.isEmpty()) {
            const auto inspectedFinish = assembly.value(u"finish").toString().trimmed();
            result.check(prefix+Tr::tr("finish"),inspectedFinish.isEmpty() ? std::nullopt
                : std::optional(finish.compare(inspectedFinish,Qt::CaseInsensitive)==0));
        }
        if (part.value(u"stripMm").isDouble())
            result.check(prefix+Tr::tr("strip length"),assembly.value(u"stripMm").isDouble()
                ? std::optional(assembly.value(u"stripMm")==part.value(u"stripMm")) : std::nullopt);
        result.check(prefix+Tr::tr("crimp inspection"),assembly.value(u"inspected").isBool()
            ? std::optional(assembly.value(u"inspected").toBool()) : std::nullopt);
        if (details.value(u"compatibilityQualification").isString() || details.contains(u"technicalDispute"))
            result.check(prefix+Tr::tr("sealed assembly qualification"),{});
    }
    result.failed.removeDuplicates();
    result.pending.removeDuplicates();
    return result;
}

} // namespace tbh::calc
