// SPDX-License-Identifier: GPL-3.0-or-later
#include "commands/SensorCommands.h"
#include "commands/EntityCommands.h"
#include "calc/Amperage.h"
#include "io/Review151.h"
#include "model/Queries.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QSet>
#include <algorithm>

namespace tbh::app {
namespace {
using namespace Qt::StringLiterals;
class Tr { Q_DECLARE_TR_FUNCTIONS(tbh::app::SensorCommands) };

bool owned(const Wire &wire, const QString &id)
{
    return wire.extra.value(u"electricalLoad").toObject().value(u"sensorInstance").toString() == id;
}

void removeConnections(HarnessModel *model, const SensorDevice &device, const QSet<QString> &kept,
                       QUndoCommand *command, const QString &retainedPlug = {})
{
    const auto &h = model->harness();
    QSet<QString> removed;
    // Each removal remembers its original index. Remove from the end so undo
    // inserts every conductor at its original index, even with unrelated wires.
    for (auto it=h.wires.rbegin();it!=h.wires.rend();++it) {
        const auto &wire = *it;
        if (!owned(wire,device.id) || kept.contains(wire.id)) continue;
        removed.insert(wire.id);
        new RemoveEntityCommand<Wire>(model,wire.id,{},command);
    }
    for (auto it=h.freeEnds.rbegin();it!=h.freeEnds.rend();++it) {
        const auto &end = *it;
        if (end.extra.value(u"sensorInstance").toString() != device.id) continue;
        const auto wires = wiresOnFreeEnd(h,end.id);
        if (std::all_of(wires.begin(),wires.end(),[&](const auto &id){return removed.contains(id);}))
            new RemoveEntityCommand<FreeEnd>(model,end.id,{},command);
    }
    // A revision can replace all conductors while keeping their physical housing.
    if (device.connectorId == retainedPlug) return;
    const auto *plug = model->find<Connector>(device.connectorId);
    if (!plug || plug->extra.value(u"createdForSensor").toString() != device.id) return;
    const auto wires = wiresOnConnector(h,plug->id);
    if (std::any_of(wires.begin(),wires.end(),[&](const auto &id){return !removed.contains(id);})) return;
    if (std::any_of(h.sensors.begin(),h.sensors.end(),[&](const auto &s){
        return s.id != device.id && s.connectorId == plug->id;
    })) return;
    if (std::any_of(h.layoutNodes.begin(),h.layoutNodes.end(),[&](const auto &n){return n.refId == plug->id;})) return;
    new RemoveEntityCommand<Connector>(model,plug->id,{},command);
}
}

QString sensorDesignator(const Harness &h, const QString &prefix)
{
    QSet<QString> taken;
    for (const auto &device : h.sensors) taken.insert(device.label.toCaseFolded());
    for (const auto &c : h.connectors) taken.insert(c.label.toCaseFolded());
    for (const auto &s : h.splices) taken.insert(s.label.toCaseFolded());
    for (int i=1;;++i) {
        const auto label = prefix + QString::number(i);
        if (!taken.contains(label.toCaseFolded())) return label;
    }
}

std::unique_ptr<QUndoCommand> removeSensor(HarnessModel *model, const QString &id)
{
    const auto *device = model->find<SensorDevice>(id);
    if (!device) return {};
    auto command = std::make_unique<QUndoCommand>(Tr::tr("Delete sensor"));
    removeConnections(model,*device,{},command.get());
    new RemoveEntityCommand<SensorDevice>(model,id,{},command.get());
    return command;
}

std::unique_ptr<QUndoCommand> sensorCommand(HarnessModel *model, SensorPlan plan, QString &error)
{
    error.clear();
    auto &device = plan.device;
    const auto &h = model->harness();
    const auto *old = model->find<SensorDevice>(device.id);
    const auto &record = device.record;
    auto &circuit = device.circuit;
    const bool manual = circuit.value(u"manual").toBool();
    const auto part = record.value(u"part").toString();
    const auto id = record.value(u"id").toString();
    if (device.id.isEmpty() || device.label.isEmpty() || record.isEmpty() ||
        io::review::retired(id,record.value(u"brand").toString(),part) ||
        (!manual && io::review::sensor(model->library(),id) != record)) {
        error = Tr::tr("Select an available sensor and review the current source before committing.");
        return {};
    }
    if (record.value(u"status").toString() == u"hold" && record.value(u"origin").toString() != u"user" && !old) {
        error = Tr::tr("Held records are available for comparison only.");
        return {};
    }
    if (old && old->circuit.value(u"locked").toBool()) {
        error = Tr::tr("This sensor is locked.");
        return {};
    }
    auto command = std::make_unique<QUndoCommand>(old ? Tr::tr("Edit sensor") : Tr::tr("Add sensor"));
    if (old && old->circuit.value(u"manual").toBool() != manual) {
        error = Tr::tr("Choose a new instance when changing between a manual load and a physical sensor.");
        return {};
    }
    if (manual) {
        if (old) new UpdateEntityCommand<SensorDevice>(model,device,{},command.get());
        else new AddEntityCommand<SensorDevice>(model,device,{}, {}, command.get());
        return command;
    }
    if (plan.plug) {
        auto &plug = *plan.plug;
        if (model->find<Connector>(plug.id) || plug.pins.empty() || std::any_of(plug.pins.begin(),plug.pins.end(),
                [](const Pin &pin){return pin.extra.contains(u"supply151");})) {
            error = Tr::tr("Choose an unused verified plug.");
            return {};
        }
        plug.extra[u"createdForSensor"] = device.id;
        device.connectorId = plug.id;
        SchematicPlacement placement;
        placement.sheetId = plan.sheet;
        placement.position = plan.position - QPointF(400,0);
        new AddEntityCommand<Connector>(model,plug,{{plug.id,placement}}, {},command.get());
    }
    const auto *plug = plan.plug ? &*plan.plug : model->find<Connector>(device.connectorId);
    const auto exactMate = record.value(u"mate").toString().trimmed();
    if (plug && !exactMate.isEmpty() && !exactMate.contains(u'/') && !exactMate.contains(u'|') &&
        !exactMate.contains(u',') && !plug->partNumber.isEmpty() && exactMate != plug->partNumber) {
        error=Tr::tr("This device lists %1. Check the housing and mating key before connecting %2.")
            .arg(exactMate,plug->partNumber);
        return {};
    }
    const auto legacy = circuit.value(u"legacyConnector").toString();
    if (plug && legacy == plug->id && plug->extra.contains(u"sensor151")) {
        const auto previous = plug->extra.value(u"sensor151").toObject();
        if (previous.value(u"id") != record.value(u"id") || previous.value(u"locked").toBool()) {
            error = Tr::tr("Resolve the locked or mismatched legacy association first.");
            return {};
        }
        auto revised = *plug;
        revised.extra.remove(u"sensor151");
        new UpdateEntityCommand<Connector>(model,revised,{},command.get());
        circuit[u"legacySnapshot"] = previous;
        circuit.remove(u"legacyConnector");
    } else if (!device.connectorId.isEmpty() && (!plug || plug->extra.contains(u"sensor151"))) {
        error = Tr::tr("The plug is missing or already has a sensor. Edit the existing instance.");
        return {};
    }
    if (circuit.value(u"style").toString() == u"mate" && !plug)
        circuit[u"mapped"] = false;
    if (plug) {
        for (const auto &other : h.sensors) {
            if (other.id == device.id || other.connectorId != plug->id) continue;
            for (const auto &entry : other.circuit.value(u"paths").toArray()) {
                const auto reserved = entry.toObject().value(u"cavity").toString();
                if (reserved.isEmpty()) continue;
                for (const auto &candidate : circuit.value(u"paths").toArray())
                    if (candidate.toObject().value(u"cavity").toString() == reserved) {
                        error = Tr::tr("Cavity %1 is reserved for %2. Choose a different cavity.").arg(reserved,other.label);
                        return {};
                    }
            }
        }
    }
    auto paths = circuit.value(u"paths").toArray();
    const bool passive = record.value(u"budgetMode").toString()==u"divider" || record.value(u"supply").toString()==u"Passive divider";
    if (passive && paths.size()>2) {
        error = Tr::tr("A passive divider needs a biased input and a return. Remove the extra connection.");
        return {};
    }
    QSet<QString> cavities, terminals, destinations, kept;
    QString returnId;
    std::vector<Wire> wires;
    int next = nextCircuitNumber(h);
    for (int row=0;row<paths.size();++row) {
        auto path = paths[row].toObject();
        const auto role = path.value(u"role").toString();
        const auto terminal = path.value(u"terminal").toString();
        const auto cavity = path.value(u"cavity").toString();
        const auto controller = path.value(u"controller").toString();
        const auto pinId = path.value(u"pin").toString();
        const auto *source = model->find<Connector>(controller);
        const auto spliceId = path.value(u"splice").toString();
        const bool splice = !spliceId.isEmpty();
        const auto *existing = model->find<Wire>(path.value(u"wire").toString());
        if (terminal.isEmpty() || terminals.contains(terminal) ||
            (!cavity.isEmpty() && cavities.contains(cavity))) {
            error = Tr::tr("Each terminal and plug cavity must be unique. Check %1.").arg(terminal);
            return {};
        }
        terminals.insert(terminal);
        if (!cavity.isEmpty()) cavities.insert(cavity);
        const bool migrating = existing && plug && legacy == plug->id &&
            (wireEndItemId(existing->endA)==plug->id || wireEndItemId(existing->endB)==plug->id);
        if (existing && !migrating && !owned(*existing,device.id)) {
            error = Tr::tr("The selected conductor belongs to another device.");
            return {};
        }
        if (plug && !cavity.isEmpty() && std::none_of(plug->pins.begin(),plug->pins.end(),
            [&](const auto &p){return p.label == cavity && !p.isCavityPlug;})) {
            error = Tr::tr("Cavity %1 does not match this housing. Check case and keying.").arg(cavity);
            return {};
        }
        if ((!splice && (controller.isEmpty() || pinId.isEmpty())) || (plug && cavity.isEmpty())) {
            circuit[u"mapped"] = false;
            path.remove(u"wire");
            paths[row] = path;
            continue;
        }
        const auto key = controller + u'/' + pinId;
        if ((splice && !model->find<Splice>(spliceId)) || (!splice && (!source || source == plug ||
            destinations.contains(key) || std::none_of(source->pins.begin(),source->pins.end(),
                [&](const auto &p){return p.id == pinId && !p.isCavityPlug;})))) {
            error = Tr::tr("Choose a distinct, available controller terminal for %1.").arg(terminal);
            return {};
        }
        destinations.insert(key);
        const auto occupied = [&](const PinRef &ref) {
            return std::any_of(h.wires.begin(),h.wires.end(),[&](const auto &wire){
                return wire.id != (existing ? existing->id : QString()) && !owned(wire,device.id) &&
                    (wire.endA == WireEnd(ref) || wire.endB == WireEnd(ref));
            });
        };
        const PinRef destination{controller,pinId};
        if (!splice && occupied(destination)) {
            error = Tr::tr("The destination for %1 is occupied. Choose a free terminal or an existing splice.").arg(terminal);
            return {};
        }
        Wire wire;
        if (existing) wire = *existing;
        else {
            wire.id = newId();
            wire.circuitId = u"C%1"_s.arg(next++,3,10,QLatin1Char('0'));
            wire.gauge = {20,GaugeSystem::Awg};
            wire.baseColor = u"black"_s;
        }
        wire.endA = splice ? WireEnd(SpliceRef{spliceId}) : WireEnd(destination);
        if (!existing || wire.name.isEmpty()) wire.name = device.label + u' ' + terminal;
        if (plug) {
            const auto pin = std::find_if(plug->pins.begin(),plug->pins.end(),[&](const Pin &p){return p.label == cavity;});
            if (pin == plug->pins.end() || pin->isCavityPlug || occupied({plug->id,pin->id})) {
                error = Tr::tr("Cavity %1 is missing, plugged or occupied. Choose an unused exact label.").arg(cavity);
                return {};
            }
            wire.endB = PinRef{plug->id,pin->id};
            if (existing) {
                const auto *ref = std::get_if<FreeEndRef>(&existing->endB);
                const auto *end = ref ? model->find<FreeEnd>(ref->freeEndId) : nullptr;
                if (end && end->extra.value(u"sensorInstance").toString() == device.id &&
                    wiresOnFreeEnd(h,end->id).size() == 1)
                    new RemoveEntityCommand<FreeEnd>(model,end->id,{},command.get());
            }
        } else {
            FreeEnd end;
            const auto *ref = std::get_if<FreeEndRef>(&wire.endB);
            const auto *previous = ref ? model->find<FreeEnd>(ref->freeEndId) : nullptr;
            if (previous) end = *previous;
            else end.id = newId();
            end.label = wire.name;
            end.extra[u"sensorInstance"] = device.id;
            end.extra[u"terminalRow"] = row;
            wire.endB = FreeEndRef{end.id};
            if (previous) new UpdateEntityCommand<FreeEnd>(model,end,{},command.get());
            else {
                SchematicPlacement placement;
                placement.sheetId = plan.sheet;
                placement.position = plan.position + QPointF(0,57+22*row);
                new AddEntityCommand<FreeEnd>(model,end,{{end.id,placement}}, {},command.get());
            }
        }
        const bool lead = circuit.value(u"style").toString() == u"leads" && !path.value(u"extension").toBool();
        if (lead && path.value(u"lengthMm").toDouble() > 0) {
            wire.factory = true;
            wire.lengthOverrideMm = path.value(u"lengthMm").toDouble();
            if (!path.value(u"color").toString().isEmpty()) wire.baseColor = path.value(u"color").toString();
            wire.stripeColor = path.value(u"stripe").toString();
        } else if (existing && existing->factory && owned(*existing,device.id)) {
            wire.factory = false;
            wire.lengthOverrideMm.reset();
            wire.stripeColor.clear();
            wire.baseColor = u"black"_s;
        }
        if (lead && !wire.factory) {
            circuit[u"mapped"] = false;
            error = Tr::tr("The integral lead length is unknown. Confirm the supplied length before connecting %1.").arg(terminal);
            return {};
        }
        auto load = wire.extra.value(u"electricalLoad").toObject();
        load[u"sensorInstance"] = device.id;
        load[u"role"] = role;
        load[u"physicalLoadId"] = device.id + u'/' + role;
        load[u"signalOnly"] = role == u"signal";
        wire.extra[u"electricalLoad"] = load;
        path[u"wire"] = wire.id;
        paths[row] = path;
        if (role == u"return") returnId = wire.id;
        if (role == u"supply" && !splice) circuit[u"source"] = key;
        kept.insert(wire.id);
        wires.push_back(wire);
    }
    if (returnId.isEmpty() || paths.isEmpty()) circuit[u"mapped"] = false;
    circuit[u"revision"] = calc::sensorRevision(record);
    if (old && old->record != record) {
        auto history = circuit.value(u"previousRecords").toArray();
        history.append(old->record);
        circuit[u"previousRecords"] = history;
    }
    if (!circuit.value(u"mapped").toBool() && !old)
        circuit[u"reviewPending"] = true;
    else circuit.remove(u"reviewPending");
    circuit[u"paths"] = paths;
    if (old) {
        removeConnections(model,*old,kept,command.get(),device.connectorId);
        new UpdateEntityCommand<SensorDevice>(model,device,{},command.get());
    } else {
        SchematicPlacement placement;
        placement.sheetId = plan.sheet;
        placement.position = plan.position;
        new AddEntityCommand<SensorDevice>(model,device,{{device.id,placement}}, {},command.get());
    }
    for (auto &wire : wires) {
        auto load = wire.extra.value(u"electricalLoad").toObject();
        if (load.value(u"role").toString() == u"supply") load[u"returnPathId"] = returnId;
        wire.extra[u"electricalLoad"] = load;
        if (model->find<Wire>(wire.id)) new UpdateEntityCommand<Wire>(model,wire,{},command.get());
        else new AddEntityCommand<Wire>(model,wire,{}, {}, command.get());
    }
    return command;
}
}
