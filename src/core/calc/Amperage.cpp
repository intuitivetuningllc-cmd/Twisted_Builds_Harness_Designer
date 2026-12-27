// SPDX-License-Identifier: GPL-3.0-or-later
#include "calc/Amperage.h"
#include "io/Review151.h"
#include "model/Queries.h"
#include "model/ConnectorCatalog.h"
#include "calc/PartFit.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <tuple>

namespace tbh::calc {
namespace {
using namespace Qt::StringLiterals;
class Tr { Q_DECLARE_TR_FUNCTIONS(tbh::calc::Amperage) };

bool positive(double n) { return std::isfinite(n) && n > 0; }

std::optional<double> numeric(const QJsonObject &row, QStringView field)
{
    const auto value = row.value(field);
    const double n = value.isDouble() ? value.toDouble() : value.toString().toDouble();
    if (!positive(n)) return {};
    return n;
}

QString number(double n) { return QString::number(n, 'g', 9); }

SensorCurrent blocked(const QString &reason)
{
    SensorCurrent result;
    result.blocked = true;
    result.notes << reason;
    return result;
}

bool validBias(const Bias &bias)
{
    return positive(bias.voltage) && positive(bias.maximumVoltage) && bias.maximumVoltage >= bias.voltage
        && positive(bias.pullup) && positive(bias.minimumPullup) && bias.minimumPullup <= bias.pullup
        && bias.confirmed && bias.isolated && !bias.shared && !bias.parallel;
}

// Use only a documented duration that covers the entire pulse. No interpolation
// or extrapolation across an unverified fuse curve.
void checkFusePulse(Rail &rail, const QJsonObject &load, const QString &branch, double startupMa)
{
    const auto curve=load.value(u"fuseCurve").toArray();
    const auto duration=numeric(load,u"startingDurationS");
    if (curve.isEmpty() || startupMa<=0) return;
    std::optional<double> limit;
    double previousTime=0, previousCurrent=0;
    bool valid=!load.value(u"protection").toString().trimmed().isEmpty();
    for (const auto &entry : curve) {
        const auto point=entry.toObject();
        const auto length=numeric(point,u"seconds"), current=numeric(point,u"amps");
        if (!length || !current || *length<=previousTime || (previousTime>0 && *current>previousCurrent)) {
            valid=false;
            break;
        }
        previousTime=*length;
        previousCurrent=*current;
        if (!limit && duration && *length>=*duration) limit=*current;
    }
    if (!valid || !limit) {
        rail.issues << Tr::tr("%1 · Fuse pulse limit unknown. Check the source and duration.").arg(branch);
        return;
    }
    if (startupMa>*limit*1000) {
        rail.branchOverload=true;
        rail.issues << Tr::tr("%1 · Startup exceeds the fuse limit of %2 A for the pulse duration.").arg(branch).arg(*limit);
    }
}

QString pinKey(const PinRef &pin) { return pin.connectorId + u'/' + pin.pinId; }
}

std::optional<Divider> divider(double voltage, double pullup, double resistance)
{
    if (!positive(voltage) || !positive(pullup) || !std::isfinite(resistance) || resistance < 0) return {};
    const double amps = voltage / (pullup + resistance);
    return Divider{1000 * amps, amps * resistance, 1000 * amps * amps * resistance};
}

SensorCurrent tpsCurrent(double voltage, double maximumVoltage, double track, double minimum,
                         bool active, bool unloaded, bool isolated)
{
    if (active) return blocked(Tr::tr("An active TPS needs its own documented maximum supply current."));
    if (!unloaded || !isolated || !positive(voltage) || !positive(track))
        return blocked(Tr::tr("Confirm the isolated track resistance, bias and unloaded wiper."));
    SensorCurrent result;
    result.averageMa = result.highestSampleMa = 1000 * voltage / track;
    if (positive(minimum) && minimum <= track && positive(maximumVoltage) && maximumVoltage >= voltage)
        result.operatingMa = 1000 * maximumVoltage / minimum;
    else result.notes << Tr::tr("Maximum voltage or minimum track resistance is unknown.");
    return result;
}

TpsReading tpsReading(const TpsTrack &track)
{
    TpsReading reading;
    const auto validTravel = [](double position) {
        return std::isfinite(position) && position >= 0 && position <= 100;
    };
    if (!validTravel(track.startPercent) || !validTravel(track.endPercent)) {
        reading.current = blocked(Tr::tr("Enter electrical travel from 0 to 100 percent."));
        return reading;
    }
    reading.current = tpsCurrent(track.voltage, track.maximumVoltage, track.resistance,
        track.minimumResistance, track.active, track.unloaded, track.independent);
    if (!track.active && track.unloaded && track.independent && positive(track.voltage)) {
        reading.startV = track.voltage * (track.startPercent / 100);
        reading.endV = track.voltage * (track.endPercent / 100);
    }
    return reading;
}

SensorCurrent sensorCurrent(const QJsonObject &sensor, const Bias &bias,
                            const std::vector<TemperatureSample> &samples, bool equalWeight)
{
    if (sensor.isEmpty()) return blocked(Tr::tr("Unknown or retired sensor. Select an exact replacement."));
    const auto order = sensor.value(u"part").toString();
    const auto mode = sensor.value(u"budgetMode").toString();
    const bool cherry = order == u"HT-010610" && sensor.value(u"origin").toString() != u"user";
    if (sensor.value(u"origin").toString()==u"user" && (mode!=u"owner" || !bias.confirmed
        || sensor.value(u"source").toString().trimmed().isEmpty() || !numeric(sensor,u"budget_upper_mA")))
        return blocked(Tr::tr("Confirm the owner-entered supply reference and circuit."));
    if (mode == u"blocked" && !(cherry && bias.cherry && bias.confirmed))
        return blocked(Tr::tr("Current budget blocked. Confirm exact hardware and supply evidence."));
    if (!positive(bias.voltage) || !positive(bias.maximumVoltage) || bias.maximumVoltage < bias.voltage)
        return blocked(Tr::tr("Enter a positive supply and its maximum voltage."));
    SensorCurrent result;
    if (cherry || sensor.contains(u"budget_upper_mA")) {
        const double low = cherry ? 5 : sensor.value(u"supplyMin").toDouble();
        const double high = cherry ? 24 : sensor.value(u"supplyMax").toDouble();
        if (bias.voltage < low || bias.maximumVoltage > high)
            return blocked(Tr::tr("Supply outside the documented %1–%2 V range.").arg(low).arg(high));
        result.operatingMa = cherry ? std::optional(6.0) : numeric(sensor,u"budget_upper_mA");
        if (!result.operatingMa || !positive(low) || high<low)
            return blocked(Tr::tr("Current or voltage limits are incomplete."));
        if (mode == u"active")
            result.notes << Tr::tr("One 10 mA allowance for the complete assembly. Shared power and return, two signals. Average and startup unknown.");
        if (sensor.value(u"kind").toString() == u"PX3 pressure")
            result.notes << Tr::tr("5 V table 3.0 mA. Planning ceiling 3.5 mA from the broader summary.");
        if (cherry || order == u"1GT101DC") {
            result.notes << (cherry ? Tr::tr("Confirmed Cherry hardware. 3 mA typical, 6 mA operating maximum, 15 kHz. Startup unknown.")
                                    : Tr::tr("50 Hz–10 kHz. 10 mA typical, 20 mA maximum. Check the external bias separately."));
            if (bias.separateBias && !bias.externalPullup)
                return blocked(Tr::tr("Select an external pull-up for a separate bias rail."));
            if (bias.externalPullup) {
                if (!validBias(bias)) return blocked(Tr::tr("Confirm one external pull-up and an independent return."));
                if (bias.separateBias) {
                    if (!positive(bias.externalVoltage))
                        return blocked(Tr::tr("Enter the separate pull-up voltage."));
                    if (!positive(bias.externalMaximumVoltage))
                        return blocked(Tr::tr("Enter the separate pull-up maximum voltage."));
                    if (bias.externalMaximumVoltage < bias.externalVoltage)
                        return blocked(Tr::tr("Separate pull-up maximum must be at least its nominal voltage."));
                    if (bias.externalVoltage < low || bias.externalMaximumVoltage > high)
                        return blocked(Tr::tr("Separate pull-up voltage must be within %1–%2 V.").arg(low).arg(high));
                }
                const double maximum = bias.separateBias ? bias.externalMaximumVoltage : bias.maximumVoltage;
                result.pullupMa = 1000 * maximum / bias.minimumPullup;
                if (!positive(*result.pullupMa)) return blocked(Tr::tr("Invalid pull-up current."));
                if (cherry && *result.pullupMa > 20) return blocked(Tr::tr("Signal pull-up exceeds the 20 mA sink ceiling."));
                if (!bias.separateBias) *result.operatingMa += *result.pullupMa;
                else result.notes << Tr::tr("Account for the pull-up on its separate bias rail.");
            }
        }
        return result;
    }
    if (mode != u"divider" && sensor.value(u"supply").toString() != u"Passive divider")
        return blocked(Tr::tr("No verified operating maximum. A signal range cannot establish supply current."));
    if (!validBias(bias)) return blocked(Tr::tr("Confirm an isolated passive leg, a known return, one pull-up and worst-case bounds."));
    if (sensor.value(u"curve_kind").toString() == u"model" &&
        (bias.pullup != 2000 || bias.minimumPullup > 1980))
        return blocked(Tr::tr("Confirm the internal 2 kΩ ±1% resistor and actual reference voltage."));
    result.operatingMa = 1000 * bias.maximumVoltage / bias.minimumPullup;
    const auto points = sensor.value(u"points").toArray();
    const auto ceiling = numeric(sensor, u"measurement_ceiling_mA");
    double total = 0, weight = 0, highest = 0, worst = 0, maxPower = 0, worstPower = 0;
    bool completeTolerance = true;
    const auto evaluate = [&](const QJsonObject &point, double dwell) {
        const auto ohm = point.value(u"ohm").toDouble(-1);
        const auto reading = divider(bias.voltage, bias.pullup, ohm);
        if (!reading || !positive(dwell)) return false;
        total += reading->currentMa * dwell;
        weight += dwell;
        highest = std::max(highest, reading->currentMa);
        maxPower = std::max(maxPower, reading->sensorMw);
        result.samples.push_back(reading->currentMa);
        result.dwellSeconds.push_back(dwell);
        const auto tolerance = point.value(u"toleranceOhm");
        if (!tolerance.isDouble() || tolerance.toDouble() < 0 || tolerance.toDouble() > ohm) completeTolerance = false;
        else {
            const auto low=ohm-tolerance.toDouble(), high=ohm+tolerance.toDouble();
            worst = std::max(worst,1000*bias.maximumVoltage/(bias.minimumPullup+low));
            const auto powerAt = std::clamp(bias.minimumPullup,low,high);
            worstPower = std::max(worstPower,divider(bias.maximumVoltage,bias.minimumPullup,powerAt)->sensorMw);
        }
        return true;
    };
    if (!samples.empty()) {
        for (const auto &sample : samples) {
            if (!std::isfinite(sample.celsius) || !positive(sample.dwellSeconds))
                return blocked(Tr::tr("Temperature and dwell must be finite. Dwell must be positive."));
            const auto point = std::find_if(points.begin(), points.end(), [&](const auto &p) {
                return std::abs(p.toObject().value(u"c").toDouble() - sample.celsius) < 1e-6;
            });
            if (point == points.end()) return blocked(Tr::tr("No exact sample at %1 °C. Interpolation and extrapolation are disabled.").arg(sample.celsius));
            if (!evaluate(point->toObject(), sample.dwellSeconds)) return blocked(Tr::tr("Invalid sample."));
        }
    } else if (equalWeight) {
        for (const auto &point : points)
            if (!evaluate(point.toObject(), 1)) return blocked(Tr::tr("Invalid sample."));
    }
    if (weight > 0) {
        if (sensor.value(u"status").toString() != u"hold") result.averageMa = total / weight;
        result.highestSampleMa = highest;
        result.powerMw = maxPower;
        if (completeTolerance) {
            result.toleranceMa = worst;
            result.worstPowerMw = worstPower;
        }
        const auto heating = numeric(sensor,u"maximumPowerMw");
        if (heating && std::max(worstPower,maxPower)>*heating)
            result.notes << Tr::tr("Sensor dissipation exceeds the documented %1 mW limit.").arg(*heating);
        else if (!heating) result.notes << Tr::tr("Self-heating limit unknown.");
        if (ceiling && std::max(highest, worst) > *ceiling) {
            result.excitationExceeded = true;
            result.notes << Tr::tr("Measurement current exceeds the %1 mA excitation ceiling.").arg(*ceiling);
        }
    }
    if (ceiling && *result.operatingMa > *ceiling)
        result.notes << Tr::tr("The circuit ceiling exceeds the %1 mA excitation limit. Check the actual operating range.").arg(*ceiling);
    if (sensor.value(u"status").toString() == u"hold")
        result.notes << Tr::tr("Held record. Only the confirmed circuit ceiling contributes to the budget.");
    if (points.isEmpty()) result.notes << Tr::tr("No qualified curve. Average and calibration remain unknown.");
    return result;
}

std::optional<double> coincidentMaximum(const std::vector<SensorCurrent> &channels)
{
    if (channels.empty()) return {};
    struct Change { double at, delta; };
    std::vector<Change> changes;
    double duration = -1;
    for (const auto &channel : channels) {
        if (channel.samples.empty() || channel.samples.size()!=channel.dwellSeconds.size() || channel.blocked) return {};
        double at=0, previous=0;
        for (size_t i=0;i<channel.samples.size();++i) {
            const auto current=channel.samples[i], dwell=channel.dwellSeconds[i];
            if (!positive(dwell) || !std::isfinite(current) || current<0) return {};
            changes.push_back({at,current-previous});
            previous=current;
            at+=dwell;
        }
        if (!std::isfinite(at) || (duration>=0 && std::abs(at-duration)>1e-7)) return {};
        duration=at;
    }
    std::sort(changes.begin(),changes.end(),[](const auto &a,const auto &b){return a.at<b.at;});
    double peak=0, total=0;
    for (size_t i=0;i<changes.size();) {
        const auto at=changes[i].at;
        do { total+=changes[i++].delta; } while (i<changes.size() && std::abs(changes[i].at-at)<1e-9);
        peak=std::max(peak,total);
    }
    return peak;
}

std::optional<double> independentMaximum(const std::vector<SensorCurrent> &channels)
{
    if (channels.empty()) return {};
    double sum = 0;
    for (const auto &channel : channels) {
        if (!channel.highestSampleMa || channel.blocked) return {};
        sum += *channel.highestSampleMa;
    }
    return sum;
}
QByteArray circuitFingerprint(const Harness &harness, const QString &connectorId)
{
    QJsonArray connections;
    const auto endpoint = [](const WireEnd &end) {
        if (const auto *pin = std::get_if<PinRef>(&end)) return pinKey(*pin);
        return wireEndItemId(end);
    };
    QHash<QString,QList<const Wire *>> edges;
    for (const auto &wire : harness.wires) {
        edges[endpoint(wire.endA)].append(&wire);
        edges[endpoint(wire.endB)].append(&wire);
    }
    QStringList queue;
    QSet<QString> nodes, connectedWires;
    for (const auto &connector : harness.connectors)
        if (connector.id == connectorId)
            for (const auto &pin : connector.pins) queue.append(pinKey({connector.id,pin.id}));
    for (qsizetype i=0;i<queue.size();++i) {
        const auto node = queue[i];
        if (nodes.contains(node)) continue;
        nodes.insert(node);
        for (const auto *wire : edges.value(node)) {
            connectedWires.insert(wire->id);
            queue.append(endpoint(wire->endA) == node ? endpoint(wire->endB) : endpoint(wire->endA));
        }
    }
    for (const auto &wire : harness.wires) {
        if (!connectedWires.contains(wire.id)) continue;
        connections.append(QJsonObject{{u"id"_s, wire.id}, {u"a"_s, endpoint(wire.endA)}, {u"b"_s, endpoint(wire.endB)},
            {u"gauge"_s, wire.gauge.value}, {u"system"_s, int(wire.gauge.system)}, {u"type"_s, wire.wireTypeId},
            {u"circuit"_s, wire.extra.value(u"electricalLoad")}});
    }
    for (const auto &connector : harness.connectors) {
        const auto attached = [&](const Pin &pin) { return nodes.contains(pinKey({connector.id,pin.id})); };
        if (connector.id != connectorId && std::none_of(connector.pins.begin(),connector.pins.end(),attached)) continue;
        if (connector.deviceMember) {
            const auto &device = *connector.deviceMember;
            connections.append(QJsonObject{{u"instance"_s,device.instanceId},{u"definition"_s,device.definitionId},
                {u"version"_s,device.definitionVersion},{u"revision"_s,device.sourceRevision},
                {u"source"_s,device.sourceUrl},{u"role"_s,device.role}});
        }
        connections.append(QJsonObject{{u"part"_s,connector.partNumber},{u"maker"_s,connector.manufacturer},
            {u"adapter"_s,connector.backshellPartNumber}});
        for (const auto &pin : connector.pins) {
            if (!attached(pin)) continue;
            connections.append(QJsonObject{{u"function"_s,pin.baseFunction},{u"id"_s,pin.id},{u"label"_s,pin.label},{u"terminal"_s,pin.terminalPartNumber},
                {u"mode"_s,pin.extra.value(u"selectedFunction")},{u"source"_s,pin.extra.value(u"supply151")},
                {u"seal"_s,pin.sealPartNumber}});
        }
    }
    return QCryptographicHash::hash(QJsonDocument(connections).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex();
}

QByteArray sensorPowerFingerprint(const Harness &harness, const QString &connectorId)
{
    // Exclude only explicitly identified signal conductors. A separate bias,
    // heater, power or return path is still part of the electrical review.
    Harness power = harness;
    std::erase_if(power.wires,[](const Wire &wire) {
        const auto load = wire.extra.value(u"electricalLoad").toObject();
        return load.value(u"role").toString()==u"signal" && load.value(u"signalOnly").toBool();
    });
    return circuitFingerprint(power,connectorId);
}

QJsonObject sensorProfile(const Connector &connector)
{
    const auto data = connector.extra.value(u"sensor151").toObject();
    const auto id = data.value(u"id").toString();
    if (!id.startsWith(u"user-")) return io::review::sensor(id);
    const auto local = data.value(u"localRecord").toObject();
    if (local.value(u"origin").toString()!=u"user" || local.value(u"id").toString()!=id
        || io::review::retiredOrder(local.value(u"brand").toString(),local.value(u"part").toString())) return {};
    return local;
}

Qualification sensorInterface(const Harness &harness,const Library &library,const Connector &connector)
{
    Qualification result;
    const auto config = connector.extra.value(u"sensor151").toObject();
    const auto sensor = sensorProfile(connector);
    if (sensor.isEmpty()) {
        result.check(Tr::tr("exact sensor and revision"),{});
        return result;
    }
    const auto type = config.value(u"interface").toString();
    const bool oxygen = sensor.contains(u"oxygen_type");
    const auto mate = sensor.value(u"mate").toString();
    if (oxygen) {
        result.check(Tr::tr("original calibrated connector"),type==u"calibrated" || type==u"downstream");
        result.check(Tr::tr("controller and LSU generation"),config.value(u"controller").toString().trimmed().isEmpty()
            ? std::nullopt : std::optional(config.value(u"controllerConfirmed").toBool()));
        if (type==u"downstream") result.check(Tr::tr("downstream adapter and mating order"),
            !mate.isEmpty() && !connector.partNumber.isEmpty() ? std::optional(mate==connector.partNumber) : std::nullopt);
    }
    const auto selected = config.value(u"lengthMm").toDouble();
    const auto length = sensor.value(u"wire_mm").toString().split(u'–');
    if (selected>0 && !length.first().isEmpty()) {
        const auto lo=length.first().toDouble(),hi=length.last().toDouble();
        result.check(Tr::tr("factory lead length"),lo>0 && hi>=lo ? std::optional(selected>=lo && selected<=hi) : std::nullopt);
    } else if (oxygen) result.check(Tr::tr("selected lead length"),{});
    if (type==u"housing") {
        const auto *housing=documentedConnector(library,connector);
        result.check(Tr::tr("exact housing"),housing ? std::optional(true) : std::nullopt);
        if (!mate.isEmpty() && !mate.contains(u"kit"))
            result.check(Tr::tr("documented mating order"),housing ? std::optional(housing->value(u"partNumber").toString()==mate) : std::nullopt);
        else result.check(Tr::tr("housing and mating interface"),{});
        result.check(Tr::tr("strain relief"),connector.strainReliefPartNumber.isEmpty() ? std::nullopt : std::optional(true));
    }
    if (type==u"kit" && sensor.value(u"part").toString()==u"HT-010610")
        result.check(Tr::tr("HT-031014 kit"),config.value(u"kit").toString()==u"HT-031014");
    if (type==u"kit" && sensor.value(u"part").toString()!=u"HT-010610")
        result.check(Tr::tr("kit contents and orientation"),{});
    const auto mapping=config.value(u"mapping").toObject();
    const auto terminals=sensor.value(u"SensorTerminals").toArray();
    QSet<QString> validTerminals;
    for (const auto &value:terminals) {
        const auto terminal=value.toObject();
        if (terminal.value(u"function").toString().compare(u"unused",Qt::CaseInsensitive)!=0)
            validTerminals.insert(terminal.value(u"terminal_or_wire").toString());
    }
    QSet<QString> cavities;
    for (auto it=mapping.begin();it!=mapping.end();++it) {
        const auto label=it.value().toString();
        if (!terminals.isEmpty() && !validTerminals.contains(it.key())) {
            result.check(Tr::tr("unknown terminal %1").arg(it.key()),false);
            continue;
        }
        const auto pin=std::find_if(connector.pins.begin(),connector.pins.end(),[&](const auto &p){return p.label==label;});
        if (pin==connector.pins.end() || pin->isCavityPlug || cavities.contains(label)) {
            result.check(Tr::tr("terminal %1 requires an available cavity %2").arg(it.key(),label),false);
            continue;
        }
        cavities.insert(label);
        if (type==u"housing" || type==u"downstream") {
            std::vector<const Wire *> wires;
            const WireEnd end=PinRef{connector.id,pin->id};
            for (const auto &wire : harness.wires)
                if (wire.endA==end || wire.endB==end) wires.push_back(&wire);
            const auto checks=qualifyCavity(library,connector,*pin,wires);
            result.pending+=checks.pending;
            result.failed+=checks.failed;
            result.warnings+=checks.warnings;
        }
    }
    for (const auto &value : terminals) {
        const auto terminal=value.toObject();
        if (terminal.value(u"function").toString().compare(u"unused",Qt::CaseInsensitive)==0) continue;
        const auto label=terminal.value(u"terminal_or_wire").toString();
        if (!mapping.contains(label)) result.check(Tr::tr("unmapped terminal %1").arg(label),{});
    }
    if (!terminals.isEmpty() && (type==u"housing" || type==u"downstream"))
        result.check(Tr::tr("cavity orientation"),config.value(u"orientationConfirmed").toBool() ? std::optional(true) : std::nullopt);
    result.failed.removeDuplicates();
    result.pending.removeDuplicates();
    return result;
}

QString sensorRevision(const QJsonObject &record)
{
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(record).toJson(QJsonDocument::Compact),
        QCryptographicHash::Sha256).toHex());
}

static bool sensorSourceCurrent(const Connector &connector, const Library *library)
{
    const auto data = connector.extra.value(u"sensor151").toObject();
    const auto sensor = sensorProfile(connector);
    if (sensor.isEmpty() || data.value(u"part") != sensor.value(u"part") || data.value(u"brand") != sensor.value(u"brand"))
        return false;
    if (sensor.value(u"origin").toString() != u"user") return true;
    // A saved snapshot establishes what was used, not whether the owner source is still current.
    if (!library) return false;
    const auto active = io::review::sensor(*library,data.value(u"id").toString());
    if (active == sensor) return true;
    return !active.isEmpty() && !active.value(u"locked").toBool() && !sensor.value(u"locked").toBool()
        && active.value(u"part") == sensor.value(u"part") && active.value(u"brand") == sensor.value(u"brand")
        && data.value(u"reviewedOverride").toString() == sensorRevision(active);
}

bool sensorConfigurationCurrent(const Harness &harness, const Connector &connector, const Library *library)
{
    const auto data = connector.extra.value(u"sensor151").toObject();
    return sensorSourceCurrent(connector,library)
        && data.value(u"circuit").toString().toLatin1() == circuitFingerprint(harness,connector.id);
}

SensorCurrent deviceCurrent(const SensorDevice &device, const Library *library)
{
    const auto &record = device.record;
    const auto &circuit = device.circuit;
    const auto id = record.value(u"id").toString();
    if (io::review::retired(id, record.value(u"brand").toString(), record.value(u"part").toString()))
        return blocked(Tr::tr("Retired sensor. Select a replacement."));
    if (library && !circuit.value(u"manual").toBool() && io::review::sensor(*library, id) != record)
        return blocked(Tr::tr("The sensor source has changed. Review its revision and confirm the circuit."));
    const auto s = circuit.value(u"bias").toObject();
    const Bias bias{s.value(u"voltage").toDouble(),s.value(u"maximumVoltage").toDouble(),
        s.value(u"pullup").toDouble(),s.value(u"minimumPullup").toDouble(),
        s.value(u"confirmed").toBool(),s.value(u"isolated").toBool(),false,false,
        s.value(u"cherry").toBool(),s.value(u"externalPullup").toBool(),s.value(u"separateBias").toBool(),
        s.value(u"externalVoltage").toDouble(),s.value(u"externalMaximumVoltage").toDouble()};
    std::vector<TemperatureSample> samples;
    for (const auto &item : circuit.value(u"samples").toArray()) {
        const auto sample = item.toObject();
        samples.push_back({sample.value(u"c").toDouble(), sample.value(u"seconds").toDouble()});
    }
    auto result = sensorCurrent(record, bias, samples, circuit.value(u"equalWeight").toBool());
    if (!result.blocked && result.operatingMa) {
        if (const auto average = numeric(circuit, u"averageMa")) result.averageMa = average;
        if (const auto startup = numeric(circuit, u"startupMa")) result.startupMa = startup;
        if (result.averageMa && *result.averageMa > *result.operatingMa)
            return blocked(Tr::tr("Average exceeds the running maximum."));
    }
    return result;
}

std::vector<Rail> traceRails(const Harness &harness, const Library *library)
{
    struct Source { QString key, pin; };
    QHash<QString, Source> sources;
    QHash<QString, Rail> rails;
    QHash<QString, const Connector *> connectors;
    for (const auto &connector : harness.connectors) {
        connectors.insert(connector.id, &connector);
        if (!connector.deviceMember) {
            for (const auto &pin : connector.pins) {
                const auto source = pin.extra.value(u"supply151").toObject();
                if (source.isEmpty()) continue;
                const auto group = source.value(u"group").toString().trimmed();
                const auto key = u"manual/"_s+connector.id+u'/' +(group.isEmpty() ? pin.id : group);
                auto &rail=rails[key];
                rail.terminals.push_back({connector.id,pin.id});
                rail.instance=connector.id;
                rail.source=connector.id;
                rail.group=group.isEmpty() ? pin.label : group;
                rail.name=connector.label+u' '+rail.group;
                const auto voltage=numeric(source,u"voltageV");
                const auto maximum=numeric(source,u"limitA");
                const auto reference=source.value(u"reference").toString().trimmed();
                const bool valid=voltage && maximum && !reference.isEmpty() && source.value(u"confirmed").toBool();
                if (!rail.pins.isEmpty() && (rail.voltage!=voltage || !maximum || !rail.limitMa
                    || *rail.limitMa!=*maximum*1000 || rail.sourceUrl!=reference)) {
                    rail.topologyConflict=true;
                    rail.issues << Tr::tr("Inconsistent manual supply specifications.");
                }
                rail.voltage=voltage;
                if (valid && !rail.topologyConflict) rail.limitMa=*maximum*1000;
                else rail.limitMa.reset();
                rail.sourceUrl=reference;
                rail.condition=Tr::tr("Owner-entered supply. Confirm the actual feed and return.");
                if (const auto peak=numeric(source,u"peakA")) rail.peakMa=*peak*1000;
                rail.peakSeconds=numeric(source,u"durationS");
                rail.reservePercent=source.value(u"reservePercent").toDouble();
                if (rail.reservePercent<0 || rail.reservePercent>=100) {
                    rail.issues << Tr::tr("Invalid reserve percentage.");
                    rail.limitMa.reset();
                }
                const auto label=connector.label+u'/' +pin.label;
                rail.pins << label;
                sources.insert(pinKey({connector.id,pin.id}),{key,label});
            }
            continue;
        }
        if (connector.deviceMember->instanceId.isEmpty()) continue;
        const auto &device = *connector.deviceMember;
        for (const auto &pin : connector.pins) {
            const auto rating = io::review::rating(device, pin.label, pin.baseFunction);
            const auto scope = rating.value(u"scope").toString();
            const auto mode = pin.extra.value(u"selectedFunction").toString();
            const auto function = mode.isEmpty() ? pin.baseFunction : mode;
            const bool sharedOutput = scope == u"channel continuous" && pin.baseFunction.contains(u" / ");
            if (sharedOutput && mode != u"Output "_s + rating.value(u"group_key").toString()) continue;
            if (rating.isEmpty() || (!sharedOutput && !mode.isEmpty() && mode != pin.baseFunction) ||
                (scope != u"channel continuous" && scope != u"shared 5V" && scope != u"input feed"
                 && !function.contains(u"+5V", Qt::CaseInsensitive))) continue;
            const auto group = rating.value(u"group_key").toString(pin.label);
            const auto key = device.instanceId + u'/' + device.definitionId + u'/' + group;
            auto &rail = rails[key];
            const auto limit = scope == u"sharing unconfirmed" || scope == u"conflict"
                ? std::optional<double>{} : numeric(rating, u"limit_A");
            if (!rail.pins.isEmpty() && (rail.limitMa.has_value() != limit.has_value()
                || (limit && *rail.limitMa != *limit * 1000))) {
                rail.topologyConflict = true;
                rail.issues << Tr::tr("Conflicting source constraints.");
                rail.limitMa.reset();
            } else if (limit && !rail.topologyConflict) rail.limitMa = *limit * 1000;
            rail.terminals.push_back({connector.id,pin.id});
            rail.instance = device.instanceId;
            rail.group = group;
            rail.source = connector.id;
            rail.name = device.instanceId + u' ' + group;
            rail.condition = rating.value(u"condition").toString();
            rail.sourceUrl = rating.value(u"source").toString();
            if (scope == u"shared 5V" || function.contains(u"+5V",Qt::CaseInsensitive)) rail.voltage = 5;
            if (const auto peak = numeric(rating,u"peak_A")) rail.peakMa = *peak * 1000;
            rail.peakSeconds = numeric(rating,u"peak_seconds");
            const auto label = connector.label + u'/' + pin.label;
            rail.pins << label;
            sources.insert(pinKey({connector.id,pin.id}), {key,label});
        }
    }
    const auto endpoint = [](const WireEnd &end) {
        if (const auto *pin = std::get_if<PinRef>(&end)) return pinKey(*pin);
        return wireEndItemId(end);
    };
    QHash<QString, QList<const Wire *>> edges;
    for (const auto &wire : harness.wires) {
        edges[endpoint(wire.endA)].append(&wire);
        edges[endpoint(wire.endB)].append(&wire);
    }
    QSet<QString> visited;
    QHash<QString,QHash<QString,QJsonObject>> counted;
    QHash<QString,QHash<QString,double>> branchCurrent, branchStartup;
    QHash<QString,QSet<QString>> returnUsers;
    QHash<QString,double> returnCurrent;
    QHash<QString,const Wire *> returnWires;
    QHash<QString,QSet<QString>> deviceReturns;
    for (const auto &wire : harness.wires) {
        const auto load = wire.extra.value(u"electricalLoad").toObject();
        if (load.value(u"role").toString()!=u"return") continue;
        returnWires.insert(wire.id,&wire);
        const auto sensor = load.value(u"sensorInstance").toString();
        if (!sensor.isEmpty()) deviceReturns[sensor].insert(wire.id);
    }
    QHash<QString,const SensorDevice *> sensors;
    QSet<QString> liveWires;
    for (const auto &wire : harness.wires) liveWires.insert(wire.id);
    for (const auto &device : harness.sensors) sensors.insert(device.id, &device);
    QSet<QString> assigned;
    for (auto start = sources.cbegin(); start != sources.cend(); ++start) {
        if (visited.contains(start.key()) || !edges.contains(start.key())) continue;
        QStringList queue{start.key()};
        QSet<QString> members, sourcesOnNet, seenWires;
        QHash<QString,QString> parent;
        QHash<QString,QString> incomingWire;
        QList<const Wire *> net;
        for (qsizetype i = 0; i < queue.size(); ++i) {
            const auto node = queue[i];
            if (members.contains(node)) continue;
            members.insert(node);
            visited.insert(node);
            if (sources.contains(node)) sourcesOnNet.insert(sources[node].key);
            for (const auto *wire : edges.value(node)) {
                if (seenWires.contains(wire->id)) continue;
                seenWires.insert(wire->id);
                net.append(wire);
                const auto next = endpoint(wire->endA) == node ? endpoint(wire->endB) : endpoint(wire->endA);
                if (!members.contains(next) && !incomingWire.contains(next)) {
                    parent[next] = node;
                    incomingWire[next] = wire->id;
                }
                queue.append(next);
            }
        }
        for (const auto &key : sourcesOnNet) {
            auto &rail = rails[key];
            if (sourcesOnNet.size() > 1 || net.size() >= members.size()) {
                rail.topologyConflict = true;
                rail.issues << (sourcesOnNet.size() > 1 ? Tr::tr("Independent sources joined.") : Tr::tr("Loop in supply path."));
            }
            for (const auto *wire : net) {
                rail.wireIds << wire->id;
                const auto load = wire->extra.value(u"electricalLoad").toObject();
                const auto role=load.value(u"role").toString();
                if ((load.value(u"signalOnly").toBool() && role!=u"bias") || role==u"return") continue;
                std::optional<double> steady, average, startup;
                QString physicalId = load.value(u"physicalLoadId").toString(wire->id);
                bool sensorAttached = false;
                QString displayName = wire->name.isEmpty() ? wire->circuitId : wire->name;
                QString origin = Tr::tr("Wire");
                const auto deviceId = load.value(u"sensorInstance").toString();
                if (const auto *device = sensors.value(deviceId)) {
                    sensorAttached = true;
                    assigned.insert(deviceId + u'/' + role);
                    physicalId = deviceId + u'/' + role;
                    displayName = device->label + u' ' + device->name;
                    origin = device->record.value(u"part").toString();
                    const auto estimate = deviceCurrent(*device, library);
                    const auto bias = device->circuit.value(u"bias").toObject();
                    const auto voltage = bias.value(role == u"bias" ? u"externalVoltage" : u"voltage").toDouble();
                    if (role == u"heater") steady = numeric(device->circuit,u"heaterMa");
                    else if (role == u"bias") steady = estimate.pullupMa;
                    else {
                        steady = estimate.operatingMa;
                        average = estimate.averageMa;
                        startup = estimate.startupMa;
                    }
                    if (role != u"heater" && rail.voltage && *rail.voltage != voltage) {
                        steady.reset(); average.reset(); startup.reset();
                        rail.issues << Tr::tr("Sensor supply differs from source voltage.");
                    }
                    for (const auto &item : device->circuit.value(u"paths").toArray()) {
                        const auto path = item.toObject();
                        if (liveWires.contains(path.value(u"wire").toString())) continue;
                        const auto missing = path.value(u"role").toString();
                        rail.issues << Tr::tr("%1 · disconnected %2 (%3)").arg(device->label,missing,
                            path.value(u"terminal").toString());
                        if (missing == u"return" || missing == u"supply") rail.topologyConflict = true;
                    }
                    if (!device->circuit.value(u"mapped").toBool())
                        rail.issues << Tr::tr("%1 mapping pending. Review the connection.").arg(device->label);
                    rail.issues << estimate.notes;
                }
                for (const auto *end : {&wire->endA, &wire->endB}) {
                    const auto *pin = std::get_if<PinRef>(end);
                    if (!pin) continue;
                    const auto *connector = connectors.value(pin->connectorId);
                    if (sensorAttached || !connector || !connector->extra.contains(u"sensor151")) continue;
                    const auto sensor = connector->extra.value(u"sensor151").toObject();
                    const auto map = sensor.value(u"mapping").toObject();
                    const auto pinLabel = std::find_if(connector->pins.begin(),connector->pins.end(),
                        [&](const Pin &p){ return p.id == pin->pinId; });
                    if (pinLabel == connector->pins.end()) continue;
                    const auto supply = sensor.value(u"feed").toString();
                    const auto signal = sensor.value(u"signalFeed").toString();
                    const bool biasPath = !signal.isEmpty() && map.value(signal).toString()==pinLabel->label
                        && sensor.value(u"bias").toObject().value(u"separateBias").toBool();
                    if (role==u"heater" || role==u"motor" || role==u"return") continue;
                    if (!biasPath && !supply.isEmpty() && map.value(supply).toString()!=pinLabel->label) continue;
                    physicalId = connector->id+(biasPath ? u"/bias"_s : QString());
                    sensorAttached = true;
                    displayName = connector->label + u' ' + sensor.value(u"part").toString();
                    origin = Tr::tr("Connector sensor");
                    if (!biasPath && (supply.isEmpty() || map.value(supply).toString().isEmpty())) {
                        rail.issues << Tr::tr("Confirm the sensor supply terminal and cavity mapping.");
                        break;
                    }
                    if (!sensorConfigurationCurrent(harness,*connector,library)) {
                        const auto proof = sensor.value(u"powerCircuit").toString().toLatin1();
                        if (proof.isEmpty() || sensor.value(u"bias").toObject().value(u"separateBias").toBool()
                            || !sensorSourceCurrent(*connector,library)
                            || proof != sensorPowerFingerprint(harness,connector->id)) {
                            rail.issues << Tr::tr("Sensor %1 requires replacement or circuit confirmation.").arg(connector->label);
                            break;
                        }
                        rail.issues << Tr::tr("Sensor %1 signal routing changed or disconnected. Review the terminal map.").arg(connector->label);
                        rail.topologyConflict = true;
                    }
                    const auto profile = sensorProfile(*connector);
                    const auto settings = sensor.value(u"bias").toObject();
                    Bias bias{settings.value(u"voltage").toDouble(),settings.value(u"maximumVoltage").toDouble(),
                        settings.value(u"pullup").toDouble(),settings.value(u"minimumPullup").toDouble(),
                        settings.value(u"confirmed").toBool(),settings.value(u"isolated").toBool(),
                        settings.value(u"shared").toBool(),settings.value(u"parallel").toBool(),
                        settings.value(u"cherry").toBool(),settings.value(u"externalPullup").toBool(),
                        settings.value(u"separateBias").toBool(),settings.value(u"externalVoltage").toDouble(),
                        settings.value(u"externalMaximumVoltage").toDouble()};
                    const auto estimate = sensorCurrent(profile,bias);
                    steady = biasPath ? estimate.pullupMa : estimate.operatingMa;
                    if (!biasPath) {
                        average=estimate.averageMa;
                        startup=estimate.startupMa;
                    }
                    if (biasPath && !positive(bias.externalVoltage)) steady.reset();
                    if (!biasPath && bias.externalPullup && bias.separateBias &&
                        (signal.isEmpty() || map.value(signal).toString().isEmpty() || signal == supply)) {
                        rail.issues << Tr::tr("Separate pull-up rail requires a distinct signal terminal and a confirmed supply.");
                        steady.reset();
                    }
                    if (rail.voltage && *rail.voltage != (biasPath ? bias.externalVoltage : bias.voltage)) {
                        rail.issues << Tr::tr("Sensor supply differs from source voltage.");
                        steady.reset();
                    }
                    if (!steady) {
                        average.reset();
                        startup.reset();
                    }
                    rail.issues << estimate.notes;
                    break;
                }
                if (!sensorAttached) {
                    // Only an unannotated leaf is an unknown consumer. A trunk feeding a
                    // splice carries its branch totals and must not be counted again.
                    if (!load.contains(u"runningA") && !load.contains(u"averageA") && !load.contains(u"startingA")) {
                        const auto leaf = [&](const WireEnd &end) {
                            const auto node = endpoint(end);
                            return !sources.contains(node) && edges.value(node).size() == 1;
                        };
                        if (!leaf(wire->endA) && !leaf(wire->endB)) continue;
                    }
                    const auto amps = [&](QStringView field) -> std::optional<double> {
                        const auto value = load.value(field).toDouble(-1);
                        if (!std::isfinite(value) || value < 0) return {};
                        return 1000 * value;
                    };
                    steady = amps(u"runningA");
                    average = amps(u"averageA");
                    startup = amps(u"startingA");
                    const auto standby = amps(u"standbyA");
                    const auto duty = load.value(u"dutyPercent").toDouble(-1);
                    if (!average && steady && standby && duty >= 0 && duty <= 100) {
                        average = (*steady * duty + *standby * (100-duty)) / 100;
                        rail.issues << Tr::tr("Duty-weighted average assumes running and standby states.");
                    }
                    if (steady && average && *average > *steady)
                        rail.issues << Tr::tr("Average exceeds the stated continuous maximum.");
                    if (steady && standby && *standby > *steady)
                        rail.issues << Tr::tr("Standby exceeds the stated continuous maximum.");
                    const auto count = load.value(u"count").toDouble(1);
                    if (count < 1 || count > 1000000 || std::floor(count) != count) {
                        rail.issues << Tr::tr("Invalid load count.");
                        steady.reset();
                        average.reset();
                        startup.reset();
                    } else {
                        if (steady) *steady *= count;
                        if (average) *average *= count;
                        if (startup) *startup *= count;
                    }
                    if (rail.voltage && numeric(load,u"voltageV") && *numeric(load,u"voltageV") != *rail.voltage)
                        rail.issues << Tr::tr("Load voltage differs from the source voltage.");
                    if (startup && rail.peakMa && *startup > *rail.peakMa)
                        rail.issues << Tr::tr("Startup exceeds peak reference.");
                    if (startup && rail.peakSeconds && numeric(load,u"startingDurationS")
                        && *numeric(load,u"startingDurationS") > *rail.peakSeconds)
                        rail.issues << Tr::tr("Startup exceeds peak duration.");
                }
                if (physicalId.isEmpty()) physicalId = wire->id;
                const auto values = QJsonObject{{u"running"_s,steady.value_or(-1)},{u"average"_s,average.value_or(-1)},
                    {u"startup"_s,startup.value_or(-1)}};
                if (counted[key].contains(physicalId)) {
                    if (counted[key].value(physicalId)!=values) {
                        rail.issues << Tr::tr("Conflicting values for a shared physical load.");
                        rail.topologyConflict=true;
                    }
                    continue;
                }
                counted[key].insert(physicalId,values);
                QString pin;
                auto from = endpoint(wire->endA);
                if (incomingWire.value(from) != wire->id) from = endpoint(wire->endB);
                while (incomingWire.contains(from)) from = parent.value(from);
                pin = sources.value(from).pin;
                rail.loads.push_back({deviceId.isEmpty() ? physicalId : deviceId, displayName, role, pin,
                    wire->id, origin, steady, average, startup, numeric(load,u"startingDurationS"),
                    std::max(1,load.value(u"count").toInt(1))});
                const auto returnId=load.value(u"returnPathId").toString();
                if (!returnId.isEmpty()) {
                    if (!returnWires.contains(returnId) || seenWires.contains(returnId)) {
                        rail.issues << Tr::tr("Missing return path or return connected to the supply.");
                        rail.topologyConflict=true;
                    } else {
                        returnUsers[returnId].insert(key);
                        if (steady) returnCurrent[returnId]+=*steady;
                        else rail.issues << Tr::tr("Return demand incomplete.");
                    }
                }
                if ((steady || startup) && !rail.topologyConflict) {
                    auto node=endpoint(wire->endA);
                    if (incomingWire.value(node)!=wire->id) node=endpoint(wire->endB);
                    while (incomingWire.contains(node)) {
                        if (steady) branchCurrent[key][incomingWire.value(node)]+=*steady;
                        if (startup) branchStartup[key][incomingWire.value(node)]+=*startup;
                        node=parent.value(node);
                    }
                }
                if (steady) rail.sustainedMa += *steady;
                else ++rail.unknownSustained;
                if (average) rail.averageMa += *average;
                else ++rail.unknownAverage;
                if (startup) rail.startupMa += *startup;
                else ++rail.unknownStartup;
            }

        }
    }
    for (const auto &wire : harness.wires) {
        if (visited.contains(endpoint(wire.endA)) || visited.contains(endpoint(wire.endB))) continue;
        const auto load=wire.extra.value(u"electricalLoad").toObject();
        if (load.isEmpty() || load.value(u"signalOnly").toBool() || load.value(u"role").toString()==u"return") continue;
        if (load.contains(u"sensorInstance")) continue;
        auto &rail=rails[u"unassigned/"_s+wire.id];
        rail.name=Tr::tr("Unknown supply · %1").arg(wire.circuitId.isEmpty() ? wire.id : wire.circuitId);
        rail.wireIds << wire.id;
        rail.issues << Tr::tr("No confirmed upstream source.");
        if (const auto running=numeric(load,u"runningA")) rail.sustainedMa=*running*1000;
        else rail.unknownSustained=1;
        rail.unknownAverage=rail.unknownStartup=1;
        rail.loads.push_back({wire.id,wire.name,load.value(u"role").toString(),{},wire.id,
            Tr::tr("Unassigned"),numeric(load,u"runningA") ? std::optional(rail.sustainedMa) : std::nullopt});
    }
    for (const auto &device : harness.sensors) {
        const auto &circuit = device.circuit;
        const auto estimate = deviceCurrent(device, library);
        const auto manual = circuit.value(u"manual").toBool();
        const auto pin = circuit.value(u"source").toString();
        const auto source = sources.value(pin);
        const auto bias = circuit.value(u"bias").toObject();
        const auto auxiliary = [&](const QString &role, const QString &field, std::optional<double> current) {
            if (assigned.contains(device.id+u'/' + role)) return;
            const auto feed = sources.value(circuit.value(field).toString());
            auto &rail = rails[feed.key.isEmpty() ? u"unassigned"_s : feed.key];
            if (feed.key.isEmpty()) {
                rail.name = Tr::tr("Unassigned");
                rail.issues << Tr::tr("No confirmed upstream source.");
            }
            if (role==u"bias" && rail.voltage && *rail.voltage!=bias.value(u"externalVoltage").toDouble()) {
                rail.issues << Tr::tr("Separate pull-up voltage differs from source voltage.");
                current.reset();
            }
            if (current) rail.sustainedMa += *current;
            else ++rail.unknownSustained;
            ++rail.unknownAverage;
            ++rail.unknownStartup;
            rail.loads.push_back({device.id,device.label+u' '+device.name,role,feed.pin,{},
                device.record.value(u"part").toString(),current});
            rail.issues << estimate.notes;
        };
        if (bias.value(u"separateBias").toBool())
            auxiliary(u"bias"_s,u"biasSource"_s,estimate.pullupMa);
        if (device.record.contains(u"heater_W"))
            auxiliary(u"heater"_s,u"heaterSource"_s,numeric(circuit,u"heaterMa"));
        if (!manual && assigned.contains(device.id + u"/supply"_s)) continue;
        auto &rail = rails[manual && !source.key.isEmpty() ? source.key : u"unassigned"_s];
        if (rail.source.isEmpty()) {
            rail.name = Tr::tr("Unassigned");
            rail.issues << Tr::tr("No confirmed upstream source.");
        }
        auto running = estimate.operatingMa;
        if (manual && rail.voltage && *rail.voltage != circuit.value(u"bias").toObject().value(u"voltage").toDouble()) {
            rail.issues << Tr::tr("Manual load voltage differs from supply.");
            running.reset();
        }
        if (running) rail.sustainedMa += *running;
        else ++rail.unknownSustained;
        if (estimate.averageMa) rail.averageMa += *estimate.averageMa;
        else ++rail.unknownAverage;
        if (estimate.startupMa) rail.startupMa += *estimate.startupMa;
        else ++rail.unknownStartup;
        rail.loads.push_back({device.id,device.label + u' ' + device.name,u"supply"_s,source.pin,{},
            manual ? Tr::tr("Manual load") : device.record.value(u"part").toString(),running,
            estimate.averageMa,estimate.startupMa,numeric(circuit,u"durationS")});
        rail.issues << estimate.notes;
    }
    // A return may carry loads from independent sources. Sum its physical
    // demand once and report the same constraint to every associated rail.
    for (auto it=returnUsers.begin();it!=returnUsers.end();++it) {
        const auto *path=returnWires.value(it.key());
        const auto data=path->extra.value(u"electricalLoad").toObject();
        const auto maximum=numeric(data,u"returnLimitA");
        const auto name=path->circuitId.isEmpty() ? path->id : path->circuitId;
        const auto demand=returnCurrent.value(it.key());
        for (const auto &key : it.value()) {
            auto &rail=rails[key];
            const auto sensor = data.value(u"sensorInstance").toString();
            if (!sensor.isEmpty() && deviceReturns.value(sensor).size()>1) {
                rail.topologyConflict=true;
                rail.issues << Tr::tr("%1 · Ambiguous return. Multiple return conductors are assigned to the same sensor. Confirm each path.").arg(name);
            }
            rail.issues << Tr::tr("%1 · Shared return subtotal %2 mA.").arg(name,number(demand));
            if (!maximum) rail.issues << Tr::tr("Return limit unknown.");
            else if (demand>*maximum*1000) {
                rail.branchOverload=true;
                rail.issues << Tr::tr("%1 · Return exceeds %2 A.").arg(name).arg(*maximum);
            }
            if (!data.value(u"returnConfirmed").toBool()) rail.issues << Tr::tr("Return or ground path unconfirmed.");
        }
    }
    std::vector<Rail> result;
    for (auto it=rails.begin();it!=rails.end();++it) {
        auto &rail=it.value();
        rail.effectiveLimitMa=rail.limitMa;
        if (rail.limitMa) rail.limitingConstraint=Tr::tr("Source");
        if (rail.effectiveLimitMa && rail.reservePercent>0 && rail.reservePercent<100)
            *rail.effectiveLimitMa*=1-rail.reservePercent/100;
        for (const auto &wire : harness.wires) {
            if (!rail.wireIds.contains(wire.id)) continue;
            const auto load=wire.extra.value(u"electricalLoad").toObject();
            const auto demand=branchCurrent.value(it.key()).value(wire.id);
            const auto branch=wire.circuitId.isEmpty() ? wire.id : wire.circuitId;
            const std::vector<std::pair<QString,QString>> limits{
                {u"wireLimitA"_s,Tr::tr("Wire")},{u"contactLimitA"_s,Tr::tr("Contact")},
                {u"thermalLimitA"_s,Tr::tr("Connector heat")},{u"feedLimitA"_s,Tr::tr("Feed")},
                {u"driverLimitA"_s,Tr::tr("Driver")},{u"fuseLimitA"_s,Tr::tr("Fuse")},
                {u"returnLimitA"_s,Tr::tr("Return")}};
            std::optional<double> minimum;
            QString reason;
            for (const auto &[field,label] : limits) {
                const auto limit=numeric(load,field);
                if (!limit) continue;
                if (!minimum || *limit*1000<*minimum) {
                    minimum=*limit*1000;
                    reason=label;
                }
                if (demand>*limit*1000) {
                    rail.branchOverload=true;
                    rail.issues << Tr::tr("%1 · %2 exceeds %3 A.").arg(branch,label).arg(*limit);
                }
            }
            if (minimum) {
                rail.issues << Tr::tr("%1 · %2 limits branch to %3 mA. Running %4 mA.").arg(branch,reason,number(*minimum),number(demand));
                if (demand==rail.sustainedMa && (!rail.effectiveLimitMa || *minimum<*rail.effectiveLimitMa)) {
                    rail.effectiveLimitMa=minimum;
                    rail.limitingConstraint=reason;
                }
            }
            const auto resistance=numeric(load,u"loopResistanceOhm"), maximumDrop=numeric(load,u"maximumDropV");
            if (resistance) {
                const auto drop=demand/1000 * *resistance;
                rail.issues << Tr::tr("%1 · voltage drop %2 V.").arg(branch,number(drop));
                if (maximumDrop && drop>*maximumDrop) {
                    rail.branchOverload=true;
                    rail.issues << Tr::tr("Voltage drop exceeds %1 V.").arg(*maximumDrop);
                }
            }
            if (load.value(u"returnConfirmed").isBool() && !load.value(u"returnConfirmed").toBool())
                rail.issues << Tr::tr("Return or ground path unconfirmed.");
            checkFusePulse(rail,load,branch,branchStartup.value(it.key()).value(wire.id));
            const auto pulse=numeric(load,u"startingDurationS"), period=numeric(load,u"pulsePeriodS");
            if (pulse && period && *period<*pulse) {
                rail.issues << Tr::tr("Pulse duration exceeds repetition interval.");
                rail.branchOverload=true;
            }
            if (period && rail.peakMa && numeric(load,u"startingA") && !numeric(load,u"minimumPulseIntervalS"))
                rail.issues << Tr::tr("Peak repetition limit unknown.");
            if (period && numeric(load,u"minimumPulseIntervalS") && *period<*numeric(load,u"minimumPulseIntervalS")) {
                rail.issues << Tr::tr("Pulse repetition exceeds the stated limit.");
                rail.branchOverload=true;
            }
        }
        rail.wireIds.removeDuplicates();
        rail.key = it.key();
        rail.branchMa = branchCurrent.value(it.key());
        rail.issues.removeDuplicates();
        rail.pins.sort();
        rail.wireIds.sort();
        rail.overload = rail.branchOverload || (rail.effectiveLimitMa && rail.sustainedMa > *rail.effectiveLimitMa);
        if (rail.peakMa && rail.startupMa > *rail.peakMa)
            rail.issues << Tr::tr("Coincident startup exceeds the peak reference.");
        result.push_back(rail);
    }
    std::sort(result.begin(),result.end(),[](const auto &a,const auto &b){
        return std::tie(a.instance,a.group,a.key) < std::tie(b.instance,b.group,b.key);
    });
    return result;
}

QString railSummary(const Rail &rail)
{
    QStringList result{rail.pins.join(u", "_s)};
    if (rail.voltage) result << Tr::tr("%1 V").arg(*rail.voltage);
    result << Tr::tr("Running %1 mA (%2 unknown)").arg(number(rail.sustainedMa)).arg(rail.unknownSustained);
    if (rail.limitMa && (rail.unknownSustained || rail.topologyConflict) && rail.sustainedMa <= *rail.limitMa) {
        result << Tr::tr("Limit %1 mA · Remaining capacity unknown").arg(number(*rail.limitMa));
    } else if (rail.limitMa) {
        const auto margin = *rail.limitMa - rail.sustainedMa;
        result << Tr::tr("Limit %1 mA · %2 mA %3 · %4%").arg(number(*rail.limitMa), number(std::abs(margin)),
            margin < 0 ? Tr::tr("over") : Tr::tr("remaining"), number(100 * rail.sustainedMa / *rail.limitMa));
    } else result << Tr::tr("Limit unknown");
    if (rail.effectiveLimitMa && rail.effectiveLimitMa!=rail.limitMa)
        result << Tr::tr("Effective limit %1 mA · %2").arg(number(*rail.effectiveLimitMa),rail.limitingConstraint);
    if (rail.reservePercent>0) result << Tr::tr("Reserve %1%").arg(number(rail.reservePercent));
    if (rail.peakMa) result << Tr::tr("Peak %1 mA").arg(number(*rail.peakMa));
    if (rail.peakSeconds) result << Tr::tr("Peak duration %1 s").arg(*rail.peakSeconds);
    result << Tr::tr("Average subtotal %1 mA (%2 unknown) · Startup subtotal %3 mA (%4 unknown)")
        .arg(number(rail.averageMa)).arg(rail.unknownAverage).arg(number(rail.startupMa)).arg(rail.unknownStartup);
    if (rail.unknownSustained || rail.unknownAverage || rail.unknownStartup || !rail.limitMa || rail.topologyConflict
        || rail.branchOverload)
        result << Tr::tr("Incomplete budget");
    if (!rail.condition.isEmpty()) result << rail.condition;
    result << rail.issues;
    return result.join(u" · "_s);
}

QByteArray railReport(const Harness &harness, const Library *library)
{
    QByteArray output = "Instance,Rail,Terminals,Wire IDs,Running mA,Unknown running,Average mA,Unknown average,Startup mA,Unknown startup,Limit mA,Peak mA,Peak seconds,Status,Source\r\n";
    const auto quote = [](QString value) { return u'"' + value.replace(u"\""_s,u"\"\""_s) + u'"'; };
    for (const auto &rail : traceRails(harness,library)) {
        const auto optional = [](const std::optional<double> &v) { return v ? number(*v) : QString(); };
        const QStringList row{rail.instance,rail.name,rail.pins.join(u" / "_s),rail.wireIds.join(u" / "_s),number(rail.sustainedMa),
            QString::number(rail.unknownSustained),number(rail.averageMa),QString::number(rail.unknownAverage),
            number(rail.startupMa),QString::number(rail.unknownStartup),optional(rail.limitMa),optional(rail.peakMa),optional(rail.peakSeconds),
            railSummary(rail),rail.sourceUrl};
        QStringList cells;
        for (const auto &cell : row) cells << quote(cell);
        output += cells.join(u',' ).toUtf8() + "\r\n";
    }
    return output;
}

} // namespace tbh::calc
