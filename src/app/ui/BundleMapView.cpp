// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/BundleMapView.h"
#include "SelectionModel.h"
#include "layout/LayoutScene.h"
#include "layout/LayoutItems.h"

#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QShowEvent>
#include <QWheelEvent>
#include <QLineF>
#include <algorithm>
#include <limits>

namespace tbh::app {

BundleMapView::BundleMapView(HarnessModel *model,QWidget *parent)
    : CanvasView(parent),m_layout(new LayoutScene(model,new SelectionModel(model,this),this))
{
    setAccessibleName(tr("Read-only physical harness map"));
    setToolTip(tr("Click a branch to inspect its construction. Wheel zooms; middle drag pans; double middle click fits."));
    setScene(m_layout);
    setInteractive(false);
    setDragMode(QGraphicsView::NoDrag);
    setMouseTracking(true);
    viewport()->setMouseTracking(true);
    m_layout->setShowBundleDiameters(false);
    setWorkspaceGrid(model->harness().info.units,false);
    connect(model,&HarnessModel::harnessReset,this,[this]{
        m_selected.clear();m_hover.clear();m_trace.clear();m_needsFit=true;
        if(isVisible()){fitWhenShown();m_needsFit=false;}
    });
}

void BundleMapView::setBranchNames(QHash<QString,QString> names,QHash<QString,QString> nodeNames)
{
    m_names=std::move(names);m_nodeNames=std::move(nodeNames);
    viewport()->update();
}

void BundleMapView::selectBranch(const QString &id)
{
    m_selected=id;
    viewport()->update();
}

void BundleMapView::setTracedSegments(const QSet<QString> &ids)
{
    m_trace=ids;
    viewport()->update();
}

void BundleMapView::showEvent(QShowEvent *event)
{
    CanvasView::showEvent(event);
    if(m_needsFit){m_needsFit=false;fitWhenShown();}
}

LayoutSegmentItem *BundleMapView::segmentAt(const QPoint &position) const
{
    const auto point=mapToScene(position);
    // Use actual graphics item hit shapes, then rank overlapping branches by
    // the distance to their rendered centreline. Junction menus expose all.
    LayoutSegmentItem *best=nullptr;
    double distance=std::numeric_limits<double>::infinity();
    for(auto *item:items(QRect(position-QPoint(4,4),QSize(9,9)))) {
        if(item->type()!=LayoutSegmentItemType)continue;
        auto *segment=static_cast<LayoutSegmentItem *>(item);
        double near=std::numeric_limits<double>::infinity();
        for(int i=0;i<=64;++i)
            near=std::min(near,QLineF(point,segment->pointAt(i/64.0)).length());
        if(near<distance){distance=near;best=segment;}
    }
    return best;
}

QStringList BundleMapView::junctionBranches(const QString &id) const
{
    QStringList result;
    for(const auto &segment:m_layout->model()->harness().layoutSegments)
        if(segment.nodeA==id||segment.nodeB==id) result<<segment.id;
    return result;
}

void BundleMapView::mouseMoveEvent(QMouseEvent *event)
{
    const auto *item=segmentAt(event->pos());
    const QString id=item?item->id():QString();
    if(id!=m_hover){m_hover=id;viewport()->update();}
    CanvasView::mouseMoveEvent(event);
}

void BundleMapView::leaveEvent(QEvent *event)
{
    m_hover.clear();viewport()->update();CanvasView::leaveEvent(event);
}

void BundleMapView::mousePressEvent(QMouseEvent *event)
{
    if(event->button()!=Qt::LeftButton){CanvasView::mousePressEvent(event);return;}
    for(auto *item:items(event->pos())) {
        if(item->type()!=LayoutNodeItemType)continue;
        const auto *node=static_cast<LayoutNodeItem *>(item);
        // Labels share the layout renderer's hit shape. Reserve the junction
        // menu for the actual node so nearby segment labels remain selectable.
        if(QLineF(event->position(),mapFromScene(node->pos())).length()>14.0)continue;
        const auto branches=junctionBranches(node->id());
        if(branches.size()==1){emit branchSelected(branches.front());event->accept();return;}
        if(branches.size()>1) {
            QMenu menu(this);menu.setTitle(tr("Connected branches"));
            for(const auto &id:branches) {
                auto *action=menu.addAction(m_names.value(id,tr("Branch")));
                connect(action,&QAction::triggered,this,[this,id]{emit branchSelected(id);});
            }
            menu.exec(event->globalPosition().toPoint());event->accept();return;
        }
    }
    if(auto *segment=segmentAt(event->pos())) emit branchSelected(segment->id());
    event->accept();
}

void BundleMapView::wheelEvent(QWheelEvent *event)
{
    // The planning map always zooms with the wheel, including when the main
    // editors use wheel-to-pan. CanvasView provides anchor and scale limits.
    QWheelEvent zoom(event->position(),event->globalPosition(),event->pixelDelta(),
        event->angleDelta(),event->buttons(),event->modifiers()|Qt::ControlModifier,
        event->phase(),event->inverted(),event->source(),event->pointingDevice());
    CanvasView::wheelEvent(&zoom);
    event->accept();
}

void BundleMapView::drawForeground(QPainter *painter,const QRectF &exposed)
{
    CanvasView::drawForeground(painter,exposed);
    painter->save();
    const double scale=std::max(0.001,transform().m11());
    const auto paint=[&](const QString &id,QColor color,double extra,bool centre) {
        const auto *item=m_layout->segmentItem(id);
        if(!item||!item->isVisible())return;
        QPainterPath path(item->endA());
        if(item->segment().bend)path.quadTo(bendControlPoint(item->endA(),item->endB(),item->segment().bend),item->endB());
        else path.lineTo(item->endB());
        painter->setBrush(Qt::NoBrush);
        painter->setPen(QPen(color,centre?extra/scale:item->lineWidth()+extra/scale,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        painter->drawPath(path);
    };
    if(!m_hover.isEmpty()&&m_hover!=m_selected)paint(m_hover,QColor(0,220,255,100),5,false);
    if(!m_selected.isEmpty())paint(m_selected,QColor(0,230,255,160),6,false);
    for(const auto &id:m_trace)paint(id,QColor("#ffb547"),3,true);
    if(!m_selected.isEmpty()&&!m_trace.contains(m_selected))paint(m_selected,QColor("#00f1ff"),2,true);
    QFont font=painter->font();font.setPixelSize(11);painter->setFont(font);
    painter->setPen(palette().color(QPalette::Text));
    for(const auto &node:m_layout->model()->harness().layoutNodes)
        if(node.type==LayoutNodeType::Branch&&node.refId.isEmpty())
            painter->drawText(node.position+QPointF(10,-10),m_nodeNames.value(node.id));
    painter->restore();
}
} // namespace tbh::app
