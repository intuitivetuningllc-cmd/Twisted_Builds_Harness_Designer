// SPDX-License-Identifier: GPL-3.0-or-later
#include "schematic/SchematicView.h"

#include "Document.h"
#include "Preferences.h"
#include "SelectionModel.h"
#include "calc/Highlight.h"
#include "calc/WireLength.h"
#include "commands/EditOps.h"
#include "commands/EntityCommands.h"
#include "commands/UndoBatch.h"
#include "io/DeviceDefinition.h"
#include "io/DeviceApplications.h"
#include "commands/CatalogPlacement.h"
#include "commands/SensorCommands.h"
#include "ui/SensorSetup.h"
#include "ui/AmperageDialog.h"
#include <QCheckBox>
#include <QTextBrowser>
#include <QVBoxLayout>
#include <QPainter>
#include <QJsonArray>
#include "io/HarnessJson.h"
#include "layout/LayoutItems.h"
#include "model/Fragment.h"
#include "model/ConnectorCatalog.h"
#include "model/Queries.h"
#include "schematic/SchematicScene.h"
#include "ui/ConnectorEdits.h"
#include "ui/ConnectorPreview.h"
#include "ui/Format.h"

#include <QApplication>
#include <QActionGroup>
#include <QClipboard>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGraphicsPathItem>
#include <QInputDialog>
#include <QHelpEvent>
#include <QToolTip>
#include "io/Review151.h"
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace tbh::app {

using namespace Qt::StringLiterals;

namespace {

constexpr auto kFragmentMime = "application/x-twisted-harness-fragment";

} // namespace

SchematicView::SchematicView(Document *document, SelectionModel *selection, QWidget *parent)
    : CanvasView(parent)
    , m_document(document)
    , m_selection(selection)
    , m_scene(new SchematicScene(document->model(), selection, this))
{
    setScene(m_scene);
    setMouseTracking(true);
    viewport()->setMouseTracking(true);
    const int routeStyle = QSettings().value(u"schematic/newWireRouteStyle"_s, int(SchematicRouteStyle::Angle45)).toInt();
    if (routeStyle >= int(SchematicRouteStyle::Angle45) && routeStyle <= int(SchematicRouteStyle::Direct))
        m_newRouteStyle = SchematicRouteStyle(routeStyle);
    setAccessibleName(tr("Schematic editor"));
    setAccessibleDescription(tr("Connectors, splices and wires. Press ] or [ to move between items, arrow "
                                "keys to move the selection, F2 to rename, Delete to delete."));
    centerOn(QPointF(400, 300));

    connect(document->model(), &HarnessModel::harnessReset, this, [this] {
        closeEditor();
        cancelPlacement();
        cancelWire();
        m_blankConnectors.clear();
        m_hoverWire.clear();
        m_pasteCount = 0;
        fitWhenShown();
    });
    connect(m_scene, &SchematicScene::currentSheetChanged, this, &SchematicView::fitWhenShown);
}

void SchematicView::setTool(Tool tool)
{
    m_tool = tool;
    cancelWire();
    viewport()->setCursor(tool == Tool::Wire ? Qt::CrossCursor : Qt::ArrowCursor);
    emit toolChanged(tool);
}

void SchematicView::setSnapToGrid(bool on)
{
    m_scene->setSnapToGrid(on);
}

// ---- mouse --------------------------------------------------------------------

SchematicView::DropTarget SchematicView::targetAt(const QPointF &scenePos) const
{
    DropTarget target;
    for (QGraphicsItem *item : m_scene->items(scenePos)) {
        if (item->type() == ConnectorItemType) {
            auto *connector = static_cast<ConnectorItem *>(item);
            const auto hit = connector->hitTest(connector->mapFromScene(scenePos));
            if (hit.row >= 0) {
                target.connector = connector;
                target.row = hit.row;
                target.end = PinRef{connector->id(), connector->connector().pins[size_t(hit.row)].id};
            }
            return target;
        }
        if (item->type() == SpliceItemType) {
            target.splice = static_cast<SpliceItem *>(item);
            target.end = SpliceRef{target.splice->id()};
            target.lead = target.splice->leadAt(item->mapFromScene(scenePos));
            return target;
        }
        if (item->type() == FreeEndItemType) {
            target.freeEnd = static_cast<FreeEndItem *>(item);
            target.end = FreeEndRef{target.freeEnd->id()};
            target.lead = target.freeEnd->leadAt(item->mapFromScene(scenePos));
            return target;
        }
    }
    return target;
}

WireItem *SchematicView::wireToDragAt(const QPoint &viewPos, bool chooseAmbiguous) const
{
    struct Hit { WireItem *wire; qreal distance; };
    std::vector<Hit> hits;
    for(QGraphicsItem *item:items(QRect(viewPos-QPoint(5,5),QSize(11,11)),Qt::IntersectsItemShape)) {
        if(item->type()!=WireItemType)continue;
        auto *wire=static_cast<WireItem *>(item);
        qreal distance=std::numeric_limits<qreal>::infinity();
        for(const auto &polygon:viewportTransform().map(wire->routePath()).toSubpathPolygons())
            for(qsizetype i=1;i<polygon.size();++i) {
                const auto a=polygon[i-1],v=polygon[i]-a;
                const auto squared=QPointF::dotProduct(v,v);
                const auto t=squared>0?std::clamp(QPointF::dotProduct(QPointF(viewPos)-a,v)/squared,qreal(0),qreal(1)):0;
                distance=std::min(distance,QLineF(QPointF(viewPos),a+t*v).length());
            }
        if(distance<=5 || wire->shape().contains(wire->mapFromScene(mapToScene(viewPos))))hits.push_back({wire,distance});
    }
    if(hits.empty())return nullptr;
    std::stable_sort(hits.begin(),hits.end(),[](const auto &a,const auto &b){return a.distance<b.distance;});
    if(chooseAmbiguous && hits.size()>1 && hits[1].distance-hits[0].distance<1.5) {
        QMenu choices;
        const auto &h=m_document->model()->harness();
        QHash<QAction *,WireItem *> candidates;
        for(const auto &hit:hits) {
            if(hit.distance-hits[0].distance>=1.5)break;
            const auto &w=hit.wire->wire();
            auto *action=choices.addAction(tr("%1 %2 [%3/%4] · %5 → %6").arg(w.circuitId,w.name,w.baseColor,w.stripeColor,
                describeWireEnd(h,w.endA),describeWireEnd(h,w.endB)));
            candidates.insert(action,hit.wire);
        }
        return candidates.value(choices.exec(viewport()->mapToGlobal(viewPos)));
    }
    return hits.front().wire;
}

void SchematicView::traceHoveredWire(const QString &id)
{
    if(id==m_hoverWire)return;
    if(auto *previous=m_scene->wireItem(m_hoverWire))previous->setTraceHovered(false);
    m_hoverWire=id;
    m_scene->setHoveredWire(id);
    if(auto *current=m_scene->wireItem(id))current->setTraceHovered(true);
}

bool SchematicView::isLeadAt(const QPointF &scenePos) const
{
    for (QGraphicsItem *item : m_scene->items(scenePos)) {
        if (item->type() == ConnectorItemType) {
            auto *connector = static_cast<ConnectorItem *>(item);
            return connector->hitTest(connector->mapFromScene(scenePos)).part == ConnectorItem::Part::PinStub;
        }
        if (item->type() == SpliceItemType)
            return static_cast<SpliceItem *>(item)->isStubAt(item->mapFromScene(scenePos));
        if (item->type() == FreeEndItemType)
            return static_cast<FreeEndItem *>(item)->isStubAt(item->mapFromScene(scenePos));
    }
    return false;
}

void SchematicView::setHover(const DropTarget &target)
{
    if (m_hoverConnector && m_hoverConnector != target.connector)
        m_hoverConnector->setHoverRow(-1);
    if (m_hoverSplice && m_hoverSplice != target.splice)
        m_hoverSplice->setHighlighted(false);
    if (m_hoverFreeEnd && m_hoverFreeEnd != target.freeEnd)
        m_hoverFreeEnd->setHighlighted(false);
    m_hoverConnector = target.connector;
    m_hoverSplice = target.splice;
    m_hoverFreeEnd = target.freeEnd;
    if (m_hoverConnector)
        m_hoverConnector->setHoverRow(target.row);
    if (m_hoverSplice)
        m_hoverSplice->setHighlighted(true);
    if (m_hoverFreeEnd)
        m_hoverFreeEnd->setHighlighted(true);
}

void SchematicView::mousePressEvent(QMouseEvent *event)
{
    closeEditor();
    if (event->button() == Qt::RightButton) {
        // The scene clears the selection on a press no item accepts (wires do not take
        // right presses), so a right-click on a selected item keeps the whole selection
        // for the context menu.
        if (QGraphicsItem *item = itemAt(event->pos()); item && item->isSelected()) {
            event->accept();
            return;
        }
    }
    if (event->button() != Qt::LeftButton) {
        CanvasView::mousePressEvent(event);
        return;
    }

    const QPointF scenePos = mapToScene(event->pos());
    if (const auto endB = selectedWireEndAt(event->pos())) {
        m_reattachWire = *m_selection->selection().wires.begin();
        m_reattachEndB = *endB;
        m_pressPos = event->pos();
        m_preview = new QGraphicsPathItem;
        m_preview->setPen(QPen(palette().color(QPalette::Highlight), 2, Qt::DashLine));
        m_preview->setZValue(10);
        m_scene->addItem(m_preview);
        return;
    }
    QGraphicsItem *item = itemAt(event->pos());
    if(!item && m_tool==Tool::Select)item=wireToDragAt(event->pos());
    if (item && item->type() == NoteItemType) {
        auto *note = static_cast<NoteItem *>(item);
        if (note->isResizeHandleAt(note->mapFromScene(scenePos))) {
            m_resizeNote = note->id();
            m_resizePressScene = scenePos;
            m_resizeStartSize = *note->note().frameSize;
            return;
        }
    }
    if (item && item->type() == ConnectorItemType) {
        auto *connector = static_cast<ConnectorItem *>(item);
        const auto hit = connector->hitTest(connector->mapFromScene(scenePos));
        switch (hit.part) {
        case ConnectorItem::Part::Collapse:
            toggleCollapsed(connector);
            return;
        case ConnectorItem::Part::Minus:
            changePinCount(this, m_document, connector->id(), connector->rowCount() - 1);
            return;
        case ConnectorItem::Part::Plus:
            changePinCount(this, m_document, connector->id(), connector->rowCount() + 1);
            return;
        case ConnectorItem::Part::Count:
            editPinCount(connector->id());
            return;
        case ConnectorItem::Part::PinLabel:
        case ConnectorItem::Part::PinCircuit:
        case ConnectorItem::Part::PinStub:
            if (!(event->modifiers() & Qt::ControlModifier) && !connector->isSelected()) {
                m_scene->clearSelection();
                connector->setSelected(true);
            }
            beginWire(PinRef{connector->id(), connector->connector().pins[size_t(hit.row)].id}, event->pos());
            return;
        default:
            break;
        }
    } else if (item && item->type() == SpliceItemType
               && (m_tool == Tool::Wire || static_cast<SpliceItem *>(item)->isStubAt(item->mapFromScene(scenePos)))) {
        auto *splice = static_cast<SpliceItem *>(item);
        beginWire(SpliceRef{splice->id()}, event->pos(), splice->leadAt(item->mapFromScene(scenePos)));
        return;
    } else if (item && item->type() == FreeEndItemType
               && (m_tool == Tool::Wire || static_cast<FreeEndItem *>(item)->isStubAt(item->mapFromScene(scenePos)))) {
        auto *freeEnd = static_cast<FreeEndItem *>(item);
        beginWire(FreeEndRef{freeEnd->id()}, event->pos(), freeEnd->leadAt(item->mapFromScene(scenePos)));
        return;
    }

    if (item && item->type() == WireItemType) {
        // Wires overlap where they share a pin row or run: grab the one whose vertical run
        // (what a drag moves) is under the mouse, not just the topmost. Raised above the
        // others for the press so the view selects it too.
        WireItem *grabbed = wireToDragAt(event->pos(), true);
        if(!grabbed)return;
        item = grabbed;
        if(event->modifiers()&Qt::ControlModifier)grabbed->setSelected(!grabbed->isSelected());
        else if(!grabbed->isSelected()) {m_scene->clearSelection();grabbed->setSelected(true);}
        if(!grabbed->isSelected())return;
        event->accept();
    } else CanvasView::mousePressEvent(event);
    if (item && item->type() == WireItemType && m_tool == Tool::Select
        && !static_cast<WireItem *>(item)->isOffSheet()) {
        auto *wire = static_cast<WireItem *>(item);
        m_routeWire = wire->id();
        m_routeDragging = false;
        m_routePressScene = scenePos;
        m_routeBends = wire->bends();
        m_routeLegacyDrag = wire->wire().schematicRouteStyle == SchematicRouteStyle::Legacy && m_routeBends.empty() && wire->laneBends().empty();
        if (m_routeLegacyDrag) {
            m_routeStart = QPointF(wire->runX(), 0);
        } else {
            const qreal radius = std::max<qreal>(5, 8 / std::max<qreal>(0.001, std::abs(transform().m11())));
            if (const auto near = wire->nearestBend(scenePos, radius)) {
                m_routeBendIndex = *near;
                m_routeStart = m_routeBends[*near];
            } else {
                m_routeBendIndex = wire->bendInsertionIndex(scenePos);
                m_routeStart = scenePos;
                m_routeBends.insert(m_routeBends.begin() + qsizetype(m_routeBendIndex), scenePos);
            }
        }
        m_pressPos = event->pos();
        return;
    }
    rememberPressPositions();
}

void SchematicView::mouseMoveEvent(QMouseEvent *event)
{
    if (m_wirePending && !m_wireDrawing
        && (event->pos() - m_pressPos).manhattanLength() >= QApplication::startDragDistance()) {
        m_wireDrawing = true;
        m_preview = new QGraphicsPathItem;
        QPen pen(palette().color(QPalette::Highlight), 2, Qt::DashLine);
        m_preview->setPen(pen);
        m_preview->setZValue(10);
        m_scene->addItem(m_preview);
    }
    if (m_wireDrawing) {
        updateWirePreview(mapToScene(event->pos()));
        return;
    }
    if (m_wirePending)
        return;
    if (!m_resizeNote.isEmpty()) {
        if (NoteItem *note = m_scene->noteItem(m_resizeNote)) {
            QSizeF size = m_resizeStartSize + QSizeF(mapToScene(event->pos()).x() - m_resizePressScene.x(),
                                                     mapToScene(event->pos()).y() - m_resizePressScene.y());
            if (m_scene->snapToGrid()) {
                const QPointF corner = SchematicScene::snapped(note->pos() + QPointF(size.width(), size.height()));
                size = QSizeF(corner.x() - note->pos().x(), corner.y() - note->pos().y());
            }
            note->previewFrameSize(size);
        }
        return;
    }
    if (!m_reattachWire.isEmpty()) {
        const QPointF scenePos = mapToScene(event->pos());
        const DropTarget target = targetAt(scenePos);
        setHover(target);
        const Wire *wire = m_document->model()->find<Wire>(m_reattachWire);
        Anchor end{scenePos, 0};
        const QPointF from = wire ? m_scene->endAnchor(*wire, !m_reattachEndB).point : scenePos;
        if (target.connector)
            end = target.connector->pinAnchor(target.row);
        else if (target.splice)
            end = target.splice->anchor(target.lead);
        else if (target.freeEnd)
            end = target.freeEnd->anchor(from, target.lead);
        if (wire) {
            const auto *placement = m_document->model()->placement(wire->id);
            const auto mode = placement ? placement->bendModeOn(m_scene->currentSheet()) : SchematicBendMode::LegacyRun;
            const auto &schematic = m_document->model()->harness().schematic;
            const auto point = schematic.positionOn(wire->id, m_scene->currentSheet());
            const auto run = point && mode == SchematicBendMode::LegacyRun ? std::optional(point->x()) : std::nullopt;
            const auto bends = placement ? placement->bendPointsOn(schematic.resolvedSheetId(placement->sheetId),
                                                                   m_scene->currentSheet()) : std::vector<QPointF>();
            const Anchor anchor = m_scene->endAnchor(*wire, !m_reattachEndB);
            showWirePreview(m_scene->previewRoute(m_reattachEndB ? anchor : end, m_reattachEndB ? end : anchor,
                                                  wire->schematicRouteStyle, run, bends));
        }
        return;
    }
    if (!m_routeWire.isEmpty() && (event->buttons() & Qt::LeftButton)) {
        if (!m_routeDragging
            && (event->pos() - m_pressPos).manhattanLength() >= QApplication::startDragDistance())
            m_routeDragging = true;
        if (m_routeDragging && m_scene->wireItem(m_routeWire)) {
            QPointF bend = m_routeStart + mapToScene(event->pos()) - m_routePressScene;
            if (m_scene->snapToGrid())
                bend = SchematicScene::snapped(bend);
            if (!m_routeLegacyDrag)
                m_routeBends[m_routeBendIndex] = bend;
            m_scene->previewWireBend(m_routeWire, m_routeLegacyDrag ? std::optional(bend.x()) : std::nullopt, m_routeBends);
        }
        return;
    }
    if (event->buttons() == Qt::NoButton && m_tool == Tool::Select) {
        const QPointF scenePos = mapToScene(event->pos());
        const QGraphicsItem *item = itemAt(event->pos());
        const auto *hovered=!item || item->type()==WireItemType?wireToDragAt(event->pos()):nullptr;
        traceHoveredWire(hovered?hovered->id():QString());
        Qt::CursorShape cursor = Qt::ArrowCursor;
        if (selectedWireEndAt(event->pos()))
            cursor = Qt::SizeAllCursor; // grab handle: drag the end elsewhere
        else if (isLeadAt(scenePos))
            cursor = Qt::CrossCursor;
        else if (hovered) {
            const auto *wire = hovered;
            cursor = wire->wire().schematicRouteStyle == SchematicRouteStyle::Legacy && wire->bends().empty()
                ? Qt::SizeHorCursor : Qt::SizeAllCursor;
        }
        else if (item && item->type() == NoteItemType
                 && static_cast<const NoteItem *>(item)->isResizeHandleAt(item->mapFromScene(scenePos)))
            cursor = Qt::SizeFDiagCursor;
        viewport()->setCursor(cursor);
    }
    CanvasView::mouseMoveEvent(event);
    if (event->buttons() & Qt::LeftButton)
        moveFollowers();
}

void SchematicView::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_wirePending && event->button() == Qt::LeftButton) {
        if (m_wireDrawing) {
            finishWire(mapToScene(event->pos()));
        } else {
            // A plain click on a pin row selects that pin (for highlighting).
            const WireEnd start = m_wireStart;
            cancelWire();
            if (const auto *pin = std::get_if<PinRef>(&start)) {
                Selection selection;
                if (event->modifiers() & Qt::ControlModifier)
                    selection = m_selection->selection();
                selection.connectors.insert(pin->connectorId);
                selection.pins.insert(calc::pinKey(pin->connectorId, pin->pinId));
                m_selection->setSelection(selection);
            }
        }
        return;
    }
    if (!m_resizeNote.isEmpty() && event->button() == Qt::LeftButton) {
        const QString id = std::exchange(m_resizeNote, {});
        NoteItem *item = m_scene->noteItem(id);
        const Note *note = m_document->model()->find<Note>(id);
        if (item && note && item->note().frameSize != note->frameSize) {
            Note updated = *note;
            updated.frameSize = item->note().frameSize;
            m_document->undoStack()->push(
                new UpdateEntityCommand<Note>(m_document->model(), updated, tr("Resize outline")));
        }
        return;
    }
    if (!m_reattachWire.isEmpty() && event->button() == Qt::LeftButton) {
        if ((event->pos() - m_pressPos).manhattanLength() < QApplication::startDragDistance())
            cancelWire(); // a click on the end, not a drag
        else
            finishReattach(mapToScene(event->pos()));
        return;
    }
    if (!m_routeWire.isEmpty() && event->button() == Qt::LeftButton) {
        CanvasView::mouseReleaseEvent(event);
        finishRouteDrag();
        return;
    }
    CanvasView::mouseReleaseEvent(event);
    if (event->button() == Qt::LeftButton) {
        setHover({});
        commitMoves();
    }
}

void SchematicView::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        CanvasView::mouseDoubleClickEvent(event);
        return;
    }
    cancelWire();
    const QPointF scenePos = mapToScene(event->pos());
    QGraphicsItem *item = itemAt(event->pos());
    if(!item || item->type()==WireItemType)item=wireToDragAt(event->pos(),true);
    if (!item)
        return;
    switch (item->type()) {
    case SensorItemType:
        editSensor(static_cast<SensorItem *>(item)->placementKey());
        break;
    case ConnectorItemType: {
        auto *connector = static_cast<ConnectorItem *>(item);
        const auto hit = connector->hitTest(connector->mapFromScene(scenePos));
        if (hit.part == ConnectorItem::Part::PinLabel)
            editPinCell(connector->id(), hit.row, 0);
        else if (hit.part == ConnectorItem::Part::PinCircuit)
            editPinCell(connector->id(), hit.row, 1);
        else if (hit.part == ConnectorItem::Part::Title)
            editConnectorTitle(connector->id());
        return;
    }
    case WireItemType:
        if (auto *wire = static_cast<WireItem *>(item); wire->tagRect().contains(scenePos)) {
            goToOtherSheet(wire->id());
            return;
        }
        [[fallthrough]];
    case SpliceItemType:
    case FreeEndItemType:
        m_scene->clearSelection();
        item->setSelected(true);
        renameSelection();
        return;
    case NoteItemType:
        editNote(static_cast<NoteItem *>(item)->id());
        return;
    default:
        return;
    }
}

bool SchematicView::wheelOverItem(QWheelEvent *event)
{
    if (event->modifiers() & Qt::ControlModifier)
        return false;
    QGraphicsItem *item = itemAt(event->position().toPoint());
    if (!item || item->type() != ConnectorItemType)
        return false;
    auto *connector = static_cast<ConnectorItem *>(item);
    if (!connector->isScrollMode())
        return false;
    const int rows = -event->angleDelta().y() / 40; // 3 rows per notch
    if (rows != 0 && connector->scrollRows(rows))
        m_scene->itemMoved(connector); // re-anchor wires
    return true;
}

void SchematicView::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        if (m_wirePending || !m_reattachWire.isEmpty()) {
            cancelWire();
        } else if (!m_routeWire.isEmpty()) {
            cancelRouteDrag();
        } else {
            m_scene->clearSelection();
            find({});
        }
        return;
    }
    CanvasView::keyPressEvent(event);
}

// ---- wire drawing ---------------------------------------------------------------

void SchematicView::beginWire(const WireEnd &start, const QPoint &pressPos, WireLead lead)
{
    m_wirePending = true;
    m_wireDrawing = false;
    m_wireStart = start;
    m_wireStartLead = lead;
    m_pressPos = pressPos;
}

Anchor SchematicView::startAnchor(const QPointF &towards) const
{
    if (const auto *pin = std::get_if<PinRef>(&m_wireStart)) {
        if (auto *item = m_scene->connectorItem(pin->connectorId))
            return item->pinAnchor(item->rowOfPin(pin->pinId));
    } else if (const auto *splice = std::get_if<SpliceRef>(&m_wireStart)) {
        if (auto *item = m_scene->spliceItem(splice->spliceId))
            return item->anchor(m_wireStartLead);
    } else if (auto *item = m_scene->freeEndItem(std::get<FreeEndRef>(m_wireStart).freeEndId)) {
        return item->anchor(towards, m_wireStartLead);
    }
    return {};
}

void SchematicView::updateWirePreview(const QPointF &scenePos)
{
    const DropTarget target = targetAt(scenePos);
    setHover(target);
    Anchor end{scenePos, 0};
    if (target.connector)
        end = target.connector->pinAnchor(target.row);
    else if (target.splice)
        end = target.splice->anchor(target.lead);
    else if (target.freeEnd)
        end = target.freeEnd->anchor(startAnchor(scenePos).point, target.lead);
    showWirePreview(m_scene->previewRoute(startAnchor(end.point), end, m_newRouteStyle));
}

void SchematicView::showWirePreview(const SchematicRoute &route)
{
    QPen pen = m_preview->pen();
    pen.setColor(route.blocked || route.bendUnavailable ? QColor(213, 70, 42) : palette().color(QPalette::Highlight));
    m_preview->setPen(pen);
    m_preview->setPath(route.path);
}

void SchematicView::finishWire(const QPointF &scenePos)
{
    const DropTarget target = targetAt(scenePos);
    const WireEnd start = m_wireStart;
    const WireLead startLead = m_wireStartLead;
    cancelWire();
    if (target.end && *target.end == start)
        return; // dropped back on the start

    Wire wire = newWire(start);
    wire.leadA = startLead;
    wire.leadB = target.lead; // Auto on a pin or empty space
    const QString id = wire.id;
    QUndoStack *stack = m_document->undoStack();
    stack->beginMacro(tr("Add wire"));
    // Dropped on empty space: the wire ends in a new flying lead there.
    wire.endB = target.end ? *target.end : WireEnd(addFreeEndAt(FreeEndKind::FlyingLead, scenePos));
    // addWire() also names the wire and copies circuit text to an empty pin at the other end.
    SchematicPlacement drawnOn; // the sheet it is drawn on (its ends may be on others too)
    drawnOn.sheetId = m_scene->currentSheet();
    const QString wireSheet = Schematic::wireSheetKey(wire.id);
    stack->push(addWire(m_document->model(), std::move(wire), {{wireSheet, drawnOn}}, tr("Add wire")).release());
    stack->endMacro();
    Selection selection;
    selection.wires.insert(id);
    m_selection->setSelection(selection);
}

Wire SchematicView::newWire(const WireEnd &start) const
{
    const WireStyle &style = m_document->wireStyle();
    Wire wire;
    wire.id = newId();
    wire.endA = start;
    wire.baseColor = style.baseColor;
    wire.stripeColor = style.stripeColor;
    wire.gauge = style.gauge;
    wire.wireTypeId = style.wireTypeId;
    if (!style.wireFamily.isEmpty())
        wire.extra[u"wireFamily"] = style.wireFamily;
    wire.schematicRouteStyle = m_newRouteStyle;
    return wire;
}

void SchematicView::cancelWire()
{
    m_reattachWire.clear();
    m_wirePending = false;
    m_wireDrawing = false;
    delete m_preview;
    m_preview = nullptr;
    setHover({});
}

// ---- re-attach --------------------------------------------------------------------

std::optional<bool> SchematicView::selectedWireEndAt(const QPoint &viewPos) const
{
    const Selection &s = m_selection->selection();
    if (s.wires.size() != 1 || !s.connectors.isEmpty() || !s.splices.isEmpty() || !s.freeEnds.isEmpty())
        return std::nullopt;
    const Wire *wire = m_document->model()->find<Wire>(*s.wires.begin());
    if (!wire)
        return std::nullopt;
    // Generous, so the end handle is easy to hit at any zoom; the nearer end wins.
    constexpr qreal kGrabRadius = 12; // pixels
    std::optional<bool> nearest;
    qreal best = kGrabRadius;
    for (bool endB : {false, true}) {
        if (!m_scene->isEndOnCurrentSheet(*wire, endB))
            continue; // that end is on another sheet
        const QPointF anchor = mapFromScene(m_scene->endAnchor(*wire, endB).point);
        const qreal distance = QLineF(anchor, QPointF(viewPos)).length();
        if (distance <= best) {
            best = distance;
            nearest = endB;
        }
    }
    return nearest;
}

void SchematicView::finishReattach(const QPointF &scenePos)
{
    const QString wireId = m_reattachWire;
    const bool endB = m_reattachEndB;
    cancelWire();
    const DropTarget target = targetAt(scenePos);
    QUndoStack *stack = m_document->undoStack();
    if (target.end) {
        if (auto command = setWireEnd(m_document->model(), wireId, endB, *target.end, target.lead))
            stack->push(command.release());
    } else {
        // Dropped on empty space: the end moves to a new flying lead there.
        stack->beginMacro(tr("Re-attach wire"));
        const FreeEndRef end = addFreeEndAt(FreeEndKind::FlyingLead, scenePos);
        stack->push(setWireEnd(m_document->model(), wireId, endB, end).release());
        stack->endMacro();
    }
    Selection selection;
    selection.wires.insert(wireId);
    m_selection->setSelection(selection);
}

// ---- moving -----------------------------------------------------------------------

std::vector<PlacedItem *> SchematicView::selectedPlacedItems() const
{
    std::vector<PlacedItem *> items;
    for (QGraphicsItem *item : m_scene->selectedItems()) {
        const int type = item->type();
        if (type == ConnectorItemType || type == SensorItemType || type == SpliceItemType || type == FreeEndItemType)
            items.push_back(static_cast<PlacedItem *>(item));
    }
    return items;
}

void SchematicView::finishRouteDrag()
{
    const QString wireId = std::exchange(m_routeWire, {});
    const bool dragged = std::exchange(m_routeDragging, false);
    WireItem *wire = m_scene->wireItem(wireId);
    if (!dragged || !wire)
        return;
    if (m_routeLegacyDrag && wire->runX() != m_routeStart.x())
        saveWireBend(wireId, QPointF(wire->runX(), 0), SchematicBendMode::LegacyRun);
    else if (!m_routeLegacyDrag && m_routeBends[m_routeBendIndex] != m_routeStart)
        saveWireBends(wireId, m_routeBends);
    else
        m_scene->updateWire(wireId);
}

void SchematicView::saveWireBend(const QString &wireId, QPointF position, SchematicBendMode mode)
{
    SchematicPlacement placement = placementAt(wireId, position);
    placement.setBendModeOn(m_scene->currentSheet(), mode);
    m_document->undoStack()->push(new SetPlacementsCommand(
        m_document->model(), {{wireId, placement}}, tr("Adjust schematic wire bend")));
}

void SchematicView::saveWireBends(const QString &wireId, const std::vector<QPointF> &bends)
{
    SchematicPlacement placement = placementAt(wireId, bends.empty() ? QPointF() : bends.front());
    const auto &schematic = m_document->model()->harness().schematic;
    placement.setBendPointsOn(schematic.resolvedSheetId(placement.sheetId), m_scene->currentSheet(), bends);
    m_document->undoStack()->push(new SetPlacementsCommand(
        m_document->model(), {{wireId, placement}}, tr("Adjust schematic wire bends")));
}

void SchematicView::cancelRouteDrag()
{
    if (m_routeDragging)
        m_scene->updateWire(m_routeWire); // back to the stored route
    m_routeWire.clear();
    m_routeDragging = false;
}

void SchematicView::rememberPressPositions()
{
    m_pressPositions.clear();
    m_notePressPositions.clear();
    for (PlacedItem *item : selectedPlacedItems())
        m_pressPositions[item->placementKey()] = item->pos();
    for (QGraphicsItem *item : m_scene->selectedItems()) {
        if (item->type() == NoteItemType)
            m_notePressPositions[static_cast<NoteItem *>(item)->id()] = item->pos();
    }
    // What lies wholly inside a selected outline moves with it.
    m_followerPositions.clear();
    m_followerNotePositions.clear();
    m_followLeader.clear();
    for (const auto &[id, pos] : std::map(m_notePressPositions)) {
        NoteItem *frame = m_scene->noteItem(id);
        if (!frame || !frame->isFrame())
            continue;
        if (m_followLeader.isEmpty()) {
            m_followLeader = id;
            m_leaderPressPos = pos;
        }
        for (QGraphicsItem *inside : m_scene->items(frame->frameSceneRect(), Qt::ContainsItemBoundingRect)) {
            if (!inside->isVisible() || inside->isSelected() || inside == frame)
                continue;
            const int type = inside->type();
            if (type == ConnectorItemType || type == SpliceItemType || type == FreeEndItemType) {
                const QString key = static_cast<PlacedItem *>(inside)->placementKey();
                m_followerPositions.emplace(key, inside->pos());
                m_pressPositions.emplace(key, inside->pos());
            } else if (type == NoteItemType) {
                const QString note = static_cast<NoteItem *>(inside)->id();
                m_followerNotePositions.emplace(note, inside->pos());
                m_notePressPositions.emplace(note, inside->pos());
            }
        }
    }
}

void SchematicView::moveFollowers()
{
    if (m_followLeader.isEmpty())
        return;
    NoteItem *leader = m_scene->noteItem(m_followLeader);
    if (!leader)
        return;
    const QPointF delta = leader->pos() - m_leaderPressPos;
    for (const auto &[key, pos] : m_followerPositions) {
        if (PlacedItem *item = m_scene->placedItem(key); item && item->pos() != pos + delta)
            item->setPos(pos + delta);
    }
    for (const auto &[id, pos] : m_followerNotePositions) {
        if (NoteItem *item = m_scene->noteItem(id); item && item->pos() != pos + delta)
            item->setPos(pos + delta);
    }
}

SchematicPlacement SchematicView::placementAt(const QString &key, const QPointF &position) const
{
    const Schematic &schematic = m_document->model()->harness().schematic;
    const SchematicPlacement *old = m_document->model()->placement(key);
    SchematicPlacement placement = old ? *old : SchematicPlacement{};
    if (!old)
        placement.sheetId = m_scene->currentSheet(); // a new placement starts on this sheet
    placement.setPositionOn(schematic.resolvedSheetId(placement.sheetId), m_scene->currentSheet(), position);
    return placement;
}

void SchematicView::commitMoves()
{
    std::map<QString, std::optional<SchematicPlacement>> changes;
    for (const auto &[key, before] : m_pressPositions) {
        PlacedItem *item = m_scene->placedItem(key);
        if (!item || item->pos() == before)
            continue;
        changes[key] = placementAt(key, item->pos());
    }
    m_pressPositions.clear();
    HarnessModel *model = m_document->model();
    auto macro = std::make_unique<QUndoCommand>(tr("Move"));
    if (!changes.empty())
        new SetPlacementsCommand(model, changes, {}, macro.get());
    for (const auto &[id, before] : m_notePressPositions) {
        NoteItem *item = m_scene->noteItem(id);
        const Note *note = model->find<Note>(id);
        if (!item || !note || item->pos() == before)
            continue;
        Note updated = *note;
        updated.position = item->pos();
        new UpdateEntityCommand<Note>(model, updated, {}, macro.get());
    }
    m_notePressPositions.clear();
    m_followerPositions.clear();
    m_followerNotePositions.clear();
    m_followLeader.clear();
    if (macro->childCount() > 0)
        m_document->undoStack()->push(macro.release());
}

bool SchematicView::nudgeSelection(const QPointF &delta)
{
    rememberPressPositions();
    if (m_pressPositions.empty() && m_notePressPositions.empty())
        return false;
    for (const auto &[key, pos] : m_pressPositions) // the selection and what its outlines hold
        m_scene->placedItem(key)->setPos(pos + delta);
    for (const auto &[id, pos] : m_notePressPositions)
        m_scene->noteItem(id)->setPos(pos + delta);
    commitMoves();
    return true;
}

void SchematicView::toggleCollapsed(ConnectorItem *item)
{
    setConnectorDisplay(item->id(), !item->isCollapsed(), item->maxVisibleRows());
}

void SchematicView::setConnectorDisplay(const QString &connectorId, bool collapsed, int maxVisibleRows)
{
    ConnectorItem *item = m_scene->connectorItem(connectorId);
    if (!item || (item->isCollapsed() == collapsed && item->maxVisibleRows() == maxVisibleRows))
        return;
    SchematicPlacement placement = placementAt(connectorId, item->pos());
    placement.collapsed = collapsed;
    placement.maxVisibleRows = maxVisibleRows;
    QString text = tr("Change connector display");
    if (collapsed != item->isCollapsed())
        text = collapsed ? tr("Collapse connector") : tr("Expand connector");
    m_document->undoStack()->push(
        new SetPlacementsCommand(m_document->model(), {{connectorId, placement}}, text));
}

// ---- inline editing ---------------------------------------------------------------

void SchematicView::editPinCell(const QString &connectorId, int row, int column)
{
    ConnectorItem *item = m_scene->connectorItem(connectorId);
    if (!item || row < 0 || row >= item->rowCount())
        return;
    if (item->isCollapsed())
        return;
    item->ensureRowVisible(row);
    m_scene->itemMoved(item);
    ensureVisible(item->mapRectToScene(item->rowRect(row)), 40, 40);
    const Pin &pin = item->connector().pins[size_t(row)];
    if (column == 0 && item->fixedCavities())
        column = 1;
    const QRectF cell = column == 0 ? item->labelCellRect(row) : item->circuitCellRect(row);
    const QString pinId = pin.id;
    editText(item->mapRectToScene(cell), column == 0 ? pin.label : pin.circuitText,
             [this, connectorId, pinId, row, column](const QString &value, Nav nav) {
                 HarnessModel *model = m_document->model();
                 const Connector *current = model->find<Connector>(connectorId);
                 if (!current)
                     return;
                 if (column == 0 && fixedConnectorCavities(model->library(), *current)) return;
                 Connector updated = *current;
                 for (Pin &p : updated.pins) {
                     if (p.id != pinId)
                         continue;
                     QString &field = column == 0 ? p.label : p.circuitText;
                     if (field != value) {
                         field = value;
                         m_document->undoStack()->push(
                             updateConnector(model, updated,
                                             column == 0 ? tr("Edit pin label") : tr("Edit circuit text"))
                                 .release());
                     }
                     break;
                 }
                 int nextRow = row;
                 int nextColumn = column;
                 switch (nav) {
                 case Nav::None:
                     return;
                 case Nav::Down:
                     ++nextRow;
                     break;
                 case Nav::Up:
                     --nextRow;
                     break;
                 case Nav::Next:
                     nextColumn = column == 0 ? 1 : 0;
                     nextRow += column == 0 ? 0 : 1;
                     break;
                 case Nav::Previous:
                     nextColumn = column == 0 ? 1 : 0;
                     nextRow -= column == 0 ? 1 : 0;
                     break;
                 }
                 QTimer::singleShot(0, this, [this, connectorId, nextRow, nextColumn] {
                     editPinCell(connectorId, nextRow, nextColumn);
                 });
             },
             column == 1 ? preferences::circuitSuggestionsFor(m_document->model()->harness()) : QStringList{});
}

void SchematicView::editConnectorTitle(const QString &connectorId)
{
    ConnectorItem *item = m_scene->connectorItem(connectorId);
    if (!item)
        return;
    editText(item->mapRectToScene(item->titleRect()), item->connector().label,
             [this, connectorId](const QString &value, Nav) {
                 HarnessModel *model = m_document->model();
                 const Connector *current = model->find<Connector>(connectorId);
                 if (!current || current->label == value)
                     return;
                 Connector updated = *current;
                 updated.label = value;
                 m_document->undoStack()->push(
                     new UpdateEntityCommand<Connector>(model, updated, tr("Rename connector")));
             });
}

void SchematicView::editPinCount(const QString &connectorId)
{
    ConnectorItem *item = m_scene->connectorItem(connectorId);
    if (!item || item->fixedCavities())
        return;
    editText(item->mapRectToScene(item->countRect()), QString::number(item->rowCount()),
             [this, connectorId](const QString &value, Nav) {
                 bool ok = false;
                 const int count = value.trimmed().toInt(&ok);
                 if (!ok || count < kMinPins || count > kMaxPins) {
                     emit statusMessage(tr("Pin count must be a whole number from %1 to %2.")
                                            .arg(kMinPins)
                                            .arg(kMaxPins));
                     return;
                 }
                 // Defer: a confirmation dialog must not open inside the editor's focus-out.
                 QTimer::singleShot(0, this, [this, connectorId, count] {
                     changePinCount(this, m_document, connectorId, count);
                 });
             });
}

void SchematicView::renameSelection()
{
    const QList<QGraphicsItem *> selected = m_scene->selectedItems();
    if (selected.size() != 1)
        return;
    QGraphicsItem *item = selected.first();
    HarnessModel *model = m_document->model();
    switch (item->type()) {
    case ConnectorItemType:
        editConnectorTitle(static_cast<ConnectorItem *>(item)->id());
        return;
    case SpliceItemType: {
        const QString id = static_cast<SpliceItem *>(item)->id();
        editText(item->mapRectToScene(QRectF(-60, -28, 120, 18)), model->find<Splice>(id)->label,
                 [this, id](const QString &value, Nav) {
                     HarnessModel *m = m_document->model();
                     Splice s = *m->find<Splice>(id);
                     if (s.label == value)
                         return;
                     s.label = value;
                     m_document->undoStack()->push(new UpdateEntityCommand<Splice>(m, s, tr("Rename splice")));
                 });
        return;
    }
    case FreeEndItemType: {
        const QString id = static_cast<FreeEndItem *>(item)->id();
        editText(item->mapRectToScene(QRectF(-60, -30, 120, 18)), model->find<FreeEnd>(id)->label,
                 [this, id](const QString &value, Nav) {
                     HarnessModel *m = m_document->model();
                     FreeEnd f = *m->find<FreeEnd>(id);
                     f.label = value;
                     if (auto command = updateFreeEnd(m, f, tr("Rename free end")))
                         m_document->undoStack()->push(command.release());
                 });
        return;
    }
    case WireItemType: {
        const QString wireId = static_cast<WireItem *>(item)->id();
        const QPointF center = item->boundingRect().center();
        editText(QRectF(center - QPointF(90, 10), QSizeF(180, 20)), model->find<Wire>(wireId)->name,
                 [this, wireId](const QString &value, Nav) {
                     HarnessModel *m = m_document->model();
                     Wire w = *m->find<Wire>(wireId);
                     if (w.name == value)
                         return;
                     w.name = value;
                     m_document->undoStack()->push(new UpdateEntityCommand<Wire>(m, w, tr("Rename wire")));
                 });
        return;
    }
    default:
        return;
    }
}

// ---- actions ------------------------------------------------------------------------

QString SchematicView::uniqueLabel(const QString &prefix, bool splice) const
{
    QSet<QString> used;
    const Harness &h = m_document->model()->harness();
    for (const auto &sensor : h.sensors) used.insert(sensor.label);
    if (splice) {
        for (const Splice &s : h.splices)
            used.insert(s.label);
    } else {
        for (const Connector &c : h.connectors)
            used.insert(c.label);
    }
    for (int n = 1;; ++n) {
        const QString label = prefix + QString::number(n);
        if (!used.contains(label))
            return label;
    }
}

QPointF SchematicView::viewCenterSnapped() const
{
    return SchematicScene::snapped(mapToScene(viewport()->rect().center()));
}

QPointF SchematicView::placementPosition(std::optional<QPointF> position) const
{
    if (!position) return viewCenterSnapped();
    return m_scene->snapToGrid() ? SchematicScene::snapped(*position) : *position;
}

QPointF SchematicView::unoccupiedPosition(QPointF position) const
{
    // Step diagonally past any connector or splice already sitting exactly here, so a new item
    // added repeatedly at the view center is visibly offset instead of stacked out of sight.
    const Harness &h = m_document->model()->harness();
    QSet<QString> ids;
    for (const Connector &c : h.connectors)
        ids.insert(c.id);
    for (const Splice &s : h.splices)
        ids.insert(s.id);
    for (const FreeEnd &f : h.freeEnds)
        ids.insert(f.id);
    const QString sheet = m_scene->currentSheet();
    auto occupied = [&](const QPointF &p) {
        for (const QString &key : std::as_const(ids)) {
            if (const auto pos = h.schematic.positionOn(key, sheet); pos && (*pos - p).manhattanLength() < 1)
                return true;
        }
        return false;
    };
    const QPointF step(2 * kCanvasGrid, 2 * kCanvasGrid);
    while (occupied(position))
        position += step;
    return position;
}

void SchematicView::drawForeground(QPainter *painter, const QRectF &rect)
{
    CanvasView::drawForeground(painter,rect);
    if (!m_inspector) return;
    painter->save();
    for (auto it=m_inspection.cbegin();it!=m_inspection.cend();++it) {
        if (auto *wire=m_scene->wireItem(it.key()); wire && wire->isVisible()) {
            const auto path = wire->mapToScene(wire->routePath());
            auto color = it.value();
            color.setAlpha(100);
            painter->setPen(QPen(color,9,Qt::SolidLine,Qt::RoundCap));
            painter->drawPath(path);
            painter->setPen(palette().color(QPalette::Text));
            painter->drawText(path.pointAtPercent(.5)+QPointF(4,-9),m_branchLabels.value(it.key()));
            for (const auto &point : {path.pointAtPercent(0),path.pointAtPercent(1)}) {
                painter->setBrush(color);
                painter->drawEllipse(point,6,6);
            }
        }
    }
    painter->restore();
}

void SchematicView::inspectCircuit(const QString &railKey, const QString &wireId)
{
    emit showSchematicRequested();
    if (m_inspector) m_inspector->close();
    auto *panel = new QDialog(this);
    panel->setObjectName(u"circuitInspector"_s);
    panel->setAttribute(Qt::WA_DeleteOnClose);
    m_inspector = panel;
    panel->setWindowTitle(tr("Show amperage"));
    panel->resize(460,520);
    auto *layout = new QVBoxLayout(panel);
    auto *rails = new QComboBox(panel);
    rails->setAccessibleName(tr("Inspect supply"));
    auto *report = new QTextBrowser(panel);
    report->setObjectName(u"inspectReport"_s);
    report->setAccessibleName(tr("Branch loads and limits"));
    report->setTabChangesFocus(true);
    layout->addWidget(rails);
    layout->addWidget(report,1);
    auto *layers = new QHBoxLayout;
    layout->addLayout(layers);
    auto *buttons = new QHBoxLayout;
    layout->addLayout(buttons);
    auto *details = new QPushButton(tr("Open rail details"),panel);
    auto *close = new QPushButton(tr("Close"),panel);
    buttons->addWidget(details);
    buttons->addWidget(close);
    connect(close,&QPushButton::clicked,panel,&QDialog::close);
    connect(details,&QPushButton::clicked,panel,[this,rails,panel]{
        const auto key=rails->currentData().toString();
        panel->close();
        AmperageDialog dialog(m_document,window(),{},this,key);
        dialog.exec();
    });
    const auto selected = m_selection->selection();
    auto *model = m_document->model();
    QString target = wireId;
    if (target.isEmpty() && !selected.wires.isEmpty()) target = *selected.wires.cbegin();
    QString deviceId;
    if (!selected.sensors.isEmpty()) deviceId = *selected.sensors.cbegin();
    if (const auto *wire=model->find<Wire>(target)) {
        const auto sensor = wire->extra.value(u"electricalLoad").toObject().value(u"sensorInstance").toString();
        if (!sensor.isEmpty()) deviceId=sensor;
    }
    const auto colors=QHash<QString,QColor>{{u"supply"_s,QColor(237,126,67)},{u"return"_s,QColor(65,156,219)},
        {u"signal"_s,QColor(54,180,144)},{u"bias"_s,QColor(182,110,218)},{u"shield"_s,QColor(138,138,138)}};
    QHash<QString,QCheckBox *> enabled;
    const std::pair<QString,QString> names[]={{u"supply"_s,tr("Power")},{u"signal"_s,tr("Signals")},
        {u"return"_s,tr("Returns")},{u"bias"_s,tr("Bias")},{u"shield"_s,tr("Shield")}};
    for (const auto &[role,label] : names) {
        auto *check=new QCheckBox(label,panel);
        check->setChecked(true);
        check->setToolTip(tr("%1 · %2").arg(label,colors.value(role).name()));
        check->setStyleSheet(u"QCheckBox { border-bottom: 3px solid %1; }"_s.arg(colors.value(role).name()));
        layers->addWidget(check);
        enabled.insert(role,check);
    }
    const auto refresh = [this,model,rails,report,enabled,colors,target,deviceId,selected,railKey] {
        m_inspection.clear();
        m_branchLabels.clear();
        const auto &h=model->harness();
        const auto result = calc::traceRails(h,&model->library());
        QString key=rails->currentData().toString();
        if (key.isEmpty()) key=railKey;
        const QSignalBlocker block(rails);
        rails->clear();
        QStringList lines;
        QSet<QString> devices;
        QSet<QString> biasedSignals;
        for (const auto &r : result) {
            rails->addItem(r.name,r.key);
            if (railKey.isEmpty() && (!target.isEmpty() || !deviceId.isEmpty())) {
                if (r.wireIds.contains(target) || std::any_of(r.loads.begin(),r.loads.end(),
                    [&](const auto &load){return load.instance==deviceId && !deviceId.isEmpty();})) key=r.key;
            } else if (key.isEmpty() && selected.connectors.contains(r.source)) key=r.key;
        }
        rails->setCurrentIndex(std::max(0,rails->findData(key)));
        const auto mark = [&](const QString &wire,const QString &role) {
            if (enabled.value(role) && enabled.value(role)->isChecked()) m_inspection[wire]=colors.value(role);
        };
        for (const auto &r : result) {
            if (r.key!=rails->currentData().toString()) continue;
            lines << r.name << calc::railSummary(r);
            if (r.pins.size()>1) lines << tr("Shared outputs · %1").arg(r.pins.join(u" / "_s));
            for (const auto &load : r.loads) {
                devices.insert(load.instance);
                if (load.role==u"bias") {
                    biasedSignals.insert(load.instance);
                    lines << tr("External pull-up · %1 · %2").arg(load.name,load.pin);
                }
                lines << tr("%1 · %2 · %3").arg(load.name,load.pin,load.runningMa ?
                    tr("%1 mA").arg(*load.runningMa) : tr("Unknown"));
            }
            for (const auto &wire : r.wireIds) {
                const auto *w=model->find<Wire>(wire);
                if (!w) continue;
                const auto role=w->extra.value(u"electricalLoad").toObject().value(u"role").toString();
                mark(wire,role==u"bias" ? role : u"supply"_s);
                if (r.branchMa.contains(wire)) m_branchLabels[wire]=tr("%1 mA").arg(r.branchMa.value(wire));
                lines << tr("%1 · %2 → %3 · %4").arg(w->circuitId,describeWireEnd(h,w->endA),
                    describeWireEnd(h,w->endB),m_branchLabels.value(wire,tr("Unverified")));
            }
        }
        for (const auto &w : h.wires) {
            const auto load=w.extra.value(u"electricalLoad").toObject();
            const auto role=load.value(u"role").toString();
            const auto sensor=load.value(u"sensorInstance").toString();
            if (devices.contains(sensor) && !role.isEmpty()) {
                mark(w.id,role==u"heater" ? u"supply"_s : role);
                if (role==u"signal" && biasedSignals.contains(sensor)) {
                    mark(w.id,u"bias"_s);
                    lines << tr("Pull-up signal · %1 · %2 → %3").arg(w.circuitId,
                        describeWireEnd(h,w.endA),describeWireEnd(h,w.endB));
                }
            }
            if (w.id==target && !m_inspection.contains(w.id)) {
                mark(w.id,enabled.contains(role) ? role : u"supply"_s);
                lines << tr("Selected conductor · %1 · review source and return").arg(w.circuitId);
            }
        }
        for (const auto &cable : h.cables)
            if (!cable.shieldWireId.isEmpty() && std::any_of(cable.wireIds.begin(),cable.wireIds.end(),
                [&](const auto &id){return m_inspection.contains(id);})) mark(cable.shieldWireId,u"shield"_s);
        if (lines.isEmpty()) lines << tr("No confirmed source. Inspect the disconnected circuit.");
        report->setPlainText(lines.join(u'\n'));
        viewport()->update();
    };
    for (auto *check : enabled) connect(check,&QCheckBox::toggled,panel,refresh);
    connect(rails,&QComboBox::currentIndexChanged,panel,refresh);
    connect(model,&HarnessModel::entityChanged,panel,refresh);
    connect(model,&HarnessModel::entityAdded,panel,refresh);
    connect(model,&HarnessModel::entityRemoved,panel,refresh);
    connect(model,&HarnessModel::libraryChanged,panel,refresh);
    connect(model,&HarnessModel::harnessReset,panel,&QDialog::close);
    connect(m_scene,&SchematicScene::currentSheetChanged,panel,refresh);
    connect(panel,&QDialog::finished,this,[this,panel]{
        if (m_inspector!=panel) return;
        m_inspector=nullptr;
        m_inspection.clear();
        m_branchLabels.clear();
        viewport()->update();
    });
    if (const auto *wire=model->find<Wire>(target)) {
        const auto sheets=wireSheets(model->harness(),*wire);
        if (!sheets.drawnOn(m_scene->currentSheet()) && !sheets.sheets.empty())
            m_scene->setCurrentSheet(sheets.sheets.front());
        if (auto *item=m_scene->wireItem(target)) centerOn(item->sceneBoundingRect().center());
    }
    refresh();
    panel->show();
}

void SchematicView::addSensor(const QString &partId, const QString &railKey)
{
    SensorSetup setup(m_document,this,partId,railKey);
    if (setup.exec()==QDialog::Accepted) placeSensor(setup.plan());
}

void SchematicView::editSensor(const QString &id, bool duplicate)
{
    SensorSetup setup(m_document,this,{},{},id,duplicate);
    if (setup.exec()==QDialog::Accepted) placeSensor(setup.plan());
}

void SchematicView::placeSensor(SensorPlan plan)
{
    const auto id = plan.device.id;
    auto *model = m_document->model();
    plan.sheet = m_scene->currentSheet();
    auto apply = [this,model,id,plan](std::optional<QPointF> point) mutable {
        if (!point) return;
        plan.position = placementPosition(point);
        QString error;
        auto command = sensorCommand(model,plan,error);
        if (!command) {
            QMessageBox::warning(this,tr("Sensor setup"),error);
            return;
        }
        m_document->undoStack()->push(command.release());
        if (!plan.device.circuit.value(u"manual").toBool()) {
            Selection selected;
            selected.sensors.insert(id);
            m_selection->setSelection(selected);
        }
    };
    if (model->find<SensorDevice>(id) || plan.device.circuit.value(u"manual").toBool()) {
        apply(model->placement(id) ? model->placement(id)->position : QPointF{});
        return;
    }
    std::vector<PlacementGhost> ghosts{{SensorItem(plan.device).boundingRect(),plan.device.label + u' ' + plan.device.name}};
    if (plan.plug)
        ghosts.push_back({ConnectorItem(*plan.plug).boundingRect().translated(-400,0),plan.plug->label});
    setTool(Tool::Select);
    emit statusMessage(tr("Click to place the sensor. Escape cancels."));
    beginPlacement(ghosts,apply);
}

void SchematicView::addConnector(std::optional<QPointF> position)
{
    Connector connector;
    connector.id = newId();
    connector.label = uniqueLabel(QStringLiteral("J"), false);
    connector.pins = resizedPins({}, 1);
    setConnectorBootMode(connector, BootSelectionMode::Automatic);
    SchematicPlacement placement;
    placement.position =
        unoccupiedPosition(placementPosition(position ? position : std::optional<QPointF>{
            SchematicScene::snapped(viewCenterSnapped() - QPointF(ConnectorItem::kWidth / 2, 40))}));
    placement.sheetId = m_scene->currentSheet();
    const QString id = connector.id;
    m_blankConnectors.insert(id, connector);
    m_document->undoStack()->push(new AddEntityCommand<Connector>(
        m_document->model(), std::move(connector), {{id, placement}}, tr("Add connector")));
    Selection selection;
    selection.connectors.insert(id);
    m_selection->setSelection(selection);
}

void SchematicView::placeDeviceGroup(const QString &anchorId, const io::DeviceDefinition &definition)
{
    if (!io::devicePlacementAllowed(definition)) return;
    if (io::isRotaryKeypad(definition) && definition.connectors.size()!=2) return;
    auto *model = m_document->model();
    const auto *anchor = model->find<Connector>(anchorId);
    const auto *anchorItem = m_scene->connectorItem(anchorId);
    const QString sheet = m_scene->currentSheet();
    if (!anchorId.isEmpty() && (!anchor || anchor->deviceMember || !anchorItem || !anchorItem->isVisible()))
        return;

    const Harness &harness = model->harness();
    const auto *anchorPlacement = model->placement(anchorId);
    const auto original = m_blankConnectors.constFind(anchorId);
    const Connector reviewedAnchor = anchor ? *anchor : Connector{};
    const bool reuse = anchor && original != m_blankConnectors.cend() && *original == *anchor && anchorPlacement
        && anchorPlacement->alsoOn.empty() && anchorPlacement->extra.isEmpty()
        && !anchorPlacement->collapsed && anchorPlacement->maxVisibleRows == 0
        && std::none_of(harness.wires.begin(), harness.wires.end(), [&](const Wire &wire) {
            return wireEndItemId(wire.endA) == anchorId || wireEndItemId(wire.endB) == anchorId;
        }) && std::none_of(harness.layoutNodes.begin(), harness.layoutNodes.end(), [&](const LayoutNode &node) {
            return node.refId == anchorId
                || std::find(node.sharedRefIds.begin(), node.sharedRefIds.end(), anchorId) != node.sharedRefIds.end();
        });

    QStringList members;
    for (const auto &member : definition.connectors) {
        members << tr("Connector %1: %2 (%3 positions)")
                       .arg(member.role, member.housingPartNumber.isEmpty() ? tr("Device-only port") : member.housingPartNumber)
                       .arg(member.pins.size());
        if (!member.matePartNumber.isEmpty())
            members << tr("Harness mate %1").arg(member.matePartNumber);
    }
    const QString deviceName = definition.manufacturer + u' ' + definition.name;
    const QString title = tr("Add %1 to Schematic").arg(deviceName);
    QMessageBox review(QMessageBox::Question, title,
        tr("%1 — pinout revision %2\n%3").arg(deviceName, definition.source.revision, members.join(u'\n')),
        QMessageBox::Cancel, this);
    review.setInformativeText(
        (reuse ? tr("The empty connector will become the first member of the group.")
               : anchor ? tr("The selected connector and its wiring will be kept. A separate group will be added.")
                        : tr("Add the selected device connectors to this sheet."))
        + u'\n' + (definition.installationWarning.isEmpty()
            ? withDiagnostic(DiagnosticCode::DeviceReferenceOrientation, tr("Pins are schematic references. Physical cavity orientation is unverified."))
            : definition.installationWarning + u'\n' + definition.orientationNote));
    auto *place = review.addButton(tr("Add package to Schematic"), QMessageBox::AcceptRole);
    review.setDefaultButton(QMessageBox::Cancel);
    review.exec();
    if (review.clickedButton() != place)
        return;

    // The modal review must still refer to the same connector and sheet.
    anchor = model->find<Connector>(anchorId);
    anchorPlacement = model->placement(anchorId);
    if ((!anchorId.isEmpty() && (!anchor || *anchor != reviewedAnchor || m_scene->connectorItem(anchorId) != anchorItem))
        || m_scene->currentSheet() != sheet || (reuse && !anchorPlacement))
        return;

    // Reserve space for the whole group, including leads, even if the source
    // anchor was placed right next to (or on top of) another connector.
    constexpr qreal verticalGap = 70;
    constexpr qreal leadMargin = ConnectorItem::kStubLength + 4;
    qreal groupHeight = -verticalGap;
    for (const auto &member : definition.connectors)
        groupHeight += ConnectorItem::kHeaderHeight + member.pins.size() * ConnectorItem::kRowHeight + verticalGap;
    const QRectF footprint(-leadMargin, -4, ConnectorItem::kWidth + 2 * leadMargin, groupHeight + 8);
    QPointF origin = anchorItem ? anchorItem->pos() : unoccupiedPosition(placementPosition(std::nullopt));
    std::vector<QRectF> obstacles;
    for (auto *item : m_scene->items()) {
        if (!item->isVisible() || (reuse && item == anchorItem) || !dynamic_cast<PlacedItem *>(item))
            continue;
        obstacles.push_back(item->sceneBoundingRect().adjusted(-24, -12, 24, 12));
    }
    std::sort(obstacles.begin(), obstacles.end(), [](const QRectF &a, const QRectF &b) {
        return a.left() < b.left();
    });
    for (const auto &bounds : obstacles) {
        if (bounds.intersects(footprint.translated(origin)))
            origin.setX(bounds.right() + leadMargin + kCanvasGrid);
    }
    if ((!anchorItem || origin != anchorItem->pos()) && m_scene->snapToGrid())
        origin = SchematicScene::snapped(origin);

    const auto labelFor = [&](int instance, const QString &role) {
        return instance == 1 ? tr("%1 Conn %2").arg(deviceName, role)
                             : tr("%1 %2 Conn %3").arg(deviceName).arg(instance).arg(role);
    };
    int number = 1;
    while (std::any_of(harness.connectors.begin(), harness.connectors.end(), [&](const Connector &c) {
        return std::any_of(definition.connectors.begin(), definition.connectors.end(), [&](const auto &member) {
            return c.label == labelFor(number, member.role);
        });
    })) {
        ++number;
    }

    const QString instanceId = newId();
    const QString undoText = tr("Place %1 group").arg(deviceName);
    auto command = std::make_unique<QUndoCommand>(undoText);
    QString firstId;
    int column = 0;
    qreal verticalOffset = 0;
    for (const auto &member : definition.connectors) {
        const bool useAnchor = reuse && column == 0;
        Connector c=makeDeviceConnector(definition,member,model->library(),instanceId,labelFor(number,member.role));
        if(useAnchor){c.id=anchorId;if(!c.pins.empty()&&!anchor->pins.empty())c.pins.front().id=anchor->pins.front().id;}
        const QString id = c.id;
        SchematicPlacement placement;
        placement.sheetId = sheet;
        placement.position = origin + QPointF(0, verticalOffset);
        verticalOffset += ConnectorItem::kHeaderHeight + qreal(member.pins.size()) * ConnectorItem::kRowHeight + verticalGap;
        if (column++ == 0)
            firstId = id;
        if (useAnchor) {
            new UpdateEntityCommand<Connector>(model, std::move(c), undoText, command.get());
            if (placement.position != anchorPlacement->position) {
                auto moved = *anchorPlacement;
                moved.position = placement.position;
                new SetPlacementsCommand(model, {{id, moved}}, undoText, command.get());
            }
        } else {
            new AddEntityCommand<Connector>(model, std::move(c), {{id, placement}}, undoText, command.get());
        }
    }
    m_document->undoStack()->push(command.release());
    CatalogPlacementRequest used;used.device=definition;recordCatalogUse(catalogPlacementKey(used));
    // Leave Connector A's pin table available without another selection step.
    Selection selection;
    selection.connectors = {firstId};
    m_selection->setSelection(selection);
    const QRectF groupBounds = footprint.translated(origin);
    focusDrawingPoint(groupBounds.center());
    fitInView(groupBounds.adjusted(-24, -24, 24, 24), Qt::KeepAspectRatio);
}

void SchematicView::addSplice(std::optional<QPointF> position)
{
    Splice splice;
    splice.id = newId();
    splice.label = uniqueLabel(QStringLiteral("S"), true);
    SchematicPlacement placement;
    placement.position = unoccupiedPosition(placementPosition(position));
    placement.sheetId = m_scene->currentSheet();
    const QString id = splice.id;
    m_document->undoStack()->push(new AddEntityCommand<Splice>(
        m_document->model(), std::move(splice), {{id, placement}}, tr("Add splice")));
    Selection selection;
    selection.splices.insert(id);
    m_selection->setSelection(selection);
}

FreeEndRef SchematicView::addFreeEndAt(FreeEndKind kind, const QPointF &scenePos)
{
    FreeEnd end;
    end.id = newId();
    end.kind = kind;
    SchematicPlacement placement;
    placement.position = SchematicScene::snapped(scenePos);
    placement.sheetId = m_scene->currentSheet();
    const QString id = end.id;
    m_document->undoStack()->push(new AddEntityCommand<FreeEnd>(m_document->model(), std::move(end),
                                                                {{id, placement}}, tr("Add free end")));
    return FreeEndRef{id};
}

void SchematicView::addFreeEnd(FreeEndKind kind, SchematicSymbol symbol, const QString &label,
                               std::optional<QPointF> position)
{
    FreeEnd end;
    end.id = newId();
    end.kind = kind;
    end.symbol = symbol;
    end.label = label;
    SchematicPlacement placement;
    placement.position = unoccupiedPosition(placementPosition(position));
    placement.sheetId = m_scene->currentSheet();
    const QString id = end.id;
    m_document->undoStack()->push(
        new AddEntityCommand<FreeEnd>(m_document->model(), std::move(end), {{id, placement}},
                                      symbol == SchematicSymbol::Ground ? tr("Add ground")
                                      : kind == FreeEndKind::Eyelet   ? tr("Add eyelet")
                                                                      : tr("Add flying lead")));
    Selection selection;
    selection.freeEnds.insert(id);
    m_selection->setSelection(selection);
}

void SchematicView::addNote(std::optional<QPointF> at)
{
    const QPointF position = placementPosition(at);
    const QString sheet = m_scene->currentSheet();
    editText(QRectF(position, QSizeF(NoteItem::kWidth, 18)), {}, [this, position, sheet](const QString &value, Nav) {
        const QString text = value.trimmed();
        if (text.isEmpty())
            return; // nothing typed: no note
        Note note{newId(), NoteCanvas::Schematic, text, position, sheet, {}};
        const QString id = note.id;
        m_document->undoStack()->push(
            new AddEntityCommand<Note>(m_document->model(), std::move(note), {}, tr("Add note")));
        Selection selection;
        selection.notes.insert(id);
        m_selection->setSelection(selection);
    });
}

void SchematicView::editNote(const QString &noteId)
{
    NoteItem *item = m_scene->noteItem(noteId);
    if (!item)
        return;
    const QRectF area = item->isFrame()
                            ? QRectF(item->pos() + QPointF(6, 4),
                                     QSizeF(std::clamp(item->note().frameSize->width() - 12, 60.0, 260.0), 18))
                            : QRectF(item->pos(), QSizeF(NoteItem::kWidth, 18));
    editText(area, item->note().text, [this, noteId](const QString &value, Nav) {
        if (auto command = setNoteText(m_document->model(), noteId, value)) // empty text deletes a note
            m_document->undoStack()->push(command.release());
    });
}

void SchematicView::addOutline()
{
    // Around the selected items with a margin (room for the title on top), else a box at
    // the view center.
    QRectF around;
    for (QGraphicsItem *item : m_scene->selectedItems()) {
        const int type = item->type();
        if (type == ConnectorItemType || type == SpliceItemType || type == FreeEndItemType || type == NoteItemType)
            around = around.united(item->sceneBoundingRect());
    }
    QRectF box = around.isNull() ? QRectF(viewCenterSnapped() - QPointF(160, 100), QSizeF(320, 200))
                                 : around.adjusted(-20, -40, 20, 20);
    if (m_scene->snapToGrid()) {
        const QPointF topLeft = SchematicScene::snapped(box.topLeft());
        const QPointF bottomRight = SchematicScene::snapped(box.bottomRight());
        box = QRectF(topLeft, bottomRight);
    }
    box.setSize(box.size().expandedTo(NoteItem::kMinFrameSize));
    Note note{newId(), NoteCanvas::Schematic, {}, box.topLeft(), m_scene->currentSheet(), box.size(), {}};
    const QString id = note.id;
    m_document->undoStack()->push(new AddEntityCommand<Note>(m_document->model(), std::move(note), {}, tr("Add outline")));
    Selection selection;
    selection.notes.insert(id);
    m_selection->setSelection(selection);
    editNote(id); // type its title, e.g. "Steering wheel"
}

void SchematicView::deleteSelection()
{
    // Items and wires also shown on other sheets only leave this one: deleting them would
    // delete them (and the items' wiring) on every sheet.
    Selection s = m_selection->selection();
    const Harness &h = m_document->model()->harness();
    const Schematic &schematic = h.schematic;
    QSet<QString> shared;
    for (QSet<QString> *ids : {&s.sensors, &s.connectors, &s.splices, &s.freeEnds}) {
        for (auto it = ids->begin(); it != ids->end();) {
            if (m_scene->isOnCurrentSheet(*it) && schematic.sheetsOf(*it).size() > 1) {
                shared.insert(*it);
                it = ids->erase(it);
            } else {
                ++it;
            }
        }
    }
    QSet<QString> sharedWires;
    for (auto it = s.wires.begin(); it != s.wires.end();) {
        const Wire *wire = m_document->model()->find<Wire>(*it);
        const WireSheets sheets = wire ? wireSheets(h, *wire) : WireSheets{};
        if (sheets.drawnOn(m_scene->currentSheet()) && sheets.sheets.size() > 1) {
            sharedWires.insert(*it);
            it = s.wires.erase(it);
        } else {
            ++it;
        }
    }
    QUndoStack *stack = m_document->undoStack();
    stack->beginMacro(tr("Delete"));
    for (const auto &id : s.sensors) {
        const auto *device = m_document->model()->find<SensorDevice>(id);
        if (!device) continue;
        s.connectors.remove(device->connectorId);
        for (const auto &path : device->circuit.value(u"paths").toArray())
            s.wires.remove(path.toObject().value(u"wire").toString());
        if (auto command = removeSensor(m_document->model(),id)) stack->push(command.release());
    }
    if (auto command = removeFromSheet(m_document->model(), shared, sharedWires, m_scene->currentSheet())) {
        stack->push(command.release());
        emit statusMessage(tr("Removed from this sheet only: still shown on other sheets."));
    }
    if (!s.connectors.isEmpty() || !s.splices.isEmpty() || !s.freeEnds.isEmpty() || !s.wires.isEmpty()
        || !s.notes.isEmpty() || !s.cables.isEmpty())
        deleteItems(this, m_document, s);
    stack->endMacro();
}

void SchematicView::selectAll()
{
    for (QGraphicsItem *item : m_scene->items()) {
        if (item->flags() & QGraphicsItem::ItemIsSelectable)
            item->setSelected(true);
    }
}

QByteArray SchematicView::selectionFragment() const
{
    const Selection &s = m_selection->selection();
    if (s.connectors.isEmpty() && s.splices.isEmpty() && s.freeEnds.isEmpty())
        return {};
    const Harness &h = m_document->model()->harness();
    Harness fragment = extractFragment(h, s.connectors, s.splices, s.freeEnds);
    // Positions as on this sheet, which is where they were copied from.
    for (auto &[key, placement] : fragment.schematic.placements) {
        if (const auto pos = h.schematic.positionOn(key, m_scene->currentSheet()))
            placement.position = *pos;
        placement.alsoOn.clear();
        placement.sheetId.clear();
    }
    // Mark the selected wires: pasted onto another sheet with the same items, those wires
    // are shown there too (see pasteFragment()).
    for (const Wire &w : fragment.wires) {
        if (auto route = fragment.schematic.placements.find(w.id); route != fragment.schematic.placements.end()) {
            const auto &source = h.schematic.placements.at(w.id);
            const QString sheet = m_scene->currentSheet();
            if (!h.schematic.positionOn(w.id, sheet)) {
                fragment.schematic.placements.erase(route);
            } else {
                const QString copiedSheet = fragment.schematic.sheets.front().id;
                auto &placement = route->second;
                placement.extra.remove(u"bendModes");
                placement.extra.remove(u"additionalBends");
                const auto points = source.bendPointsOn(h.schematic.resolvedSheetId(source.sheetId), sheet);
                if (points.empty())
                    placement.setBendModeOn(copiedSheet, source.bendModeOn(sheet));
                else
                    placement.setBendPointsOn(copiedSheet, copiedSheet, points);
            }
        }
        if (s.wires.contains(w.id)) {
            SchematicPlacement marker;
            marker.sheetId = fragment.schematic.sheets.front().id;
            fragment.schematic.placements[Schematic::wireSheetKey(w.id)] = marker;
        }
    }
    return io::writeZip(io::serializeHarness(fragment), nullptr).value_or(QByteArray());
}

void SchematicView::copySelection()
{
    const QByteArray bytes = selectionFragment();
    if (bytes.isEmpty()) {
        emit statusMessage(tr("Select connectors, splices, flying leads or eyelets to copy."));
        return;
    }
    auto *mime = new QMimeData;
    mime->setData(QLatin1StringView(kFragmentMime), bytes);
    QApplication::clipboard()->setMimeData(mime);
    m_pasteCount = 0;
}

void SchematicView::pasteFragmentBytes(const QByteArray &bytes, QPointF offset)
{
    QString error;
    const auto entries = io::readZip(bytes, &error);
    auto fragment = entries ? io::deserializeHarness(*entries, &error) : std::nullopt;
    if (!fragment) {
        emit statusMessage(tr("Could not paste: %1").arg(error));
        return;
    }
    QSet<QString> newIds;
    m_document->undoStack()->push(
        pasteFragment(m_document->model(), std::move(*fragment), offset, &newIds, m_scene->currentSheet())
            .release());
    Selection selection;
    for (const QString &id : newIds) {
        if (m_document->model()->find<Connector>(id))
            selection.connectors.insert(id);
        else if (m_document->model()->find<Splice>(id))
            selection.splices.insert(id);
        else
            selection.freeEnds.insert(id);
    }
    m_selection->setSelection(selection);
}

void SchematicView::paste()
{
    const QMimeData *mime = QApplication::clipboard()->mimeData();
    if (!mime || !mime->hasFormat(QLatin1StringView(kFragmentMime)))
        return;
    ++m_pasteCount;
    pasteFragmentBytes(mime->data(QLatin1StringView(kFragmentMime)), QPointF(40, 40) * m_pasteCount);
}

void SchematicView::duplicateSelection()
{
    if (m_selection->selection().sensors.size() == 1) {
        editSensor(*m_selection->selection().sensors.cbegin(),true);
        return;
    }
    const QByteArray bytes = selectionFragment();
    if (!bytes.isEmpty())
        pasteFragmentBytes(bytes, QPointF(40, 40));
}

void SchematicView::align(Qt::Alignment alignment)
{
    const std::vector<PlacedItem *> items = selectedPlacedItems();
    if (items.size() < 2)
        return;
    // Connectors align by their box; point-like items (splices, free ends) by their position.
    auto rectOf = [](PlacedItem *item) {
        if (item->type() == ConnectorItemType)
            return QRectF(item->pos(), static_cast<ConnectorItem *>(item)->bodyRect().size());
        return QRectF(item->pos(), QSizeF(0, 0));
    };
    QRectF bounds;
    for (PlacedItem *item : items)
        bounds = bounds.isNull() ? rectOf(item) : bounds.united(rectOf(item));
    std::map<QString, std::optional<SchematicPlacement>> changes;
    for (PlacedItem *item : items) {
        const QRectF r = rectOf(item);
        QPointF delta;
        if (alignment & Qt::AlignLeft)
            delta.setX(bounds.left() - r.left());
        else if (alignment & Qt::AlignRight)
            delta.setX(bounds.right() - r.right());
        else if (alignment & Qt::AlignHCenter)
            delta.setX(bounds.center().x() - r.center().x());
        if (alignment & Qt::AlignTop)
            delta.setY(bounds.top() - r.top());
        else if (alignment & Qt::AlignBottom)
            delta.setY(bounds.bottom() - r.bottom());
        else if (alignment & Qt::AlignVCenter)
            delta.setY(bounds.center().y() - r.center().y());
        changes[item->placementKey()] = placementAt(item->placementKey(), item->pos() + delta);
    }
    m_document->undoStack()->push(new SetPlacementsCommand(m_document->model(), changes, tr("Align")));
}

void SchematicView::distribute(Qt::Orientation orientation)
{
    std::vector<PlacedItem *> items = selectedPlacedItems();
    if (items.size() < 3)
        return;
    auto coord = [orientation](PlacedItem *item) {
        const QPointF c = item->sceneBoundingRect().center();
        return orientation == Qt::Horizontal ? c.x() : c.y();
    };
    std::sort(items.begin(), items.end(), [&](PlacedItem *a, PlacedItem *b) { return coord(a) < coord(b); });
    const qreal first = coord(items.front());
    const qreal step = (coord(items.back()) - first) / qreal(items.size() - 1);
    std::map<QString, std::optional<SchematicPlacement>> changes;
    for (size_t i = 0; i < items.size(); ++i) {
        const qreal delta = first + step * qreal(i) - coord(items[i]);
        changes[items[i]->placementKey()] = placementAt(
            items[i]->placementKey(),
            items[i]->pos() + (orientation == Qt::Horizontal ? QPointF(delta, 0) : QPointF(0, delta)));
    }
    m_document->undoStack()->push(new SetPlacementsCommand(m_document->model(), changes, tr("Distribute")));
}

int SchematicView::find(const QString &text)
{
    if (text != m_searchText) {
        m_searchText = text;
        m_searchIndex = -1;
        m_scene->setSearchText(text);
    }
    if (text.isEmpty())
        return 0;
    const auto matches = m_scene->searchMatches();
    if (matches.empty()) {
        emit statusMessage(tr("No pins match \"%1\".").arg(text));
        return 0;
    }
    m_searchIndex = (m_searchIndex + 1) % int(matches.size());
    const auto &[connectorId, row] = matches[size_t(m_searchIndex)];
    ConnectorItem *item = m_scene->connectorItem(connectorId);
    if (item->isCollapsed())
        toggleCollapsed(item);
    item->ensureRowVisible(row);
    m_scene->itemMoved(item);
    centerOn(item->mapRectToScene(item->rowRect(row)).center());
    Selection selection;
    selection.connectors.insert(connectorId);
    m_selection->setSelection(selection);
    emit statusMessage(tr("Match %1 of %2: %3 : %4")
                           .arg(m_searchIndex + 1)
                           .arg(matches.size())
                           .arg(item->connector().label, item->connector().pins[size_t(row)].label));
    return int(matches.size());
}

// ---- sheets ------------------------------------------------------------------------

void SchematicView::goToOtherSheet(const QString &wireId)
{
    const Wire *wire = m_document->model()->find<Wire>(wireId);
    if (!wire)
        return;
    const WireSheets sheets = wireSheets(m_document->model()->harness(), *wire);
    if (!sheets.sheets.empty())
        return; // drawn in full: no tag
    const bool aHere = sheets.tagSheetA == m_scene->currentSheet();
    const QString farId = wireEndItemId(aHere ? wire->endB : wire->endA);
    m_scene->setCurrentSheet(aHere ? sheets.tagSheetB : sheets.tagSheetA);
    Selection selection;
    selection.wires.insert(wireId);
    m_selection->setSelection(selection);
    if (PlacedItem *item = m_scene->placedItem(farId))
        centerOn(item);
}

void SchematicView::moveSelectionToSheet(const QString &sheetId)
{
    const Selection &s = m_selection->selection();
    QSet<QString> keys = s.connectors;
    keys.unite(s.splices).unite(s.freeEnds).unite(s.sensors);
    auto command = tbh::app::moveToSheet(m_document->model(), keys, s.notes, m_scene->currentSheet(), sheetId);
    if (!command) {
        emit statusMessage(tr("Select connectors, splices, flying leads, eyelets or notes to move to another sheet."));
        return;
    }
    const Selection moved = s; // hiding the items clears the selection
    m_document->undoStack()->push(command.release());
    // Follow the items to their new sheet.
    m_scene->setCurrentSheet(sheetId);
    m_selection->setSelection(moved);
}

void SchematicView::showSelectionOnSheet(const QString &sheetId)
{
    const Selection &s = m_selection->selection();
    std::map<QString, QPointF> positions;
    for (const QSet<QString> *ids : {&s.sensors, &s.connectors, &s.splices, &s.freeEnds}) {
        for (const QString &id : *ids) {
            if (PlacedItem *item = m_scene->placedItem(id))
                positions[id] = item->pos(); // same place as on this sheet
        }
    }
    auto command = showOnSheet(m_document->model(), positions, s.wires, sheetId);
    if (!command) {
        emit statusMessage(tr("Select connectors, splices, flying leads, eyelets or wires that are not on that sheet "
                              "yet (a wire also needs both its ends there)."));
        return;
    }
    const Selection shown = s;
    m_document->undoStack()->push(command.release());
    m_scene->setCurrentSheet(sheetId);
    m_selection->setSelection(shown);
}

void SchematicView::showExistingItem(const QString &id, std::optional<QPointF> at)
{
    const QPointF position = unoccupiedPosition(placementPosition(at));
    auto command = showOnSheet(m_document->model(), {{id, position}}, {}, m_scene->currentSheet());
    if (!command)
        return;
    m_document->undoStack()->push(command.release());
    Selection selection;
    if (m_document->model()->find<Connector>(id))
        selection.connectors.insert(id);
    else if (m_document->model()->find<Splice>(id))
        selection.splices.insert(id);
    else
        selection.freeEnds.insert(id);
    m_selection->setSelection(selection);
}

void SchematicView::addExistingItemActions(QMenu *menu, std::optional<QPointF> position)
{
    const Harness &h = m_document->model()->harness();
    const QString sheet = m_scene->currentSheet();
    auto add = [&](const QString &id, const QString &label) {
        if (!h.schematic.isOnSheet(id, sheet))
            menu->addAction(label, this, [this, id, position] { showExistingItem(id, position); });
    };
    for (const Connector &c : h.connectors)
        add(c.id, c.label.isEmpty() ? tr("(unnamed connector)") : c.label);
    menu->addSeparator();
    for (const Splice &sp : h.splices)
        add(sp.id, sp.label.isEmpty() ? tr("(unnamed splice)") : sp.label);
    menu->addSeparator();
    for (const FreeEnd &f : h.freeEnds)
        add(f.id, describeFreeEnd(f));
    bool any = false;
    for (QAction *action : menu->actions())
        any = any || !action->isSeparator();
    if (!any) {
        menu->clear();
        menu->addAction(tr("Everything is on this sheet already"))->setEnabled(false);
    }
}

bool SchematicView::viewportEvent(QEvent *event)
{
    if(event->type()==QEvent::Leave)traceHoveredWire({});
    if (event->type() == QEvent::ToolTip && m_tool == Tool::Select) {
        auto *help = static_cast<QHelpEvent *>(event);
        if (auto *item = itemAt(help->pos()); item && item->type() == ConnectorItemType) {
            const auto *housing = static_cast<ConnectorItem *>(item);
            const auto &connector = housing->connector();
            const auto hit = housing->hitTest(housing->mapFromScene(mapToScene(help->pos())));
            auto text = connectorPreviewTooltip(m_document,housing->id());
            if (hit.row >= 0 && connector.deviceMember) {
                const auto &pin = connector.pins[size_t(hit.row)];
                const auto rating = io::review::rating(*connector.deviceMember,pin.label,pin.baseFunction);
                const auto detail = io::review::ratingText(rating);
                text.prepend(QStringLiteral("<p><b>%1 · %2</b><br>%3<br>%4</p>").arg(
                    connector.label.toHtmlEscaped(),pin.label.toHtmlEscaped(),pin.baseFunction.toHtmlEscaped(),
                    detail.isEmpty() ? tr("Current rating unknown") : detail.toHtmlEscaped()));
            }
            QToolTip::showText(help->globalPos(), text, viewport());
            return true;
        }
    }
    return CanvasView::viewportEvent(event);
}

void SchematicView::arrangeSelectedWires()
{
    std::map<QString,std::optional<SchematicPlacement>> placements;
    std::vector<QGraphicsPathItem *> preview;
    const auto &schematic=m_document->model()->harness().schematic;
    for(const auto &id:m_selection->selection().wires) {
        const auto *wire=m_scene->wireItem(id);
        if(!wire || wire->laneBends().empty() || wire->isOffSheet())continue;
        const auto bends=wire->laneBends();
        const auto route=m_scene->previewRoute(wire->anchorA(),wire->anchorB(),wire->wire().schematicRouteStyle,{},bends,id);
        if(route.blocked||route.bendUnavailable)continue;
        auto placement=placementAt(id,bends.front());
        placement.setBendPointsOn(schematic.resolvedSheetId(placement.sheetId),m_scene->currentSheet(),bends);
        placements.emplace(id,placement);
        auto *ghost=m_scene->addPath(route.path,QPen(palette().color(QPalette::Highlight),3,Qt::DashLine));
        ghost->setZValue(10);preview.push_back(ghost);
    }
    if(placements.empty()) {
        emit statusMessage(tr("No separated runs in the selected wires can be saved as clear bends."));return;
    }
    const auto answer=QMessageBox::question(this,tr("Arrange selected wires"),
        tr("The dashed preview shows the proposed saved bends for %n selected wire(s). Apply these routes? Existing manual bends on these wires will be replaced; connections and lengths remain the same.",nullptr,int(placements.size())),
        QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel);
    for(auto *ghost:preview)delete ghost;
    if(answer==QMessageBox::Yes)m_document->undoStack()->push(new SetPlacementsCommand(m_document->model(),placements,tr("Arrange selected wires")));
}

void SchematicView::contextMenuEvent(QContextMenuEvent *event)
{
    QGraphicsItem *item = itemAt(event->pos());
    if(!item || item->type()==WireItemType)item=wireToDragAt(event->pos());
    if (item && !item->isSelected()) {
        m_scene->clearSelection();
        item->setSelected(true);
    }
    const Selection &s = m_selection->selection();
    QMenu menu(this);
    const DropTarget target = targetAt(mapToScene(event->pos()));
    if (target.connector && target.row >= 0 && target.row < target.connector->rowCount()) {
        const Connector &c = target.connector->connector();
        const PinRef pin{c.id, c.pins[size_t(target.row)].id};
        menu.addAction(tr("Connect Pin %1 To...").arg(c.pins[size_t(target.row)].label), this,
                       [this, pin] { connectPinByName(pin); });
        menu.addSeparator();
    }
    const QPointF scenePos = mapToScene(event->pos());
    if (!item) {
        menu.addAction(tr("Select"), this, [this] { setTool(Tool::Select); });
        menu.addAction(tr("Draw Wire"), this, [this] { setTool(Tool::Wire); });
        menu.addSeparator();
        menu.addAction(tr("Add Connector"), this, [this, scenePos] { addConnector(scenePos); });
        menu.addAction(tr("Add Sensor"), this, [this] { addSensor(); });
        menu.addAction(tr("Add Splice"), this, [this, scenePos] { addSplice(scenePos); });
        menu.addAction(tr("Add Flying Lead"), this, [this, scenePos] { addFreeEnd(FreeEndKind::FlyingLead, {}, {}, scenePos); });
        menu.addAction(tr("Add Eyelet"), this, [this, scenePos] { addFreeEnd(FreeEndKind::Eyelet, {}, {}, scenePos); });
        menu.addAction(tr("Add Ground"), this, [this, scenePos] {
            addFreeEnd(FreeEndKind::Eyelet, SchematicSymbol::Ground, QStringLiteral("GND"), scenePos);
        });
        menu.addAction(tr("Add Note"), this, [this, scenePos] { addNote(scenePos); });
        menu.addSeparator();
    }
    if (item && (item->type() == ConnectorItemType || item->type() == WireItemType || item->type() == SensorItemType))
        menu.addAction(tr("Show amperage"),this,[this]{inspectCircuit();});
    if (item && item->type() == SensorItemType) {
        const auto id = static_cast<SensorItem *>(item)->placementKey();
        menu.addAction(tr("Edit Sensor"),this,[this,id]{editSensor(id);});
        menu.addAction(tr("Duplicate Sensor"),this,[this,id]{editSensor(id,true);});
        const auto transform = [this,id](bool flip) {
            auto *model = m_document->model();
            if (!model->placement(id)) return;
            auto p = *model->placement(id);
            if (flip) p.extra[u"flip"] = !p.extra.value(u"flip").toBool();
            else p.extra[u"rotationDegrees"] = (p.extra.value(u"rotationDegrees").toInt()+90)%360;
            m_document->undoStack()->push(new SetPlacementsCommand(model,{{id,p}},tr("Orient sensor")));
        };
        menu.addAction(tr("Rotate 90 degrees"),this,[transform]{transform(false);});
        menu.addAction(tr("Flip Sensor"),this,[transform]{transform(true);});
        menu.addAction(tr("Delete Sensor"),this,[this,id]{
            if (auto cmd = removeSensor(m_document->model(),id)) m_document->undoStack()->push(cmd.release());
        });
    }
    if (item && item->type() == ConnectorItemType) {
        const QString id = static_cast<ConnectorItem *>(item)->id();
        menu.addAction(tr("Physical Face / Compatible Parts…"), this, [this, id] { showConnectorPreview(m_document, id, this); });
        auto changeOrientation = [this, id](bool flipSide) {
            HarnessModel *model = m_document->model();
            if (const auto *existing = model->find<Connector>(id)) {
                Connector edited = *existing;
                if (flipSide)
                    edited.schematicPinsLeft = !edited.schematicPinsLeft;
                else
                    edited.schematicReverseRows = !edited.schematicReverseRows;
                m_document->undoStack()->push(new UpdateEntityCommand<Connector>(model, edited,
                    flipSide ? tr("Flip connector pin side") : tr("Reverse connector pin display order")));
            }
        };
        auto *rotate = menu.addMenu(tr("Rotate"));
        const auto changeRotation = [this, id](int angle, bool reset) {
            auto *model = m_document->model();
            auto placement = model->placement(id) ? *model->placement(id) : SchematicPlacement{};
            if (!model->placement(id)) {
                if (auto *item = m_scene->connectorItem(id)) placement.position = item->pos();
                placement.sheetId = m_scene->currentSheet();
            }
            const int degrees = (placement.extra.value(u"rotationDegrees").toInt() + angle) % 360;
            if (reset || degrees == 0) placement.extra.remove(u"rotationDegrees");
            else placement.extra[u"rotationDegrees"] = degrees;
            m_document->undoStack()->push(new SetPlacementsCommand(model, {{id, placement}}, tr("Rotate connector")));
        };
        rotate->addAction(tr("Rotate 90 degrees"), this, [changeRotation] { changeRotation(90, false); });
        rotate->addAction(tr("Rotate 45 degrees"), this, [changeRotation] { changeRotation(45, false); });
        rotate->addAction(tr("Rotate 180 degrees"), this, [changeRotation] { changeRotation(180, false); });
        rotate->addAction(tr("Reset rotation"), this, [changeRotation] { changeRotation(0, true); });
        menu.addAction(tr("Flip Pin Side"), this, [changeOrientation] { changeOrientation(true); });
        menu.addAction(tr("Reverse Pin Display Order"), this, [changeOrientation] { changeOrientation(false); });
        menu.addAction(tr("Add Boot"), this, [this, id] { emit bootRequested(id); });
        menu.addAction(tr("Edit Connector"), this, [this] { emit propertiesRequested(); });
        menu.addSeparator();
    }
    const auto routingMenu = [this](QMenu *submenu, const QString &wireId, SchematicRouteStyle current) {
        auto *group = new QActionGroup(submenu);
        for (const auto &[style, label] : {std::pair{SchematicRouteStyle::Angle45, tr("45 degrees")},
                                          std::pair{SchematicRouteStyle::Angle90, tr("90 degrees")},
                                          std::pair{SchematicRouteStyle::Direct, tr("Direct")}}) {
            auto *action = submenu->addAction(label, this, [this, wireId, style] {
                if (wireId.isEmpty()) {
                    m_newRouteStyle = style;
                    QSettings().setValue(u"schematic/newWireRouteStyle"_s, int(style));
                } else {
                    HarnessModel *model = m_document->model();
                    if (const Wire *existing = model->find<Wire>(wireId); existing && existing->schematicRouteStyle != style) {
                        Wire edited = *existing;
                        edited.schematicRouteStyle = style;
                        m_document->undoStack()->push(new UpdateEntityCommand<Wire>(model, edited, tr("Change wire routing")));
                    }
                }
            });
            action->setCheckable(true);
            action->setChecked(style == current || (style == SchematicRouteStyle::Angle90
                                                    && current == SchematicRouteStyle::Legacy));
            group->addAction(action);
        }
    };
    routingMenu(menu.addMenu(tr("New Wire Routing")), {}, m_newRouteStyle);
    if (item && item->type() == WireItemType) {
        const auto *wire = static_cast<WireItem *>(item);
        const QString wireId = wire->id();
        routingMenu(menu.addMenu(tr("Wire Routing")), wireId, wire->wire().schematicRouteStyle);
        if (!wire->isOffSheet()) {
            menu.addAction(tr("Add Bend Here"), this, [this, wireId, scenePos] {
                if (const auto *current = m_scene->wireItem(wireId)) {
                    auto bends = current->bends();
                    const auto position = m_scene->snapToGrid() ? SchematicScene::snapped(scenePos) : scenePos;
                    bends.insert(bends.begin() + qsizetype(current->bendInsertionIndex(scenePos)), position);
                    saveWireBends(wireId, bends);
                }
            });
            if (!wire->bends().empty()) {
                menu.addAction(tr("Remove Nearest Bend"), this, [this, wireId, scenePos] {
                    if (const auto *current = m_scene->wireItem(wireId)) {
                        auto bends = current->bends();
                        if (const auto index = current->nearestBend(scenePos, std::numeric_limits<qreal>::infinity())) {
                            bends.erase(bends.begin() + qsizetype(*index));
                            saveWireBends(wireId, bends);
                        }
                    }
                });
            }
            menu.addAction(tr("Reset Bends"), this, [this, wireId] { saveWireBends(wireId, {}); });
        }
        menu.addAction(tr("Cut Wire Here"), this, [this, wireId, scenePos] { askAndCutWire(wireId, scenePos); });
        menu.addAction(tr("Insert Splice Here"), this, [this, wireId, scenePos] { askAndCutWire(wireId, scenePos, true); });
        menu.addAction(tr("Wire Properties"), this, [this] { emit propertiesRequested(); });
        menu.addSeparator();
    }
    if (item && item->type() == WireItemType && !s.wires.isEmpty()) {
        menu.addAction(tr("Arrange selected wires…"), this, &SchematicView::arrangeSelectedWires);
        const auto error = cableSelectionError(m_document->model()->harness(),
            std::vector<QString>(s.wires.begin(), s.wires.end()));
        auto construction = [&](const QString &label, bool twist, bool shield) {
            auto *action = menu.addAction(label, this, [this, twist, shield] { makeCableFromSelection(twist, shield); });
            action->setEnabled(error.isEmpty());
            action->setToolTip(error);
        };
        menu.setToolTipsVisible(true);
        if (s.wires.size() == 1) {
            construction(tr("Add Shield / Create Shielded Wire"), false, true);
        } else {
            construction(s.wires.size() == 2 ? tr("Twist Selected Wires / Make Twisted Pair") : tr("Twist Selected Wires"), true, false);
            construction(tr("Add Common Shield"), false, true);
            construction(tr("Twist and Shield"), true, true);
        }
        construction(tr("Make Cable Group"), false, false);
        if (!error.isEmpty()) menu.addAction(error)->setEnabled(false);
        menu.addSeparator();
    }
    if (item && item->type() == CableItemType) {
        const Cable &cable = static_cast<CableItem *>(item)->cable();
        const QString cableId = cable.id;
        menu.addAction(tr("Edit Cable"), this, [this] { emit propertiesRequested(); });
        auto *twist = menu.addAction(cable.twisted ? tr("Remove Twist") : tr("Add Twist"), this, [this, cableId] {
            auto *model = m_document->model();
            if (const auto *current = model->find<Cable>(cableId)) {
                Cable updated = *current;
                updated.twisted = !updated.twisted;
                m_document->undoStack()->push(new UpdateEntityCommand<Cable>(model, updated, tr("Change cable twist")));
            }
        });
        twist->setEnabled(cable.wireIds.size() >= 2);
        if (cable.twisted) menu.addAction(tr("Edit Twist"), this, [this] { emit propertiesRequested(); });
        if (!cable.shielded()) {
            menu.addAction(tr("Add Shield and Flying Leads"), this, [this, cableId] { addShieldWire(cableId); });
        } else {
            menu.addAction(tr("Edit Shield"), this, [this] { emit propertiesRequested(); });
            menu.addAction(tr("Edit Shield Terminations"), this, [this, id = cable.shieldWireId] {
                Selection selection;
                selection.wires.insert(id);
                m_selection->setSelection(selection);
                emit propertiesRequested();
            });
            menu.addAction(tr("Remove Shield"), this, [this, cableId] {
                if (auto command = removeShieldWire(m_document->model(), cableId))
                    m_document->undoStack()->push(command.release());
            });
        }
        if (cable.shielded() && convertBareShieldEnds(m_document->model(), cableId))
            menu.addAction(tr("Review Bare Shield Ends"), this, [this, cableId] {
                if (QMessageBox::question(this, tr("Review bare shield ends"),
                        tr("Convert unused, unlabeled bare shield ends to flying leads? Keep any intentionally bare end by canceling."))
                    == QMessageBox::Yes) {
                    if (auto command = convertBareShieldEnds(m_document->model(), cableId))
                        m_document->undoStack()->push(command.release());
                }
            });
        menu.addAction(tr("Ungroup Cable"), this, [this, cableId] {
            if (auto command = removeItems(m_document->model(), {}, {}, {}, {}, {}, {cableId}))
                m_document->undoStack()->push(command.release());
        });
        menu.addSeparator();
    }
    if (item && item->type() == FreeEndItemType
        && static_cast<FreeEndItem *>(item)->freeEnd().kind == FreeEndKind::Cut) {
        const QString freeEndId = static_cast<FreeEndItem *>(item)->id();
        menu.addAction(tr("Replace Cut with Splice"), this, [this, freeEndId] { replaceWithSplice(freeEndId); });
        menu.addSeparator();
    }
    if (!s.sensors.isEmpty() || !s.connectors.isEmpty() || !s.splices.isEmpty() || !s.freeEnds.isEmpty() || !s.notes.isEmpty()) {
        addMoveToSheetActions(menu.addMenu(tr("Move to Sheet")));
    }
    if (!s.sensors.isEmpty() || !s.connectors.isEmpty() || !s.splices.isEmpty() || !s.freeEnds.isEmpty() || !s.wires.isEmpty())
        addShowOnSheetActions(menu.addMenu(tr("Also Show on Sheet")));
    addExistingItemActions(menu.addMenu(tr("Add Existing Item to This Sheet")), scenePos);
    menu.exec(event->globalPos());
}

bool SchematicView::makeCableFromSelection(bool twisted, bool shielded)
{
    HarnessModel *model = m_document->model();
    const QSet<QString> &selected = m_selection->selection().wires;
    QString cableId;
    auto command = makeCable(model, std::vector<QString>(selected.begin(), selected.end()),
                             nextCableLabel(model->harness()), &cableId, twisted);
    if (!command) {
        emit statusMessage(cableSelectionError(model->harness(), std::vector<QString>(selected.begin(), selected.end())));
        return false;
    }
    if (shielded) m_document->undoStack()->beginMacro(tr("Create shielded cable"));
    m_document->undoStack()->push(command.release());
    if (shielded) {
        addShieldWire(cableId);
        m_document->undoStack()->endMacro();
    }
    Selection s;
    s.cables.insert(cableId);
    m_selection->setSelection(s);
    return true;
}

bool SchematicView::addShieldWire(const QString &cableId)
{
    HarnessModel *model = m_document->model();
    const Cable *cable = model->find<Cable>(cableId);
    if (!cable || cable->wireIds.empty())
        return false;
    // Loose ends a little beyond the first conductor's ends, along its leads.
    QPointF atA = mapToScene(viewport()->rect().center());
    QPointF atB = atA + QPointF(200, 0);
    if (const WireItem *wire = m_scene->wireItem(cable->wireIds.front()); wire && wire->isVisible() && !wire->isOffSheet()) {
        auto beside = [](const Anchor &a) {
            const int direction = a.direction == 0 ? 1 : a.direction;
            return a.point + QPointF(direction * 60, -ConnectorItem::kRowHeight * 1.5);
        };
        atA = beside(wire->anchorA());
        atB = beside(wire->anchorB());
    }
    const bool snap = m_scene->snapToGrid();
    QString shieldId;
    auto command = tbh::app::addShieldWire(model, cableId, snap ? SchematicScene::snapped(atA) : atA,
                                           snap ? SchematicScene::snapped(atB) : atB, m_scene->currentSheet(), &shieldId);
    if (!command)
        return false;
    m_document->undoStack()->push(command.release());
    Selection s;
    s.wires.insert(shieldId);
    m_selection->setSelection(s);
    emit statusMessage(tr("Terminate each shield lead independently at a splice, terminal or connector cavity."));
    return true;
}

void SchematicView::askAndCutWire(const QString &wireId, const QPointF &scenePos, bool insertSplice)
{
    HarnessModel *model = m_document->model();
    const Wire *wire = model->find<Wire>(wireId);
    if (!wire)
        return;
    const Harness &h = model->harness();
    const calc::WireLength route = calc::wireLength(h, calc::LayoutGraph(h), *wire, &m_document->model()->library());
    if (route.status != calc::RouteStatus::Ok || route.baseMm <= 0) {
        if (!cutWireAt(wireId, scenePos, std::nullopt, insertSplice) || insertSplice) return;
        emit statusMessage(tr("Wire cut. It is not routed in the layout: when it is, drag one cut end onto the "
                              "other there, so both sit at the cut."));
        return;
    }
    // Both cut ends go to one point in the loom; ask where, measured from either end
    // (a factory connector by default: what an installer can measure from).
    const Units units = h.info.units;
    auto isFactoryPin = [&](const WireEnd &end) {
        const auto *pin = std::get_if<PinRef>(&end);
        const Connector *c = pin ? model->find<Connector>(pin->connectorId) : nullptr;
        return c && c->factory;
    };
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Cut Wire"));
    auto *form = new QFormLayout(&dialog);
    form->addRow(new QLabel(tr("Where along the loom is the wire cut? Its route is %1 long.")
                                .arg(formatLength(route.baseMm, units)),
                            &dialog));
    auto *distance = new QLineEdit(formatLength(route.baseMm / 2, units, false), &dialog);
    auto *from = new QComboBox(&dialog);
    from->addItem(describeWireEnd(h, wire->endA));
    from->addItem(describeWireEnd(h, wire->endB));
    from->setCurrentIndex(!isFactoryPin(wire->endA) && isFactoryPin(wire->endB) ? 1 : 0);
    form->addRow(tr("&Distance (%1):").arg(unitsSymbol(units)), distance);
    form->addRow(tr("&From:"), from);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    form->addRow(buttons);
    distance->selectAll();
    while (dialog.exec() == QDialog::Accepted) {
        const auto mm = parseLength(distance->text(), units);
        if (mm && cutWireAt(wireId, scenePos, CutPosition{from->currentIndex() == 1, *mm}, insertSplice))
            return;
        QMessageBox::warning(&dialog, tr("Cut Wire"),
                             mm ? tr("The cut must be between the two ends of the wire's route, not on a "
                                     "connector, splice or other end along it.")
                                : tr("\"%1\" is not a length in %2.").arg(distance->text(), unitsSymbol(units)));
    }
}

bool SchematicView::cutWireAt(const QString &wireId, const QPointF &scenePos, std::optional<CutPosition> inLoom,
                              bool insertSplice)
{
    HarnessModel *model = m_document->model();
    const Wire *wire = model->find<Wire>(wireId);
    if (!wire)
        return false;
    // Where both cut ends go in the loom: inside a segment, or in place of a bend or fork.
    std::optional<calc::RoutePoint> loomPoint;
    if (inLoom) {
        loomPoint = calc::pointAlongRoute(calc::LayoutGraph(model->harness()), *wire, inLoom->fromEndB,
                                          inLoom->distanceMm);
        if (!loomPoint)
            return false;
        if (!loomPoint->atNodeId.isEmpty()) {
            const LayoutNode *point = model->find<LayoutNode>(loomPoint->atNodeId);
            if (!point || point->type != LayoutNodeType::Branch)
                return false;
        }
    }
    // The cut ends sit either side of the point, the one for end A on end A's side.
    constexpr qreal kGap = 40;
    const QPointF at = SchematicScene::snapped(scenePos);
    bool endAOnLeft = true;
    if (const PlacedItem *a = m_scene->placedItem(wireEndItemId(wire->endA)))
        endAOnLeft = a->scenePos().x() <= at.x();
    else if (const PlacedItem *b = m_scene->placedItem(wireEndItemId(wire->endB)))
        endAOnLeft = b->scenePos().x() > at.x();
    const QPointF left = SchematicScene::snapped(at - QPointF(kGap, 0));
    const QPointF right = SchematicScene::snapped(at + QPointF(kGap, 0));
    QString secondId;
    std::pair<QString, QString> cutEnds;
    auto command = cutWire(model, wireId, endAOnLeft ? left : right, endAOnLeft ? right : left,
                           m_scene->currentSheet(), &secondId, &cutEnds);
    if (!command)
        return false;
    QUndoStack *stack = m_document->undoStack();
    stack->beginMacro(insertSplice ? tr("Insert splice") : command->text());
    stack->push(command.release());
    if (loomPoint)
        placeCutInLoom(cutEnds.first, cutEnds.second, *loomPoint);
    if (insertSplice) {
        Splice splice;
        splice.id = newId();
        splice.label = uniqueLabel(QStringLiteral("S"), true);
        stack->push(replaceFreeEndWithSplice(model, cutEnds.first, splice).release());
        stack->push(setWireEnd(model, secondId, false, SpliceRef{splice.id}).release());
        auto placement = *model->placement(splice.id);
        placement.position = placementPosition(scenePos);
        stack->push(new SetPlacementsCommand(model, {{splice.id, placement}}, {}));
        stack->endMacro();
        Selection selection;
        selection.splices.insert(splice.id);
        m_selection->setSelection(selection);
        return true;
    }
    stack->endMacro();
    Selection selection;
    selection.wires = {wireId, secondId};
    m_selection->setSelection(selection);
    return true;
}

void SchematicView::placeCutInLoom(const QString &cutA, const QString &cutB, const calc::RoutePoint &at)
{
    HarnessModel *model = m_document->model();
    QUndoStack *stack = m_document->undoStack();
    if (!at.atNodeId.isEmpty()) {
        // Exactly on a bend or fork: the cut takes its place.
        LayoutNode point = *model->find<LayoutNode>(at.atNodeId);
        point.type = LayoutNodeType::FlyingLead;
        point.refId = cutA;
        point.sharedRefIds = {cutB};
        stack->push(new UpdateEntityCommand<LayoutNode>(model, point, {}));
        return;
    }
    const LayoutSegment segment = *model->find<LayoutSegment>(at.segmentId);
    const QPointF a = model->find<LayoutNode>(segment.nodeA)->position;
    const QPointF b = model->find<LayoutNode>(segment.nodeB)->position;
    const double fromA = at.fromNodeA ? at.offsetMm / segment.lengthMm : 1 - at.offsetMm / segment.lengthMm;
    // The drawing is not to scale: keep the cut clear of the segment's ends.
    const SegmentSplit split = splitAt(a, b, segment.bend, fromA);
    LayoutNode node;
    node.id = newId();
    node.type = LayoutNodeType::FlyingLead;
    node.refId = cutA;
    node.sharedRefIds = {cutB};
    node.position = split.point;
    const QString nodeId = node.id;
    stack->push(new AddEntityCommand<LayoutNode>(model, std::move(node), {}, {}));
    QString newSegmentId;
    stack->push(
        splitSegmentAt(model, segment.id, nodeId, split.fraction, split.bendA, split.bendB, &newSegmentId).release());
    if (auto distance = setDistanceAlongRun(model, nodeId, at.fromNodeA ? segment.id : newSegmentId, at.offsetMm))
        stack->push(distance.release());
}

void SchematicView::replaceWithSplice(const QString &freeEndId)
{
    Splice splice;
    splice.id = newId();
    splice.label = uniqueLabel(QStringLiteral("S"), true);
    const QString id = splice.id;
    if (auto command = replaceFreeEndWithSplice(m_document->model(), freeEndId, std::move(splice))) {
        m_document->undoStack()->push(command.release());
        Selection selection;
        selection.splices.insert(id);
        m_selection->setSelection(selection);
    }
}

void SchematicView::connectPinByName(const PinRef &pin)
{
    const Harness &harness = m_document->model()->harness();
    QStringList choices;
    for (const WireEndChoice &choice : wireEndChoices(harness)) {
        if (choice.end != WireEnd(pin))
            choices << choice.text;
    }
    QInputDialog dialog(this);
    dialog.setWindowTitle(tr("Connect Pin"));
    dialog.setLabelText(tr("Wire %1 to (a pin as \"Connector : Pin\", a splice or a flying lead; "
                           "separate several with commas):")
                            .arg(describeWireEnd(harness, pin)));
    dialog.setComboBoxItems(choices);
    dialog.setComboBoxEditable(true);
    dialog.setTextValue(pinConnectionsText(harness, pin));
    if (dialog.exec() != QDialog::Accepted)
        return;
    const PinConnections connections{{pin, dialog.textValue()}};
    QStringList unknown;
    if (!checkPinConnections(this, m_document, connections, &unknown)) {
        if (!unknown.isEmpty())
            QMessageBox::warning(this, tr("Connect Pin"),
                                 tr("Nothing is called %1. The pin was not wired.").arg(unknown.join(tr(", "))));
        return;
    }
    UndoBatch batch(m_document->undoStack(), tr("Connect pin"));
    applyPinConnections(m_document, connections, batch);
}

void SchematicView::addMoveToSheetActions(QMenu *menu)
{
    const Schematic &schematic = m_document->model()->harness().schematic;
    for (int i = 0; i < int(schematic.sheets.size()); ++i) {
        const QString id = schematic.sheets[size_t(i)].id;
        QAction *action = menu->addAction(sheetDisplayName(schematic, i), this, [this, id] { moveSelectionToSheet(id); });
        action->setEnabled(id != m_scene->currentSheet());
    }
    menu->addSeparator();
    menu->addAction(tr("New Sheet"), this, [this] {
        QString id;
        m_document->undoStack()->beginMacro(tr("Move to new sheet"));
        m_document->undoStack()->push(addSheet(m_document->model(), &id).release());
        moveSelectionToSheet(id);
        m_document->undoStack()->endMacro();
    });
}

void SchematicView::addShowOnSheetActions(QMenu *menu)
{
    const Schematic &schematic = m_document->model()->harness().schematic;
    for (int i = 0; i < int(schematic.sheets.size()); ++i) {
        const QString id = schematic.sheets[size_t(i)].id;
        QAction *action = menu->addAction(sheetDisplayName(schematic, i), this, [this, id] { showSelectionOnSheet(id); });
        action->setEnabled(id != m_scene->currentSheet());
    }
    menu->addSeparator();
    menu->addAction(tr("New Sheet"), this, [this] {
        QString id;
        m_document->undoStack()->beginMacro(tr("Show on new sheet"));
        m_document->undoStack()->push(addSheet(m_document->model(), &id).release());
        showSelectionOnSheet(id);
        m_document->undoStack()->endMacro();
    });
}

} // namespace tbh::app
