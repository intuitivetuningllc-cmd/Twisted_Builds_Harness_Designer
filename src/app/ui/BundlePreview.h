// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "calc/Construction.h"
#include <QWidget>
#include <thread>

class QComboBox;
class QDoubleSpinBox;
class QGraphicsScene;
class QGraphicsView;
class QLabel;
class QProgressBar;
class QPushButton;
class QTableWidget;
class QTreeWidget;
class QTreeWidgetItem;

namespace tbh::app {
class Document;
class SelectionModel;
class BundleMapView;
class CanvasView;

class BundlePreview : public QWidget {
    Q_OBJECT
public:
    explicit BundlePreview(Document *document,QWidget *parent=nullptr,SelectionModel *selection=nullptr);
    ~BundlePreview() override;
    CanvasView *mapCanvas() const;
private:
    void start(bool compare,bool selectedOnly=false);
    void refreshBranches();
    void selectBranch(const QString &id);
    void rebuildSpans();
    void refreshIssues();
    void reviewIssue(QTreeWidgetItem *item);
    void selectElement(int index,const QString &wireId={});
    void populateElements();
    QString length(double mm) const;
    QString preciseLength(double mm) const;
    void displayPlan();
    void displayRun();
    void displayElement(int row);
    void editStock();
    void editManualStock();
    void refreshStockLabel();
    void displayFillerMaterials();
    void lockPosition(bool unlock);
    void chooseTrunk();
    void acceptPlan();
    void resetPlan();
    void exportReport();
    void markStale();
    void restoreAccepted();
    const calc::ConstructionPlan *plan() const;
    const calc::ConstructionRun *run() const;
    void setRunning(bool running);
    Document *m_document;
    QComboBox *m_mode,*m_run,*m_branch,*m_layerFilter;
    QComboBox *m_station;
    QDoubleSpinBox *m_lay;
    QPushButton *m_start,*m_cancel,*m_recalculate,*m_compare,*m_lock,*m_unlock,*m_accept,*m_export,*m_reset;
    QLabel *m_status,*m_summary,*m_details,*m_stockLabel;
    QLabel *m_branchHeading,*m_reviewStatus;
    QProgressBar *m_progress;
    QTableWidget *m_layers,*m_fillers;
    QTreeWidget *m_issues;
    BundleMapView *m_map;
    SelectionModel *m_selection;
    QString m_selectedBranch,m_selectedElement,m_selectedWire;
    QHash<QString,QString> m_branchNames;
    QHash<QString,std::vector<QString>> m_usage;
    bool m_syncingBranch=false,m_updatingElements=false,m_refreshPending=false;
    QGraphicsScene *m_scene;
    QGraphicsView *m_view;
    calc::ConstructionOptions m_options;
    std::optional<calc::ConstructionPlan> m_smallest,m_smoothest;
    std::jthread m_worker;
    bool m_running=false,m_stale=false,m_accepting=false;
    quint64 m_generation=0;
};
} // namespace tbh::app
