// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ui/CanvasView.h"
#include <QSet>

namespace tbh { class HarnessModel; }
namespace tbh::app {
class LayoutScene;
class LayoutNodeItem;
class LayoutSegmentItem;

// A second view of the physical layout. The renderer tracks the document
// model; view-only overlays never change layout items, routes or saved data.
class BundleMapView final : public CanvasView
{
    Q_OBJECT
public:
    explicit BundleMapView(HarnessModel *model, QWidget *parent = nullptr);
    LayoutScene *layoutScene() const { return m_layout; }
    void setBranchNames(QHash<QString, QString> names, QHash<QString,QString> nodeNames);
    void selectBranch(const QString &id);
    void setTracedSegments(const QSet<QString> &ids);
    QString selectedBranch() const { return m_selected; }
    QString hoveredBranch() const { return m_hover; }
    const QSet<QString> &tracedSegments() const { return m_trace; }
signals:
    void branchSelected(const QString &id);
protected:
    void mouseMoveEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void drawForeground(QPainter *painter, const QRectF &exposed) override;
private:
    LayoutSegmentItem *segmentAt(const QPoint &position) const;
    QStringList junctionBranches(const QString &id) const;
    LayoutScene *m_layout;
    QHash<QString, QString> m_names,m_nodeNames;
    QString m_selected, m_hover;
    QSet<QString> m_trace;
    bool m_needsFit = true;
};
} // namespace tbh::app
