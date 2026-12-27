// SPDX-License-Identifier: GPL-3.0-or-later
#include "calc/PartFit.h"

#include "calc/WireLength.h"
#include "calc/Bundle.h"
#include <QJsonArray>
#include <QRegularExpression>
#include "model/Queries.h"
#include "model/ConnectorCatalog.h"

#include <QCoreApplication>
#include <QHash>

#include <cmath>
#include <algorithm>
#include <numbers>

namespace tbh::calc {

namespace {

// Translation context for this file (picked up by lupdate).
class Tr
{
    Q_DECLARE_TR_FUNCTIONS(tbh::calc::PartFit)
};

constexpr double kTolerance = 0.02;

Fit rangeFit(double value, std::optional<double> min, std::optional<double> max)
{
    if (!min && !max)
        return Fit::Unknown;
    if (min && value < *min * (1 - kTolerance))
        return Fit::TooSmall;
    if (max && value > *max * (1 + kTolerance))
        return Fit::TooLarge;
    return Fit::Fits;
}

std::optional<double> area(const std::optional<Gauge> &gauge)
{
    return gauge ? std::optional<double>(gaugeAreaMm2(*gauge)) : std::nullopt;
}

} // namespace

double gaugeAreaMm2(const Gauge &gauge)
{
    if (gauge.system == GaugeSystem::Mm2)
        return gauge.value;
    const double diameter = 0.127 * std::pow(92.0, (36.0 - gauge.value) / 39.0);
    return std::numbers::pi * diameter * diameter / 4.0;
}

double circularMilArea(double mm2)
{
    return mm2 / (std::numbers::pi * 0.0254 * 0.0254 / 4);
}

CrimpCandidate evaluateCrimpCandidate(const QJsonObject &part, const Library &library,
    const std::vector<const Wire *> &wires, const QString &studSize, double requiredCurrentA)
{
    CrimpCandidate result;
    result.part=&part;
    bool missing=false,excluded=false;
    const auto details=part.value(u"details").toObject();
    const bool ring=part.value(u"type").toString()==u"ring";
    const auto require=[&](bool condition,const QString &reason){if(!condition){missing=true;result.reasons<<reason;}};
    const auto reject=[&](bool condition,const QString &reason){if(condition){excluded=true;result.reasons<<reason;}};
    require(!wires.empty(),Tr::tr("Connect the actual conductors for a crimp comparison."));
    for(const auto *wire:wires) if(wire)result.combinedAreaMm2+=gaugeAreaMm2(wire->gauge);
    result.combinedCma=circularMilArea(result.combinedAreaMm2);
    if(ring){
        const auto normalize=[](QString s){return s.trimmed().toUpper().remove(u'#').remove(u' ');};
        const auto listed=details.value(u"studSize").toString().split(u'/',Qt::SkipEmptyParts);
        require(!studSize.isEmpty()&&!listed.empty(),Tr::tr("Specify the exact stud size; hole diameter alone does not identify the thread."));
        if(!studSize.isEmpty()&&!listed.empty())reject(std::none_of(listed.begin(),listed.end(),[&](const QString &s){
            return normalize(s)==normalize(studSize);
        }),Tr::tr("Stud size differs from the documented mounting requirement."));
    }
    const int count=int(wires.size());
    const auto counts=details.value(u"allowedWireCounts").toArray();
    const int maximumCount=details.value(u"maximumConductorCount").toInt();
    if(count>1){
        const bool explicitCount=counts.contains(count);
        if(ring) reject(!explicitCount,Tr::tr("The exact multi-wire terminal combination is not documented."));
        else if(!counts.isEmpty())reject(!explicitCount,Tr::tr("Conductor count is outside the documented combination."));
        else if(maximumCount>0)reject(count>maximumCount,Tr::tr("Exceeds documented maximum conductor count."));
        else require(false,Tr::tr("Confirm the specific multi-conductor splice configuration."));
    }
    double minArea=details.value(u"wireMinMm2").toDouble(details.value(u"conductorAreaMinMm2").toDouble());
    double maxArea=details.value(u"wireMaxMm2").toDouble(details.value(u"conductorAreaMaxMm2").toDouble());
    const double minCma=details.value(u"conductorCmaMin").toDouble(),maxCma=details.value(u"conductorCmaMax").toDouble();
    if(minCma>0&&maxCma>=minCma){
        reject(result.combinedCma>0&&(result.combinedCma+1e-6<minCma||result.combinedCma>maxCma+1e-6),
            Tr::tr("Combined conductor area is outside the product-specific CMA range %1-%2.").arg(minCma).arg(maxCma));
    } else {
        const auto parse=[](const QString &text){
            static const QRegularExpression gauge(QStringLiteral("^(\\d+(?:\\.\\d+)?)\\s*AWG$"),QRegularExpression::CaseInsensitiveOption);
            const auto match=gauge.match(text.trimmed());
            return match.hasMatch()?gaugeAreaMm2(Gauge{match.captured(1).toDouble(),GaugeSystem::Awg}):0.0;
        };
        if(minArea<=0||maxArea<=0){
            const double a=parse(part.value(u"wireFrom").toString()),b=parse(part.value(u"wireTo").toString());
            if(a>0&&b>0){minArea=std::min(a,b);maxArea=std::max(a,b);}
        }
        require(minArea>0&&maxArea>=minArea,Tr::tr("Exact barrel conductor range unavailable."));
        if(minArea>0&&maxArea>=minArea&&result.combinedAreaMm2>0)
            reject(result.combinedAreaMm2<minArea*0.98||result.combinedAreaMm2>maxArea*1.02,
                Tr::tr("Combined conductor area is outside the listed barrel range."));
    }
    if(ring){
        const double low=part.value(u"insulationMinMm").toDouble(),high=part.value(u"insulationMaxMm").toDouble();
        require(low>0&&high>=low,Tr::tr("Insulation support diameter range is missing."));
        for(const auto *wire:wires)if(wire){
            const auto diameter=wireOuterDiameter(library,*wire);
            require(!diameter.estimated,Tr::tr("A conductor needs a documented or measured insulation OD."));
            if(!diameter.estimated&&low>0&&high>=low)
                reject(diameter.odMm<low||diameter.odMm>high,Tr::tr("A conductor insulation OD is outside the barrel range."));
        }
    } else require(!details.value(u"applicationSpecification").toString().isEmpty(),
        Tr::tr("Verify insulation stripping, wire layout and the precise pigtail or through-crimp assembly."));
    const double rating=details.value(u"currentRatingA").toDouble(part.value(u"ratedCurrentA").toDouble());
    require(requiredCurrentA>0&&rating>0,Tr::tr("Confirm actual current and the documented application rating."));
    if(requiredCurrentA>0&&rating>0)reject(requiredCurrentA>rating,Tr::tr("Required current exceeds the documented rating."));
    const auto material=details.value(u"wireMaterial").toString();
    require(!material.isEmpty(),Tr::tr("Verify compatible conductor material."));
    for(const auto *wire:wires)if(wire&&!material.isEmpty()){
        const auto *type=library.wireType(wire->wireTypeId);
        const auto actual=wire->extra.value(u"conductorMaterial").toString(type?type->extra.value(u"conductorMaterial").toString():QString());
        if(actual.isEmpty())require(false,Tr::tr("Confirm conductor base material."));
        else reject(!actual.contains(material,Qt::CaseInsensitive),Tr::tr("Conductor material is outside the published application."));
    }
    require(!details.value(u"crimpToolPartNumber").toString().isEmpty(),Tr::tr("Confirm the approved exact crimp tooling and inspection criteria."));
    result.reasons.removeDuplicates();
    result.state=excluded?CrimpCandidateState::Excluded:missing?CrimpCandidateState::NeedsEvidence:CrimpCandidateState::SuitableDimensions;
    return result;
}

std::vector<CrimpCandidate> crimpCandidates(const std::vector<const QJsonObject *> &parts,
    const Library &library,const std::vector<const Wire *> &wires,const QString &studSize,double current)
{
    std::vector<CrimpCandidate> result;
    for(const auto *part:parts)if(part)result.push_back(evaluateCrimpCandidate(*part,library,wires,studSize,current));
    std::stable_sort(result.begin(),result.end(),[](const auto&a,const auto&b){return a.state<b.state;});
    return result;
}

Fit wireSizeFit(const PinPart &part, const Gauge &gauge)
{
    std::optional<double> min = area(part.wireMin);
    std::optional<double> max = area(part.wireMax);
    if (min && max && *min > *max)
        std::swap(min, max); // entered largest first, e.g. "14-16 AWG"
    return rangeFit(gaugeAreaMm2(gauge), min, max);
}

Fit insulationFit(const PinPart &part, double outerDiameterMm)
{
    return rangeFit(outerDiameterMm, part.insulationMinMm, part.insulationMaxMm);
}

namespace {

QString rangeText(const QString &min, const QString &max)
{
    if (!min.isEmpty() && !max.isEmpty())
        return Tr::tr("%1 to %2").arg(min, max);
    return min.isEmpty() ? Tr::tr("up to %1").arg(max) : Tr::tr("%1 or larger").arg(min);
}

QString sizeRangeText(const PinPart &part)
{
    std::optional<Gauge> min = part.wireMin;
    std::optional<Gauge> max = part.wireMax;
    if (min && max && gaugeAreaMm2(*min) > gaugeAreaMm2(*max))
        std::swap(min, max);
    return rangeText(min ? gaugeText(*min) : QString(), max ? gaugeText(*max) : QString());
}

QString millimeters(double value)
{
    return Tr::tr("%1 mm").arg(QString::number(value, 'g', 4));
}

QString diameterRangeText(const PinPart &part)
{
    return rangeText(part.insulationMinMm ? millimeters(*part.insulationMinMm) : QString(),
                     part.insulationMaxMm ? millimeters(*part.insulationMaxMm) : QString());
}

QString kindName(PinPartKind kind)
{
    switch (kind) {
    case PinPartKind::Seal:
        return Tr::tr("seal");
    case PinPartKind::Plug:
        return Tr::tr("plug");
    case PinPartKind::Terminal:
        break;
    }
    return Tr::tr("terminal");
}

QString wireName(const Wire &w)
{
    if (!w.circuitId.isEmpty())
        return w.circuitId;
    return w.name.isEmpty() ? Tr::tr("the wire") : w.name;
}

} // namespace

QString cavityRestriction(const QJsonObject &housing, const QJsonObject &part, const Pin &pin,
                          const std::vector<const Wire *> &wires, const Library &library, const Connector *connector, bool *needsEvidence)
{
    if (needsEvidence) *needsEvidence = false;
    const auto pending = [&](const QString &text) {
        if (needsEvidence) *needsEvidence = true;
        return text;
    };
    const auto details = part.value(u"details").toObject();
    const auto groups = housing.value(u"details").toObject().value(u"contactSizeLabels").toObject();
    const auto size = details.value(u"contactSize");
    const auto sizeText = size.isDouble() ? QString::number(size.toInt()) : size.toString().toUpper();
    if (!groups.isEmpty() && !sizeText.isEmpty() && !groups.value(sizeText).toArray().contains(pin.label))
        return Tr::tr("Position %1 is outside the documented size %2 group.").arg(pin.label, sizeText);
    const auto mask = details.value(u"cavityLabels").toArray();
    if (!mask.isEmpty() && !mask.contains(pin.label)) return Tr::tr("Position excluded by the cavity mask.");
    if (details.contains(u"technicalDispute") || !details.value(u"applicationHold").toString().isEmpty())
        return pending(Tr::tr("The exact application is on hold."));
    if (wires.empty()) return {};
    const auto low = part.value(u"insulationMinMm"), high = part.value(u"insulationMaxMm");
    for (const auto *wire : wires) {
        const auto diameter = wireOuterDiameter(library, *wire);
        if (!diameter.estimated && ((low.isDouble() && diameter.odMm < low.toDouble())
            || (high.isDouble() && diameter.odMm > high.toDouble())))
            return Tr::tr("Insulation OD %1 mm is outside the exact part limits.").arg(diameter.odMm);
    }
    for (const auto &entry : details.value(u"review150").toArray()) {
        const auto review = entry.toObject();
        const auto field = review.value(u"field").toString();
        const auto scope = review.value(u"facts").toObject().value(u"scope").toObject();
        if (field == u"ASL_thermocouple")
            return pending(Tr::tr("The thermocouple conductor, positioner and crimp setting require qualification."));
        const bool pmu = connector && connector->deviceMember
            && connector->deviceMember->definitionId == u"ecumaster.pmu-24-dl"
            && connector->deviceMember->sourceRevision == u"1.4" && connector->deviceMember->role == u"Main"
            && connector->deviceMember->extra.value(u"side").toString() != u"mate";
        if (field == u"PMU_wire_limits" && pmu) {
            if (wires.size() != 1) return pending(Tr::tr("Review the exact single-conductor termination."));
            const auto &wire = *wires.front();
            const auto awg = scope.value(u"device_AWG").toArray();
            const auto area = scope.value(u"area_mm2").toArray();
            const auto insulation = scope.value(u"insulation_OD_mm").toArray();
            if (awg.size() != 2 || area.size() != 2 || insulation.size() != 2)
                return pending(Tr::tr("The exact PMU wire limits require review."));
            if (wire.gauge.system != GaugeSystem::Awg || wire.gauge.value < awg[0].toDouble()
                || wire.gauge.value > awg[1].toDouble())
                return Tr::tr("Check the device conductor range of %1–%2 AWG.").arg(awg[0].toDouble()).arg(awg[1].toDouble());
            const auto measured = wire.extra.value(u"measuredConductorAreaMm2").toDouble();
            const auto od = wireOuterDiameter(library, wire);
            if (measured <= 0 || wire.extra.value(u"odMeasurementSource").toString().trimmed().isEmpty() || od.estimated)
                return pending(Tr::tr("Confirm conductor area and insulated OD independently for this PMU contact."));
            if (measured < area[0].toDouble() || measured > area[1].toDouble())
                return Tr::tr("Conductor area %1 mm² is outside the %2–%3 mm² contact range.")
                    .arg(measured).arg(area[0].toDouble()).arg(area[1].toDouble());
            if (od.odMm < insulation[0].toDouble() || od.odMm > insulation[1].toDouble())
                return Tr::tr("Insulated OD %1 mm is outside the %2–%3 mm contact range.")
                    .arg(od.odMm).arg(insulation[0].toDouble()).arg(insulation[1].toDouble());
        }
        if (field == u"Series 109 insulation OD and hand tool") {
            if (wires.size() != 1 || wires.front()->gauge.system != GaugeSystem::Awg
                || !scope.value(u"awg").toArray().contains(wires.front()->gauge.value))
                return Tr::tr("The Series 109 contact requires a documented discrete AWG.");
            const auto od = wireOuterDiameter(library, *wires.front());
            const auto maximum = scope.value(u"max_insulation_mm_converted").toString().toDouble();
            if (od.estimated || maximum <= 0) return pending(Tr::tr("Verify the exact Series 109 insulation OD."));
            if (od.odMm > maximum) return Tr::tr("Insulated OD exceeds the %1 mm limit.").arg(maximum);
        }
        if (field != u"terminal qualification"
            || !review.value(u"facts").toObject().value(u"sourceLevel").toString().startsWith(u"114-151004 E1")) continue;
        const auto order = part.value(u"partNumber").toString();
        if (wires.size() != 1 || wires.front()->gauge.system != GaugeSystem::Awg)
            return pending(Tr::tr("E1 requires an exact AWG and a documented crimp combination."));
        const double awg = wires.front()->gauge.value;
        if (order == u"0460-202-2031" || order == u"0462-201-2031") {
            if (awg == 22) return pending(Tr::tr("22 AWG requires exact gold finish and tooling evidence."));
            if (awg == 20) return {};
        } else if (order == u"0460-202-20141" || order == u"0462-201-20141") {
            if (awg == 20) return {};
        } else if (order == u"0460-010-20141" || order == u"0460-010-2031") {
            if (awg == 16 || awg == 18) return {};
        } else if (order == u"0460-220-1231" || order == u"0462-210-1231") {
            if (awg == 12 || awg == 14) return {};
        }
        return Tr::tr("The exact E1 order does not document %1 AWG.").arg(awg);
    }
    return {};
}

void addPartProblems(const Harness &harness, const Library &library, std::vector<Problem> &problems)
{
    QHash<QString, std::vector<const Wire *>> wiresAt; // "connectorId/pinId" or free end id
    for (const Wire &w : harness.wires) {
        for (const WireEnd *end : {&w.endA, &w.endB}) {
            if (const auto *pin = std::get_if<PinRef>(end))
                wiresAt[pin->connectorId + u'/' + pin->pinId].push_back(&w);
            else if (const auto *free = std::get_if<FreeEndRef>(end))
                wiresAt[free->freeEndId].push_back(&w);
        }
    }
    auto report = [&](const QString &itemId, DiagnosticCode code, const QString &message) {
        problems.push_back({Problem::Kind::PartMismatch, itemId, message, {}, code});
    };
    auto checkSize = [&](const QString &itemId, const QString &where, const PinPart &part,
                         const std::vector<const Wire *> &wires) {
        if (wires.empty())
            return;
        Gauge gauge = wires.front()->gauge;
        if (wires.size() > 1) {
            double total = 0;
            for (const Wire *w : wires)
                total += gaugeAreaMm2(w->gauge);
            gauge = Gauge{std::round(total * 100) / 100, GaugeSystem::Mm2};
        }
        const Fit fit = wireSizeFit(part, gauge);
        if (fit != Fit::TooSmall && fit != Fit::TooLarge)
            return;
        report(itemId, wires.size() == 1 ? DiagnosticCode::TerminalWireSize : DiagnosticCode::TerminalCombinedWireSize,
                wires.size() == 1
                           ? Tr::tr("%1: terminal %2 takes %3; its wire %4 is %5.")
                                 .arg(where, part.partNumber, sizeRangeText(part), wireName(*wires.front()),
                                      gaugeText(gauge))
                           : Tr::tr("%1: terminal %2 takes %3; its wires total %4.")
                                 .arg(where, part.partNumber, sizeRangeText(part), gaugeText(gauge)));
    };
    auto checkInsulation = [&](const QString &itemId, const QString &where, const PinPart &part,
                               const std::vector<const Wire *> &wires) {
        if (wires.size() != 1)
            return;
        const WireType *type = library.wireType(wires.front()->wireTypeId);
        if (type && type->extra.value(u"familyOdEstimate").toBool()) {
            if (part.insulationMinMm || part.insulationMaxMm)
                report(itemId, part.kind == PinPartKind::Terminal ? DiagnosticCode::TerminalInsulationDiameter
                                                                : DiagnosticCode::SealInsulationDiameter,
                    Tr::tr("%1: %2 %3 fit is unverified. Wire %4 uses an estimated family insulation diameter.")
                        .arg(where, kindName(part.kind), part.partNumber, wireName(*wires.front())));
            return;
        }
        const std::optional<double> od = type ? type->outerDiameterMm(wires.front()->gauge) : std::nullopt;
        if (!od)
            return;
        const Fit fit = insulationFit(part, *od);
        if (fit == Fit::TooSmall || fit == Fit::TooLarge)
            report(itemId, part.kind == PinPartKind::Terminal ? DiagnosticCode::TerminalInsulationDiameter
                                                            : DiagnosticCode::SealInsulationDiameter,
                           Tr::tr("%1: %2 %3 takes insulation %4; wire %5 is %6.")
                               .arg(where, kindName(part.kind), part.partNumber, diameterRangeText(part),
                                    wireName(*wires.front()), millimeters(*od)));
    };

    for (const Connector &c : harness.connectors) {
        const ConnectorPart *housing = library.connectorPart(c.partNumber);
        const auto ref = c.extra.value(u"catalogRef").toString();
        if (housing && !ref.isEmpty() && housing->extra.value(u"catalogRef").toString() != ref)
            housing = nullptr;
        const auto *documented = documentedConnector(library, c);
        for (const Pin &pin : c.pins) {
            const QString where = describeWireEnd(harness, PinRef{c.id, pin.id});
            const std::vector<const Wire *> wires = wiresAt.value(c.id + u'/' + pin.id);
            if (documented && (!wires.empty() || pin.isCavityPlug)) {
                const auto qualification = qualifyCavity(library,c,pin,wires);
                if (!qualification.failed.isEmpty())
                    report(c.id,DiagnosticCode::TerminalNotListedForHousing,Tr::tr("%1: %2").arg(where,qualification.description()));
            }
            for (const auto &[kind, number] : {std::pair{PinPartKind::Terminal, &pin.terminalPartNumber},
                                               std::pair{PinPartKind::Seal, &pin.sealPartNumber},
                                               std::pair{PinPartKind::Plug, &pin.plugPartNumber}}) {
                const QString partNumber = number->trimmed();
                // A plug part number left on an open cavity (older files) is not fitted.
                if (partNumber.isEmpty() || (kind == PinPartKind::Plug && !pin.isCavityPlug))
                    continue;
                bool exactDocumented = false;
                if (documented) {
                    const QStringView type = kind == PinPartKind::Terminal ? QStringView(u"contact")
                        : kind == PinPartKind::Seal ? QStringView(u"connector-seal") : QStringView(u"cavity-plug");
                    const auto choices = compatibleConnectorAccessories(library, *documented, type);
                    for (const auto *record : choices) {
                        if (record->value(u"partNumber").toString().compare(partNumber, Qt::CaseInsensitive) != 0) continue;
                        exactDocumented = true;
                        const auto issue = cavityRestriction(*documented, *record, pin, wires, library, &c);
                        if (!issue.isEmpty())
                            report(c.id, kind == PinPartKind::Seal ? DiagnosticCode::SealNotListedForHousing
                                : DiagnosticCode::TerminalNotListedForHousing, Tr::tr("%1: %2 %3. %4")
                                .arg(where, kindName(kind), partNumber, issue));
                    }
                }
                if (housing && !housing->parts(kind).contains(partNumber) && !exactDocumented) {
                    const auto code = kind == PinPartKind::Terminal ? DiagnosticCode::TerminalNotListedForHousing
                        : kind == PinPartKind::Seal ? DiagnosticCode::SealNotListedForHousing
                        : DiagnosticCode::PlugNotListedForHousing;
                    report(c.id, code, Tr::tr("%1: %2 %3 is not listed for housing %4.")
                                     .arg(where, kindName(kind), partNumber, housing->partNumber));
                }
                const PinPart *part = library.pinPart(kind, partNumber);
                if (!part)
                    continue;
                if (kind == PinPartKind::Terminal)
                    checkSize(c.id, where, *part, wires);
                if (kind != PinPartKind::Plug)
                    checkInsulation(c.id, where, *part, wires);
            }
        }
    }
    for (const FreeEnd &f : harness.freeEnds) {
        if (const PinPart *part = library.pinPart(PinPartKind::Terminal, f.terminalPartNumber))
            checkSize(f.id, describeFreeEnd(f), *part, wiresAt.value(f.id));
    }
}

} // namespace tbh::calc
