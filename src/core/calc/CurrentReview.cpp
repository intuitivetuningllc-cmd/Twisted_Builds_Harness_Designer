// SPDX-License-Identifier: GPL-3.0-or-later
#include "calc/CurrentReview.h"
#include "calc/Amperage.h"

#include <QCoreApplication>
#include <QHash>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace tbh::calc {
namespace {
class Tr { Q_DECLARE_TR_FUNCTIONS(tbh::calc::CurrentReview) };

constexpr auto pinoutSource = "https://www.ecumaster.com/files/PMU/PMU-24_Pinout_v1.4.pdf#page=4";
constexpr auto groupSource = "https://www.ecumaster.com/files/PMU/PMU_Manual.pdf#page=76";
constexpr auto totalSource = "https://www.ecumaster.com/files/PMU/PMU_Manual.pdf#page=9";
constexpr auto studSource = "https://www.ecumaster.com/files/PMU/PMU-24_Pinout_v1.4.pdf#page=1";
constexpr auto thermalSource = "https://www.ecumaster.com/files/PMU/PMU_Manual.pdf#page=35";

struct Channel { int position; int output; double amps; bool shared; };
// PMU-24 DL v1.4 page 4. The manual fan illustration on p30 is
// inconsistent with both socket tables: 38 is O1 and 39 is O2.
constexpr Channel channels[] = {
    {1,13,25,false}, {2,12,25,false}, {3,11,15,false}, {4,10,15,false}, {5,9,15,false},
    {6,17,7,true}, {8,22,7,true}, {9,8,15,false}, {10,7,15,false}, {11,6,15,false},
    {12,5,25,false}, {13,4,25,false}, {14,14,25,false}, {20,19,7,true}, {21,21,7,true},
    {22,24,7,true}, {26,3,25,false}, {27,15,25,false}, {28,16,25,false}, {33,18,7,true},
    {34,20,7,true}, {35,23,7,true}, {38,1,25,false}, {39,2,25,false}
};

std::optional<double> number(const QJsonObject &object, QStringView key, bool zeroAllowed = false)
{
    const auto value = object.value(key);
    if (!value.isDouble() || !std::isfinite(value.toDouble()) || value.toDouble() < 0
        || (!zeroAllowed && value.toDouble() == 0)) return {};
    return value.toDouble();
}

bool exactPmu(const Connector &connector)
{
    return connector.deviceMember && connector.deviceMember->definitionId == u"ecumaster.pmu-24-dl"
        && connector.deviceMember->sourceRevision == u"1.4"
        && connector.deviceMember->extra.value(u"side").toString() != u"mate";
}

const Channel *channelFor(const Pin &pin)
{
    const auto found = std::find_if(std::begin(channels), std::end(channels), [&](const Channel &channel) {
        return pin.label == QString::number(channel.position);
    });
    if (found == std::end(channels)) return nullptr;
    const auto output = QStringLiteral("Output O%1").arg(found->output);
    const auto selected = pin.extra.value(u"selectedFunction").toString();
    // Shared pins must explicitly be in output mode. Fixed channels must
    // retain the exact documented output rather than an arbitrary label.
    if (found->shared) return selected == output ? found : nullptr;
    const auto function = selected.isEmpty() ? pin.baseFunction : selected;
    return function == output || (found->output == 8 && function == u"Output O8 - Wipers") ? found : nullptr;
}

QString pinKey(const PinRef &ref) { return ref.connectorId + u'/' + ref.pinId; }
} // namespace

CurrentScreen screenOperatingCurrent(std::optional<double> runningA, std::optional<double> limitA,
    int freeSameType, bool groupingDocumented, std::optional<double> startingA)
{
    if (!runningA || !limitA || !std::isfinite(*runningA) || !std::isfinite(*limitA)
        || *runningA <= 0 || *limitA <= 0) return CurrentScreen::Unknown;
    if (*runningA > *limitA) {
        if (groupingDocumented && freeSameType >= 2 && *runningA <= 2 * *limitA) return CurrentScreen::ReviewPair;
        return CurrentScreen::ReviewSeparateDriver;
    }
    if (!startingA || !std::isfinite(*startingA) || *startingA <= 0) return CurrentScreen::CheckStarting;
    return CurrentScreen::CheckCircuit;
}

std::vector<CurrentFinding> reviewOperatingCurrent(const Harness &harness, const Library *library)
{
    std::vector<CurrentFinding> findings;
    QHash<QString, std::vector<const Wire *>> wiresAt;
    for (const auto &wire : harness.wires)
        for (const auto *end : {&wire.endA, &wire.endB})
            if (const auto *pin = std::get_if<PinRef>(end)) wiresAt[pinKey(*pin)].push_back(&wire);

    QHash<QString, double> totals;
    QHash<QString, QString> firstWire;
    QSet<QString> deviceWires;
    struct AdjacentLoad { double amps; QString wireId; QString pinId; };
    QHash<QString, std::vector<AdjacentLoad>> adjacent;
    for (const auto &connector : harness.connectors) {
        if (!exactPmu(connector)) continue;
        const bool stud = connector.deviceMember->role == u"Battery stud";
        if (!stud && connector.deviceMember->role != u"Main") continue;
        for (const auto &pin : connector.pins) {
            const auto wires = wiresAt.value(pinKey({connector.id, pin.id}));
            if (wires.empty()) continue;
            const auto *channel = stud ? nullptr : channelFor(pin);
            // Sensor supply has its own reference and never enters the power output total.
            if (!stud && !channel && pin.label == u"15") {
                for (const auto *wire : wires) {
                    const auto load = wire->extra.value(u"electricalLoad").toObject();
                    if (load.value(u"signalOnly").toBool()) continue;
                    const auto current = number(load,u"runningA");
                    deviceWires.insert(wire->id);
                    if (current && *current > 0.5)
                        findings.push_back({wire->id, connector.label + u'/' + pin.label,
                            Tr::tr("%1 A exceeds the independent 0.5 A sensor supply limit.").arg(*current),
                            QString::fromLatin1(pinoutSource), true});
                }
                continue;
            }
            const QString station = connector.label + u'/' + pin.label;
            const auto source = QString::fromLatin1(stud ? studSource : pinoutSource);
            int freeSameType = 0;
            if (channel) {
                for (const auto &other : connector.pins) {
                    const auto *candidate = channelFor(other);
                    if (candidate && candidate != channel && candidate->amps == channel->amps
                        && wiresAt.value(pinKey({connector.id, other.id})).empty()) ++freeSameType;
                }
            }
            double knownLoad = 0;
            bool missing = false;
            for (const auto *wire : wires) {
                if (wire->extra.value(u"electricalLoad").toObject().isEmpty()) {
                    missing = true;
                    if (channel || stud)
                        findings.push_back({wire->id, station, Tr::tr("Running and starting currents are unknown. Enter the operating load to review this station."), source});
                    continue;
                }
                deviceWires.insert(wire->id);
                const auto load = wire->extra.value(u"electricalLoad").toObject();
                if (load.value(u"signalOnly").toBool()) continue;
                auto running = number(load, u"runningA");
                const auto count = load.value(u"count").toDouble(1);
                if (count < 1 || count > 1000000 || std::floor(count) != count) running.reset();
                if (running) *running *= count;
                if (running) knownLoad += *running;
                else missing = true;
                const auto starting = number(load, u"startingA");
                if (!channel && !stud) {
                    findings.push_back({wire->id, station, Tr::tr("No verified power-output mode or station limit. Confirm exact function and device configuration."), source});
                    continue;
                }
                const double limit = stud ? 150 : channel->amps;
                const auto result = screenOperatingCurrent(running, limit, freeSameType, !stud, starting);
                QString message;
                bool overload = false;
                if (result == CurrentScreen::ReviewPair || result == CurrentScreen::ReviewSeparateDriver) {
                    overload = true;
                    message = Tr::tr("%1 A running exceeds %2 A station limit by %3 A.").arg(*running).arg(limit).arg(*running - limit);
                    message += result == CurrentScreen::ReviewPair
                        ? Tr::tr(" Review two free compatible same-type outputs in one supported function (maximum three). Confirm individual worst case, separation, firmware, startup and thermal limits. %1").arg(QString::fromLatin1(groupSource))
                        : Tr::tr(" Review a suitably rated separate driver or input path.");
                } else if (result == CurrentScreen::Unknown) {
                    message = Tr::tr("Running current is unknown. Document the load and operating conditions.");
                } else {
                    message = Tr::tr("%1 A running against the %2 A station reference. Engineering review required.").arg(*running).arg(limit);
                }
                if (!starting || !number(load, u"startingDurationS")) message += Tr::tr(" Starting or stall current and duration are required.");
                if (!number(load, u"voltageV") || !number(load, u"dutyPercent") || !load.value(u"ambientC").isDouble()
                    || load.value(u"protection").toString().trimmed().isEmpty() || load.value(u"operatingMode").toString().trimmed().isEmpty())
                    message += Tr::tr(" Enter voltage, duty, ambient, protection and operating mode.");
                message += Tr::tr(" Confirm contact, crimp, wire, return, splice, fuse, voltage drop, adjacency and derating.");
                findings.push_back({wire->id, station, message, source, overload});
                // A contact width on a device face does not qualify the actual
                // terminal order. Require measured, scoped application evidence.
                if (!stud && running && load.value(u"confirmedContactWidthMm").toDouble() == 2.8
                    && !load.value(u"contactConditionSource").toString().trimmed().isEmpty()) {
                    const auto ambient = load.value(u"ambientC");
                    if (ambient.isDouble() && ambient.toDouble() == 40 && *running > 23)
                        findings.push_back({wire->id, station, Tr::tr("%1 A exceeds the applicable single 2.8 mm contact reference of 23 A at 40 °C.").arg(*running), QString::fromLatin1(thermalSource), true});
                    const auto pair = load.value(u"adjacentPairId").toString().trimmed();
                    if (ambient.isDouble() && ambient.toDouble() == 23 && !pair.isEmpty())
                        adjacent[connector.id + u'/' + pair].push_back({*running, wire->id, pin.id});
                }
            }
            if (!channel && !stud) continue;
            const double limit = stud ? 150 : channel->amps;
            if (wires.size() > 1 && knownLoad > limit)
                findings.push_back({wires.front()->id, station, Tr::tr("Known simultaneous wire loads total %1 A, above %2 A station limit.").arg(knownLoad).arg(limit), source, true});
            if (missing && knownLoad > 0)
                findings.push_back({wires.front()->id, station, Tr::tr("Other connected loads are unknown. The partial total cannot establish capacity."), source});
            if (!stud && knownLoad > 0) {
                const auto instance = connector.deviceMember->instanceId;
                totals[instance] += knownLoad;
                if (!firstWire.contains(instance)) firstWire[instance] = wires.front()->id;
            }
        }
    }
    for (const auto &loads : adjacent) {
        if (loads.size() != 2 || loads[0].pinId == loads[1].pinId) continue;
        const auto sum = loads[0].amps + loads[1].amps;
        if (sum > 38) {
            for (const auto &load : loads)
                findings.push_back({load.wireId, Tr::tr("Confirmed adjacent 2.8 mm contact pair"),
                    Tr::tr("%1 A combined exceeds the 38 A reference at 23 °C. Review both paths.").arg(sum), QString::fromLatin1(thermalSource), true});
        }
    }
    for (auto it = totals.constBegin(); it != totals.constEnd(); ++it) {
        if (it.value() > 170)
            findings.push_back({firstWire.value(it.key()), Tr::tr("PMU-24 DL output total"),
                Tr::tr("Known running output loads total %1 A against the 170 A aggregate limit. Check the separate 150 A continuous input limit.").arg(it.value()), QString::fromLatin1(totalSource), true});
    }
    for (const auto &rail : traceRails(harness,library)) {
        if (rail.wireIds.isEmpty() || (!rail.overload && !rail.topologyConflict && !rail.unknownSustained && rail.limitMa && rail.issues.isEmpty())) continue;
        const auto summary=railSummary(rail);
        for (const auto &id : rail.wireIds) {
            deviceWires.insert(id);
            findings.push_back({id, rail.name, summary, rail.sourceUrl, rail.overload || rail.topologyConflict});
        }
    }
    for (const auto &wire : harness.wires) {
        const auto load=wire.extra.value(u"electricalLoad").toObject();
        if (!deviceWires.contains(wire.id) && !load.isEmpty() && !load.value(u"signalOnly").toBool()
            && load.value(u"role").toString()!=u"return")
            findings.push_back({wire.id, Tr::tr("Circuit load"), Tr::tr("No qualified station limit for this path. Confirm all components and the return path using exact source and installation conditions."), {}});
    }
    return findings;
}

} // namespace tbh::calc
