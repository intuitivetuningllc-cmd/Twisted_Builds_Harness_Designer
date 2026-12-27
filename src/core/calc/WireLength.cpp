// SPDX-License-Identifier: GPL-3.0-or-later
#include "calc/WireLength.h"
#include "calc/Protection.h"
#include "calc/LabelFit.h"

#include "calc/Bundle.h"
#include "calc/PartFit.h"
#include "model/Queries.h"
#include "model/Library.h"

#include <QCoreApplication>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

namespace tbh::calc {

namespace {
// Translation context for this file (picked up by lupdate).
class Tr
{
    Q_DECLARE_TR_FUNCTIONS(tbh::calc::WireLength)
};
} // namespace

namespace {

std::vector<QString> sharedCableSegments(const std::vector<Route> &routes)
{
    if (routes.empty())
        return {};
    auto shared = routes.front().segmentIds;
    std::erase_if(shared, [&](const QString &id) {
        return std::any_of(routes.begin() + 1, routes.end(), [&](const Route &route) {
            return std::find(route.segmentIds.begin(), route.segmentIds.end(), id) == route.segmentIds.end();
        });
    });
    return shared;
}

} // namespace

QString endKey(const Wire &wire, bool endB)
{
    const WireEnd &end = endB ? wire.endB : wire.endA;
    if (const auto *pin = std::get_if<PinRef>(&end))
        return pin->connectorId;
    if (const auto *splice = std::get_if<SpliceRef>(&end))
        return splice->spliceId;
    return std::get<FreeEndRef>(end).freeEndId;
}

EndType endType(const Harness &harness, const WireEnd &end)
{
    if (std::holds_alternative<PinRef>(end))
        return EndType::Pin;
    if (std::holds_alternative<SpliceRef>(end))
        return EndType::Splice;
    const FreeEnd *free = findFreeEnd(harness, std::get<FreeEndRef>(end).freeEndId);
    if (!free)
        return EndType::FlyingLead;
    switch (free->kind) {
    case FreeEndKind::FlyingLead:
        return EndType::FlyingLead;
    case FreeEndKind::Eyelet:
        return EndType::Eyelet;
    case FreeEndKind::RingTerminal:
        return EndType::RingTerminal;
    case FreeEndKind::Bare:
    case FreeEndKind::Cut: // a cut wire end is stripped like a bare end
        return EndType::Bare;
    }
    Q_UNREACHABLE_RETURN(EndType::Bare);
}

LayoutGraph::LayoutGraph(const Harness &harness)
{
    for (const LayoutNode &n : harness.layoutNodes) {
        m_adjacency[n.id];
        if (!n.refId.isEmpty())
            m_nodeByRef.insert(n.refId, n.id);
        for (const QString &id : n.sharedRefIds)
            m_nodeByRef.insert(id, n.id);
    }
    for (const LayoutSegment &s : harness.layoutSegments) {
        m_adjacency[s.nodeA].push_back({s.id, s.nodeB});
        m_adjacency[s.nodeB].push_back({s.id, s.nodeA});
        m_segmentNodes.insert(s.id, {s.nodeA, s.nodeB});
        m_lengths.insert(s.id, s.lengthMm);
    }
    QHash<QString, const Wire *> wires;
    for (const Wire &wire : harness.wires)
        wires.insert(wire.id, &wire);
    for (const Cable &cable : harness.cables) {
        if (!cable.shielded())
            continue;
        std::vector<Route> conductors;
        for (const QString &id : cable.wireIds) {
            const auto *wire = wires.value(id);
            const Route route = wire ? routeBetweenEnds(*wire) : Route{};
            if (route.status != RouteStatus::Ok)
                break;
            conductors.push_back(route);
        }
        const bool routed = conductors.size() == cable.wireIds.size() && !conductors.empty();
        m_integralShields.insert(cable.shieldWireId, routed ? Route{RouteStatus::Ok, sharedCableSegments(conductors)}
                                                           : Route{RouteStatus::ParentCableUnrouted, {}});
    }
}

QString LayoutGraph::nodeForEnd(const Wire &wire, bool endB) const
{
    return m_nodeByRef.value(endKey(wire, endB));
}

Route LayoutGraph::route(const Wire &wire) const
{
    const auto inherited = m_integralShields.constFind(wire.id);
    return inherited == m_integralShields.cend() ? routeBetweenEnds(wire) : *inherited;
}

Route LayoutGraph::routeBetweenEnds(const Wire &wire) const
{
    const QString from = nodeForEnd(wire, false);
    const QString to = nodeForEnd(wire, true);
    if (from.isEmpty())
        return {RouteStatus::EndANotInLayout, {}};
    if (to.isEmpty())
        return {RouteStatus::EndBNotInLayout, {}};
    if (!wire.routeSegmentIds.empty()) {
        if (!isPath(wire.routeSegmentIds, from, to))
            return {RouteStatus::InvalidOverride, {}};
        return {RouteStatus::Ok, wire.routeSegmentIds};
    }
    return shortestPath(from, to);
}

bool LayoutGraph::isPath(const std::vector<QString> &segmentIds, const QString &from, const QString &to) const
{
    QString current = from;
    for (const QString &id : segmentIds) {
        const auto it = m_segmentNodes.constFind(id);
        if (it == m_segmentNodes.cend())
            return false;
        if (it->first == current)
            current = it->second;
        else if (it->second == current)
            current = it->first;
        else
            return false;
    }
    return current == to;
}

QHash<QString, double> LayoutGraph::search(const QString &from, const QString &to,
                                          QHash<QString, std::pair<QString, QString>> *previous) const
{
    QHash<QString, double> distance;
    using Item = std::pair<double, QString>;
    std::priority_queue<Item, std::vector<Item>, std::greater<>> queue;
    distance.insert(from, 0);
    queue.push({0, from});
    while (!queue.empty()) {
        const auto [d, node] = queue.top();
        queue.pop();
        if (d > distance.value(node, std::numeric_limits<double>::infinity()))
            continue;
        if (!to.isEmpty() && node == to)
            break;
        for (const Edge &edge : m_adjacency.value(node)) {
            const double next = d + std::max(0.0, m_lengths.value(edge.segmentId));
            if (next < distance.value(edge.otherNode, std::numeric_limits<double>::infinity())) {
                distance.insert(edge.otherNode, next);
                if (previous)
                    previous->insert(edge.otherNode, {node, edge.segmentId});
                queue.push({next, edge.otherNode});
            }
        }
    }
    return distance;
}

QHash<QString, double> LayoutGraph::distancesFrom(const QString &from) const
{
    return search(from, {}, nullptr);
}

Route LayoutGraph::shortestPath(const QString &from, const QString &to) const
{
    if (from == to)
        return {RouteStatus::Ok, {}};
    QHash<QString, std::pair<QString, QString>> previous; // node -> (prev node, segment)
    search(from, to, &previous);
    if (!previous.contains(to))
        return {RouteStatus::NoPath, {}};
    std::vector<QString> segments;
    for (QString node = to; node != from;) {
        const auto &[prev, segment] = previous[node];
        segments.insert(segments.begin(), segment);
        node = prev;
    }
    return {RouteStatus::Ok, segments};
}

std::optional<RoutePoint> pointAlongRoute(const LayoutGraph &graph, const Wire &wire, bool fromEndB,
                                          double distanceMm)
{
    Route route = graph.route(wire);
    if (route.status != RouteStatus::Ok || distanceMm <= 0)
        return std::nullopt;
    if (fromEndB)
        std::reverse(route.segmentIds.begin(), route.segmentIds.end());
    constexpr double kSame = 1e-6; // mm
    QString at = graph.nodeForEnd(wire, fromEndB);
    double rest = distanceMm;
    for (size_t i = 0; i < route.segmentIds.size(); ++i) {
        const QString &id = route.segmentIds[i];
        const double length = graph.segmentLengthMm(id);
        if (length <= 0)
            return std::nullopt;
        const auto [nodeA, nodeB] = graph.segmentNodes(id);
        const QString next = nodeA == at ? nodeB : nodeA;
        if (rest < length - kSame)
            return RoutePoint{id, nodeA == at, rest, {}};
        if (rest <= length + kSame) // on the point at the end of this segment
            return i + 1 < route.segmentIds.size() ? std::optional(RoutePoint{{}, true, 0, next}) : std::nullopt;
        rest -= length;
        at = next;
    }
    return std::nullopt;
}

FactoryParts factoryOnlyParts(const Harness &harness, const QHash<QString, std::vector<QString>> &wiresBySegment)
{
    QSet<QString> factoryWires;
    for (const Wire &w : harness.wires) {
        if (w.factory)
            factoryWires.insert(w.id);
    }
    QSet<QString> factoryConnectorNodes;
    for (const LayoutNode &n : harness.layoutNodes) {
        if (n.type != LayoutNodeType::Connector)
            continue;
        const auto c = std::find_if(harness.connectors.begin(), harness.connectors.end(),
                                    [&](const Connector &c) { return c.id == n.refId; });
        if (c != harness.connectors.end() && c->factory)
            factoryConnectorNodes.insert(n.id);
    }
    FactoryParts parts;
    for (const LayoutSegment &s : harness.layoutSegments) {
        const std::vector<QString> wires = wiresBySegment.value(s.id);
        // No wires routed yet: factory when it runs between two factory connectors.
        const bool factory = wires.empty()
                                 ? factoryConnectorNodes.contains(s.nodeA) && factoryConnectorNodes.contains(s.nodeB)
                                 : std::all_of(wires.begin(), wires.end(),
                                               [&](const QString &id) { return factoryWires.contains(id); });
        if (factory)
            parts.segmentIds.insert(s.id);
    }
    QHash<QString, bool> allFactory; // node -> all its segments are factory-only so far
    for (const LayoutSegment &s : harness.layoutSegments) {
        const bool factory = parts.segmentIds.contains(s.id);
        for (const QString &node : {s.nodeA, s.nodeB})
            allFactory[node] = allFactory.value(node, true) && factory;
    }
    for (const LayoutNode &n : harness.layoutNodes) {
        if (allFactory.contains(n.id)) {
            if (allFactory.value(n.id))
                parts.nodeIds.insert(n.id);
        } else if (factoryConnectorNodes.contains(n.id)) {
            parts.nodeIds.insert(n.id);
        }
    }
    return parts;
}

std::optional<FactoryDistance> nearestFactoryConnector(const Harness &harness, const LayoutGraph &graph,
                                                       const QString &nodeId)
{
    const QHash<QString, double> distances = graph.distancesFrom(nodeId);
    std::optional<FactoryDistance> nearest;
    for (const LayoutNode &n : harness.layoutNodes) {
        if (n.type != LayoutNodeType::Connector || n.id == nodeId || !distances.contains(n.id))
            continue;
        const auto c = std::find_if(harness.connectors.begin(), harness.connectors.end(),
                                    [&](const Connector &c) { return c.id == n.refId; });
        if (c == harness.connectors.end() || !c->factory)
            continue;
        const double d = distances.value(n.id);
        if (!nearest || d < nearest->distanceMm)
            nearest = FactoryDistance{c->id, d};
    }
    return nearest;
}

double roundUpToIncrement(double value, double increment)
{
    if (increment <= 0)
        return value;
    return std::ceil(value / increment - 1e-9) * increment;
}

WireLength wireLength(const Harness &harness, const LayoutGraph &graph, const Wire &wire)
{
    WireLength result;
    const Route route = graph.route(wire);
    result.status = route.status;
    result.segmentIds = route.segmentIds;
    if (route.status == RouteStatus::Ok) {
        const Settings &s = harness.settings;
        auto allowance = [&](const WireEnd &end) {
            const auto it = s.stripAllowanceMm.find(endType(harness, end));
            return it == s.stripAllowanceMm.end() ? 0.0 : it->second;
        };
        for (const QString &id : route.segmentIds)
            result.baseMm += graph.segmentLengthMm(id);
        result.endAllowanceAMm = allowance(wire.endA);
        result.endAllowanceBMm = allowance(wire.endB);
        if (isTwistedByBuilder(harness, wire.id))
            result.twistTakeUpMm = result.baseMm * s.twistTakeUpPercent / 100.0;
        const double beforeLoop =
            result.baseMm + result.endAllowanceAMm + result.endAllowanceBMm + result.twistTakeUpMm;
        result.serviceLoopMm = beforeLoop * s.serviceLoopPercent / 100.0;
        result.totalMm = beforeLoop + result.serviceLoopMm;
        result.cutMm = roundUpToIncrement(result.totalMm, s.lengthRoundingIncrementMm);
    }
    if (wire.lengthOverrideMm) {
        result.overridden = true;
        result.cutMm = *wire.lengthOverrideMm;
    }
    return result;
}

bool isTwistedByBuilder(const Harness &harness, const QString &wireId)
{
    return std::any_of(harness.cables.begin(), harness.cables.end(), [&](const Cable &c) {
        return c.twisted && c.wireIds.size() > 1 && c.source == CableSource::Built
               && std::find(c.wireIds.begin(), c.wireIds.end(), wireId) != c.wireIds.end();
    });
}

namespace {

// Routes of a cable's conductors, or empty if one is missing or not routed.
std::vector<Route> conductorRoutes(const LayoutGraph &graph, const Harness &harness, const Cable &cable)
{
    std::vector<Route> routes;
    for (const QString &id : cable.wireIds) {
        const auto it = std::find_if(harness.wires.begin(), harness.wires.end(), [&](const Wire &w) { return w.id == id; });
        if (it == harness.wires.end())
            return {};
        Route route = graph.route(*it);
        if (route.status != RouteStatus::Ok)
            return {};
        routes.push_back(std::move(route));
    }
    return routes;
}

} // namespace

std::optional<double> cableRunLengthMm(const LayoutGraph &graph, const Harness &harness, const Cable &cable)
{
    const std::vector<Route> routes = conductorRoutes(graph, harness, cable);
    if (routes.empty())
        return std::nullopt;
    double length = 0;
    for (const QString &segment : sharedCableSegments(routes))
        length += graph.segmentLengthMm(segment);
    return length;
}

QHash<QString, std::vector<QString>> wiresBySegment(const Harness &harness, const LayoutGraph &graph)
{
    QHash<QString, std::vector<QString>> result;
    for (const Wire &w : harness.wires) {
        const Route route = graph.route(w);
        if (route.status != RouteStatus::Ok)
            continue;
        for (const QString &segment : route.segmentIds)
            result[segment].push_back(w.id);
    }
    return result;
}

std::optional<double> spliceRunLengthMm(const Harness &harness, const QString &spliceNodeId)
{
    QHash<QString, std::vector<const LayoutSegment *>> segmentsAt;
    for (const LayoutSegment &s : harness.layoutSegments) {
        segmentsAt[s.nodeA].push_back(&s);
        segmentsAt[s.nodeB].push_back(&s);
    }
    QHash<QString, const LayoutNode *> nodes;
    for (const LayoutNode &n : harness.layoutNodes)
        nodes.insert(n.id, &n);
    const auto isPassThroughSplice = [&](const QString &id) {
        const LayoutNode *n = nodes.value(id);
        return n && n->type == LayoutNodeType::Splice && segmentsAt.value(id).size() == 2;
    };
    if (!isPassThroughSplice(spliceNodeId))
        return std::nullopt;

    double total = 0;
    QSet<const LayoutSegment *> visited; // a loop of splices would otherwise never end
    for (const LayoutSegment *start : segmentsAt.value(spliceNodeId)) {
        const LayoutSegment *s = start;
        QString from = spliceNodeId;
        while (s && !visited.contains(s)) {
            visited.insert(s);
            if (s->lengthMm <= 0)
                return std::nullopt;
            total += s->lengthMm;
            const QString next = s->nodeA == from ? s->nodeB : s->nodeA;
            if (!isPassThroughSplice(next))
                break;
            const auto &pair = segmentsAt.value(next);
            s = pair[0] == s ? pair[1] : pair[0];
            from = next;
        }
    }
    return total;
}

QString routeStatusReason(const Harness &harness, const Wire &wire, RouteStatus status)
{
    switch (status) {
    case RouteStatus::Ok:
        return {};
    case RouteStatus::EndANotInLayout:
        return Tr::tr("%1 is not placed in the layout").arg(describeWireEnd(harness, wire.endA));
    case RouteStatus::EndBNotInLayout:
        return Tr::tr("%1 is not placed in the layout").arg(describeWireEnd(harness, wire.endB));
    case RouteStatus::NoPath:
        return Tr::tr("no layout path connects its ends");
    case RouteStatus::InvalidOverride:
        return Tr::tr("its manual route is not a connected path between its ends");
    case RouteStatus::ParentCableUnrouted:
        return Tr::tr("the shield follows its parent cable, which is unrouted");
    }
    return {};
}

std::vector<Problem> findProblems(const Harness &harness, const Library &library)
{
    std::vector<Problem> problems;
    const LayoutGraph graph(harness);
    for (const Wire &w : harness.wires) {
        const Route route = graph.route(w);
        if (route.status == RouteStatus::Ok || route.status == RouteStatus::ParentCableUnrouted)
            continue;
        const QString reason = routeStatusReason(harness, w, route.status);
        const auto code = route.status == RouteStatus::NoPath ? DiagnosticCode::WireRouteMissing
            : route.status == RouteStatus::InvalidOverride ? DiagnosticCode::WireOverrideInvalid
            : DiagnosticCode::WireEndOutsideLayout;
        problems.push_back({Problem::Kind::UnroutedWire, w.id,
                            Tr::tr("Wire %1 is not routed: %2.").arg(describeWire(harness, w), reason), {}, code});
    }
    // Isolated schematic connectors have no wire warning to point out missing layout placement.
    for (const auto &c : harness.connectors) {
        const bool inLayout = std::any_of(harness.layoutNodes.begin(), harness.layoutNodes.end(), [&](const auto &n) {
            return n.type == LayoutNodeType::Connector && n.refId == c.id;
        });
        const bool wired = std::any_of(harness.wires.begin(), harness.wires.end(), [&](const auto &w) {
            return wireEndItemId(w.endA) == c.id || wireEndItemId(w.endB) == c.id;
        });
        if (!inLayout && !wired && harness.schematic.placements.contains(c.id))
            problems.push_back({Problem::Kind::ConnectorNotInLayout, c.id,
                                Tr::tr("%1 — connector is not placed in Layout.").arg(c.label), {}, DiagnosticCode::NoLayoutConnector});
    }
    addPartProblems(harness, library, problems);
    QHash<QString, int> circuitUses;
    for (const Wire &w : harness.wires) {
        const QString id = w.circuitId.trimmed();
        if (!id.isEmpty() && ++circuitUses[id.toCaseFolded()] == 2) {
            // Reported once per id, on the second wire that uses it.
            problems.push_back({Problem::Kind::DuplicateCircuitId, w.id,
                                Tr::tr("Circuit ID %1 is used by more than one wire.").arg(id), {}, DiagnosticCode::DuplicateCircuit});
        }
    }
    for (const LayoutSegment &s : harness.layoutSegments) {
        if (s.lengthMm <= 0) {
            const QString name = s.label.isEmpty() ? Tr::tr("(unlabeled)") : s.label;
            problems.push_back({Problem::Kind::SegmentWithoutLength, s.id,
                                Tr::tr("Layout segment %1 has no length.").arg(name), {}, DiagnosticCode::SegmentNeedsLength});
        }
    }
    for (const Cable &c : harness.cables) {
        const QString name = c.label.isEmpty() ? Tr::tr("(unlabeled)") : c.label;
        const std::vector<Route> routes = conductorRoutes(graph, harness, c);
        auto sameSegments = [](std::vector<QString> a, std::vector<QString> b) {
            std::sort(a.begin(), a.end());
            std::sort(b.begin(), b.end());
            return a == b;
        };
        if (c.twisted && !routes.empty()
            && !std::all_of(routes.begin() + 1, routes.end(),
                            [&](const Route &r) { return sameSegments(r.segmentIds, routes.front().segmentIds); })) {
            problems.push_back({Problem::Kind::CableSplit, c.id,
                                Tr::tr("The wires of twisted cable %1 take different routes in the layout, "
                                       "so the twist would split.")
                                    .arg(name), {}, DiagnosticCode::CableRoutesDiffer});
        }
        if (c.source == CableSource::Bought && !c.jacketOdMm) {
            problems.push_back({Problem::Kind::CableWithoutDiameter, c.id,
                                Tr::tr("Bought cable %1 has no jacket diameter; bundle sizes count its "
                                       "wires one by one.")
                                    .arg(name), {}, DiagnosticCode::CableDiameterMissing});
        }
    }
    const auto usage = wiresBySegment(harness, graph);
    for (const LayoutSegment &s : harness.layoutSegments) {
        const Sleeving *sleeving = library.sleeving(s.sleevingId);
        if (s.sleevingId.isEmpty() && s.protectionLayers.empty())
            continue;
        const BundleDiameter bundle = bundleDiameter(harness, library, usage.value(s.id));
        const auto stack = evaluateProtection(s, library, bundle, harness.settings.sleevingDiameterMarginPercent,true);
        if(!sleeveChoiceSignature(s).isEmpty()){
            const bool tape=std::any_of(s.protectionLayers.begin(),s.protectionLayers.end(),[](const auto &l){return l.tapeOverlapPercent.has_value();});
            const bool lace=std::any_of(s.protectionLayers.begin(),s.protectionLayers.end(),[](const auto &l){return isInstalledLacing(l);});
            if(!tape&&!s.extra.value(u"optionalTapeNotRequired").toBool())problems.push_back({Problem::Kind::OptionalTapeReview,s.id,Tr::tr("NO TAPE ASSIGNED ? REVIEW IF REQUIRED"), {}, DiagnosticCode::OptionalTapeReview});
            if(!lace&&!s.extra.value(u"optionalLaceNotRequired").toBool())problems.push_back({Problem::Kind::OptionalLacingReview,s.id,Tr::tr("NO LACING ASSIGNED ? REVIEW IF REQUIRED"), {}, DiagnosticCode::OptionalLacingReview});
        }
        if (sleeving && stack.primaryFit == SleevingFit::TooSmall) {
            const QString name = s.label.isEmpty() ? Tr::tr("(unlabeled)") : s.label;
            problems.push_back({Problem::Kind::SleevingTooSmall, s.id,
                                Tr::tr("%1 %2 on %3: ASSIGNED SLEEVE SIZE TOO SMALL.")
                                    .arg(sleeving->family, sleeving->sizeLabel, name), {}, DiagnosticCode::SleeveTooSmall});
        }
        if(!sleeving&&!s.sleevingId.isEmpty())problems.push_back({Problem::Kind::SleevingTooSmall,s.id,Tr::tr("MISSING ASSIGNED SLEEVE RECORD: %1").arg(s.sleevingId), {}, DiagnosticCode::SleeveRecordMissing});
        if(sleeving&&stack.primaryFit==SleevingFit::Unknown)
            problems.push_back({Problem::Kind::SleevingTooSmall,s.id,Tr::tr("%1: MISSING SLEEVE DIMENSIONAL DATA").arg(sleeving->sizeLabel), {}, DiagnosticCode::SleeveDimensionsMissing});
        if(sleeving&&stack.primaryFit!=SleevingFit::TooSmall&&stack.primaryFit!=SleevingFit::Unknown&&stack.primaryFit!=SleevingFit::Fits)
            problems.push_back({Problem::Kind::SleevingTooSmall,s.id,Tr::tr("%1: ASSIGNED SLEEVE OUTSIDE USABLE RANGE").arg(sleeving->sizeLabel), {}, DiagnosticCode::SleeveOutsideFitRange});
        if(sleeving&&sleeving->family.endsWith(u"RAYCHEM DR-25")&&std::any_of(s.protectionLayers.begin(),s.protectionLayers.end(),[](const auto &l){return l.tapeOverlapPercent&&belowPrimarySleeve(l);}))
            problems.push_back({Problem::Kind::ProtectionLayerReview,s.id,Tr::tr("REVIEW DR-25 PREPARATION: TE INSTALLATION GUIDANCE CALLS FOR REMOVING ADHESIVE TAPE FROM THE SUBSTRATE."), {}, DiagnosticCode::Dr25PreparationReview});
        if (sleeving && sleeving->id == u"seed-hs2-1-2" && sleeving->approximate)
            problems.push_back({Problem::Kind::ProtectionLayerReview,s.id,Tr::tr("LEGACY GENERIC APPROXIMATE SLEEVE: NO MANUFACTURER PART MAPPING. REVIEW OR EXPLICITLY REASSIGN."), {}, DiagnosticCode::LegacySleeveReview});
        if(sleeving&&sleeving->kind==SleevingKind::HeatShrink)
            problems.push_back({Problem::Kind::ProtectionLayerReview,s.id,Tr::tr("%1: REVIEW INSTALLATION PATH AND RECOVERY").arg(sleeving->sizeLabel), {}, DiagnosticCode::SleeveInstallationReview});
        for (size_t i = 0; i < stack.layers.size(); ++i) {
            const auto &f = stack.layers[i];
            const auto &layer = s.protectionLayers[i];
            const auto *part = library.sleeving(layer.sleevingId);
            const auto *tape = tapeRecord(library, layer.sleevingId);
            const QString partLabel = part ? part->family + u' ' + part->sizeLabel
                : tape ? tape->value(u"manufacturer").toString() + u' ' + tape->value(u"partNumber").toString() : isInstalledLacing(layer)?layer.extra.value(u"installedLacingMaterial").toString():layer.sleevingId;
            const auto mm = [](std::optional<double> value) {
                return value ? Tr::tr("%1 mm").arg(*value, 0, 'g', 5) : Tr::tr("unknown");
            };
            QStringList reasons;
            if (!f.coverageFits)
                reasons << withDiagnostic(DiagnosticCode::LayerCoverageExceedsBranch, Tr::tr("Installed coverage exceeds the defined branch length."));
            if (f.installationConflict)
                reasons << withDiagnostic(DiagnosticCode::LayerInstallationClearance, Tr::tr("The part cannot pass the entered installation clearance."));
            if(isInstalledLacing(layer)) reasons<<f.sizingGuidance;
            else if (layer.tapeOverlapPercent) {
                if (f.tapeQuantityUnknown) reasons << withDiagnostic(DiagnosticCode::TapeCutEstimateMissing, Tr::tr("Tape cut estimate is unavailable."));
            } else if (f.fit == SleevingFit::Unknown)
                reasons << withDiagnostic(DiagnosticCode::LayerFitUnknown, Tr::tr("Fit is unknown."));
            else if (f.fit != SleevingFit::Fits)
                reasons << withDiagnostic(DiagnosticCode::LayerOutsideFitRange, Tr::tr("The part is outside the local fit limits."));
            if (f.lockChanged)
                reasons << withDiagnostic(DiagnosticCode::LayerLockChanged,
                    Tr::tr("Locked baseline changed. Prior maximum OD %1, current %2.")
                        .arg(mm(layer.lockedUnderlayMm), mm(f.maximumUnderlayMm)));
            if (f.unverifiedPart)
                reasons << withDiagnostic(DiagnosticCode::LayerDimensionsUnverified, Tr::tr("The assigned part dimensions are unverified."));
            if (layer.cutLengthOverrideMm && f.cutLengthMm + 1e-7 < f.calculatedCutLengthMm)
                reasons << withDiagnostic(DiagnosticCode::LayerCutLengthTooShort, Tr::tr("Manual cut length %1 is below the calculated %2.")
                               .arg(mm(f.cutLengthMm), mm(f.calculatedCutLengthMm)));
            if ((f.estimatedUnderlay || f.installationUnconfirmed || !reasons.isEmpty())
                && !f.sizingGuidance.isEmpty() && !reasons.contains(f.sizingGuidance))
                reasons << f.sizingGuidance;
            if (reasons.isEmpty())
                continue;
            problems.push_back({Problem::Kind::ProtectionLayerReview, s.id,
                                Tr::tr("%1 · layer %2 · %3 · %4 to %5 from A. %6")
                                    .arg(layoutBranchLabel(harness, s)).arg(i + 1)
                                    .arg(partLabel, mm(f.interval.startMm), mm(f.interval.endMm), reasons.join(u'\n').toUpper()),
                                layer.id, DiagnosticCode::ProtectionLayerReview});
        }
    }
    for (const auto &a : harness.accessories) {
        if (a.kind == AccessoryKind::Tie && a.extra.value(u"catalogRef").isString()) {
            const auto s = std::find_if(harness.layoutSegments.begin(), harness.layoutSegments.end(), [&](const auto &s) { return s.id == a.segmentId; });
            const auto *record = catalogPartByReference(library,a.extra.value(u"catalogRef").toString());
            const auto *p = record && record->value(u"partNumber").toString()==a.partNumber ? record : nullptr;
            if (s != harness.layoutSegments.end()) {
                const auto stack = evaluateProtection(*s, library, bundleDiameter(harness, library, usage.value(s->id)), harness.settings.sleevingDiameterMarginPercent);
                const auto fit = !p || p->value(u"type").toString() != u"clamp" ? SleevingFit::Unknown
                    : applicationDiameterFit(*p, localProtectionDiameter(stack, a.offsetMm, a.offsetMm));
                if (fit != SleevingFit::Fits) {
                    const auto type=!p?QString():p->value(u"type").toString();
                    QString message;
                    if(type==u"tie") message=Tr::tr("Cable tie %1 on %2: diameter fit unknown; verify tie application range separately. Review Clamp Size offers clamp stock only; assigned tie retained.").arg(a.partNumber,layoutBranchLabel(harness,*s));
                    else if(type==u"clamp") message=Tr::tr("Clamp %1 on %2: %3. Review Clamp Size; assigned part retained.").arg(a.partNumber,layoutBranchLabel(harness,*s),
                        fit==SleevingFit::Unknown?Tr::tr("diameter fit unknown"):Tr::tr("outside documented diameter range"));
                    else message=Tr::tr("Strain relief %1 on %2: exact stock or diameter fit unknown; assigned part retained.").arg(a.partNumber,layoutBranchLabel(harness,*s));
                    const auto code = type == u"tie" ? DiagnosticCode::TieDiameterFitUnknown :
                        type != u"clamp" ? DiagnosticCode::StrainReliefStockUnknown :
                        fit == SleevingFit::Unknown ? DiagnosticCode::ClampDiameterFitUnknown :
                        DiagnosticCode::ClampOutsideDiameterRange;
                    problems.push_back({Problem::Kind::AccessoryReview,a.id,message,{},code});
                }
            }
            continue;
        }
        if (a.kind != AccessoryKind::Label || !a.extra.value(u"labelSizing").isObject()) continue;
        const auto segment = std::find_if(harness.layoutSegments.begin(), harness.layoutSegments.end(), [&](const auto &s) { return s.id == a.segmentId; });
        if (segment == harness.layoutSegments.end()) continue;
        const auto info = a.extra.value(u"labelSizing").toObject();
        if(info.value(u"labelFitVersion").toInt()==1){
            QStringList reasons;
            const double ll=info.value(u"labelMm").toDouble();
            const auto *cover=catalogPartByReference(library,a.coverSleevingId);
            const auto length=labelCoverLengths(cover?*cover:QJsonObject{},a.coverLengthMm,info);
            const double lc=a.coverSleevingId.isEmpty()?0:length.installedMaximumMm.value_or(a.coverLengthMm);
            const auto stack=evaluateProtection(*segment,library,bundleDiameter(harness,library,usage.value(segment->id)),harness.settings.sleevingDiameterMarginPercent,true);
            const auto g=labelGeometry(a,stack,ll,lc);
            const auto sleeveReason=sleeveRecommendationIssue(stack,a.offsetMm-ll/2,a.offsetMm+ll/2);
            if(!sleeveReason.isEmpty())reasons<<sleeveReason;
            else if(!g.substrate.minimumMm||!g.substrate.maximumMm)reasons<<Tr::tr("MISSING COMPLETED SLEEVE OD DATA");
            if(!constructionMeasurementsCurrent(info,stack))reasons<<Tr::tr("REVIEW COMPLETED OD MEASUREMENT APPLICABILITY");
            const auto t=labelTextDimensions(info);
            const auto warn=[&](const LabelFitCheck &check,const QString &message){
                if(check.requiredMm&&check.availableMm&&*check.requiredMm>*check.availableMm)
                    reasons<<(check.state==LabelFitState::Estimated?Tr::tr("Estimated: "):QString())+message;
            };
            warn(labelCircumferenceCheck(t,g),Tr::tr("Installed text height exceeds usable substrate circumference."));
            if(const auto *stock=catalogPartByReference(library,a.extra.value(u"catalogRef").toString())){
                warn(markerPrintHeightCheck(*stock,t),Tr::tr("Print-layout height exceeds label media capacity."));
                warn(markerPrintWidthCheck(*stock,t),Tr::tr("Print-layout width exceeds label media capacity."));
                warn(markerDiameterCheck(*stock,g),Tr::tr("Selected label outside documented cable range."));
            }
            if(auto anchor=storedLabelAnchor(a)){
                const auto center=labelAnchorCenter(harness,*segment,*anchor,ll);
                if(!center||std::abs(*center-a.offsetMm)>1e-6)reasons<<Tr::tr("Saved connector datum or route needs review; retained last placed position.");
                if(anchor->gapMm<info.value(u"datumKeepoutMm").toDouble()) reasons<<Tr::tr("Label enters measured connector keep-out.");
                if(lc>ll&&anchor->gapMm-(lc-ll)/2<info.value(u"datumKeepoutMm").toDouble())reasons<<Tr::tr("Cover may intrude into connector keep-out.");
            }
            LabelSizingLengths occupation;occupation.labelMm=ll;occupation.coverMm=lc;
            if(!labelSizingFitsBranch(occupation,a.offsetMm,segment->lengthMm,!a.coverSleevingId.isEmpty()))
                reasons<<Tr::tr("Label or cover extent is outside branch.");
            if(!a.coverSleevingId.isEmpty()){
                const auto reason=cover?labelClearCoverFit(*cover,g,info):Tr::tr("Selected cover has no exact professional record.");
                if(!reason.isEmpty())reasons<<reason;
                if(length.conditional||!length.installedMaximumMm)reasons<<Tr::tr("Installed coverage bounds need review.");
                if(length.insufficientCut||length.stockTooShort)reasons<<Tr::tr("Cover cut or stock length insufficient.");
            }
            if(info.value(u"legendText").isString()&&a.text!=info.value(u"legendText").toString())reasons<<Tr::tr("Printed legend changed; remeasure it.");
            if(!reasons.isEmpty())problems.push_back({Problem::Kind::AccessoryReview,a.id,
                Tr::tr("Label %1 on %2: %3 Review Size Label / Clear Cover.").arg(a.text,layoutBranchLabel(harness,*segment),reasons.join(u'\n').toUpper()),
                {}, DiagnosticCode::LabelReview});
            continue;
        }
        if(a.coverSleevingId.isEmpty())continue;
        const auto number = [&](QStringView key) -> std::optional<double> {
            return info.value(key).isDouble() ? std::optional(info.value(key).toDouble()) : std::nullopt;
        };
        const auto stack = evaluateProtection(*segment, library, bundleDiameter(harness, library, usage.value(segment->id)), harness.settings.sleevingDiameterMarginPercent);
        const auto *part = library.sleeving(a.coverSleevingId);
        const auto record = std::find_if(library.catalogParts.begin(), library.catalogParts.end(), [&](const auto &p) { return catalogReference(p) == a.coverSleevingId; });
        QString reason = !part || record == library.catalogParts.end() ? Tr::tr("Selected cover has no exact professional record.")
            : clearCoverFit(*record, labelUnderlay(a, stack), number(u"clearanceMm"), number(u"temperatureC"), harness.settings.sleevingDiameterMarginPercent);
        if (a.offsetMm - a.coverLengthMm / 2 < 0 || a.offsetMm + a.coverLengthMm / 2 > segment->lengthMm)
            reason += Tr::tr(" Cover extends beyond the branch.");
        if (a.coverLengthMm < info.value(u"labelMm").toDouble()) reason += Tr::tr(" Cover is shorter than the finished label.");
        if (info.value(u"legendText").isString() && a.text != info.value(u"legendText").toString())
            reason += Tr::tr(" Printed legend changed; remeasure it.");
        if (!reason.isEmpty()) problems.push_back({Problem::Kind::AccessoryReview, a.id,
            Tr::tr("Label %1 on %2: %3 Review Size Label / Clear Cover.").arg(a.text, layoutBranchLabel(harness, *segment), reason),
            {}, DiagnosticCode::LabelReview});
    }
    return problems;
}

} // namespace tbh::calc
