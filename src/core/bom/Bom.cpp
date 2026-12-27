// SPDX-License-Identifier: GPL-3.0-or-later
#include "diagnostics/LocalDiagnostics.h"
#include "bom/Bom.h"
#include "calc/Protection.h"
#include "calc/Construction.h"
#include "calc/Amperage.h"
#include "io/Review151.h"

#include "calc/WireLength.h"
#include "model/Queries.h"
#include "model/ConnectorCatalog.h"
#include "model/Library.h"

#include <QCoreApplication>
#include <QHash>
#include <QJsonArray>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <tuple>

namespace tbh::bom {

int Bom::flaggedCount() const
{
    int count = 0;
    for (const WireLine &w : wires)
        count += w.piecesWithoutLength > 0 ? 1 : 0;
    for (const PartLine &p : parts)
        count += p.partNumber.isEmpty() ? 1 : 0;
    for (const SleevingLine &s : sleeving)
        count += !s.known || s.piecesWithoutLength > 0 ? 1 : 0;
    for (const CableLine &c : cables)
        count += c.partNumber.isEmpty() || c.piecesWithoutLength > 0 ? 1 : 0;
    return count;
}

namespace {

class Tr
{
    Q_DECLARE_TR_FUNCTIONS(tbh::bom::Bom)
};

// Legacy/manual lines group by P/N. Explicit catalog identities also retain
// their maker/type identity so distinct stock records cannot be conflated.
class PartCounter
{
public:
    void add(PartCategory category, const QString &partNumber, const QString &description,
             const QString &reference, const QString &catalogRef = {})
    {
        const auto key = std::make_tuple(int(category), partNumber.trimmed(), catalogRef);
        auto it = m_index.find(key);
        if (it == m_index.end()) {
            it = m_index.emplace(key, m_lines.size()).first;
            m_lines.push_back(PartLine{category, partNumber.trimmed(), description, 0, {}});
        }
        PartLine &line = m_lines[it->second];
        ++line.quantity;
        if (line.description.isEmpty())
            line.description = description;
        if (!reference.isEmpty())
            line.references.append(reference);
    }

    std::vector<PartLine> take()
    {
        // Category order, then part number, with "(no part number)" last in each category.
        std::stable_sort(m_lines.begin(), m_lines.end(), [](const PartLine &a, const PartLine &b) {
            if (a.category != b.category)
                return a.category < b.category;
            if (a.partNumber.isEmpty() != b.partNumber.isEmpty())
                return b.partNumber.isEmpty();
            return a.partNumber < b.partNumber;
        });
        return std::move(m_lines);
    }

private:
    std::map<std::tuple<int, QString, QString>, size_t> m_index;
    std::vector<PartLine> m_lines;
};

} // namespace

Bom buildBom(const Harness &harness, const Library &library)
{
    diagnostics::Span operation(u"bom.generate");
    Bom bom;
    const Settings &settings = harness.settings;
    const calc::LayoutGraph graph(harness);
    const auto construction = calc::currentAcceptedConstruction(harness, library);

    // Wires that are not bought as wire: inside a bought cable, or a cable's shield.
    QSet<QString> notWire;
    QHash<QString, QStringList> cableLabels;
    QSet<QString> shields;
    for (const Cable &c : harness.cables) {
        for (const QString &id : c.wireIds) {
            cableLabels[id].append(c.label);
            if (c.source == CableSource::Bought)
                notWire.insert(id);
        }
        if (c.shielded()) {
            cableLabels[c.shieldWireId].append(c.label);
            shields.insert(c.shieldWireId);
            notWire.insert(c.shieldWireId);
        }
    }

    // Wires and cut list.
    using WireKey = std::tuple<QString, QString, int, double, QString>;
    std::map<WireKey, size_t> wireIndex;
    for (const Wire &w : harness.wires) {
        if (w.factory)
            continue;
        const calc::WireLength length = calc::wireLength(harness, graph, w, &library, &construction);
        const WireType *type = library.wireType(w.wireTypeId);
        const QString unassignedFamily = w.wireTypeId.isEmpty() ? selectedWireFamily(library, w) : QString();
        const QString typeName = type ? type->name : unassignedFamily;

        CutLine cut;
        cut.wireId = w.id;
        cut.circuitId = w.circuitId;
        cut.name = w.name;
        cut.endA = describeWireEnd(harness, w.endA);
        cut.endB = describeWireEnd(harness, w.endB);
        cut.baseColor = w.baseColor;
        cut.stripeColor = w.stripeColor;
        cut.gauge = w.gauge;
        cut.wireTypeName = typeName.isEmpty() ? w.wireTypeId : typeName;
        cut.overridden = length.overridden;
        cut.baseMm = length.baseMm;
        cut.endAllowanceMm = length.endAllowanceAMm + length.endAllowanceBMm;
        cut.serviceLoopMm = length.serviceLoopMm;
        cut.cutAdderMm = length.cutAdderMm;
        cut.twistMm = length.twistTakeUpMm;
        cut.geometricLayUsed = length.calculatedLayUsed;
        cut.layFallback = length.layFallback;
        cut.roundingMm = length.cutMm - length.totalMm;
        if (length.isKnown())
            cut.cutMm = length.cutMm;
        cut.cables = cableLabels.value(w.id);
        cut.shield = shields.contains(w.id);
        bom.cutList.push_back(cut);
        if (notWire.contains(w.id))
            continue;

        const WireKey key{w.baseColor.toUpper(), w.stripeColor.toUpper(), int(w.gauge.system), w.gauge.value,
                          w.wireTypeId.isEmpty() ? unassignedFamily : w.wireTypeId};
        auto it = wireIndex.find(key);
        if (it == wireIndex.end()) {
            it = wireIndex.emplace(key, bom.wires.size()).first;
            WireLine line;
            line.baseColor = w.baseColor;
            line.stripeColor = w.stripeColor;
            line.gauge = w.gauge;
            line.wireTypeId = w.wireTypeId;
            line.wireTypeName = typeName;
            bom.wires.push_back(line);
        }
        WireLine &line = bom.wires[it->second];
        ++line.pieces;
        if (cut.cutMm)
            line.lengthMm += *cut.cutMm;
        else
            ++line.piecesWithoutLength;
    }
    for (WireLine &line : bom.wires)
        line.lengthWithWasteMm = line.lengthMm * (1.0 + settings.wasteFactorWirePercent / 100.0);

    // Bought cables and built shield braid.
    using CableKey = std::pair<int, QString>;
    std::map<CableKey, size_t> cableIndex;
    QHash<QString, const Wire *> wireById;
    for (const Wire &w : harness.wires)
        wireById.insert(w.id, &w);
    for (const Cable &c : harness.cables) {
        const bool allFactory = std::all_of(c.wireIds.begin(), c.wireIds.end(), [&](const QString &id) {
            const Wire *w = wireById.value(id);
            return w && w->factory;
        });
        if (allFactory)
            continue;
        CableLine::Kind kind;
        QString partNumber;
        if (c.source == CableSource::Bought) {
            kind = CableLine::Kind::Cable;
            partNumber = c.partNumber.trimmed();
        } else if (c.shielded()) {
            kind = CableLine::Kind::ShieldBraid;
            partNumber = c.shieldPartNumber.trimmed();
        } else {
            continue; // loose wires, counted as wire
        }
        const CableKey key{int(kind), partNumber};
        auto it = cableIndex.find(key);
        if (it == cableIndex.end()) {
            it = cableIndex.emplace(key, bom.cables.size()).first;
            CableLine line;
            line.kind = kind;
            line.partNumber = partNumber;
            bom.cables.push_back(line);
        }
        CableLine &line = bom.cables[it->second];
        ++line.pieces;
        if (!c.label.isEmpty())
            line.references.append(c.label);
        if (const auto run = calc::cableRunLengthMm(graph, harness, c)) {
            double cut = *run;
            if (c.source == CableSource::Bought && settings.cutLengthAdderPercent) {
                cut += *run * *settings.cutLengthAdderPercent / 100.0;
                if (settings.calculatedLayTakeUp) {
                    // Outer concentric lay of the purchased jacket, counted
                    // once as cable; no internal conductor twist allowance.
                    for (const auto &value : construction.value(u"runs").toArray())
                        for (const auto &entry : value.toObject().value(u"elements").toArray()) {
                            const auto element=entry.toObject();
                            if (element.value(u"id").toString()==c.id)
                                cut+=std::max(0.0,element.value(u"helicalMm").toDouble()-element.value(u"axialMm").toDouble());
                        }
                }
                cut *= 1 + settings.serviceLoopPercent / 100.0;
            }
            line.lengthMm += calc::roundUpToIncrement(cut, settings.lengthRoundingIncrementMm);
        } else
            ++line.piecesWithoutLength;
    }
    std::stable_sort(bom.cables.begin(), bom.cables.end(), [](const CableLine &a, const CableLine &b) {
        if (a.kind != b.kind)
            return a.kind < b.kind;
        if (a.partNumber.isEmpty() != b.partNumber.isEmpty())
            return b.partNumber.isEmpty();
        return a.partNumber < b.partNumber;
    });
    for (CableLine &line : bom.cables)
        line.lengthWithWasteMm = line.lengthMm * (1.0 + settings.wasteFactorWirePercent / 100.0);

    // Sleeving: covered segments and label covers.
    std::map<QString, size_t> sleevingIndex;
    auto addSleeving = [&](const QString &sleevingId, double lengthMm, bool quantityUnknown = false,
                           std::optional<double> wasteOverride = std::nullopt) {
        if (sleevingId.isEmpty())
            return;
        auto it = sleevingIndex.find(sleevingId);
        if (it == sleevingIndex.end()) {
            it = sleevingIndex.emplace(sleevingId, bom.sleeving.size()).first;
            SleevingLine line;
            line.sleevingId = sleevingId;
            if (const Sleeving *entry = library.sleeving(sleevingId)) {
                line.family = entry->family;
                line.sizeLabel = entry->sizeLabel;
            } else if (const auto *tape = calc::tapeRecord(library, sleevingId)) {
                line.family = tape->value(u"manufacturer").toString() + u' ' + tape->value(u"family").toString();
                line.sizeLabel = tape->value(u"partNumber").toString();
            } else {
                line.known = false;
                line.family = sleevingId;
            }
            bom.sleeving.push_back(line);
        }
        SleevingLine &line = bom.sleeving[it->second];
        ++line.pieces;
        line.lengthMm += lengthMm;
        line.piecesWithoutLength += quantityUnknown ? 1 : 0;
        if (wasteOverride) line.lengthWithWasteMm += lengthMm * (*wasteOverride - settings.wasteFactorSleevingPercent) / 100;
    };
    // Sleeving on the factory harness (segments with only factory wires) is already there,
    // unless the user marked it as added by this build. Labels and ties are always placed by
    // the user, so they always count.
    const auto usage = calc::wiresBySegment(harness, graph);
    const calc::FactoryParts factory = calc::factoryOnlyParts(harness, usage);
    for (const LayoutSegment &s : harness.layoutSegments) {
        if (!factory.segmentIds.contains(s.id) || s.addOnSleeving)
            addSleeving(s.sleevingId, s.lengthMm);
        const auto stack = calc::evaluateProtection(s, library, calc::protectionBundleDiameter(harness, library, s, usage.value(s.id)), settings.sleevingDiameterMarginPercent,true);
        for (size_t i = 0; i < s.protectionLayers.size(); ++i) {
            const auto &layer = s.protectionLayers[i];
            if(calc::isInstalledLacing(layer))continue; // Installed geometry only; stitch/consumption not modeled.
            const double finished = calc::protectionCoverage(layer, s.lengthMm).lengthMm();
            if (finished > 0)
                addSleeving(layer.sleevingId, stack.layers[i].cutLengthMm,
                            stack.layers[i].tapeQuantityUnknown && !layer.cutLengthOverrideMm,
                            layer.tapeOverlapPercent ? layer.tapeWastePercent : std::nullopt);
        }
    }
    for (const LayoutAccessory &a : harness.accessories) {
        if (a.kind == AccessoryKind::Label)
            addSleeving(a.coverSleevingId, calc::labelCoverCutLength(a, library));
    }
    for (SleevingLine &line : bom.sleeving) {
        line.lengthWithWasteMm += line.lengthMm * (1.0 + settings.wasteFactorSleevingPercent / 100.0);
        if (const auto *tape = calc::tapeRecord(library, line.sleevingId); tape && !line.piecesWithoutLength) {
            const double roll = tape->value(u"packageLengthMm").toDouble();
            if (roll > 0) {
                const double count = std::ceil(line.lengthWithWasteMm / roll);
                if (count <= std::numeric_limits<int>::max()) {
                    line.rolls = int(count);
                    const auto verification = tape->value(u"verification").toString();
                    line.rollsEstimated = verification != u"reviewed" && verification != u"source-backed";
                }
            }
        }
    }

    // Parts. Only wires to be built (not factory wires) need terminals, seals and splices.
    QSet<QString> wiredPins;
    QSet<QString> endsWithFactoryWires; // splices and free ends
    QSet<QString> endsWithBuiltWires;
    for (const Wire &w : harness.wires) {
        for (const WireEnd *end : {&w.endA, &w.endB}) {
            if (const auto *pin = std::get_if<PinRef>(end)) {
                if (!w.factory)
                    wiredPins.insert(pin->connectorId + QLatin1Char('/') + pin->pinId);
            } else {
                (w.factory ? endsWithFactoryWires : endsWithBuiltWires).insert(wireEndItemId(*end));
            }
        }
    }
    // Splices and free ends whose wires are all factory wires already exist.
    auto alreadyExists = [&](const QString &id) {
        return endsWithFactoryWires.contains(id) && !endsWithBuiltWires.contains(id);
    };
    PartCounter parts;
    for (const auto &device : harness.sensors) {
        if (device.circuit.value(u"manual").toBool()) continue;
        const auto part = device.record.value(u"part").toString();
        const bool current = calc::deviceCurrent(device, &library).operatingMa.has_value();
        const bool held = device.record.value(u"status").toString() == u"hold";
        auto description = Tr::tr("Sensor %1 %2").arg(device.record.value(u"brand").toString(),part);
        if (!current || held || !device.circuit.value(u"mapped").toBool())
            description += Tr::tr(" · review required");
        parts.add(PartCategory::Connector, current && !held ? part : QString(), description, device.label,
                  QStringLiteral("sensor:") + device.record.value(u"id").toString());
    }
    std::optional<ConnectorBootIndex> bootIndex;
    for (const Connector &c : harness.connectors) {
        const auto *record = catalogConnectorRecord(library, c);
        const bool header = !c.extra.value(u"catalogRef").toString().isEmpty() && record
            && record->value(u"type").toString() == u"header";
        // A documented single-pole assembly can include the whole contact.
        // Never infer this from the family name or a manually typed part number.
        const bool integrated = record && !c.extra.value(u"catalogRef").toString().isEmpty()
            && record->value(u"type").toString() == u"connector"
            && record->value(u"details").toObject().value(u"integralContact").toBool()
            && c.pins.size() == 1 && record->value(u"cavityCount").toInt() == 1
            && record->value(u"terminals").toArray().isEmpty()
            && !record->value(u"sources").toArray().isEmpty()
            && documentedConnector(library, c) == record;
        const auto countTerminal = [&](const Pin &pin) {
            return !(header || integrated) || !pin.terminalPartNumber.trimmed().isEmpty();
        };
        if (c.factory) {
            // Add-on wiring can require terminals even in a retained housing.
            for (const Pin &p : c.pins) {
                if (p.isCavityPlug || !wiredPins.contains(c.id + QLatin1Char('/') + p.id))
                    continue;
                const QString reference = QStringLiteral("%1 : %2").arg(c.label, p.label);
                if (countTerminal(p))
                    parts.add(PartCategory::Terminal, p.terminalPartNumber, {}, reference);
                if (!p.sealPartNumber.trimmed().isEmpty())
                    parts.add(PartCategory::Seal, p.sealPartNumber, {}, reference);
            }
            continue;
        }
        const auto sensor = c.extra.value(u"sensor151").toObject();
        const auto interface = sensor.value(u"interface").toString();
        const auto kitStyle = sensor.value(u"kitStyle").toString();
        const bool kit = interface == u"kit" && (!sensor.value(u"kit").toString().isEmpty() || kitStyle.startsWith(u"ev1-"));
        const bool included = kit || interface == u"calibrated" || interface == u"leads";
        if (!sensor.isEmpty()) {
            const auto order = sensor.value(u"part").toString();
            const auto label = Tr::tr("Sensor %1 · %2 · %3 mm").arg(sensor.value(u"brand").toString(),order)
                .arg(sensor.value(u"lengthMm").toDouble());
            const bool current = calc::sensorConfigurationCurrent(harness,c,&library);
            const auto reference = calc::sensorProfile(c);
            const auto description = current ? label : label + Tr::tr(" · legacy or changed configuration, review required");
            const bool orderable = current && reference.value(u"status").toString() == u"review"
                && !order.contains(u'/') && !order.contains(u'|');
            parts.add(PartCategory::Connector, orderable ? order : QString(), description, c.label, QStringLiteral("sensor:") + sensor.value(u"id").toString());
            if (kit) {
                const auto description = kitStyle == u"ev1-90" ? Tr::tr("Bosch EV1 kit with 90° boot")
                    : kitStyle == u"ev1-straight" ? Tr::tr("Bosch EV1 kit with straight boot") : Tr::tr("Selected sensor kit");
                parts.add(PartCategory::Connector,sensor.value(u"kit").toString(),description,c.label);
            }
        }
        const QString order = record && documentedConnector(library, c) == record
            && !record->value(u"details").toObject().value(u"orderingAliases").toArray().isEmpty()
                ? record->value(u"partNumber").toString() : c.partNumber;
        if (!included && !c.extra.value(u"deviceBatteryStud").toBool() && !c.extra.value(u"deviceProvidedHousing").toBool() && !order.startsWith(u"TB-REF-",Qt::CaseInsensitive)) parts.add(PartCategory::Connector, order,
                  header ? c.manufacturer + QStringLiteral(" — ") + c.description : (c.description.isEmpty() ? c.manufacturer : c.description),
                  c.label, header ? c.extra.value(u"catalogRef").toString() : QString());
        const auto assignment = connectorBootAssignment(c);
        const QString bootNumber = assignment.partNumber.trimmed();
        const QString &bootRef = assignment.catalogRef;
        if (!bootNumber.isEmpty() || !bootRef.isEmpty()) {
            const auto *boot = catalogPartByReference(library, bootRef);
            const auto *housing = documentedConnector(library, c);
            bool exact = false;
            QString fitCondition;
            if (boot && housing && boot->value(u"partNumber").toString() == bootNumber
                && boot->value(u"type").toString() == u"connector-boot") {
                if (!bootIndex) bootIndex.emplace(library);
                const auto choices = bootIndex->assignable(*housing, c);
                const bool exactApplication = std::find(choices.begin(), choices.end(), boot) != choices.end();
                bool documented = exactApplication;
                for (const auto &application : bootIndex->applications(*housing))
                    if (application.boot == boot && (application.evidence.value(u"basis").toString() == u"manufacturer"
                        || application.evidence.value(u"basis").toString() == u"supplier")) documented = true;
                const auto acceptance = c.extra.value(u"bootConditionalAcceptance").toObject();
                const bool accepted = acceptance.value(u"bootRef").toString() == bootRef
                    && acceptance.value(u"housing").toString() == c.partNumber
                    && acceptance.value(u"manufacturer").toString() == c.manufacturer
                    && acceptance.value(u"backshell").toString() == c.backshellPartNumber;
                const auto *adapter = catalogPartByReference(library, c.extra.value(u"backshellCatalogRef").toString());
                const auto fit = calc::classifyConnectorBoot(calc::connectorBootHousing(*housing, c, harness, library),
                    adapter, *boot, calc::connectorBootOutlets(harness, library, c),
                    harness.settings.sleevingDiameterMarginPercent, documented);
                using State = calc::ConnectorBootCandidateState;
                exact = fit.state == State::Recommended
                    || (fit.state == State::DocumentedApplication && (exactApplication || accepted))
                    || (fit.state == State::DimensionalCandidate && accepted);
                if (fit.state != State::Recommended) fitCondition = fit.fit.condition;
            }
            if (exact) {
                parts.add(PartCategory::Boot, bootNumber,
                          catalogOrderingDisplay(*boot) + QStringLiteral(" — ") + boot->value(u"manufacturer").toString() + QStringLiteral(" — ") + boot->value(u"description").toString()
                          + (fitCondition.isEmpty() ? QString() : QStringLiteral(" - ") + fitCondition),
                          c.label, bootRef);
            } else {
                // Keep unresolved hardware visible without ordering an unconfirmed part.
                parts.add(PartCategory::Boot, {}, Tr::tr("Review boot %1 for housing %2 before ordering.")
                          .arg(boot ? catalogOrderingDisplay(*boot) : bootNumber, c.partNumber)
                          + (fitCondition.isEmpty() ? QString() : QStringLiteral(" ") + fitCondition), c.label, c.id);
            }
        }
        if (included) continue;
        const auto pair=c.extra.value(u"backshellPair151").toArray();
        const auto choices=record && !pair.isEmpty() ? io::review::componentPairs(*record) : std::vector<QStringList>{};
        QStringList selected;
        for (const auto &piece : pair) selected << piece.toString();
        const bool exactPair=selected.size()==2 && selected.front()==c.backshellPartNumber
            && std::find(choices.begin(),choices.end(),selected)!=choices.end();
        if (exactPair) {
            for (const auto &piece : selected)
                parts.add(PartCategory::Backshell,{},Tr::tr("Review backshell component %1 · confirm mounting and order").arg(piece),
                          c.label,catalogReference(*record)+u'/' +piece);
        } else if (!pair.isEmpty() && selected.front()==c.backshellPartNumber) {
            parts.add(PartCategory::Backshell,{},Tr::tr("Review changed backshell pair %1").arg(selected.join(QStringLiteral(" + "))),c.label,c.id);
        } else if (!c.backshellPartNumber.trimmed().isEmpty()) {
            const auto ref=c.extra.value(u"backshellCatalogRef").toString();
            const auto *back=catalogPartByReference(library,ref);
            const bool exact=back && back->value(u"type").toString()==u"backshell" && back->value(u"partNumber").toString()==c.backshellPartNumber;
            parts.add(PartCategory::Backshell,c.backshellPartNumber,
                exact?back->value(u"manufacturer").toString()+QStringLiteral(" — ")+back->value(u"description").toString():QString(),
                c.label,exact?ref:QString());
        }
        if (!c.strainReliefPartNumber.trimmed().isEmpty())
            parts.add(PartCategory::Tie, c.strainReliefPartNumber, {}, c.label);
        for (const Pin &p : c.pins) {
            const QString reference = QStringLiteral("%1 : %2").arg(c.label, p.label);
            if (p.isCavityPlug) {
                parts.add(PartCategory::CavityPlug, p.plugPartNumber, {}, reference);
                if (!p.sealPartNumber.trimmed().isEmpty()) // plugs that need a seal too
                    parts.add(PartCategory::Seal, p.sealPartNumber, {}, reference);
                continue;
            }
            if (!wiredPins.contains(c.id + QLatin1Char('/') + p.id))
                continue;
            if (countTerminal(p))
                parts.add(PartCategory::Terminal, p.terminalPartNumber, {}, reference);
            if (!p.sealPartNumber.trimmed().isEmpty())
                parts.add(PartCategory::Seal, p.sealPartNumber, {}, reference);
        }
    }
    for (const FreeEnd &f : harness.freeEnds) {
        if (f.kind == FreeEndKind::Cut || alreadyExists(f.id))
            continue;
        const bool needsTerminal = f.kind == FreeEndKind::Eyelet || f.kind == FreeEndKind::RingTerminal;
        if (needsTerminal || !f.terminalPartNumber.trimmed().isEmpty())
            parts.add(PartCategory::Terminal, f.terminalPartNumber, {}, describeFreeEnd(f));
    }
    for (const Splice &s : harness.splices) {
        if (alreadyExists(s.id))
            continue;
        parts.add(PartCategory::Splice, s.partNumber, {}, s.label);
    }
    for (const auto &node : harness.layoutNodes) {
        const auto ref = node.extra.value(u"breakoutCatalogRef").toString();
        if (ref.isEmpty()) continue;
        const auto *boot = catalogPartByReference(library, ref);
        const auto number = node.extra.value(u"breakoutPartNumber").toString();
        if (boot && boot->value(u"partNumber").toString() == number
            && node.extra.value(u"breakoutIncludeInBom").toBool() && breakoutAssignmentMatches(harness, node, *boot)) {
            parts.add(PartCategory::Boot, number, Tr::tr("%1 — planning selection; verify installation before ordering.")
                .arg(catalogOrderingDisplay(*boot) + QStringLiteral(" ? ") + boot->value(u"manufacturer").toString()), node.id, ref);
        }
    }
    for (const LayoutAccessory &a : harness.accessories) {
        const auto ref = a.extra.value(u"catalogRef").toString();
        const auto *record = catalogPartByReference(library, ref);
        const bool exact = record && record->value(u"partNumber").toString() == a.partNumber;
        auto description = exact ? record->value(u"manufacturer").toString() + QStringLiteral(" — ")
            + record->value(u"description").toString() : QString();
        if (exact && record->value(u"details").toObject().contains(u"bundleDiameterRanges")) {
            const QString bundleClass = a.extra.value(u"clampBundleClass").toString();
            description += bundleClass == u"soft" ? Tr::tr(" (soft bundle)")
                         : bundleClass == u"hard" ? Tr::tr(" (hard bundle)")
                                                 : Tr::tr(" (bundle class unknown)");
        }
        parts.add(a.kind == AccessoryKind::Label ? PartCategory::Label : PartCategory::Tie, a.partNumber, description,
                  a.text, exact ? ref : QString());
    }
    bom.parts = parts.take();

    bom.extras = harness.bomExtras;
    QHash<QString,size_t> purchaseIndex;
    const auto accepted=calc::readAcceptedConstruction(construction);
    for (const auto &run:accepted.runs) {
        for (const auto &line:calc::fillerMaterials(run)) {
            if(line.totalMm<=0 || !std::isfinite(line.totalMm)) continue;
            bom.fillers.push_back({calc::constructionRunName(harness,run.segmentIds),line});
            const auto &e=line.element;
            calc::FillerStock stock;
            stock.material=e.group;stock.partNumber=e.partNumber;stock.odMm=e.odMm;stock.article=e.article;
            const auto key=calc::fillerStockKey(stock);
            if(!purchaseIndex.contains(key)) {
                purchaseIndex.insert(key,bom.fillerPurchases.size());
                FillerPurchaseLine purchase;
                purchase.partNumber=e.partNumber;
                purchase.manufacturer=e.article.value(u"manufacturer").toString();
                purchase.availableMm=e.availableMm;purchase.costPerMetre=e.costPerMetre;
                // Combine only exact approved catalog identities; a family or
                // similar designation cannot establish interchangeable stock.
                const auto ref=e.article.value(u"catalogRef").toString();
                if(!ref.isEmpty())for(const auto &wire:bom.wires)
                    if(const auto *type=library.wireType(wire.wireTypeId);
                        type && type->extra.value(u"catalogRef").toString()==ref)
                        purchase.electricalMm+=wire.lengthWithWasteMm;
                bom.fillerPurchases.push_back(std::move(purchase));
            }
            auto &purchase=bom.fillerPurchases[purchaseIndex.value(key)];
            purchase.fillerMm+=line.totalMm;
        }
    }
    return bom;
}

} // namespace tbh::bom
