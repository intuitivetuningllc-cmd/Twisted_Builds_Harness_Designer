// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/BundlePreview.h"
#include "ui/BundleMapView.h"
#include "ui/FillerStockDialog.h"
#include "SelectionModel.h"
#include "calc/LayoutGeometry.h"
#include "calc/Protection.h"
#include "calc/Bundle.h"
#include "calc/WireLength.h"
#include "model/Queries.h"
#include "Document.h"
#include "commands/HarnessCommands.h"
#include "ui/WireColors.h"
#include "ui/Format.h"

#include <QComboBox>
#include <QCompleter>
#include <QLocale>
#include <QMap>
#include <QResizeEvent>
#include <QScrollArea>
#include <QTabWidget>
#include <QTreeWidget>
#include <QTimer>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGraphicsEllipseItem>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>
#include <algorithm>
#include <QLabel>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QMetaObject>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QTableWidget>
#include <QVBoxLayout>
#include <cmath>
#include <numbers>

namespace tbh::app {
namespace {
class ConductorBand : public QGraphicsPathItem {
public:
    ConductorBand(const QPainterPath &path,const Wire &wire,int index,QGraphicsItem *parent)
        : QGraphicsPathItem(path,parent),m_color(wireColor(wire.baseColor)),m_stripe(wireColor(wire.stripeColor))
    {
        setFlag(ItemIsSelectable);
        setData(0,index);setData(1,wire.id);
        setToolTip(wire.circuitId+u' '+wire.name);
    }
    void paint(QPainter *painter,const QStyleOptionGraphicsItem *,QWidget *) override {
        painter->save();
        painter->setBrush(m_color.isValid()?m_color:QColor("#b1bcc8"));
        painter->setPen(QPen(isSelected()?QColor("#2684ff"):QColor("#202b36"),isSelected()?.10:.025));
        painter->drawPath(path());
        if(m_stripe.isValid()) {
            painter->setClipPath(path());painter->setPen(Qt::NoPen);painter->setBrush(m_stripe);
            const auto bounds=path().boundingRect();
            painter->drawRect(QRectF(bounds.left(),bounds.center().y()-bounds.height()*.12,bounds.width(),bounds.height()*.24));
        }
        painter->restore();
    }
private:
    QColor m_color,m_stripe;
};
class ElementCircle : public QGraphicsEllipseItem {
public:
    ElementCircle(const calc::ConstructionSlot &position,int index,const Harness &h)
        : QGraphicsEllipseItem(QRectF(-position.element.odMm/2,-position.element.odMm/2,
            position.element.odMm,position.element.odMm)),m_color(wireColor(position.element.color)),
          m_stripe(wireColor(position.element.stripe)),m_group(position.element.wireIds.size()>1),
          m_filler(position.element.filler),m_label(position.element.filler?position.element.name.section(u'/',-1):position.element.name)
    {
        if(m_filler) {
            if(!m_color.isValid())m_color=QColor(position.element.color);
            if(!m_stripe.isValid())m_stripe=QColor(position.element.stripe);
        }
        if(!m_color.isValid())m_color=position.element.filler?QColor("#d0a03a"):QColor("#b1bcc8");
        setPos(position.centerMm);
        setFlag(ItemIsSelectable);
        setData(0,index);
        setToolTip(position.element.name);
        if(m_group) {
            // The envelope is the calculated cable element. Colored bands
            // identify its conductors without implying their internal lay.
            QPainterPath envelope;envelope.addEllipse(rect().adjusted(.04,.04,-.04,-.04));
            const double width=rect().width()/position.element.wireIds.size();
            for(int i=0;i<position.element.wireIds.size();++i) {
                const auto &id=position.element.wireIds[i];
                const auto wire=std::find_if(h.wires.begin(),h.wires.end(),[&](const auto &w){return w.id==id;});
                if(wire==h.wires.end())continue;
                QPainterPath band;band.addRect(QRectF(rect().left()+i*width,rect().top(),width,rect().height()));
                new ConductorBand(envelope.intersected(band),*wire,index,this);
            }
        }
    }
    void paint(QPainter *painter,const QStyleOptionGraphicsItem *,QWidget *) override
    {
        painter->save();
        painter->setBrush(m_color);
        QPen pen(isSelected()?QColor("#2684ff"):QColor("#202b36"),0);
        pen.setWidthF(isSelected()?0.10:0.035);
        if(m_group)pen.setStyle(Qt::DashLine);
        painter->setPen(pen);
        painter->drawEllipse(rect());
        if(m_stripe.isValid()){
            QPainterPath clip;clip.addEllipse(rect());
            painter->setClipPath(clip);
            painter->setPen(Qt::NoPen);
            painter->setBrush(m_stripe);
            painter->drawRect(QRectF(rect().left(),-rect().height()*0.13,rect().width(),rect().height()*0.26));
        }
        if(m_filler) {
            painter->setClipping(false);
            painter->setBrush(Qt::NoBrush);
            QPen outline(isSelected()?QColor("#2684ff"):QColor("#d08820"),rect().width()*.075,Qt::DashLine);
            painter->setPen(outline);painter->drawEllipse(rect().adjusted(.025,.025,-.025,-.025));
            painter->setPen(m_color.lightness()<100?Qt::white:Qt::black);
            QFont font=painter->font();font.setPixelSize(100);painter->setFont(font);
            painter->save();
            const double scale=rect().width()/240;
            painter->scale(scale,scale);
            painter->drawText(QRectF(rect().topLeft()/scale,rect().size()/scale),Qt::AlignCenter,m_label);
            painter->restore();
        }
        painter->restore();
    }
private:
    QColor m_color,m_stripe;
    bool m_group,m_filler;
    QString m_label;
};
std::vector<const calc::ConstructionSlot *> positions(const calc::ConstructionRun &run)
{
    std::vector<const calc::ConstructionSlot *> result;
    for(const auto &layer:run.layers)for(const auto &slot:layer.positions)result.push_back(&slot);
    return result;
}
class CrossSectionView final : public QGraphicsView {
public:
    using QGraphicsView::QGraphicsView;
protected:
    void resizeEvent(QResizeEvent *event) override {
        QGraphicsView::resizeEvent(event);
        if(scene()&&!scene()->itemsBoundingRect().isEmpty()) fitInView(scene()->sceneRect(),Qt::KeepAspectRatio);
    }
};
}

BundlePreview::BundlePreview(Document *document,QWidget *parent,SelectionModel *selection)
    : QWidget(parent),m_document(document),
      m_selection(selection?selection:new SelectionModel(document->model(),this))
{
    auto *layout=new QVBoxLayout(this);
    layout->setContentsMargins(8,8,8,8);
    auto *controls=new QHBoxLayout;
    m_mode=new QComboBox(this);
    m_mode->setAccessibleName(tr("Construction optimization mode"));
    m_mode->addItems({tr("Smallest"),tr("Smoothest")});
    m_start=new QPushButton(tr("Calculate All"),this);
    m_cancel=new QPushButton(tr("Cancel"),this);
    m_recalculate=new QPushButton(tr("Recalculate Selected"),this);
    m_recalculate->setToolTip(tr("Recalculate the selected branch with all dependent adjoining branches from the current project snapshot."));
    m_compare=new QPushButton(tr("Compare"),this);
    m_accept=new QPushButton(tr("Accept selected plan"),this);
    m_reset=new QPushButton(tr("Reset recommendations"),this);
    for(QWidget *control:std::initializer_list<QWidget*>{m_mode,m_start,m_recalculate,m_compare,m_cancel})controls->addWidget(control);
    controls->addStretch();
    m_progress=new QProgressBar(this);m_progress->setAccessibleName(tr("Construction calculation progress"));
    m_progress->setMaximumWidth(160);m_progress->hide();controls->addWidget(m_progress);
    layout->addLayout(controls);
    auto *parameters=new QHBoxLayout;
    m_lay=new QDoubleSpinBox(this);
    m_lay->setRange(8,12);m_lay->setValue(10);m_lay->setSingleStep(0.5);
    m_lay->setAccessibleName(tr("Lay pitch multiplier"));
    parameters->addWidget(new QLabel(tr("Lay pitch multiplier"),this));parameters->addWidget(m_lay);
    auto *overrideLay = new QPushButton(tr("Documented lay override..."),this);
    parameters->addWidget(overrideLay);
    connect(overrideLay,&QPushButton::clicked,this,[this] {
        bool ok = false;
        const auto basis = QInputDialog::getText(this,tr("Documented lay override"),
            tr("Construction drawing or specification reference (blank restores 8 to 12)"),QLineEdit::Normal,m_options.layOverrideSource,&ok).trimmed();
        if (!ok) return;
        m_options.layOverrideSource = basis;
        m_lay->setRange(basis.isEmpty()?8:0.1,basis.isEmpty()?12:100);
        m_lay->setToolTip(basis);
        markStale();
    });
    auto *stock=new QPushButton(tr("Approved filler stock..."),this);
    auto *trunk=new QPushButton(tr("Trunk and direction…"),this);
    trunk->setToolTip(tr("Choose the build start and finish, or select a continuation at a fork."));
    connect(trunk,&QPushButton::clicked,this,&BundlePreview::chooseTrunk);
    parameters->addWidget(trunk);
    parameters->addStretch();layout->addLayout(parameters);
    auto *stockControls=new QHBoxLayout;
    stockControls->addWidget(stock);
    auto *manualStock=new QPushButton(tr("Manual filler..."),this);stockControls->addWidget(manualStock);
    connect(manualStock,&QPushButton::clicked,this,&BundlePreview::editManualStock);
    m_stockLabel=new QLabel(tr("No approved filler stock"),this);
    m_stockLabel->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Preferred);
    m_stockLabel->setWordWrap(true);
    stockControls->addWidget(m_stockLabel,1);layout->addLayout(stockControls);
    auto *statusRow=new QHBoxLayout;
    m_status=new QLabel(tr("Select a branch or calculate the harness."),this);
    m_status->setAccessibleName(tr("Construction status"));
    m_status->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    m_reviewStatus=new QLabel(this);m_reviewStatus->setAccessibleName(tr("Engineering review status"));
    statusRow->addWidget(m_status,1);statusRow->addWidget(m_reviewStatus);
    layout->addLayout(statusRow);

    auto *vertical=new QSplitter(Qt::Vertical,this);
    auto *top=new QSplitter(Qt::Horizontal,vertical);
    auto *mapPanel=new QWidget(top);auto *mapLayout=new QVBoxLayout(mapPanel);
    mapPanel->setMinimumWidth(340);
    mapLayout->setContentsMargins(0,0,0,0);
    auto *branchRow=new QHBoxLayout;
    m_branch=new QComboBox(mapPanel);
    m_branch->setAccessibleName(tr("Physical branch selector"));
    m_branch->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_branch->setMinimumContentsLength(12);m_branch->setEditable(true);
    m_branch->setInsertPolicy(QComboBox::NoInsert);
    m_branch->completer()->setFilterMode(Qt::MatchContains);
    m_branch->completer()->setCaseSensitivity(Qt::CaseInsensitive);
    branchRow->addWidget(m_branch,1);
    auto *fit=new QPushButton(tr("Fit harness"),mapPanel);branchRow->addWidget(fit);
    mapLayout->addLayout(branchRow);
    m_map=new BundleMapView(document->model(),mapPanel);mapLayout->addWidget(m_map,1);
    connect(fit,&QPushButton::clicked,m_map,&CanvasView::zoomToFit);

    auto *crossPanel=new QWidget(top);auto *crossLayout=new QVBoxLayout(crossPanel);
    crossPanel->setMinimumWidth(300);
    crossLayout->setContentsMargins(0,0,0,0);
    m_branchHeading=new QLabel(crossPanel);
    m_branchHeading->setWordWrap(true);m_branchHeading->setAccessibleName(tr("Selected physical branch"));
    QFont heading=m_branchHeading->font();heading.setBold(true);m_branchHeading->setFont(heading);
    crossLayout->addWidget(m_branchHeading);
    m_run=new QComboBox(crossPanel);m_run->setAccessibleName(tr("Construction run and branch"));
    crossLayout->addWidget(m_run);
    m_station=new QComboBox(crossPanel);
    m_station->setAccessibleName(tr("Construction cross-section station"));
    m_station->addItems({tr("Start of run"),tr("End of run")});
    crossLayout->addWidget(m_station);
    connect(m_station,&QComboBox::currentIndexChanged,this,[this]{displayRun();});
    m_summary=new QLabel(crossPanel);m_summary->setWordWrap(true);
    m_summary->setAccessibleName(tr("Construction comparison and measurements"));
    auto *summaryScroll = new QScrollArea(crossPanel);
    summaryScroll->setWidgetResizable(true);
    summaryScroll->setWidget(m_summary);
    summaryScroll->setMinimumHeight(120);
    summaryScroll->setMaximumHeight(245);
    summaryScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    crossLayout->addWidget(summaryScroll);
    m_scene=new QGraphicsScene(this);
    m_view=new CrossSectionView(m_scene,crossPanel);
    m_view->setAccessibleName(tr("Interactive circular bundle cross section"));
    m_view->setRenderHint(QPainter::Antialiasing);
    m_view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_view->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_view->setMinimumSize(180,180);
    crossLayout->addWidget(m_view,1);
    top->addWidget(mapPanel);top->addWidget(crossPanel);
    top->setStretchFactor(0,3);top->setStretchFactor(1,2);
    top->setChildrenCollapsible(false);top->setSizes({900,600});
    vertical->addWidget(top);

    auto *bottom=new QSplitter(Qt::Horizontal,vertical);
    auto *tablePanel=new QWidget(bottom);auto *tableLayout=new QVBoxLayout(tablePanel);
    tableLayout->setContentsMargins(0,0,0,0);
    auto *layerRow=new QHBoxLayout;
    layerRow->addWidget(new QLabel(tr("Layer"),tablePanel));
    m_layerFilter=new QComboBox(tablePanel);m_layerFilter->setAccessibleName(tr("Filter construction layer"));
    m_layerFilter->addItem(tr("All layers"),-1);layerRow->addWidget(m_layerFilter);
    layerRow->addStretch();tableLayout->addLayout(layerRow);
    m_layers=new QTableWidget(tablePanel);
    m_layers->setAccessibleName(tr("Construction layer and element table"));
    m_layers->setColumnCount(9);
    m_layers->setHorizontalHeaderLabels({tr("Circuit / element"),tr("AWG / group"),tr("Layer"),tr("Slot"),tr("OD"),tr("Lay"),tr("Pitch"),tr("Axial"),tr("Calculated length")});
    m_layers->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
    for(int i=1;i<9;++i)m_layers->horizontalHeader()->setSectionResizeMode(i,QHeaderView::ResizeToContents);
    m_layers->setEditTriggers(QAbstractItemView::NoEditTriggers);m_layers->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_layers->setSelectionMode(QAbstractItemView::SingleSelection);tableLayout->addWidget(m_layers,1);
    auto *tabs=new QTabWidget(bottom);
    auto *detailsScroll=new QScrollArea(tabs);detailsScroll->setWidgetResizable(true);
    m_details=new QLabel(detailsScroll);m_details->setWordWrap(true);m_details->setAlignment(Qt::AlignTop|Qt::AlignLeft);
    m_details->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_details->setAccessibleName(tr("Selected construction element detail"));detailsScroll->setWidget(m_details);
    tabs->addTab(detailsScroll,tr("Element details"));
    m_fillers=new QTableWidget(tabs);
    m_fillers->setAccessibleName(tr("Grouped filler materials"));
    m_fillers->setColumnCount(11);
    m_fillers->setHorizontalHeaderLabels({tr("Part number"),tr("Color"),tr("Gauge"),tr("Insulated OD"),tr("Layer"),
        tr("Quantity"),tr("Cut length"),tr("Total length"),tr("Available / shortage"),tr("Cost"),tr("Filler IDs / slots")});
    m_fillers->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_fillers->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_fillers->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    tabs->addTab(m_fillers,tr("Bundle fillers"));
    auto *review=new QWidget(tabs);auto *reviewLayout=new QVBoxLayout(review);
    m_issues=new QTreeWidget(review);m_issues->setHeaderHidden(true);
    m_issues->setAccessibleName(tr("Grouped engineering warnings"));
    reviewLayout->addWidget(m_issues,1);
    auto *reviewItem=new QPushButton(tr("Review affected item"),review);reviewLayout->addWidget(reviewItem);
    connect(reviewItem,&QPushButton::clicked,this,[this]{reviewIssue(m_issues->currentItem());});
    connect(m_issues,&QTreeWidget::itemDoubleClicked,this,[this](QTreeWidgetItem *item){reviewIssue(item);});
    tabs->addTab(review,tr("Engineering review"));
    bottom->addWidget(tablePanel);bottom->addWidget(tabs);bottom->setStretchFactor(0,3);bottom->setStretchFactor(1,2);
    bottom->setSizes({900,600});
    vertical->addWidget(bottom);vertical->setStretchFactor(0,3);vertical->setStretchFactor(1,2);
    vertical->setChildrenCollapsible(false);vertical->setSizes({590,310});
    layout->addWidget(vertical,1);

    auto *actions=new QHBoxLayout;
    m_lock=new QPushButton(tr("Lock selected elements"),this);m_unlock=new QPushButton(tr("Unlock"),this);
    m_export=new QPushButton(tr("Export construction report"),this);
    actions->addWidget(m_lock);actions->addWidget(m_unlock);actions->addStretch();actions->addWidget(m_accept);
    actions->addWidget(m_reset);actions->addWidget(m_export);layout->addLayout(actions);
    connect(m_start,&QPushButton::clicked,this,[this]{start(false);});
    connect(m_recalculate,&QPushButton::clicked,this,[this]{start(false,true);});
    connect(m_compare,&QPushButton::clicked,this,[this]{start(true);});
    connect(m_cancel,&QPushButton::clicked,this,[this]{m_worker.request_stop();m_status->setText(tr("Cancelling calculation..."));});
    connect(stock,&QPushButton::clicked,this,&BundlePreview::editStock);
    connect(m_mode,&QComboBox::currentIndexChanged,this,[this]{displayPlan();});
    connect(m_branch,&QComboBox::activated,this,[this](int row){selectBranch(m_branch->itemData(row).toString());});
    connect(m_map,&BundleMapView::branchSelected,this,&BundlePreview::selectBranch);
    connect(m_selection,&SelectionModel::selectionChanged,this,[this]{
        if(m_syncingBranch)return;
        const auto &selected=m_selection->selection().layoutSegments;
        if(selected.size()==1)selectBranch(*selected.begin());
    });
    connect(m_run,&QComboBox::currentIndexChanged,this,[this]{displayRun();});
    connect(m_lay,&QDoubleSpinBox::valueChanged,this,[this]{markStale();});
    connect(m_lock,&QPushButton::clicked,this,[this]{lockPosition(false);});
    connect(m_unlock,&QPushButton::clicked,this,[this]{lockPosition(true);});
    connect(m_accept,&QPushButton::clicked,this,&BundlePreview::acceptPlan);
    connect(m_reset,&QPushButton::clicked,this,&BundlePreview::resetPlan);
    connect(m_export,&QPushButton::clicked,this,&BundlePreview::exportReport);
    connect(m_layerFilter,&QComboBox::currentIndexChanged,this,&BundlePreview::populateElements);
    connect(m_layers,&QTableWidget::currentCellChanged,this,[this](int row){if(!m_updatingElements)displayElement(row);});
    connect(m_scene,&QGraphicsScene::selectionChanged,this,[this]{
        const auto selected=m_scene->selectedItems();
        if(m_updatingElements||selected.empty())return;
        const auto *r=run();if(!r)return;
        const auto elements=positions(*r);
        const auto changed=std::find_if(selected.begin(),selected.end(),[&](const auto *item){
            const int index=item->data(0).toInt();
            return index>=0&&size_t(index)<elements.size()
                &&(elements[size_t(index)]->element.id!=m_selectedElement||item->data(1).toString()!=m_selectedWire);
        });
        const auto *item=changed!=selected.end()?*changed:selected.front();
        selectElement(item->data(0).toInt(),item->data(1).toString());
    });
    auto *model=document->model();
    connect(model,&HarnessModel::harnessReset,this,&BundlePreview::restoreAccepted);
    connect(model,&HarnessModel::settingsChanged,this,[this]{
        // Undoing or redoing approval changes only the stored decision.
        // The calculation fingerprint deliberately excludes that decision.
        const auto *current=plan();
        if(m_running||!current||current->fingerprint!=calc::constructionFingerprint(m_document->model()->harness(),m_document->model()->library()))
            markStale();
        else if(!m_accepting&&!m_stale)
            m_status->setText(calc::currentAcceptedConstruction(m_document->model()->harness(),m_document->model()->library()).isEmpty()
                ?tr("Calculation complete. Review each branch and accept the selected eligible plan.")
                :tr("Accepted construction saved with the project."));
        displayRun();
    });
    connect(model,&HarnessModel::libraryChanged,this,&BundlePreview::markStale);
    connect(model,&HarnessModel::infoChanged,this,[this]{
        refreshStockLabel();
        rebuildSpans();displayRun();
    });
    for(auto signal:{&HarnessModel::entityAdded,&HarnessModel::entityChanged,&HarnessModel::entityRemoved})
        connect(model,signal,this,[this](EntityKind){
            markStale();
            if (m_refreshPending) return;
            m_refreshPending=true;
            QTimer::singleShot(0,this,[this]{m_refreshPending=false;refreshBranches();});
        });
    setRunning(false);
    restoreAccepted();
}

BundlePreview::~BundlePreview()
{
    m_worker.request_stop();
    if(m_worker.joinable())m_worker.join();
    // Removing selected graphics items emits selectionChanged. Disconnect the
    // scene while both views still exist so child destruction cannot call a
    // table that QWidget has already destroyed.
    disconnect(m_scene,nullptr,this,nullptr);
    disconnect(m_layers,nullptr,this,nullptr);
    m_scene->clear();
}

CanvasView *BundlePreview::mapCanvas() const { return m_map; }

const calc::ConstructionPlan *BundlePreview::plan() const
{
    const auto &value=m_mode->currentIndex()==0?m_smallest:m_smoothest;
    return value?&*value:nullptr;
}
const calc::ConstructionRun *BundlePreview::run() const
{
    const auto *p=plan();
    if(!p)return nullptr;
    const auto id=m_run->currentData(Qt::UserRole).toString();
    const auto found=std::find_if(p->runs.begin(),p->runs.end(),[&](const auto &r){return r.id==id;});
    return found!=p->runs.end()?&*found:nullptr;
}

void BundlePreview::setRunning(bool running)
{
    m_running=running;
    m_start->setEnabled(!running);m_cancel->setEnabled(running);m_recalculate->setEnabled(!running&&!m_selectedBranch.isEmpty());
    m_compare->setEnabled(!running);m_mode->setEnabled(!running);
    m_progress->setVisible(running);
    const auto *selected = run();
    m_accept->setEnabled(!running && !m_stale && plan() && plan()->issues.isEmpty() && selected && selected->eligible()
        && calc::constructionProtectionIssues(m_document->model()->harness(), m_document->model()->library(), *selected).isEmpty());
    m_export->setEnabled(!running&&plan());
    m_lock->setEnabled(!running&&run());m_unlock->setEnabled(!running&&run());
    m_reset->setEnabled(!running);
}

void BundlePreview::start(bool compare,bool selectedOnly)
{
    if(m_running)return;
    if(m_worker.joinable())m_worker.join();
    const Harness snapshot=m_document->model()->harness();
    const Library library=m_document->model()->library();
    auto options=m_options;
    options.mode=m_mode->currentIndex()==0?calc::ConstructionMode::Smallest:calc::ConstructionMode::Smoothest;
    options.layMultiplier=m_lay->value();
    if(selectedOnly)options.selectedSegmentId=m_selectedBranch;
    const auto generation=++m_generation;
    m_document->invalidateConstructionPreview();
    m_stale=false;m_progress->setRange(0,0);setRunning(true);
    m_status->setText(selectedOnly?tr("Recalculating selected branch and dependent branches..."):tr("Calculating from a project snapshot..."));
    m_worker=std::jthread([this,snapshot,library,options,compare,generation](std::stop_token stop) mutable {
        std::optional<calc::ConstructionPlan> smallest,smoothest;
        const auto progress=[this,generation](int done,int total) {
            QMetaObject::invokeMethod(this,[this,generation,done,total]{
                if(generation==m_generation&&m_running){m_progress->setRange(0,std::max(1,total));m_progress->setValue(done);}
            },Qt::QueuedConnection);
        };
        if(compare||options.mode==calc::ConstructionMode::Smallest){
            options.mode=calc::ConstructionMode::Smallest;smallest=calc::planConstruction(snapshot,library,options,stop,progress);
        }
        if(!stop.stop_requested()&&(compare||options.mode==calc::ConstructionMode::Smoothest)){
            options.mode=calc::ConstructionMode::Smoothest;smoothest=calc::planConstruction(snapshot,library,options,stop,progress);
        }
        const bool cancelled=stop.stop_requested();
        QMetaObject::invokeMethod(this,[this,generation,cancelled,smallest=std::move(smallest),smoothest=std::move(smoothest)]() mutable {
            if(generation!=m_generation)return;
            if(cancelled){m_stale=true;setRunning(false);m_status->setText(tr("Calculation cancelled. Existing project and accepted plan are unchanged."));return;}
            m_smallest=std::move(smallest);m_smoothest=std::move(smoothest);
            const auto *result=plan();
            m_stale=m_stale||!result||result->fingerprint!=calc::constructionFingerprint(m_document->model()->harness(),m_document->model()->library());
            setRunning(false);
            displayPlan();
            m_status->setText(m_stale?tr("Project changed during calculation. Recalculate before accepting."):
                tr("Calculation complete. Review each branch and accept the selected eligible plan."));
        },Qt::QueuedConnection);
    });
}

QString BundlePreview::preciseLength(double value) const
{
    const auto units=m_document->model()->harness().info.units;
    return QLocale().toString(mmToUnits(value,units),'f',4)+u' '+unitsSymbol(units);
}

QString BundlePreview::length(double value) const
{
    const auto units=m_document->model()->harness().info.units;
    return QLocale().toString(mmToUnits(value,units),'f',2)+u' '+unitsSymbol(units);
}

void BundlePreview::refreshBranches()
{
    const auto &h=m_document->model()->harness();
    const auto names=calc::constructionNodeNames(h);
    m_branchNames.clear();
    QHash<QString,int> duplicates;
    for(const auto &segment:h.layoutSegments)++duplicates[calc::constructionSegmentName(segment,names)];
    QHash<QString,int> ordinal;
    const QSignalBlocker blocker(m_branch);
    m_branch->clear();
    for(const auto &segment:h.layoutSegments) {
        QString name=calc::constructionSegmentName(segment,names);
        if(duplicates.value(name)>1)name=tr("%1 (%2)").arg(name).arg(++ordinal[name]);
        m_branchNames.insert(segment.id,name);m_branch->addItem(name,segment.id);
    }
    m_usage=calc::wiresBySegment(h,calc::LayoutGraph(h));
    if(!m_branchNames.contains(m_selectedBranch))m_selectedBranch=h.layoutSegments.empty()?QString():h.layoutSegments.front().id;
    m_branch->setCurrentIndex(m_branch->findData(m_selectedBranch));
    m_map->setBranchNames(m_branchNames,names);m_map->selectBranch(m_selectedBranch);
    rebuildSpans();displayRun();
}

void BundlePreview::selectBranch(const QString &id)
{
    if(id.isEmpty()||!m_branchNames.contains(id))return;
    const bool changed=m_selectedBranch!=id;
    m_selectedBranch=id;
    if(changed) {
        const auto &members=m_usage.value(id);
        if (std::find(members.cbegin(),members.cend(),m_selectedWire)==members.cend()) {
            m_selectedElement.clear();m_selectedWire.clear();m_map->setTracedSegments({});
        }
    }
    {const QSignalBlocker block(m_branch);m_branch->setCurrentIndex(m_branch->findData(id));}
    m_map->selectBranch(id);
    if(!m_syncingBranch){
        m_syncingBranch=true;
        Selection selection;selection.layoutSegments.insert(id);
        m_selection->setSelection(selection);
        m_syncingBranch=false;
    }
    rebuildSpans();displayRun();
}

void BundlePreview::rebuildSpans()
{
    const auto *p=plan();
    const auto *segment=m_document->model()->find<LayoutSegment>(m_selectedBranch);
    const auto previous=m_run->currentData(Qt::UserRole+1).toString();
    const QSignalBlocker blocker(m_run);m_run->clear();
    if(!p||!segment){m_run->addItem(tr("Whole branch"));m_run->setEnabled(false);return;}
    for(const auto &r:p->runs) {
        if(!r.segmentIds.contains(m_selectedBranch))continue;
        const calc::BundleDiameter bundle{r.bareOdMm,int(r.wireIds.size()),{}};
        const auto stack=calc::evaluateProtection(*segment,m_document->model()->library(),bundle,
            m_document->model()->harness().settings.sleevingDiameterMarginPercent,true);
        if(stack.sections.size()<=1){
            m_run->addItem(r.segmentIds.size()>1?tr("Shared plan: %1").arg(r.label):tr("Whole branch"),r.id);
            m_run->setItemData(m_run->count()-1,r.id,Qt::UserRole+1);
            m_run->setItemData(m_run->count()-1,!stack.sections.empty(),Qt::UserRole+3);
            if(!stack.sections.empty()&&stack.sections.front().outerDiameterMm)
                m_run->setItemData(m_run->count()-1,*stack.sections.front().outerDiameterMm,Qt::UserRole+2);
        }else for(const auto &section:stack.sections) {
            m_run->addItem(tr("%1 to %2").arg(length(section.interval.startMm),length(section.interval.endMm)),r.id);
            m_run->setItemData(m_run->count()-1,r.id+QString::number(section.interval.startMm)+u'/'+QString::number(section.interval.endMm),Qt::UserRole+1);
            m_run->setItemData(m_run->count()-1,true,Qt::UserRole+3);
            if(section.outerDiameterMm)m_run->setItemData(m_run->count()-1,*section.outerDiameterMm,Qt::UserRole+2);
        }
    }
    if(!m_run->count())m_run->addItem(tr("No routed construction plan"));
    m_run->setCurrentIndex(std::max(0,m_run->findData(previous,Qt::UserRole+1)));
    m_run->setEnabled(m_run->count()>1);
}

void BundlePreview::displayPlan()
{
    if (m_stale || m_running) m_document->invalidateConstructionPreview();
    else m_document->setConstructionPreview(plan());
    rebuildSpans();displayRun();
}

void BundlePreview::displayRun()
{
    const auto *r=run();const auto *p=plan();
    const auto &h=m_document->model()->harness();
    const auto *segment=m_document->model()->find<LayoutSegment>(m_selectedBranch);
    m_branchHeading->setText(m_branchNames.value(m_selectedBranch,tr("Select a physical branch")));
    {
        const QSignalBlocker sceneBlock(m_scene),tableBlock(m_layers),filterBlock(m_layerFilter);
        m_scene->clear();m_layers->setRowCount(0);m_details->clear();m_summary->clear();
        const int priorLayer=m_layerFilter->currentData().toInt();
        m_layerFilter->clear();m_layerFilter->addItem(tr("All layers"),-1);
        if(r) {
            for(const auto &layer:r->layers)m_layerFilter->addItem(layer.number==0?tr("Core"):tr("Layer %1").arg(layer.number),layer.number);
            m_layerFilter->setCurrentIndex(std::max(0,m_layerFilter->findData(priorLayer)));
            const auto list=positions(*r);
            for(int i=0;i<int(list.size());++i) {
                auto slot=*list[size_t(i)];
                if (m_station->currentIndex()==1) slot.centerMm=slot.endCenterMm();
                m_scene->addItem(new ElementCircle(slot,i,h));
            }
            const QRectF bounds=m_scene->itemsBoundingRect();
            if(!bounds.isEmpty()){
                const auto margin=std::max(.7,r->bareOdMm*.08);
                m_scene->setSceneRect(bounds.adjusted(-margin,-margin,margin,margin));
                m_view->fitInView(m_scene->sceneRect(),Qt::KeepAspectRatio);
            }
        }
        if(segment) {
            const auto *a=m_document->model()->find<LayoutNode>(segment->nodeA),*b=m_document->model()->find<LayoutNode>(segment->nodeB);
            const auto measured=a&&b?calc::layoutLength(a->position,b->position,segment->bend):0;
            QString summary=tr("%1 wires | Specified %2 | Drawn %3").arg(m_usage.value(segment->id).size()).arg(length(segment->lengthMm),a&&b?length(measured):tr("Unknown"));
            const auto area=calc::bundleDiameter(h,m_document->model()->library(),m_usage.value(segment->id));
            const auto margin=h.settings.sleevingDiameterMarginPercent;
            const auto acceptedBasis = calc::protectionBundleDiameter(h, m_document->model()->library(), *segment, m_usage.value(segment->id));

            if(r) {
                const auto finished=m_run->currentData(Qt::UserRole+2);
                const auto diameter=finished.isValid()?std::optional(finished.toDouble()):m_run->currentData(Qt::UserRole+3).toBool()?std::nullopt:r->finishedOdMm;
                if (!m_stale && !m_running) {
                    summary += u'\n' + calc::constructionRevisionLabel(*p) + u'\n' + calc::constructionRunState(h, m_document->model()->library(), *p, *r);
                    summary += u'\n' + calc::constructionSleeveReview(*segment, m_document->model()->library(),
                        r->bareOdMm, int(r->wireIds.size()), margin, h.info.units);
                } else summary += tr("\nStale estimate; recalculate to review assigned material.");

                summary+=tr("\nPlan axial %1 | Bare %2 | Estimated finished %3 with assigned material (layered cross-section)").arg(length(r->axialMm),preciseLength(r->bareOdMm),diameter?preciseLength(*diameter):tr("Unknown"));
                if (!r->startId.isEmpty()) summary+=tr("\nBuild %1 → %2 | station %3 | continuation %4")
                    .arg(r->startNode,r->stopNode,length(r->stationMm+(m_station->currentIndex()?r->axialMm:0)),
                         m_branchNames.value(r->continuation,tr("End")));
                summary+=tr("\nBare + %1% margin: %2; planned fillers and concentric layers affect the estimate.").arg(margin,0,'f',1).arg(preciseLength(r->bareOdMm*(1+margin/100)));
                summary+=tr("\nRoundness %1% | Gap %2 | Filler %3 (%4)").arg(r->roundness*100,0,'f',1).arg(preciseLength(r->maximumGapMm)).arg(r->fillerCount).arg(length(r->fillerLengthMm));
                if(r->fillerCost)summary+=tr(" | Cost %1").arg(*r->fillerCost,0,'f',2);

                const auto &other=m_mode->currentIndex()==0?m_smoothest:m_smallest;
                if(other)for(const auto &comparison:other->runs)if(comparison.id==r->id)
                    summary+=tr("\n%1: OD %2, gap %3, filler %4 (%5), roundness %6%").arg(other->mode==calc::ConstructionMode::Smallest?tr("Smallest"):tr("Smoothest"),preciseLength(comparison.bareOdMm),preciseLength(comparison.maximumGapMm)).arg(comparison.fillerCount).arg(length(comparison.fillerLengthMm)).arg(comparison.roundness*100,0,'f',1);
            }else summary+=tr("\nCalculate All or Recalculate Selected for a construction estimate.");
            if (acceptedBasis.acceptedConstruction)
                summary += u'\n' + tr("Accepted layered underlay %1 controls assigned protection.").arg(preciseLength(acceptedBasis.diameterMm))
                    + u'\n' + calc::constructionSleeveReview(*segment, m_document->model()->library(),
                        acceptedBasis.diameterMm, acceptedBasis.wireCount, margin, h.info.units);
            summary+=tr("\nLayout packing estimate (%1% packing): bare %2, bare + margin %3 (%4%). Drawn length is geometry; specified length controls cuts.")
                .arg(h.settings.packingFactor*100,0,'f',1).arg(preciseLength(area.diameterMm),preciseLength(area.diameterMm*(1+margin/100))).arg(margin,0,'f',1);
            const auto areaStack=calc::evaluateProtection(*segment,m_document->model()->library(),area,margin,true);
            if(areaStack.primaryMaximumUnderlayMm)summary+=tr("\nLayout primary sleeve underlay %1; required ID %2 after below-primary layers.")
                .arg(preciseLength(*areaStack.primaryMaximumUnderlayMm),preciseLength(*areaStack.primaryMaximumUnderlayMm*(1+margin/100)));
            summary += u'\n' + tr("Packed-area comparison only.") + u'\n'
                + calc::constructionSleeveReview(*segment, m_document->model()->library(), area.diameterMm, area.wireCount, margin, h.info.units);
            m_summary->setText(summary);
            m_summary->adjustSize();
        }
    }
    populateElements();displayFillerMaterials();refreshIssues();setRunning(m_running);
}

void BundlePreview::populateElements()
{
    const auto *r=run();
    if(!r){m_layers->setRowCount(0);m_map->setTracedSegments({});return;}
    const auto list=positions(*r);
    const int filter=m_layerFilter->currentData().toInt();
    m_updatingElements=true;
    {
        const QSignalBlocker blocker(m_layers),sceneBlock(m_scene);
        m_layers->setRowCount(0);
        // Apply layer emphasis once per element; other layers remain visible.
        for(auto *item:m_scene->items()){
            if(item->parentItem())continue;
            const int index=item->data(0).toInt();
            if(index>=0&&size_t(index)<list.size())item->setOpacity(filter<0||list[size_t(index)]->layer==filter?1.0:0.25);
        }
        for(int index=0;index<int(list.size());++index){
            const auto &slot=*list[size_t(index)];
            if(filter>=0&&slot.layer!=filter)continue;
            const auto addRow=[&](const Wire *w,bool member){
                const int row=m_layers->rowCount();m_layers->insertRow(row);
                const auto label=member?QStringLiteral("    %1 %2").arg(w->circuitId,w->name):slot.element.filler?slot.element.name.section(u'/',-1):slot.element.name;
                const auto diameter=member?calc::wireOuterDiameter(m_document->model()->library(),*w).odMm:slot.element.odMm;
                const QStringList values{label,w?gaugeText(w->gauge):slot.element.filler?slot.element.article.value(u"gauge").toString(slot.element.group):slot.element.group,
                    slot.layer==0?tr("Core"):QString::number(slot.layer),QString::number(slot.slot),
                    QLocale().toString(mmToUnits(diameter,m_document->model()->harness().info.units),'f',4)+u' '+unitsSymbol(m_document->model()->harness().info.units),slot.layer==0?tr("Straight"):slot.leftHand?tr("Left"):tr("Right"),
                    slot.pitchMm>0?length(slot.pitchMm):tr("Straight"),length(slot.axialMm),length(slot.element.filler?slot.cutMm:slot.helicalMm)};
                for(int col=0;col<values.size();++col){
                    auto *cell=new QTableWidgetItem(values[col]);cell->setData(Qt::UserRole,index);
                    if(member)cell->setData(Qt::UserRole+1,w->id);
                    m_layers->setItem(row,col,cell);
                }
            };
            const auto &wireIds=slot.element.wireIds;
            addRow(wireIds.size()==1?m_document->model()->find<Wire>(wireIds.front()):nullptr,false);
            if(wireIds.size()>1)for(const auto &id:wireIds)
                if(const auto *wire=m_document->model()->find<Wire>(id))addRow(wire,true);
        }
        int selectedRow=-1;
        for(int row=0;row<m_layers->rowCount();++row)
            if(list[size_t(m_layers->item(row,0)->data(Qt::UserRole).toInt())]->element.id==m_selectedElement
                && m_layers->item(row,0)->data(Qt::UserRole+1).toString()==m_selectedWire)selectedRow=row;
        if(selectedRow<0&&m_layers->rowCount()>0)selectedRow=0;
        if(selectedRow>=0)m_layers->selectRow(selectedRow);
    }
    m_updatingElements=false;
    displayElement(m_layers->currentRow());
}

void BundlePreview::selectElement(int index,const QString &wireId)
{
    const auto *r=run();if(!r)return;
    const auto list=positions(*r);if(index<0||size_t(index)>=list.size())return;
    m_selectedElement=list[size_t(index)]->element.id;
    m_selectedWire=wireId;
    if(m_layerFilter->currentData().toInt()>=0&&m_layerFilter->currentData().toInt()!=list[size_t(index)]->layer)
        m_layerFilter->setCurrentIndex(m_layerFilter->findData(list[size_t(index)]->layer));
    for(int row=0;row<m_layers->rowCount();++row)if(m_layers->item(row,0)->data(Qt::UserRole).toInt()==index
        &&m_layers->item(row,0)->data(Qt::UserRole+1).toString()==wireId){
        m_layers->selectRow(row);displayElement(row);break;
    }
}

void BundlePreview::displayElement(int row)
{
    const auto *r=run();if(!r){m_map->setTracedSegments({});return;}
    const auto list=positions(*r);
    const auto *cell=m_layers->item(row,0);
    if(!cell){m_details->clear();m_map->setTracedSegments({});return;}
    const int index=cell->data(Qt::UserRole).toInt();
    if(index<0||size_t(index)>=list.size())return;
    const auto &slot=*list[size_t(index)];const auto &e=slot.element;m_selectedElement=e.id;
    m_selectedWire=cell->data(Qt::UserRole+1).toString();
    {const QSignalBlocker blocker(m_scene);for(auto *item:m_scene->items())
        item->setSelected(item->data(0).toInt()==index&&item->data(1).toString()==m_selectedWire);}
    QString text=tr("%1 | %2 | Part %3\nOD %4; layer %5, slot %6; %7; pitch %8; turns %9\nAxial %10; ideal helix %11; trim per end %12; proposed cut %13.")
        .arg(e.name,e.group,e.partNumber.isEmpty()?tr("Unspecified"):e.partNumber,preciseLength(e.odMm))
        .arg(slot.layer).arg(slot.slot).arg(slot.layer==0?tr("Straight"):slot.leftHand?tr("Left hand"):tr("Right hand"),length(slot.pitchMm))
        .arg(slot.turns,0,'f',2).arg(length(slot.axialMm),length(slot.helicalMm),length(e.trimMm),length(slot.cutMm));
    if(!e.endpoints.isEmpty())text+=u'\n'+e.endpoints;
    if (!slot.exitNode.isEmpty()) {
        const auto point=m_station->currentIndex()?slot.endCenterMm():slot.centerMm;
        text+=tr("\n%1 | exit %2 at %3 | destination %4 | phase %5°")
            .arg(e.id,slot.exitNode,length(r->stationMm+slot.distanceToExitMm),slot.destination)
            .arg(std::atan2(point.y(),point.x())*180/std::numbers::pi,0,'f',2);
    }
    if(e.filler) {
        const auto units=m_document->model()->harness().info.units;
        text+=tr("\nInsulated OD %1 %2 | %3 | %4 | %5\n%6")
            .arg(QLocale().toString(mmToUnits(e.odMm,units),'f',4),unitsSymbol(units),e.article.value(u"orderingDesignation").toString(),
                 e.article.value(u"manufacturer").toString(),e.article.value(u"gauge").toString(),
                 e.article.value(u"measuredSource").toString(e.article.value(u"odBasis").toString()));
    }
    if(e.filler)text+=tr("\nFiller purpose: %1. Branch %2; start %3; stop %4; no electrical assignment.").arg(e.purpose,r->label,r->startNode,r->stopNode);
    const auto &h=m_document->model()->harness();
    QStringList wireIds=m_selectedWire.isEmpty()?e.wireIds:QStringList{m_selectedWire};
    if(const auto *c=m_document->model()->find<Cable>(e.id);m_selectedWire.isEmpty()&&c&&!c->shieldWireId.isEmpty())wireIds<<c->shieldWireId;
    const calc::LayoutGraph graph(h);QSet<QString> trace;
    for(const auto &id:wireIds)if(const auto *wire=m_document->model()->find<Wire>(id)) {
        const auto route=graph.route(*wire);
        for(const auto &sid:route.segmentIds)trace.insert(sid);
        const auto lengthResult=calc::wireLength(h,graph,*wire,&m_document->model()->library());
        const auto diameter=calc::wireOuterDiameter(m_document->model()->library(),*wire);
        text+=tr("\n%1 %2 | %3 | %4%5 | %6%7 | Calculated cut %8").arg(wire->circuitId,wire->name,gaugeText(wire->gauge),
            length(diameter.odMm),diameter.estimated?tr(" (estimated)"):QString(),wireColorName(wire->baseColor),
            wire->stripeColor.isEmpty()?QString():tr(" / %1 tracer").arg(wireColorName(wire->stripeColor)),
            lengthResult.isKnown()?length(lengthResult.cutMm):tr("Unrouted"));
    }
    m_map->setTracedSegments(trace);
    m_details->setText(text);
}

void BundlePreview::refreshIssues()
{
    if(!m_issues)return;
    const auto *p=plan();m_issues->clear();
    if(!p){m_reviewStatus->setText(tr("No calculation yet"));return;}
    const auto localMeasurements=[this](QString text) {
        return calc::constructionTextInUnits(std::move(text),m_document->model()->harness().info.units);
    };
    QMap<int,QMap<QString,calc::ConstructionIssue>> groups;
    const auto add=[&](const calc::ConstructionIssue &issue){
        // Count unique affected entities for structured categories. Keep every
        // distinct other engineering warning, including several on one branch.
        const auto key=issue.id.isEmpty()||issue.kind==calc::ConstructionIssueKind::Other?issue.id+issue.message:issue.id;
        groups[int(issue.kind)].insert(key,issue);
    };
    for(const auto &issue:p->reviewIssues)add(issue);
    for(const auto &r:p->runs){
        QSet<QString> structured;
        for(const auto &issue:r.reviewIssues){add(issue);structured.insert(issue.message);}
        for(const auto &message:r.issues)if(!structured.contains(message))
            add({calc::ConstructionIssueKind::Other,calc::ConstructionSubject::Segment,r.segmentIds.value(0),message});
    }
    int total=0;
    for(auto group=groups.cbegin();group!=groups.cend();++group){
        const int count=int(group.value().size());total+=count;
        QString title;
        using Kind=calc::ConstructionIssueKind;
        switch(Kind(group.key())){
        case Kind::MissingDiameter:title=tr("%n wire(s) require confirmed insulated outside diameters",nullptr,count);break;
        case Kind::SplitCable:title=tr("%n cable(s) have split routing",nullptr,count);break;
        case Kind::LengthMismatch:title=tr("%n segment(s) have inconsistent physical length",nullptr,count);break;
        case Kind::Route:title=tr("%n circuit(s) have unresolved routes",nullptr,count);break;
        case Kind::CableGeometry:title=tr("%n cable group(s) require geometry review",nullptr,count);break;
        case Kind::Separation:title=tr("%n circuit(s) require separation review",nullptr,count);break;
        default:title=tr("%n other engineering check(s)",nullptr,count);break;
        }
        auto *category=new QTreeWidgetItem(m_issues,{title});
        for(const auto &issue:group.value()){
            QString detail=issue.message;
            if(const auto *wire=m_document->model()->find<Wire>(issue.id);issue.subject==calc::ConstructionSubject::Wire&&wire)
                detail=tr("%1 %2 (%3): %4").arg(wire->circuitId,wire->name,gaugeText(wire->gauge),issue.kind==Kind::MissingDiameter?tr("Confirm insulated outside diameter"):issue.message);
            if(issue.kind==Kind::LengthMismatch)if(const auto *segment=m_document->model()->find<LayoutSegment>(issue.id)){
                const auto *a=m_document->model()->find<LayoutNode>(segment->nodeA),*b=m_document->model()->find<LayoutNode>(segment->nodeB);
                detail=tr("%1: specified %2; drawn %3").arg(m_branchNames.value(issue.id),length(segment->lengthMm),a&&b?length(calc::layoutLength(a->position,b->position,segment->bend)):tr("Unknown"));
            }
            detail=localMeasurements(detail);
            auto *child=new QTreeWidgetItem(category,{detail});child->setData(0,Qt::UserRole,int(issue.subject));child->setData(0,Qt::UserRole+1,issue.id);child->setToolTip(0,detail);
        }
    }
    if(m_mode->currentIndex()==1&&m_options.fillerStock.empty()) {
        auto *stock=new QTreeWidgetItem(m_issues,{tr("No approved filler stock selected")});
        stock->setData(0,Qt::UserRole+1,QStringLiteral("fillerStock"));
    }
    if(total>0)m_reviewStatus->setText(tr("Engineering review: %1 checks").arg(total));
    else m_reviewStatus->setText(tr("No calculation blockers"));
    m_reviewStatus->setStyleSheet(total>0?QStringLiteral("font-weight: bold"):QString());
    if(const auto *r=run();r&&!r->bootTail.isEmpty()) {
        auto *category=new QTreeWidgetItem(m_issues,{tr("Boot-tail recommendation")});
        new QTreeWidgetItem(category,{localMeasurements(r->bootTail)});
    }
    if(const auto *r=run();r&&!r->transitions.empty()){
        auto *category=new QTreeWidgetItem(m_issues,{tr("Adjacent branch construction transitions")});
        for(const auto &message:r->transitions)new QTreeWidgetItem(category,{localMeasurements(message)});
    }
}

void BundlePreview::reviewIssue(QTreeWidgetItem *item)
{
    if(!item)return;
    if(!item->parent()) {
        if(item->data(0,Qt::UserRole+1).toString()==u"fillerStock")editStock();
        return;
    }
    const auto id=item->data(0,Qt::UserRole+1).toString();Selection selection;
    if(id.isEmpty())return;
    switch(calc::ConstructionSubject(item->data(0,Qt::UserRole).toInt())){
    case calc::ConstructionSubject::Wire:selection.wires.insert(id);break;
    case calc::ConstructionSubject::Cable:selection.cables.insert(id);break;
    case calc::ConstructionSubject::Segment:selectBranch(id);return;
    default:return;
    }
    m_selection->setSelection(selection);
    QStringList wires;
    if(!selection.wires.isEmpty())wires<<id;
    else if(const auto *c=m_document->model()->find<Cable>(id))for(const auto &wire:c->wireIds)wires<<wire;
    const calc::LayoutGraph graph(m_document->model()->harness());QSet<QString> trace;
    for(const auto &wire:wires)if(const auto *w=m_document->model()->find<Wire>(wire))
        for(const auto &sid:graph.route(*w).segmentIds)trace.insert(sid);
    m_map->setTracedSegments(trace);
}

void BundlePreview::refreshStockLabel()
{
    QStringList labels;
    const auto units=m_document->model()->harness().info.units;
    for(const auto &stock:m_options.fillerStock)
        labels<<tr("%1 (%2 %3)").arg(stock.article.value(u"orderingDesignation").toString(stock.material),
            QLocale().toString(mmToUnits(stock.odMm,units),'f',4),unitsSymbol(units));
    int manual=0,unavailable=0;
    for(const auto &stock:m_options.fillerStock){
        if(stock.article.isEmpty())++manual;
        if(stock.availableMm && *stock.availableMm<=0)++unavailable;
    }
    QString summary=labels.isEmpty()?tr("No approved filler stock"):(labels.size()==1?tr("Approved stock - 1 item"):tr("Approved stock - %1 items").arg(labels.size()));
    if(manual)summary+=tr(", %1 manual").arg(manual);
    if(unavailable)summary+=tr(", %1 unavailable").arg(unavailable);
    if(!m_options.lockedFillerKey.isEmpty())summary+=tr(" (locked)");
    m_stockLabel->setText(summary);
    m_stockLabel->setToolTip(labels.join(u'\n'));
}

void BundlePreview::editStock()
{
    if(m_running)return;
    if(!editFillerStock(this,m_document->model()->library(),m_document->model()->harness().info.units,m_options))return;
    refreshStockLabel();
    markStale();
    refreshIssues();
}

void BundlePreview::displayFillerMaterials()
{
    m_fillers->setRowCount(0);
    const auto *r=run();if(!r)return;
    const auto units=m_document->model()->harness().info.units;
    auto materials=calc::fillerMaterials(*r);
    for(const auto &line:materials) {
        const auto &e=line.element;
        double required=0;
        if(const auto *p=plan())for(const auto &branch:p->runs) {
            if(branch.id!=r->id&&!branch.eligible())continue;
            for(const auto &other:calc::fillerMaterials(branch))if(other.element.partNumber==e.partNumber &&
                other.element.article==e.article && other.element.odMm==e.odMm && other.element.group==e.group)
                required+=other.totalMm;
        }
        const QString stock=e.availableMm?tr("%1 / %2").arg(length(*e.availableMm),length(std::max(0.0,required-*e.availableMm))):tr("Unknown");
        const QStringList cells{e.partNumber,e.color,e.article.value(u"gauge").toString(),
            QLocale().toString(mmToUnits(e.odMm,units),'f',4)+u' '+unitsSymbol(units),QString::number(line.layer),
            QString::number(line.quantity),length(line.cutMm),length(line.totalMm),stock,
            e.costPerMetre?QLocale().toString(line.totalMm/1000 * *e.costPerMetre,'f',2):tr("Unknown"),line.locations.join(QStringLiteral(", "))};
        const int row=m_fillers->rowCount();m_fillers->insertRow(row);
        for(int i=0;i<cells.size();++i)m_fillers->setItem(row,i,new QTableWidgetItem(cells[i]));
    }
}

void BundlePreview::editManualStock()
{
    if(m_running)return;
    QDialog dialog(this);dialog.setWindowTitle(tr("Approve manual filler stock"));
    auto *form=new QFormLayout(&dialog);
    auto *material=new QLineEdit(&dialog);
    auto *part=new QLineEdit(&dialog);
    const auto units=m_document->model()->harness().info.units;
    auto *od=new QDoubleSpinBox(&dialog);od->setDecimals(4);od->setRange(mmToUnits(.01,units),mmToUnits(100,units));
    auto *trim=new QDoubleSpinBox(&dialog);trim->setDecimals(4);trim->setRange(0,mmToUnits(1000,units));
    auto *cost=new QDoubleSpinBox(&dialog);cost->setRange(0,100000);cost->setDecimals(3);cost->setSpecialValueText(tr("Unknown"));
    auto *entry=new QComboBox(&dialog);
    entry->addItem(tr("Add stock"),-1);
    for (int i=0;i<int(m_options.fillerStock.size());++i)
        if(m_options.fillerStock[size_t(i)].article.isEmpty())entry->addItem(tr("%1, %2").arg(m_options.fillerStock[size_t(i)].material,length(m_options.fillerStock[size_t(i)].odMm)),i);
    const auto updateFields=[&]{
        const int index=entry->currentData().toInt();
        const auto old=index>=0?m_options.fillerStock[size_t(index)]:calc::FillerStock{};
        material->setText(old.material);part->setText(old.partNumber);od->setValue(mmToUnits(old.odMm>0?old.odMm:1.4,units));
        trim->setValue(mmToUnits(old.trimMm,units));cost->setValue(old.costPerMetre.value_or(0));
    };
    connect(entry,&QComboBox::currentIndexChanged,&dialog,updateFields);
    updateFields();
    form->addRow(tr("Stock entry"),entry);
    form->addRow(tr("Approved filler material"),material);form->addRow(tr("Exact part number if known"),part);
    form->addRow(tr("Measured stock OD (%1)").arg(unitsSymbol(units)),od);form->addRow(tr("End trim each end (%1)").arg(unitsSymbol(units)),trim);form->addRow(tr("Cost per metre"),cost);
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);
    auto *remove=buttons->addButton(tr("Remove selected stock"),QDialogButtonBox::DestructiveRole);
    remove->setEnabled(false);
    connect(entry,&QComboBox::currentIndexChanged,&dialog,[&]{remove->setEnabled(entry->currentData().toInt()>=0);});
    bool removing=false;
    form->addRow(buttons);connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    connect(remove,&QPushButton::clicked,&dialog,[&]{removing=true;dialog.accept();});
    if(dialog.exec()!=QDialog::Accepted)return;
    const int index=entry->currentData().toInt();
    if(removing && index>=0) m_options.fillerStock.erase(m_options.fillerStock.begin()+index);
    else if(!material->text().trimmed().isEmpty()){
        calc::FillerStock value{material->text().trimmed(),part->text().trimmed(),unitsToMm(od->value(),units),unitsToMm(trim->value(),units),
            cost->value()>0?std::optional(cost->value()):std::nullopt};
        auto duplicate=std::find_if(m_options.fillerStock.begin(),m_options.fillerStock.end(),[&](const auto &old){
            if(value.partNumber.isEmpty())return calc::fillerStockKey(old)==calc::fillerStockKey(value);
            return old.partNumber.compare(value.partNumber,Qt::CaseInsensitive)==0 ||
                old.article.value(u"orderingDesignation").toString().compare(value.partNumber,Qt::CaseInsensitive)==0;
        });
        if(duplicate!=m_options.fillerStock.end() && (index<0 || &*duplicate!=&m_options.fillerStock[size_t(index)])) {
            QMessageBox::information(this,tr("Filler stock"),tr("This stock already has an approval. Select that entry to edit its dimensions."));
            return;
        }
        if (index>=0) m_options.fillerStock[size_t(index)]=value;
        else m_options.fillerStock.push_back(value);
    }else return;
    refreshStockLabel();
    markStale();
}

void BundlePreview::chooseTrunk()
{
    if (m_running) return;
    const auto &h=m_document->model()->harness();
    const auto names=calc::constructionNodeNames(h);
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Trunk and direction"));
    auto *form=new QFormLayout(&dialog);
    auto *startNode=new QComboBox(&dialog);
    auto *finishNode=new QComboBox(&dialog);
    auto *fork=new QComboBox(&dialog);
    auto *outgoing=new QComboBox(&dialog);
    auto *clearance=new QDoubleSpinBox(&dialog);
    auto *travel=new QDoubleSpinBox(&dialog);
    for (auto *input:{clearance,travel}) {
        input->setDecimals(3);
        input->setRange(-1,100000);
        input->setSpecialValueText(tr("Unverified"));
        input->setSuffix(tr(" mm"));
    }
    startNode->addItem(tr("Longest continuous route"),QString());
    finishNode->addItem(tr("Farthest endpoint"),QString());
    fork->addItem(tr("Keep current continuations"),QString());
    for (const auto &node:h.layoutNodes) {
        const auto caption=names.value(node.id,node.id);
        startNode->addItem(caption,node.id);
        finishNode->addItem(caption,node.id);
        const auto degree=std::count_if(h.layoutSegments.begin(),h.layoutSegments.end(),
            [&](const auto &edge){return edge.nodeA==node.id || edge.nodeB==node.id;});
        if (degree>2) fork->addItem(caption,node.id);
    }
    startNode->setCurrentIndex(std::max(0,startNode->findData(m_options.trunkStartId)));
    finishNode->setCurrentIndex(std::max(0,finishNode->findData(m_options.trunkEndId)));
    const auto fill=[&] {
        outgoing->clear();
        outgoing->addItem(tr("Automatic"),QString());
        const auto id=fork->currentData().toString();
        for (const auto &s:h.layoutSegments) if (s.nodeA==id || s.nodeB==id)
            outgoing->addItem(m_branchNames.value(s.id,s.id),s.id);
        outgoing->setCurrentIndex(std::max(0,outgoing->findData(m_options.continuations.value(id))));
        const auto *n=m_document->model()->find<LayoutNode>(id);
        const auto limits=m_options.transitionLimits.value(id,n?n->extra:QJsonObject{});
        clearance->setValue(limits.value(u"constructionClearanceMm").toDouble(-1));
        travel->setValue(limits.value(u"constructionTravelMm").toDouble(-1));
        clearance->setEnabled(n!=nullptr);
        travel->setEnabled(n!=nullptr);
    };
    connect(fork,&QComboBox::currentIndexChanged,&dialog,fill);
    fill();
    form->addRow(tr("Build from"),startNode);
    form->addRow(tr("Build toward"),finishNode);
    form->addRow(tr("Junction"),fork);
    form->addRow(tr("Continue along"),outgoing);
    form->addRow(tr("Required exit clearance"),clearance);
    form->addRow(tr("Available transition travel"),travel);
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);
    form->addRow(buttons);
    connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    if (dialog.exec()!=QDialog::Accepted) return;
    m_options.trunkStartId=startNode->currentData().toString();
    m_options.trunkEndId=m_options.trunkStartId.isEmpty()?QString():finishNode->currentData().toString();
    const auto junction=fork->currentData().toString();
    if (!junction.isEmpty()) {
        const auto edge=outgoing->currentData().toString();
        if (edge.isEmpty()) m_options.continuations.remove(junction);
        else m_options.continuations.insert(junction,edge);
        const auto *node=m_document->model()->find<LayoutNode>(junction);
        auto limits=m_options.transitionLimits.value(junction,node?node->extra:QJsonObject{});
        limits[u"constructionClearanceMm"]=clearance->value();
        limits[u"constructionTravelMm"]=travel->value();
        m_options.transitionLimits[junction]=limits;
    }
    markStale();
    m_status->setText(tr("Build direction changed. Calculate to preview the new plan."));
}

void BundlePreview::lockPosition(bool unlock)
{
    const auto *r=run();if(!r)return;
    const auto *cell=m_layers->item(m_layers->currentRow(),0);const auto list=positions(*r);
    if(!cell)return;
    const auto index=cell->data(Qt::UserRole).toInt();
    if(index<0||size_t(index)>=list.size())return;
    const auto &slot=*list[size_t(index)];
    if(slot.element.filler)return;
    const QString id=r->id+u'/'+slot.element.id;
    if(unlock)m_options.locks.remove(id);
    else {
        QDialog dialog(this);dialog.setWindowTitle(tr("Lock selected layer and slot"));
        auto *form=new QFormLayout(&dialog);
        auto *layer=new QSpinBox(&dialog);layer->setRange(0,500);layer->setValue(slot.layer);
        auto *index=new QSpinBox(&dialog);index->setRange(0,1000);index->setValue(slot.slot);
        form->addRow(tr("Layer"),layer);form->addRow(tr("Slot"),index);
        auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);
        form->addRow(buttons);connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        if(dialog.exec()!=QDialog::Accepted)return;
        m_options.locks[id]={layer->value(),index->value()};
    }
    markStale();
    m_status->setText(tr("Layer lock changed. Recalculate to validate the requested position."));
}

void BundlePreview::acceptPlan()
{
    const auto *p=plan();const auto *selected=run();
    auto *model=m_document->model();
    if(!p||!selected||!selected->eligible()||m_stale||m_running)return;
    const auto current=calc::constructionFingerprint(model->harness(),model->library());
    if(current!=p->fingerprint){markStale();return;}
    if(!calc::constructionProtectionIssues(model->harness(),model->library(),*selected).isEmpty()) {
        QMessageBox::information(this,tr("Construction review"),tr("Assigned protection needs review on the layered underlay before acceptance."));
        return;
    }
    if(!p->issues.isEmpty()){
        QMessageBox::information(this,tr("Construction review"),tr("Resolve unresolved wire routes before accepting a construction plan."));
        return;
    }
    // All eligible runs are accepted when the complete plan passes. If other
    // runs are blocked, only this explicitly reviewed run can be accepted.
    QStringList acceptedIds;
    const bool all=std::all_of(p->runs.begin(),p->runs.end(),[&](const auto &r){return r.eligible() && calc::constructionProtectionIssues(model->harness(), model->library(), r).isEmpty();});
    if(all)for(const auto &r:p->runs)acceptedIds<<r.id;
    else acceptedIds<<selected->id;
    const auto msg=all?(p->completeLayout?tr("Accept the entire calculated construction plan? Approved filler will appear in the BOM."):
        tr("Accept the calculated selected branch and its dependent branches? Approved filler will appear in the BOM.")):
        tr("Other branches require review. Accept only the selected eligible plan? Its approved filler will appear in the BOM.");
    if(QMessageBox::question(this,tr("Accept construction"),msg,QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes)return;
    if(calc::constructionFingerprint(model->harness(),model->library())!=p->fingerprint){markStale();return;}
    auto settings=model->harness().settings;
    auto accepted=calc::acceptedConstructionJson(*p,acceptedIds);
    QJsonArray stock;
    for(const auto &entry:m_options.fillerStock)stock.append(calc::fillerStockJson(entry));
    accepted[QStringLiteral("approvedFillerStock")]=stock;
    accepted[QStringLiteral("allowMixedFiller")]=m_options.allowMixedFiller;
    accepted[QStringLiteral("lockedFillerKey")]=m_options.lockedFillerKey;
    if(!all||!p->completeLayout){
        const auto previous=calc::currentAcceptedConstruction(model->harness(),model->library());
        auto runs=accepted.value(u"runs").toArray();
        for(const auto &entry:previous.value(u"runs").toArray())
            if(!acceptedIds.contains(entry.toObject().value(u"id").toString()))runs.append(entry);
        accepted[QStringLiteral("runs")]=runs;
    }
    QHash<QString,double> required;
    QHash<QString,double> available;
    for(const auto &entry:calc::readAcceptedConstruction(accepted).runs)
        for(const auto &line:calc::fillerMaterials(entry)) {
            const auto &e=line.element;
            calc::FillerStock stock;stock.material=e.group;stock.partNumber=e.partNumber;stock.article=e.article;stock.odMm=e.odMm;
            const auto key=calc::fillerStockKey(stock);
            required[key]+=line.totalMm;
            if(e.availableMm)available[key]=std::min(available.value(key,*e.availableMm),*e.availableMm);
        }
    for(auto it=available.cbegin();it!=available.cend();++it)if(required.value(it.key())>it.value()+1e-7) {
        QMessageBox::information(this,tr("Filler stock review"),tr("Combined accepted branches would exceed the available filler length by %1. Review stock and recalculate.")
            .arg(length(required.value(it.key())-it.value())));
        return;
    }
    settings.extra[QStringLiteral("acceptedConstructionPlan")]=accepted;
    m_accepting=true;
    m_document->undoStack()->push(new SetHarnessSettingsCommand(model,settings));
    m_accepting=false;
    displayRun();m_status->setText(tr("Accepted %1 construction plan(s).").arg(acceptedIds.size()));
}

void BundlePreview::resetPlan()
{
    if(m_running)return;
    auto *model=m_document->model();
    auto settings=model->harness().settings;
    if(settings.extra.contains(u"acceptedConstructionPlan")){
        if(QMessageBox::question(this,tr("Reset recommendations"),tr("Remove the accepted construction plan and its calculated filler items?"),
            QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes)return;
        settings.extra.remove(u"acceptedConstructionPlan");
        m_accepting=true;m_document->undoStack()->push(new SetHarnessSettingsCommand(model,settings));m_accepting=false;
    }
    m_options.locks.clear();m_smallest.reset();m_smoothest.reset();m_stale=false;
    displayPlan();m_status->setText(tr("Recommendations reset. Run a new comparison when ready."));
}

void BundlePreview::exportReport()
{
    const auto *p=plan();if(!p)return;
    const auto path=QFileDialog::getSaveFileName(this,tr("Export construction report"),QStringLiteral("construction-report.txt"),tr("Text files (*.txt)"));
    if(path.isEmpty())return;
    QSaveFile file(path);
    const auto units=m_document->model()->harness().info.units;
    const auto &h = m_document->model()->harness();
    const auto &library = m_document->model()->library();
    const auto usage = calc::wiresBySegment(h, calc::LayoutGraph(h));
    const auto names = calc::constructionNodeNames(h);
    const auto reportFor = [&](const calc::ConstructionPlan &candidate) {
        QString text = calc::constructionReport(candidate, units);
        if (m_stale || candidate.fingerprint != calc::constructionFingerprint(h, library))
            return tr("Stale calculation; recalculate to review assignment.\n") + text;
        for (const auto &r : candidate.runs) {
            text += u'\n' + calc::constructionRunState(h, library, candidate, r);
            for (const auto &segment : h.layoutSegments) if (r.segmentIds.contains(segment.id)) {
                const auto packed = calc::bundleDiameter(h, library, usage.value(segment.id));
                text += u'\n' + calc::constructionSegmentName(segment, names) + u'\n'
                    + tr("Layered estimate") + u'\n'
                    + calc::constructionSleeveReview(segment, library, r.bareOdMm, int(r.wireIds.size()),
                        h.settings.sleevingDiameterMarginPercent, units) + u'\n'
                    + tr("Packed-area comparison (%1% packing) only").arg(h.settings.packingFactor * 100) + u'\n'
                    + calc::constructionSleeveReview(segment, library, packed.diameterMm, packed.wireCount,
                        h.settings.sleevingDiameterMarginPercent, units) + u'\n';
            }
        }
        return text;
    };
    QString report = reportFor(*p);
    const auto &other=m_mode->currentIndex()==0?m_smoothest:m_smallest;
    if(other)report+=u'\n'+reportFor(*other);
    const auto bytes=report.toUtf8();
    if(!file.open(QIODevice::WriteOnly)||file.write(bytes)!=bytes.size()||!file.commit())
        QMessageBox::warning(this,tr("Construction report"),file.errorString());
}

void BundlePreview::markStale()
{
    if(m_accepting)return;
    m_document->invalidateConstructionPreview();
    if(m_running||m_smallest||m_smoothest){
        m_stale=true;m_accept->setEnabled(false);
        m_status->setText(tr("Project or construction options changed. Recalculate before accepting."));
        displayRun();
    }
}

void BundlePreview::restoreAccepted()
{
    m_document->setConstructionPreview(nullptr);
    ++m_generation;m_worker.request_stop();m_smallest.reset();m_smoothest.reset();m_stale=false;
    m_options = calc::ConstructionOptions{};
    loadPreferredFillerStock(m_options);
    {const QSignalBlocker block(m_lay);m_lay->setRange(8,12);m_lay->setValue(10);}
    m_lay->setToolTip({});m_stockLabel->setText(tr("No approved filler stock"));
    m_selectedBranch.clear();m_selectedElement.clear();m_selectedWire.clear();setRunning(false);refreshBranches();
    const auto *model=m_document->model();
    const auto current=calc::currentAcceptedConstruction(model->harness(),model->library());
    if(!current.isEmpty()) {
        auto saved = calc::readAcceptedConstruction(current);
        m_options.trunkStartId=saved.trunkStartId;
        m_options.trunkEndId=saved.trunkEndId;
        m_options.continuations=saved.continuations;
        m_options.transitionLimits=saved.transitionLimits;
        m_options.locks=saved.locks;
        if(current.contains(u"approvedFillerStock")) {
            m_options.fillerStock.clear();
            for(const auto &entry:current.value(u"approvedFillerStock").toArray())
                m_options.fillerStock.push_back(calc::readFillerStock(entry.toObject()));
            m_options.allowMixedFiller=current.value(u"allowMixedFiller").toBool(true);
            m_options.lockedFillerKey=current.value(u"lockedFillerKey").toString();
        } else {
            // Older accepted plans stored only the actual filler cuts. Recover
            // those explicitly accepted materials as reusable stock options.
            for(const auto &r:saved.runs)for(const auto &line:calc::fillerMaterials(r)) {
                const auto &e=line.element;
                calc::FillerStock stock{e.group,e.partNumber,e.odMm,e.trimMm,e.costPerMetre,e.availableMm,e.article};
                if(std::none_of(m_options.fillerStock.begin(),m_options.fillerStock.end(),[&](const auto &old){
                    return calc::fillerStockKey(old)==calc::fillerStockKey(stock);
                }))m_options.fillerStock.push_back(std::move(stock));
            }
        }
        const auto names=calc::constructionNodeNames(model->harness());
        for(auto &run:saved.runs) {
            run.label=calc::constructionRunName(model->harness(),run.segmentIds);
            run.startNode=names.value(run.startNode,run.startNode);
            run.stopNode=names.value(run.stopNode,run.stopNode);
        }
        const bool smooth = saved.mode == calc::ConstructionMode::Smoothest;
        m_options.layOverrideSource=saved.layOverrideSource;
        {const QSignalBlocker block(m_lay);m_lay->setRange(saved.layOverrideSource.isEmpty()?8:0.1,saved.layOverrideSource.isEmpty()?12:100);
            m_lay->setValue(saved.layMultiplier);}
        m_lay->setToolTip(saved.layOverrideSource);
        if (smooth) m_smoothest = std::move(saved); else m_smallest = std::move(saved);
        m_mode->setCurrentIndex(smooth ? 1 : 0);
        displayPlan();
        m_status->setText(tr("Accepted construction saved with this project (%1 plans). Calculate to compare new recommendations.").arg(current.value(u"runs").toArray().size()));
    }
    else if(model->harness().settings.extra.contains(u"acceptedConstructionPlan"))
        m_status->setText(tr("Saved construction needs recalculation after project changes."));
    else m_status->setText(tr("Calculate the harness or select a branch to review construction."));
    refreshStockLabel();
}
} // namespace tbh::app
