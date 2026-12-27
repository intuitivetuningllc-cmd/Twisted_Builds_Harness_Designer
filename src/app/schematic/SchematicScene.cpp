// SPDX-License-Identifier: GPL-3.0-or-later
#include "schematic/SchematicScene.h"
#include "model/ConnectorCatalog.h"

#include "SelectionModel.h"
#include "model/Queries.h"
#include "ui/CanvasView.h"
#include "ui/DrawingFrame.h"

#include <QPainter>
#include <QJsonArray>
#include <QPalette>

#include <algorithm>
#include <cmath>

namespace tbh::app {

SchematicScene::SchematicScene(HarnessModel *model, SelectionModel *selection, QObject *parent)
    : QGraphicsScene(parent)
    , m_model(model)
    , m_selection(selection)
{
    // Unbounded-feeling canvas; grows with items.
    setSceneRect(-5000, -5000, 10000, 10000);
    setItemIndexMethod(QGraphicsScene::BspTreeIndex);

    connect(model, &HarnessModel::harnessReset, this, &SchematicScene::rebuild);
    connect(model, &HarnessModel::libraryChanged, this, [this] {
        for (auto *item : m_connectors)
            item->setFixedCavities(fixedConnectorCavities(m_model->library(), item->connector()));
    });
    connect(model, &HarnessModel::entityAdded, this, &SchematicScene::onAdded);
    connect(model, &HarnessModel::entityChanged, this, &SchematicScene::onChanged);
    connect(model, &HarnessModel::entityRemoved, this, &SchematicScene::onRemoved);
    connect(model, &HarnessModel::placementChanged, this, &SchematicScene::onPlacementChanged);
    connect(model, &HarnessModel::sheetsChanged, this, &SchematicScene::onSheetsChanged);
    connect(model, &HarnessModel::settingsChanged, this, [this] { updateAllRoutes(); update(); });
    connect(this, &QGraphicsScene::selectionChanged, this, &SchematicScene::syncSelectionToModel);
    connect(selection, &SelectionModel::selectionChanged, this, &SchematicScene::syncSelectionFromModel);
    rebuild();
}

SchematicScene::~SchematicScene()
{
    // Deleting selected items emits selectionChanged; this object must not receive it
    // once its own destructor has run.
    const QSignalBlocker blocker(this);
    clear();
}

QPointF SchematicScene::snapped(const QPointF &point)
{
    return snapToCanvasGrid(point);
}

PlacedItem *SchematicScene::placedItem(const QString &key) const
{
    if (auto *c = m_connectors.value(key))
        return c;
    if (auto *s = m_splices.value(key))
        return s;
    if (auto *sensor = m_sensors.value(key)) return sensor;
    return m_freeEnds.value(key);
}

void SchematicScene::rebuild()
{
    m_building = true;
    {
        const QSignalBlocker blocker(this);
        clear();
    }
    m_connectors.clear();
    m_sensors.clear();
    m_splices.clear();
    m_wires.clear();
    m_hoveredWire.clear();
    m_freeEnds.clear();
    m_notes.clear();
    m_cables.clear();
    m_cablesByWire.clear();
    m_wiresByItem.clear();
    m_autoPlaced.clear();
    invalidateRoutingGeometry();

    const Harness &h = m_model->harness();
    const QString previousSheet = m_sheet;
    m_sheet = h.schematic.resolvedSheetId(m_sheet);
    for (const Connector &c : h.connectors)
        addConnector(c);
    for (const auto &sensor : h.sensors)
        addSensor(sensor);
    for (const Splice &s : h.splices)
        addSplice(s);
    for (const FreeEnd &f : h.freeEnds)
        addFreeEnd(f);
    for (const Wire &w : h.wires)
        addWire(w);
    for (const Note &n : h.notes)
        addNote(n);
    for (const Cable &c : h.cables)
        addCable(c);
    m_building = false;
    updateAllRoutes();
    applyShieldWires();
    syncSelectionFromModel();
    if (m_sheet != previousSheet)
        emit currentSheetChanged(m_sheet);
}

QString SchematicScene::sheetOf(const QString &key) const
{
    return m_model->harness().schematic.sheetOf(key);
}

bool SchematicScene::isEndOnCurrentSheet(const Wire &wire, bool endB) const
{
    const WireSheets sheets = wireSheets(m_model->harness(), wire);
    return sheets.drawnOn(m_sheet) || (endB ? sheets.tagSheetB : sheets.tagSheetA) == m_sheet;
}

bool SchematicScene::isOnCurrentSheet(const QString &key) const
{
    return m_model->harness().schematic.isOnSheet(key, m_sheet);
}

void SchematicScene::setCurrentSheet(const QString &sheetId)
{
    const QString resolved = m_model->harness().schematic.resolvedSheetId(sheetId);
    if (resolved == m_sheet)
        return;
    m_sheet = resolved;
    applySheet();
    emit currentSheetChanged(m_sheet);
}

void SchematicScene::onSheetsChanged()
{
    const QString resolved = m_model->harness().schematic.resolvedSheetId(m_sheet);
    const bool changed = resolved != m_sheet;
    m_sheet = resolved;
    applySheet(); // also refreshes the sheet names in off-sheet tags
    if (changed)
        emit currentSheetChanged(m_sheet);
}

void SchematicScene::applySheet()
{
    // Items shown on several sheets sit at their position on this one.
    auto apply = [this](PlacedItem *item) { applyPlacement(item); };
    std::for_each(m_connectors.cbegin(), m_connectors.cend(), apply);
    std::for_each(m_sensors.cbegin(), m_sensors.cend(), apply);
    std::for_each(m_splices.cbegin(), m_splices.cend(), apply);
    std::for_each(m_freeEnds.cbegin(), m_freeEnds.cend(), apply);
    for (NoteItem *note : std::as_const(m_notes))
        applyNoteSheet(note);
    updateAllRoutes();
}

void SchematicScene::applyNoteSheet(NoteItem *item)
{
    item->setVisible(m_model->harness().schematic.resolvedSheetId(item->note().sheetId) == m_sheet);
}

void SchematicScene::addSensor(const SensorDevice &sensor)
{
    if (sensor.circuit.value(u"manual").toBool()) return;
    auto *item = new SensorItem(sensor);
    addItem(item);
    m_sensors.insert(sensor.id, item);
    applyPlacement(item);
}

void SchematicScene::drawForeground(QPainter *p, const QRectF &)
{
    // Mates are drawing relationships, never a wire or a layout segment.
    p->save();
    p->setPen(QPen(palette().color(QPalette::Text),1.5,Qt::DashLine));
    for (auto *item : m_sensors) {
        if (!item->isVisible()) continue;
        const auto &device = item->device();
        const auto *plug = connectorItem(device.connectorId);
        if (!plug || !plug->isVisible()) continue;
        int row = 0;
        for (const auto &entry : device.circuit.value(u"paths").toArray()) {
            const auto path = entry.toObject();
            const auto cavity = path.value(u"cavity").toString();
            const auto &pins = plug->connector().pins;
            const auto pin = std::find_if(pins.begin(),pins.end(),[&](const Pin &pin){return pin.label == cavity;});
            if (pin != pins.end()) {
                const auto anchor = plug->pinAnchor(int(pin - pins.begin()));
                p->drawLine(anchor.point,item->terminal(row).point);
            }
            ++row;
        }
    }
    p->restore();
}

void SchematicScene::addConnector(const Connector &connector)
{
    auto *item = new ConnectorItem(connector);
    item->setFixedCavities(fixedConnectorCavities(m_model->library(), connector));
    item->setSearchText(m_search);
    addItem(item);
    m_connectors.insert(connector.id, item);
    applyPlacement(item);
}

void SchematicScene::addNote(const Note &note)
{
    if (note.canvas != NoteCanvas::Schematic)
        return;
    auto *item = new NoteItem(note, [this](const QPointF &p) { return m_snap ? snapped(p) : p; });
    addItem(item);
    m_notes.insert(note.id, item);
    applyNoteSheet(item);
}

void SchematicScene::addSplice(const Splice &splice)
{
    auto *item = new SpliceItem(splice);
    addItem(item);
    m_splices.insert(splice.id, item);
    applyPlacement(item);
}

void SchematicScene::addFreeEnd(const FreeEnd &end)
{
    auto *item = new FreeEndItem(end);
    addItem(item);
    m_freeEnds.insert(end.id, item);
    applyPlacement(item);
    if (end.extra.contains(u"sensorInstance")) item->setVisible(false);
}

void SchematicScene::addWire(const Wire &wire)
{
    auto *item = new WireItem(wire);
    addItem(item);
    m_wires.insert(wire.id, item);
    indexWire(wire);
    if (!m_building)
        updateWire(wire.id);
}

void SchematicScene::addCable(const Cable &cable)
{
    auto *item = new CableItem(cable);
    addItem(item);
    m_cables.insert(cable.id, item);
    for (const QString &id : cable.wireIds)
        m_cablesByWire.insert(id, cable.id);
    if (!m_building)
        updateCable(cable.id);
}

void SchematicScene::removeCable(const QString &id)
{
    const std::vector<QString> wireIds = m_cables.contains(id) ? m_cables.value(id)->cable().wireIds
                                                               : std::vector<QString>{};
    delete m_cables.take(id);
    for (auto it = m_cablesByWire.begin(); it != m_cablesByWire.end();) {
        if (it.value() == id)
            it = m_cablesByWire.erase(it);
        else
            ++it;
    }
    // Drawn whole again unless another cable bundles them.
    for (const QString &wireId : wireIds) {
        if (WireItem *wire = m_wires.value(wireId))
            updateWireBundleAppearance(wireId);
    }
}

void SchematicScene::updateCable(const QString &cableId)
{
    CableItem *item = m_cables.value(cableId);
    if (!item)
        return;
    std::vector<const WireItem *> conductors;
    for (const QString &id : item->cable().wireIds)
        conductors.push_back(m_wires.value(id));
    std::vector<const WireItem *> others;
    for (auto it = m_wires.cbegin(); it != m_wires.cend(); ++it) {
        if (!m_cablesByWire.contains(it.key(), cableId) && it.key() != item->cable().shieldWireId)
            others.push_back(it.value());
    }
    auto bounds = routeObstacles();
    // Existing cable gathers start at the endpoint pins. Preserve their physical
    // endpoint stub clearance while keeping the larger nonendpoint envelopes.
    for (const auto *wire : conductors) if (wire) {
        for (const auto anchor : {wire->anchorA(), wire->anchorB()}) if (anchor.connectorBody) {
            for (auto &rect : bounds) if (rect.center() == anchor.connectorBody->center())
                rect = anchor.connectorBody->adjusted(-4,-4,4,4);
        }
    }
    item->follow(conductors, others, bounds);
    // A cable draws its bundled conductors itself past their leads.
    for (const QString &id : item->cable().wireIds) {
        if (WireItem *wire = m_wires.value(id))
            updateWireBundleAppearance(id);
    }
    if (WireItem *shield = m_wires.value(item->cable().shieldWireId)) {
        QPainterPath connections;
        if (item->bundle() && shield->isVisible() && !shield->isOffSheet()) {
            const auto &bundle = *item->bundle();
            const QPointF first = bundle.path.pointAtPercent(0);
            const QPointF last = bundle.path.pointAtPercent(1);
            for (const auto &[anchor, junction] : {std::pair{shield->anchorA(), first},
                                                  std::pair{shield->anchorB(), last}}) {
                const SchematicRoute route = routeSchematicWire(anchor, {junction, 0},
                                                               SchematicRouteStyle::Angle90, bounds);
                connections.addPath(route.path);
            }
        }
        shield->setShieldConnections(connections);
    }
}

void SchematicScene::updateWireBundleAppearance(const QString &wireId)
{
    auto *wire = m_wires.value(wireId);
    if (!wire) return;
    qreal a = 0, b = 0;
    for (const QString &cableId : m_cablesByWire.values(wireId)) {
        const CableItem *cable = m_cables.value(cableId);
        if (!cable || !cable->bundle())
            continue;
        for (const CableItem::Lane &lane : cable->bundle()->lanes) {
            if (lane.wireId == wireId) {
                const qreal first = lane.visibleLeadA >= 0 ? lane.visibleLeadA : cable->bundle()->leadLength;
                const qreal last = lane.visibleLeadB >= 0 ? lane.visibleLeadB : cable->bundle()->leadLength;
                if (a == 0 || first < a) a = first;
                if (b == 0 || last < b) b = last;
            }
        }
    }
    wire->setVisibleLeads(a, b);
}

void SchematicScene::updateCables()
{
    if (m_building)
        return;
    const QList<QString> cables = m_cables.keys();
    for (const QString &id : cables)
        updateCable(id);
}

void SchematicScene::applyShieldWires()
{
    QSet<QString> shields;
    for (const Cable &c : m_model->harness().cables) {
        if (c.shielded())
            shields.insert(c.shieldWireId);
    }
    for (auto it = m_wires.cbegin(); it != m_wires.cend(); ++it) {
        it.value()->setShield(shields.contains(it.key()));
        if (!shields.contains(it.key()))
            it.value()->setShieldConnections({});
    }
}

void SchematicScene::applyPlacement(PlacedItem *item)
{
    const bool wasBuilding = m_building;
    m_building = true; // wires are updated by the caller
    const Schematic &schematic = m_model->harness().schematic;
    if (const SchematicPlacement *p = m_model->placement(item->placementKey())) {
        item->setPos(schematic.positionOn(item->placementKey(), m_sheet).value_or(p->position));
        if (auto *connector = dynamic_cast<ConnectorItem *>(item)) {
            connector->setDisplay(p->collapsed, p->maxVisibleRows);
            connector->setTransformOriginPoint(connector->bodyRect().center());
            connector->setRotation(p->extra.value(u"rotationDegrees").toInt() % 360);
        } else if (auto *sensor = dynamic_cast<SensorItem *>(item)) {
            sensor->setTransformOriginPoint(sensor->boundingRect().center());
            sensor->setRotation(p->extra.value(u"rotationDegrees").toInt() % 360);
            sensor->setTransform(p->extra.value(u"flip").toBool()
                ? QTransform().translate(sensor->boundingRect().width(),0).scale(-1,1) : QTransform{});
        }
    } else if (!schematic.explicitlyUnplaced(item->placementKey())&&!m_autoPlaced.contains(item->placementKey())) {
        // Laid out once; switching sheets must not move it again.
        item->setPos(nextFreePosition(sheetOf(item->placementKey())));
        m_autoPlaced.insert(item->placementKey());
    }
    const auto *end = dynamic_cast<FreeEndItem *>(item);
    item->setVisible(isOnCurrentSheet(item->placementKey()) && (!end || !end->freeEnd().extra.contains(u"sensorInstance")));
    m_building = wasBuilding;
}

QPointF SchematicScene::nextFreePosition(const QString &sheetId) const
{
    qreal right = 0;
    qreal top = 0;
    bool any = false;
    const Schematic &schematic = m_model->harness().schematic;
    // Scene rect the item has on `sheetId` (its item position is the one on the current sheet).
    auto rectOn = [&](const PlacedItem *item) -> std::optional<QRectF> {
        if (!schematic.isOnSheet(item->placementKey(), sheetId))
            return std::nullopt;
        const QPointF pos = schematic.positionOn(item->placementKey(), sheetId).value_or(item->pos());
        return item->boundingRect().translated(pos);
    };
    for (auto *c : m_connectors) {
        const auto rect = rectOn(c);
        if (!rect)
            continue;
        const QRectF r = *rect;
        right = any ? std::max(right, r.right()) : r.right();
        top = any ? std::min(top, r.top()) : r.top();
        any = true;
    }
    for (const auto &items : {QList<PlacedItem *>(m_sensors.cbegin(),m_sensors.cend()),
                              QList<PlacedItem *>(m_splices.cbegin(), m_splices.cend()),
                              QList<PlacedItem *>(m_freeEnds.cbegin(), m_freeEnds.cend())}) {
        for (PlacedItem *item : items) {
            const auto rect = rectOn(item);
            if (!rect)
                continue;
            const QRectF r = *rect;
            right = any ? std::max(right, r.right()) : r.right();
            any = true;
        }
    }
    return any ? snapped(QPointF(right + 80, top)) : QPointF(0, 0);
}

QStringList SchematicScene::endKeys(const Wire &wire)
{
    QStringList keys;
    for (const WireEnd *end : {&wire.endA, &wire.endB}) {
        if (const auto *pin = std::get_if<PinRef>(end))
            keys << pin->connectorId;
        else if (const auto *splice = std::get_if<SpliceRef>(end))
            keys << splice->spliceId;
        else
            keys << std::get<FreeEndRef>(*end).freeEndId;
    }
    return keys;
}

void SchematicScene::indexWire(const Wire &wire)
{
    for (const QString &key : endKeys(wire)) {
        if (!m_wiresByItem.contains(key, wire.id))
            m_wiresByItem.insert(key, wire.id);
    }
}

void SchematicScene::unindexWire(const QString &wireId)
{
    for (auto it = m_wiresByItem.begin(); it != m_wiresByItem.end();) {
        if (it.value() == wireId)
            it = m_wiresByItem.erase(it);
        else
            ++it;
    }
}

QPointF SchematicScene::endReference(const WireEnd &end) const
{
    if (const auto *pin = std::get_if<PinRef>(&end)) {
        if (auto *item = m_connectors.value(pin->connectorId))
            return item->sceneBoundingRect().center();
    } else if (const auto *splice = std::get_if<SpliceRef>(&end)) {
        if (auto *item = m_splices.value(splice->spliceId))
            return item->scenePos();
    } else if (auto *item = m_freeEnds.value(std::get<FreeEndRef>(end).freeEndId)) {
        return item->scenePos();
    }
    return {};
}

Anchor SchematicScene::endAnchor(const Wire &wire, bool endB) const
{
    const WireEnd &end = endB ? wire.endB : wire.endA;
    const WireEnd &other = endB ? wire.endA : wire.endB;
    const WireLead lead = endB ? wire.leadB : wire.leadA;
    // The other end's position means nothing on another sheet: face right, towards the tag.
    const bool sameSheet = wireSheets(m_model->harness(), wire).drawnOn(m_sheet);
    const QPointF towards = sameSheet ? endReference(other) : endReference(end) + QPointF(1e5, 0);
    if (const auto *pin = std::get_if<PinRef>(&end)) {
        if (auto *item = m_connectors.value(pin->connectorId))
            return item->pinAnchor(item->rowOfPin(pin->pinId));
    } else if (const auto *splice = std::get_if<SpliceRef>(&end)) {
        if (auto *item = m_splices.value(splice->spliceId))
            return item->anchor(lead);
    } else if (auto *item = m_freeEnds.value(std::get<FreeEndRef>(end).freeEndId)) {
        const auto &extra = item->freeEnd().extra;
        if (auto *sensor = sensorItem(extra.value(u"sensorInstance").toString()))
            return sensor->terminal(extra.value(u"terminalRow").toInt());
        return item->anchor(towards, lead);
    }
    return {};
}

void SchematicScene::updateWire(const QString &wireId)
{
    routeWire(wireId);
    separateOverlappingRuns();
    updateCables();
}

std::vector<QRectF> SchematicScene::routeObstacles(qreal additionalClearance) const
{
    if (!m_obstacleBodies) {
        m_obstacleBodies.emplace();
        m_obstacleBodies->reserve(size_t(m_connectors.size()));
        for (const ConnectorItem *connector : m_connectors) {
            if (connector->isVisible()) m_obstacleBodies->push_back(connector->mapRectToScene(connector->bodyRect()));
        }
    }
    auto obstacles = *m_obstacleBodies;
    const qreal clearance = m_model->harness().settings.schematicWireClearance + additionalClearance;
    for (auto &rect : obstacles) rect.adjust(-clearance, -clearance, clearance, clearance);
    return obstacles;
}

void SchematicScene::invalidateRoutingGeometry()
{
    m_obstacleBodies.reset();
    m_routeLanesValid = false;
}

void SchematicScene::refreshRouteLanes() const
{
    if (m_routeLanesValid) return;
    m_routeLanes.clear();
    QHash<QPair<QString, QString>, qreal> nextLane;
    const auto &h = m_model->harness();
    for (const auto &wire : h.wires) {
        auto first = wireEndItemId(wire.endA), last = wireEndItemId(wire.endB);
        if (last < first) std::swap(first, last);
        auto &lane = nextLane[{first, last}];
        m_routeLanes.insert(wire.id, lane);
        if (wireSheets(h, wire).drawnOn(m_sheet)) lane = std::min<qreal>(lane + 4, 16);
    }
    m_routeLanesValid = true;
}

SchematicRoute SchematicScene::previewRoute(const Anchor &a, const Anchor &b, SchematicRouteStyle style,
                                            std::optional<qreal> run, const std::vector<QPointF> &bends, const QString &wireId) const
{
    qreal lane = 0;
    if (!run && bends.empty()) {
        refreshRouteLanes();
        lane = m_routeLanes.value(wireId);
    }
    const auto routed = routeSchematicWire(a, b, style, routeObstacles(lane), run, bends);
    // Never make an otherwise routable wire fail solely for aesthetic separation.
    return lane > 0 && routed.blocked ? routeSchematicWire(a, b, style, routeObstacles(), run, bends) : routed;
}

void SchematicScene::previewWireBend(const QString &wireId, std::optional<qreal> run, const std::vector<QPointF> &bends)
{
    WireItem *item = m_wires.value(wireId);
    const Anchor a = item->anchorA();
    const Anchor b = item->anchorB();
    item->setRoute(a, b, previewRoute(a, b, item->wire().schematicRouteStyle, run, bends, wireId), run, bends);
    updateCables();
}

void SchematicScene::updateAllRoutes()
{
    invalidateRoutingGeometry();
    for (const Wire &wire : m_model->harness().wires)
        routeWire(wire.id);
    separateOverlappingRuns();
    updateCables();
}

void SchematicScene::separateOverlappingRuns()
{
    // Intervals share a lane only when their vertical spans do not overlap.
    // Model order is persistent across reloads, unlike QHash iteration order.
    constexpr qreal spacing = 11;
    struct Run { qreal x, top, bottom; int element; };
    const auto verticalRuns=[](const QPainterPath &path) {
        std::vector<Run> runs;
        for(int i=1;i<path.elementCount();++i) {
            const auto a=path.elementAt(i-1), b=path.elementAt(i);
            if(b.isLineTo() && std::abs(a.x-b.x)<0.01 && std::abs(a.y-b.y)>=8)
                runs.push_back({a.x,std::min(a.y,b.y),std::max(a.y,b.y),i});
        }
        return runs;
    };
    const auto obstacles=routeObstacles(-m_model->harness().settings.schematicWireClearance+4);
    std::vector<Run> occupied;
    const auto available=[&](const Run &r,qreal x) {
        return std::none_of(occupied.begin(),occupied.end(),[&](const Run &other){
            return std::abs(x-other.x)<spacing-0.01 && std::min(r.bottom,other.bottom)-std::max(r.top,other.top)>1;
        });
    };
    for(const auto &wire:m_model->harness().wires) {
        auto *item=m_wires.value(wire.id);
        if(!item || !item->isVisible() || item->isOffSheet())continue;
        auto path=item->originalRoutePath();
        std::vector<QPointF> bends;
        // Cable geometry is built from the original conductor routes, so retain its lanes.
        const bool movable=!item->routingWarning() && !m_cablesByWire.contains(wire.id) && !item->isShield();
        for(const auto &run:verticalRuns(path)) {
            if(movable && !available(run,run.x)) {
                // Translate the adjacent rounded corners along with the straight run.
                // Their neighbouring horizontal leads absorb the displacement.
                int first=run.element-1,last=run.element;
                if(path.elementAt(first).type==QPainterPath::CurveToDataElement && first>=4)first-=3;
                if(last+3<path.elementCount() && path.elementAt(last+1).type==QPainterPath::CurveToElement)last+=3;
                if(first>0 && last+1<path.elementCount()) {
                    for(int lane=1;lane<=64;++lane) {
                        bool moved=false;
                        const auto startSide=item->anchorA().outward().x();
                        const int preferred=startSide<0?-1:1;
                        for(int direction:{preferred,-preferred}) {
                            const qreal delta=direction*lane*spacing;
                            if(!available(run,run.x+delta))continue;
                            auto candidate=path;
                            const auto cornerShift=[&](int a,int b){
                                const auto x=path.elementAt(a),y=path.elementAt(b);
                                const qreal dx=y.x-x.x,dy=y.y-x.y;
                                return wire.schematicRouteStyle==SchematicRouteStyle::Angle45 && std::abs(dx)>0.01 && std::abs(std::abs(dx)-std::abs(dy))<0.01 ? delta*dy/dx : qreal(0);
                            };
                            const qreal firstY=cornerShift(first-1,first),lastY=cornerShift(last,last+1);
                            for(int i=first;i<=last;++i) {
                                const auto e=path.elementAt(i);
                                candidate.setElementPositionAt(i,e.x+delta,e.y+(i<run.element?firstY:lastY));
                            }
                            const auto a=candidate.elementAt(run.element-1),b=candidate.elementAt(run.element);
                            const Run shifted{a.x,std::min(a.y,b.y),std::max(a.y,b.y),run.element};
                            if(shifted.bottom-shifted.top<8 || !available(shifted,a.x))continue;
                            const auto endpointExit=[&](const Anchor &anchor,int adjacent){
                                const auto p=candidate.elementAt(adjacent);
                                return anchor.outward().isNull() || QPointF::dotProduct(QPointF(p.x,p.y)-anchor.point,anchor.outward())>=8;
                            };
                            if(first==1 && !endpointExit(item->anchorA(),first))continue;
                            if(last==candidate.elementCount()-2 && !endpointExit(item->anchorB(),last))continue;
                            // Keep the real endpoint exits and reject every candidate crossing a connector body.
                            if(crossesSchematicObstacle(candidate,obstacles))continue;
                            path=candidate;
                            bends.push_back(QPointF(a.x,a.y));bends.push_back(QPointF(b.x,b.y));
                            moved=true;break;
                        }
                        if(moved)break;
                    }
                }
            }
            const auto a=path.elementAt(run.element-1),b=path.elementAt(run.element);
            occupied.push_back({a.x,std::min(a.y,b.y),std::max(a.y,b.y),run.element});
        }
        item->setDisplayRoute(path,bends);
    }
}

void SchematicScene::routeWire(const QString &wireId)
{
    WireItem *item = m_wires.value(wireId);
    const Wire *wire = m_model->find<Wire>(wireId);
    if (!item || !wire)
        return;
    const Harness &h = m_model->harness();
    const WireSheets sheets = wireSheets(h, *wire);
    if (sheets.drawnOn(m_sheet)) {
        item->setVisible(true);
        // A dragged route is kept per sheet, like item positions.
        const std::optional<QPointF> route = h.schematic.positionOn(wireId, m_sheet);
        const SchematicPlacement *placement = m_model->placement(wireId);
        const auto bendMode = placement ? placement->bendModeOn(m_sheet) : SchematicBendMode::LegacyRun;
        const auto bends = placement ? placement->bendPointsOn(h.schematic.resolvedSheetId(placement->sheetId), m_sheet)
                                     : std::vector<QPointF>();
        const auto run = route && bendMode == SchematicBendMode::LegacyRun ? std::optional(route->x()) : std::nullopt;
        const Anchor a = endAnchor(*wire, false);
        const Anchor b = endAnchor(*wire, true);
        item->setRoute(a, b, previewRoute(a, b, wire->schematicRouteStyle, run, bends, wireId), run, bends);
        return;
    }
    const bool aHere = sheets.sheets.empty() && sheets.tagSheetA == m_sheet;
    const bool bHere = sheets.sheets.empty() && sheets.tagSheetB == m_sheet && !aHere;
    item->setVisible(aHere || bHere);
    if (aHere || bHere) {
        const WireEnd &far = aHere ? wire->endB : wire->endA;
        const int farSheet = h.schematic.sheetIndex(aHere ? sheets.tagSheetB : sheets.tagSheetA);
        item->setOffSheet(endAnchor(*wire, !aHere), QStringLiteral("%1 (%2)").arg(
                                                         describeWireEnd(h, far), sheetDisplayName(h.schematic, farSheet)),
                          routeObstacles());
    }
}

void SchematicScene::updateWiresOf(const QString &key)
{
    if (m_connectors.contains(key)) {
        updateAllRoutes();
        return;
    }
    const QList<QString> wires = m_wiresByItem.values(key);
    for (const QString &wireId : wires)
        routeWire(wireId);
    separateOverlappingRuns();
    updateCables();
}

void SchematicScene::itemMoved(PlacedItem *item)
{
    if (!m_building) {
        updateWiresOf(item->placementKey());
        if (!m_sensors.isEmpty()) {
            update();
            if (item->type() == SensorItemType)
                for (const auto &end : m_model->harness().freeEnds)
                    if (end.extra.value(u"sensorInstance").toString() == item->placementKey())
                        updateWiresOf(end.id);
        }
    }
}

void SchematicScene::onAdded(EntityKind kind, const QString &id)
{
    switch (kind) {
    case EntityKind::LayoutNode:
    case EntityKind::LayoutSegment:
    case EntityKind::BomExtra:
    case EntityKind::LayoutAccessory:
        break;
    case EntityKind::Note:
        addNote(*m_model->find<Note>(id));
        break;
    case EntityKind::Sensor:
        addSensor(*m_model->find<SensorDevice>(id));
        updateAllRoutes();
        break;
    case EntityKind::Connector:
        addConnector(*m_model->find<Connector>(id));
        updateWiresOf(id);
        break;
    case EntityKind::Splice:
        addSplice(*m_model->find<Splice>(id));
        updateWiresOf(id);
        break;
    case EntityKind::FreeEnd:
        addFreeEnd(*m_model->find<FreeEnd>(id));
        updateWiresOf(id);
        break;
    case EntityKind::Wire:
        m_routeLanesValid = false;
        addWire(*m_model->find<Wire>(id));
        applyShieldWires(); // undoing a delete may bring back a shield
        break;
    case EntityKind::Cable:
        addCable(*m_model->find<Cable>(id));
        applyShieldWires();
        break;
    }
}

void SchematicScene::onChanged(EntityKind kind, const QString &id)
{
    switch (kind) {
    case EntityKind::LayoutNode:
    case EntityKind::LayoutSegment:
    case EntityKind::BomExtra:
    case EntityKind::LayoutAccessory:
        break;
    case EntityKind::Note:
        if (NoteItem *item = m_notes.value(id)) {
            item->setNote(*m_model->find<Note>(id));
            applyNoteSheet(item);
        }
        break;
    case EntityKind::Sensor:
        if (auto *item = sensorItem(id)) item->setDevice(*m_model->find<SensorDevice>(id));
        updateAllRoutes();
        break;
    case EntityKind::Connector:
        if (auto *item = m_connectors.value(id)) {
            const QRectF oldBody = item->bodyRect();
            item->setConnector(*m_model->find<Connector>(id));
            item->setFixedCavities(fixedConnectorCavities(m_model->library(), item->connector()));
            if (oldBody != item->bodyRect()) updateWiresOf(id);
            else {
                // The body stayed put. Pin order, side and off-sheet tag names
                // may still change, so reroute the attached wires only.
                for (const auto &wireId : m_wiresByItem.values(id)) routeWire(wireId);
                separateOverlappingRuns();
                updateCables();
            }
        }
        break;
    case EntityKind::Splice:
        if (auto *item = m_splices.value(id)) {
            item->setSplice(*m_model->find<Splice>(id));
            updateWiresOf(id); // off-sheet tags name it
        }
        break;
    case EntityKind::FreeEnd:
        if (auto *item = m_freeEnds.value(id)) {
            item->setFreeEnd(*m_model->find<FreeEnd>(id));
            updateWiresOf(id);
        }
        break;
    case EntityKind::Wire:
        if (auto *item = m_wires.value(id)) {
            const Wire &wire = *m_model->find<Wire>(id);
            const Wire old = item->wire();
            item->setWire(wire);
            if (old.endA != wire.endA || old.endB != wire.endB) {
                unindexWire(id);
                indexWire(wire);
                updateAllRoutes();  // the old and new endpoint pairs have new lane assignments
            } else if (old.leadA != wire.leadA || old.leadB != wire.leadB || old.schematicRouteStyle != wire.schematicRouteStyle) {
                updateWire(id);
            } else {
                for (const auto &cable : m_cablesByWire.values(id)) updateCable(cable);
            }
        }
        break;
    case EntityKind::Cable:
        if (CableItem *item = m_cables.value(id)) {
            const Cable &cable = *m_model->find<Cable>(id);
            const std::vector<QString> oldWireIds = item->cable().wireIds;
            item->setCable(cable);
            // Conductors may have changed: index them again.
            for (auto it = m_cablesByWire.begin(); it != m_cablesByWire.end();)
                it = it.value() == id ? m_cablesByWire.erase(it) : std::next(it);
            for (const QString &wireId : cable.wireIds)
                m_cablesByWire.insert(wireId, id);
            updateCable(id);
            for (const QString &wireId : oldWireIds) { // conductors no longer in the cable
                if (WireItem *wire = m_wires.value(wireId))
                    updateWireBundleAppearance(wireId);
            }
            applyShieldWires();
        }
        break;
    }
}

void SchematicScene::onRemoved(EntityKind kind, const QString &id)
{
    switch (kind) {
    case EntityKind::LayoutNode:
    case EntityKind::LayoutSegment:
    case EntityKind::BomExtra:
    case EntityKind::LayoutAccessory:
        break;
    case EntityKind::Note:
        delete m_notes.take(id);
        break;
    case EntityKind::Sensor:
        delete m_sensors.take(id);
        updateAllRoutes();
        break;
    case EntityKind::Connector:
        delete m_connectors.take(id);
        updateAllRoutes();
        break;
    case EntityKind::Splice:
        delete m_splices.take(id);
        break;
    case EntityKind::FreeEnd:
        delete m_freeEnds.take(id);
        break;
    case EntityKind::Wire:
        delete m_wires.take(id);
        unindexWire(id);
        updateAllRoutes();
        break;
    case EntityKind::Cable:
        removeCable(id);
        applyShieldWires();
        break;
    }
}

void SchematicScene::onPlacementChanged(const QString &key)
{
    if (PlacedItem *item = placedItem(key)) {
        applyPlacement(item);
        invalidateRoutingGeometry();
        updateAllRoutes();
    } else if (m_wires.contains(key)) {
        updateWire(key); // a dragged wire route
    } else if (const QString suffix = Schematic::wireSheetKey({}); key.endsWith(suffix)) {
        updateAllRoutes(); // the sheet changes parallel route lane assignments
    }
}

void SchematicScene::syncSelectionToModel()
{
    if (m_syncingSelection)
        return;
    Selection selection;
    for (QGraphicsItem *item : selectedItems()) {
        switch (item->type()) {
        case SensorItemType:
            selection.sensors.insert(static_cast<SensorItem *>(item)->placementKey());
            break;
        case ConnectorItemType:
            selection.connectors.insert(static_cast<ConnectorItem *>(item)->id());
            break;
        case SpliceItemType:
            selection.splices.insert(static_cast<SpliceItem *>(item)->id());
            break;
        case WireItemType:
            selection.wires.insert(static_cast<WireItem *>(item)->id());
            break;
        case FreeEndItemType:
            selection.freeEnds.insert(static_cast<FreeEndItem *>(item)->id());
            break;
        case NoteItemType:
            selection.notes.insert(static_cast<NoteItem *>(item)->id());
            break;
        case CableItemType:
            selection.cables.insert(static_cast<CableItem *>(item)->id());
            break;
        default:
            break;
        }
    }
    m_syncingSelection = true;
    m_selection->setSelection(selection);
    m_syncingSelection = false;
    refreshTracePins();
}

void SchematicScene::syncSelectionFromModel()
{
    if (m_syncingSelection)
        return;
    m_syncingSelection = true;
    const Selection &s = m_selection->selection();
    for (auto it=m_sensors.cbegin();it!=m_sensors.cend();++it)
        it.value()->setSelected(s.sensors.contains(it.key()));
    followSelectionSheet(s);
    for (auto it = m_connectors.cbegin(); it != m_connectors.cend(); ++it)
        it.value()->setSelected(s.connectors.contains(it.key()));
    for (auto it = m_splices.cbegin(); it != m_splices.cend(); ++it)
        it.value()->setSelected(s.splices.contains(it.key()));
    for (auto it = m_wires.cbegin(); it != m_wires.cend(); ++it)
        it.value()->setSelected(s.wires.contains(it.key()));
    for (auto it = m_freeEnds.cbegin(); it != m_freeEnds.cend(); ++it)
        it.value()->setSelected(s.freeEnds.contains(it.key()));
    for (auto it = m_notes.cbegin(); it != m_notes.cend(); ++it)
        it.value()->setSelected(s.notes.contains(it.key()));
    for (auto it = m_cables.cbegin(); it != m_cables.cend(); ++it)
        it.value()->setSelected(s.cables.contains(it.key()));
    m_syncingSelection = false;
    refreshTracePins();
}

void SchematicScene::followSelectionSheet(const Selection &s)
{
    // Sheets of the selected items, in model order; stay if any of them is shown here.
    const Harness &h = m_model->harness();
    std::vector<QString> sheets;
    auto addItem = [&](const QString &key) {
        const std::vector<QString> on = h.schematic.sheetsOf(key);
        sheets.insert(sheets.end(), on.begin(), on.end());
    };
    for (const SensorDevice &sensor : h.sensors)
        if (s.sensors.contains(sensor.id)) addItem(sensor.id);
    for (const Connector &c : h.connectors) {
        if (s.connectors.contains(c.id))
            addItem(c.id);
    }
    for (const Splice &sp : h.splices) {
        if (s.splices.contains(sp.id))
            addItem(sp.id);
    }
    for (const FreeEnd &f : h.freeEnds) {
        if (s.freeEnds.contains(f.id))
            addItem(f.id);
    }
    for (const Wire &w : h.wires) {
        if (s.wires.contains(w.id)) {
            const WireSheets on = wireSheets(h, w);
            sheets.insert(sheets.end(), on.sheets.begin(), on.sheets.end());
            for (const QString &sheet : {on.tagSheetA, on.tagSheetB}) {
                if (!sheet.isEmpty())
                    sheets.push_back(sheet);
            }
        }
    }
    for (const Note &n : h.notes) {
        if (n.canvas == NoteCanvas::Schematic && s.notes.contains(n.id))
            sheets.push_back(h.schematic.resolvedSheetId(n.sheetId));
    }
    if (sheets.empty() || std::find(sheets.begin(), sheets.end(), m_sheet) != sheets.end())
        return;
    setCurrentSheet(sheets.front());
}

void SchematicScene::setHoveredWire(const QString &id)
{
    if(m_hoveredWire==id)return;
    m_hoveredWire=id;refreshTracePins();
}

void SchematicScene::refreshTracePins()
{
    QHash<QString,QSet<QString>> pins;
    auto wires=m_selection->selection().wires;
    if(!m_hoveredWire.isEmpty())wires.insert(m_hoveredWire);
    for(const auto &id:wires)if(const auto *wire=m_model->find<Wire>(id))
        for(const auto &end:{wire->endA,wire->endB})if(const auto *pin=std::get_if<PinRef>(&end))pins[pin->connectorId].insert(pin->pinId);
    for(auto it=m_connectors.cbegin();it!=m_connectors.cend();++it)it.value()->setTracePins(pins.value(it.key()));
}

void SchematicScene::setHighlight(const std::optional<calc::HighlightSet> &set)
{
    m_highlight = set;
    applyHighlight();
}

void SchematicScene::applyHighlight()
{
    constexpr qreal kDimmed = 0.18;
    const calc::HighlightSet *set = m_highlight ? &*m_highlight : nullptr;
    auto opacity = [set](const QSet<QString> &ids, const QString &id) {
        return !set || ids.contains(id) ? 1.0 : kDimmed;
    };
    for (auto it = m_connectors.cbegin(); it != m_connectors.cend(); ++it) {
        it.value()->setOpacity(set ? opacity(set->connectors, it.key()) : 1.0);
        QSet<QString> pins;
        if (set) {
            const QString prefix = it.key() + QLatin1Char('/');
            for (const QString &key : set->pins) {
                if (key.startsWith(prefix))
                    pins.insert(key.mid(prefix.size()));
            }
        }
        it.value()->setRelatedPins(set != nullptr, pins);
    }
    for (auto it = m_splices.cbegin(); it != m_splices.cend(); ++it)
        it.value()->setOpacity(set ? opacity(set->splices, it.key()) : 1.0);
    for (auto it = m_wires.cbegin(); it != m_wires.cend(); ++it)
        it.value()->setOpacity(set ? opacity(set->wires, it.key()) : 1.0);
    for (auto it = m_freeEnds.cbegin(); it != m_freeEnds.cend(); ++it)
        it.value()->setOpacity(set ? opacity(set->freeEnds, it.key()) : 1.0);
    for (auto it = m_cables.cbegin(); it != m_cables.cend(); ++it)
        it.value()->setOpacity(set ? opacity(set->cables, it.key()) : 1.0);
}

void SchematicScene::setSearchText(const QString &text)
{
    m_search = text;
    for (auto *item : std::as_const(m_connectors))
        item->setSearchText(text);
}

std::vector<std::pair<QString, int>> SchematicScene::searchMatches() const
{
    std::vector<std::pair<QString, int>> matches;
    for (const Connector &c : m_model->harness().connectors) {
        if (auto *item = m_connectors.value(c.id)) {
            for (int row : item->searchMatches())
                matches.emplace_back(c.id, row);
        }
    }
    return matches;
}

void SchematicScene::drawBackground(QPainter *painter, const QRectF &rect)
{
    drawCanvasBackground(painter, rect, palette());
}

} // namespace tbh::app
