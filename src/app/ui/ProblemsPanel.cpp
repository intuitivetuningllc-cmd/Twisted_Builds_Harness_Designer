// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/ProblemsPanel.h"
#include "calc/Protection.h"

#include "Document.h"
#include "commands/EntityCommands.h"
#include "model/DrawingZones.h"
#include "model/Queries.h"
#include "schematic/SchematicScene.h"

#include <QCoreApplication>
#include <QPainterPath>
#include <QStyle>
#include <QMenu>
#include <QMessageBox>
#include <QTimer>
#include <algorithm>

namespace tbh::app {
namespace {
class Tr { Q_DECLARE_TR_FUNCTIONS(tbh::app::ProblemsPanel) };

QPointF segmentPoint(const HarnessModel &model, const LayoutSegment &segment, double offset, bool arc)
{
    const auto *a = model.find<LayoutNode>(segment.nodeA);
    const auto *b = model.find<LayoutNode>(segment.nodeB);
    if (!a || !b) return {};
    const QPointF delta = b->position - a->position;
    const QPointF c = segment.bend ? a->position + delta * segment.bend->x() + QPointF(-delta.y(), delta.x()) * segment.bend->y()
                                  : (a->position + b->position) / 2;
    const double fraction = segment.lengthMm > 0 ? std::clamp(offset / segment.lengthMm, 0.0, 1.0) : 0.5;
    if (arc) {
        QPainterPath path(a->position);
        path.quadTo(c, b->position);
        return path.pointAtPercent(path.percentAtLength(path.length() * fraction));
    }
    return (1-fraction)*(1-fraction)*a->position + 2*fraction*(1-fraction)*c + fraction*fraction*b->position;
}
}

ProblemDestination locateProblem(const HarnessModel &model, const calc::Problem &problem, const SchematicScene *scene)
{
    const auto &h = model.harness();
    ProblemDestination d;
    d.id = problem.itemId;
    const auto drawingPoint = [&](const QString &id, const QString &sheet) -> std::optional<QPointF> {
        if (const auto pos = h.schematic.positionOn(id, sheet)) return pos;
        if (scene && scene->currentSheet() == sheet) {
            if (const auto *item = scene->placedItem(id); item && item->isVisible()) return item->scenePos();
        }
        return {};
    };
    const auto sheetName = [&](const QString &id) { return sheetDisplayName(h.schematic, h.schematic.sheetIndex(id)); };
    const auto schematicEntity = [&](const QString &id) {
        d.layout = false; d.id = id;
        d.kind = model.find<Connector>(id) ? EntityKind::Connector : model.find<Splice>(id) ? EntityKind::Splice : EntityKind::FreeEnd;
        d.sheetId = scene && h.schematic.isOnSheet(id, scene->currentSheet()) ? scene->currentSheet() : h.schematic.sheetOf(id);
        d.position = drawingPoint(id, d.sheetId);
        const QString ref = d.position ? schematicWorkspaceGrid(h, d.sheetId).location(*d.position) : Tr::tr("location unavailable");
        d.location = Tr::tr("%1 · %2 · %3").arg(sheetName(d.sheetId), ref, layoutRefLabel(h, id));
    };
    const auto schematicWire = [&](const Wire &wire) {
        d.layout = false; d.id = wire.id; d.kind = EntityKind::Wire;
        const auto sheets = wireSheets(h, wire);
        if (scene && (sheets.drawnOn(scene->currentSheet()) || sheets.tagSheetA == scene->currentSheet() || sheets.tagSheetB == scene->currentSheet()))
            d.sheetId = scene->currentSheet();
        else if (!sheets.sheets.empty()) d.sheetId = sheets.sheets.front();
        else d.sheetId = sheets.tagSheetA.isEmpty() ? h.schematic.sheetOf(wireEndItemId(wire.endA)) : sheets.tagSheetA;
        QStringList refs;
        for (const auto *end : {&wire.endA, &wire.endB}) {
            const QString id = wireEndItemId(*end);
            const auto sheet = h.schematic.isOnSheet(id, d.sheetId) ? d.sheetId : h.schematic.sheetOf(id);
            if (const auto p = drawingPoint(id, sheet))
                refs << Tr::tr("%1 · %2 (%3)").arg(sheetName(sheet), schematicWorkspaceGrid(h, sheet).location(*p), layoutRefLabel(h, id));
        }
        d.location = refs.isEmpty() ? sheetName(d.sheetId) : refs.join(QStringLiteral(" ↔ "));
    };
    if (const auto *s = model.find<LayoutSegment>(problem.itemId)) {
        d.layout = true; d.kind = EntityKind::LayoutSegment;
        const auto grid = layoutWorkspaceGrid(h);
        const auto layer = std::find_if(s->protectionLayers.begin(), s->protectionLayers.end(), [&](const auto &l) { return l.id == problem.layerId; });
        if (layer != s->protectionLayers.end()) {
            const auto coverage = calc::protectionCoverage(*layer, s->lengthMm);
            d.position = segmentPoint(model, *s, (coverage.startMm + coverage.endMm) / 2, true);
            d.location = Tr::tr("Layout · %1 · %2 (protection interval)").arg(grid.location(*d.position), layoutBranchLabel(h, *s));
        } else {
            d.position = segmentPoint(model, *s, s->lengthMm / 2, true);
            const auto zones = layoutBranchZones(h, *s, grid);
            d.location = Tr::tr("Layout · %1 · %2").arg(zones.size() > 8 ? zones.front() + QStringLiteral(" … ") + zones.back() : zones.join(QStringLiteral(", ")),
                layoutBranchLabel(h, *s));
        }
        return d;
    }
    if (const auto *a = model.find<LayoutAccessory>(problem.itemId)) {
        d.layout = true; d.kind = EntityKind::LayoutAccessory;
        if (const auto *s = model.find<LayoutSegment>(a->segmentId)) {
            d.position = segmentPoint(model, *s, a->offsetMm, false);
            d.location = Tr::tr("Layout · %1 · %2").arg(layoutWorkspaceGrid(h).location(*d.position), layoutBranchLabel(h, *s));
        }
        return d;
    }
    if (model.find<Connector>(problem.itemId) || model.find<Splice>(problem.itemId) || model.find<FreeEnd>(problem.itemId)) {
        schematicEntity(problem.itemId);
        return d;
    }
    if (const auto *w = model.find<Wire>(problem.itemId)) {
        if (problem.kind == calc::Problem::Kind::UnroutedWire) {
            const calc::LayoutGraph graph(h);
            const auto route = graph.route(*w);
            if (route.status == calc::RouteStatus::EndANotInLayout || route.status == calc::RouteStatus::EndBNotInLayout) {
                schematicEntity(wireEndItemId(route.status == calc::RouteStatus::EndANotInLayout ? w->endA : w->endB));
                return d;
            }
            const auto *a = model.find<LayoutNode>(graph.nodeForEnd(*w, false));
            const auto *b = model.find<LayoutNode>(graph.nodeForEnd(*w, true));
            if (a && b) {
                d.layout = true; d.id = a->id; d.kind = EntityKind::LayoutNode; d.position = a->position;
                const auto grid = layoutWorkspaceGrid(h);
                d.location = Tr::tr("Layout · %1 ↔ %2").arg(grid.location(a->position), grid.location(b->position));
                return d;
            }
        }
        schematicWire(*w);
        return d;
    }
    if (const auto *c = model.find<Cable>(problem.itemId)) {
        for (const auto &id : c->wireIds) {
            if (const auto *w = model.find<Wire>(id)) {
                schematicWire(*w);
                return d; // center and highlight an actual conductor, even when the bundle overlay is absent
            }
        }
    }
    return d;
}

ProblemsPanel::ProblemsPanel(Document *document, QWidget *parent, SchematicScene *scene)
    : QListWidget(parent), m_document(document), m_scene(scene)
{
    setWordWrap(true);
    setContextMenuPolicy(Qt::CustomContextMenu);
    connect(this,&QListWidget::customContextMenuRequested,this,[this](const QPoint &pos){
        auto *item=itemAt(pos);if(!item)return;
        const auto kind=calc::Problem::Kind(item->data(Qt::UserRole).toInt());
        const auto id=item->data(Qt::UserRole+1).toString();
        QMenu menu(this);
        if(kind==calc::Problem::Kind::CableSplit || kind==calc::Problem::Kind::SleevingTooSmall) {
            auto *review=menu.addAction(kind==calc::Problem::Kind::CableSplit?tr("Review conductor routes"):tr("Review sleeve assignment"));
            if(menu.exec(mapToGlobal(pos))!=review)return;
            emit problemActivated(kind,id,item->data(Qt::UserRole+2).toString());
            if(kind==calc::Problem::Kind::CableSplit) {
                const auto *model=m_document->model();const auto &h=model->harness();
                const auto *cable=model->find<Cable>(id);if(!cable)return;
                const calc::LayoutGraph graph(h);QStringList rows;
                for(const auto &wireId:cable->wireIds)if(const auto *wire=model->find<Wire>(wireId)) {
                    const auto route=graph.route(*wire);QStringList branches;
                    for(const auto &segmentId:route.segmentIds)if(const auto *segment=model->find<LayoutSegment>(segmentId))branches<<layoutBranchLabel(h,*segment);
                    rows<<describeWire(h,*wire)+QStringLiteral("\n  ")+(branches.isEmpty()?calc::routeStatusReason(h,*wire,route.status):branches.join(QStringLiteral(" → ")));
                }
                QMessageBox details(QMessageBox::Information,tr("Review split cable %1").arg(cable->label),
                    tr("These conductors do not share one continuous route. Review the intended breakout or edit the affected conductor routes in Layout. Connections and lengths are preserved until you make an explicit change."),QMessageBox::Ok,this);
                details.setDetailedText(rows.join(QStringLiteral("\n\n")));details.exec();
            }
            return;
        }
        if(kind!=calc::Problem::Kind::OptionalTapeReview&&kind!=calc::Problem::Kind::OptionalLacingReview)return;
        auto *omit=menu.addAction(tr("Not required for this branch"));
        if(menu.exec(mapToGlobal(pos))!=omit)return;
        auto *model=m_document->model();const auto *seg=model->find<LayoutSegment>(id);if(!seg)return;
        auto updated=*seg;
        auto requirements=calc::protectionRequirements(updated);
        if(kind==calc::Problem::Kind::OptionalTapeReview) requirements.tapeWaived=true;
        else requirements.lacingWaived=true;
        calc::setProtectionRequirements(updated,requirements);
        m_document->undoStack()->push(new UpdateEntityCommand<LayoutSegment>(model,updated,tr("Review optional branch material")));
    });
    HarnessModel *model = document->model();
    connect(document, &Document::constructionPreviewChanged, this, &ProblemsPanel::scheduleRefresh);
    connect(model, &HarnessModel::harnessReset, this, &ProblemsPanel::scheduleRefresh);
    connect(model, &HarnessModel::entityAdded, this, &ProblemsPanel::scheduleRefresh);
    connect(model, &HarnessModel::entityChanged, this, &ProblemsPanel::scheduleRefresh);
    connect(model, &HarnessModel::entityRemoved, this, &ProblemsPanel::scheduleRefresh);
    connect(model, &HarnessModel::settingsChanged, this, &ProblemsPanel::scheduleRefresh);
    connect(model, &HarnessModel::libraryChanged, this, &ProblemsPanel::scheduleRefresh);
    connect(model, &HarnessModel::placementChanged, this, &ProblemsPanel::scheduleRefresh);
    connect(model, &HarnessModel::sheetsChanged, this, &ProblemsPanel::scheduleRefresh);
    connect(model, &HarnessModel::infoChanged, this, &ProblemsPanel::scheduleRefresh);
    if (scene) connect(scene, &SchematicScene::currentSheetChanged, this, &ProblemsPanel::scheduleRefresh);
    auto activate = [this](QListWidgetItem *item) {
        emit problemActivated(calc::Problem::Kind(item->data(Qt::UserRole).toInt()),
                              item->data(Qt::UserRole + 1).toString(), item->data(Qt::UserRole + 2).toString());
    };
    connect(this, &QListWidget::itemClicked, this, activate);
    connect(this, &QListWidget::itemActivated, this, [this, activate](QListWidgetItem *item) {
        activate(item);
        const QString layer = item->data(Qt::UserRole + 2).toString();
        if (!layer.isEmpty()) emit protectionReviewRequested(item->data(Qt::UserRole + 1).toString(), layer);
    });
    refresh();
}

void ProblemsPanel::scheduleRefresh()
{
    if (m_pending) return;
    m_pending = true;
    QTimer::singleShot(0, this, [this] { m_pending = false; refresh(); });
}

void ProblemsPanel::refresh()
{
    clear();
    const auto *model = m_document->model();
    auto problems = calc::findProblems(model->harness(), model->library());
    const auto &h = model->harness();
    const auto &library = model->library();
    if (const auto *preview = m_document->constructionPreview(); preview && preview->fingerprint == calc::constructionFingerprint(h,library)) {
        for (const auto &run : preview->runs) for (const auto &segment : h.layoutSegments) {
            if (!run.segmentIds.contains(segment.id) || segment.sleevingId.isEmpty()) continue;
            const auto review = calc::reviewPrimarySleeve(segment,library,{run.bareOdMm,int(run.wireIds.size()),{}},h.settings.sleevingDiameterMarginPercent);
            if (review.stack.primaryFit != calc::SleevingFit::Fits && review.assigned)
                problems.push_back({calc::Problem::Kind::SleevingTooSmall,segment.id,
                    tr("Layered preview: %1 %2. Recalculate after explicit assignment review.").arg(review.assigned->sizeLabel,calc::primarySleeveFitDescription(review)),
                    {},DiagnosticCode::SleeveTooSmall,calc::Problem::Severity::Warning});
        }
    } else if (m_document->staleConstructionPreview()) {
        for (const auto &id : m_document->previewSleeveConflicts())
            if (model->find<LayoutSegment>(id))
                problems.push_back({calc::Problem::Kind::SleevingTooSmall,id,tr("Previous construction sleeve review is stale. Recalculate the branch."),{},DiagnosticCode::SleeveTooSmall,calc::Problem::Severity::Warning});
    }
    for (const auto &p : problems) {
        const auto target = locateProblem(*model, p, m_scene);
        const bool optional=p.kind==calc::Problem::Kind::OptionalTapeReview||p.kind==calc::Problem::Kind::OptionalLacingReview;
        const QString message = p.code ? withDiagnostic(*p.code, p.message) : p.message;
        const auto severity = p.severity == calc::Problem::Severity::Error ? tr("Error")
            : p.severity == calc::Problem::Severity::Information ? tr("Information") : tr("Warning");
        const auto icon = style()->standardIcon(p.severity == calc::Problem::Severity::Error ? QStyle::SP_MessageBoxCritical
            : p.severity == calc::Problem::Severity::Information ? QStyle::SP_MessageBoxInformation : QStyle::SP_MessageBoxWarning);
        const QString described = tr("%1: %2").arg(severity, message);
        auto *item = new QListWidgetItem(icon,
            target.location.isEmpty() ? described : target.location + u'\n' + described, this);
        item->setData(Qt::UserRole, int(p.kind));
        item->setData(Qt::UserRole + 1, p.itemId);
        item->setData(Qt::UserRole + 2, p.layerId);
        item->setData(Qt::UserRole + 3, int(p.severity));
        item->setToolTip(optional?tr("Right-click: Not required for this branch. Revisit in Manage Layers."):
            p.kind==calc::Problem::Kind::CableSplit?tr("Right-click to compare conductor routes and locate the cable."):
            p.kind==calc::Problem::Kind::SleevingTooSmall?tr("Right-click to locate the branch and review the exact sleeve assignment in Properties."):
            p.layerId.isEmpty()?tr("Click to locate and select this issue."):tr("Click to locate the protection interval. Activate to review the affected layer."));
    }
    emit countChanged(int(problems.size()));
}
} // namespace tbh::app
