// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/MainWindow.h"

#include "Document.h"
#include "BuildInfo.h"
#include "DevelopmentProfile.h"
#include "io/FileFormat.h"
#include "io/DeviceDefinition.h"
#include "io/PartsCsv.h"
#include "calc/CurrentReview.h"
#include "Autosave.h"
#include "ui/BundlePreview.h"
#include "diagnostics/LocalDiagnostics.h"
#include <QDesktopServices>
#include <QUrl>
#include "Highlighter.h"
#include "Preferences.h"
#include "ui/RecoveryDialog.h"
#include "bom/BomView.h"
#include "LibraryStore.h"
#include "ReleaseDownloader.h"
#include "SelectionModel.h"
#include "commands/HarnessCommands.h"
#include "commands/CatalogPlacement.h"
#include "schematic/SchematicItems.h"
#include "layout/LayoutItems.h"
#include <QEventLoop>
#include <QScopedValueRollback>
#include "layout/LayoutScene.h"
#include "schematic/SchematicScene.h"
#include "ui/HelpDialog.h"
#include "ui/AmperageDialog.h"
#include "io/Interchange.h"
#include "ui/LibraryDialog.h"
#include "model/Queries.h"
#include "model/DiagnosticCode.h"
#include "model/Library.h"
#include "layout/LayoutView.h"
#include "schematic/SchematicView.h"
#include "schematic/SheetTabBar.h"
#include "ui/Format.h"
#include "ui/DrawingFrame.h"
#include "ui/ProblemsPanel.h"
#include "ui/ProtectionDialog.h"
#include "ui/PreferencesDialog.h"
#include "print/PdfExport.h"
#include "ui/properties/ConnectorPanel.h"
#include "ui/properties/CablePanel.h"
#include "ui/properties/PropertiesPanel.h"
#include "ui/properties/WirePanel.h"
#include "ui/properties/HousingBootPanel.h"

#include <QActionGroup>
#include <algorithm>
#include <QApplication>
#include <QCloseEvent>
#include <QDir>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileOpenEvent>
#include <QInputDialog>
#include <QDialogButtonBox>
#include <QListWidget>
#include <QVBoxLayout>
#include <QLabel>
#include <QRegularExpression>
#include <QLineEdit>
#include <QLocale>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSaveFile>
#include <QSettings>
#include "RecentHarnesses.h"
#include <QSplitter>
#include <QStatusBar>
#include <QTabWidget>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>

namespace tbh::app {

namespace {
class PropertiesScrollArea final : public QScrollArea
{
public:
    using QScrollArea::QScrollArea;

protected:
    bool viewportEvent(QEvent *event) override
    {
        const bool handled = QScrollArea::viewportEvent(event);
        if (event->type() == QEvent::Resize && widget())
            widget()->setMaximumWidth(viewport()->width());
        return handled;
    }
};


constexpr auto kSplitViewKey = "view/split";
constexpr auto kSplitStackedKey = "view/splitStacked";

QString fileFilter()
{
    return QCoreApplication::translate("tbh::app::MainWindow", "Harness files (*.%1)")
        .arg(io::kFileExtension);
}


} // namespace

MainWindow::MainWindow(Theme *theme, QWidget *parent)
    : QMainWindow(parent)
    , m_theme(theme)
    , m_document(new Document(this))
    , m_selection(new SelectionModel(m_document->model(), this))
{
    QString libraryWarning;
    m_document->model()->setUserLibrary(libraryStore::loadUserLibrary(&libraryWarning));
    if (!libraryWarning.isEmpty())
        QTimer::singleShot(0, this, [this, libraryWarning] {
            QMessageBox::warning(this, tr("Parts Library"), libraryWarning);
        });

    m_schematic = new SchematicView(m_document, m_selection, this);
    // The schematic editor page: sheet tabs over the canvas.
    m_schematicPage = new QWidget(this);
    auto *schematicLayout = new QVBoxLayout(m_schematicPage);
    schematicLayout->setContentsMargins(0, 0, 0, 0);
    schematicLayout->setSpacing(0);
    m_sheetTabs = new SheetTabBar(m_document, m_schematic->schematicScene(), m_schematicPage);
    schematicLayout->addWidget(m_sheetTabs);
    schematicLayout->addWidget(m_schematic, 1);
    m_layout = new LayoutEditor(m_document, m_selection, this);
    m_highlighter = new Highlighter(m_document->model(), m_selection, this);
    connect(m_highlighter, &Highlighter::changed, this, [this] {
        m_schematic->schematicScene()->setHighlight(m_highlighter->current());
        m_layout->view()->layoutScene()->setHighlight(m_highlighter->current());
    });
    m_tabs = new QTabWidget(this);
    m_tabs->setDocumentMode(true);
    m_tabs->addTab(m_schematicPage, tr("Schematic"));
    m_tabs->addTab(m_layout, tr("Layout"));
    m_bundlePreview = new BundlePreview(m_document, this, m_selection);
    m_tabs->addTab(m_bundlePreview, tr("Bundle Preview"));
    m_bom = new BomView(m_document, this);
    m_tabs->addTab(m_bom, tr("BOM"));
    connect(m_bom, &BomView::wireActivated, this, [this](const QString &wireId) {
        Selection selection;
        selection.wires.insert(wireId);
        m_selection->setSelection(selection);
        showEditor(m_schematic);
    });
    setCentralWidget(m_tabs);
    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_splitter->setChildrenCollapsible(false);
    m_splitter->hide();
    m_lastCanvas = m_schematic;
    connect(qApp, &QApplication::focusChanged, this, [this](QWidget *, QWidget *now) {
        if (now == m_schematic || m_schematicPage->isAncestorOf(now))
            m_lastCanvas = m_schematic;
        else if (m_layout->isAncestorOf(now))
            m_lastCanvas = m_layout->view();
    });

    createDocks();
    recentHarnesses::migrateOrdinaryUpgrade();
    createMenus();

    connect(m_document, &Document::filePathChanged, this, &MainWindow::updateTitle);
    connect(m_document, &Document::modifiedChanged, this, &MainWindow::updateTitle);
    HarnessModel *model = m_document->model();
    connect(model, &HarnessModel::harnessReset, this, &MainWindow::refreshProjectTree);
    connect(model, &HarnessModel::infoChanged, this, &MainWindow::refreshProjectTree);
    connect(model, &HarnessModel::entityAdded, this, &MainWindow::refreshProjectTree);
    connect(model, &HarnessModel::entityRemoved, this, &MainWindow::refreshProjectTree);
    connect(model, &HarnessModel::entityChanged, this, [this](EntityKind kind) {
        if (kind != EntityKind::Wire)
            refreshProjectTree();
    });
    auto showMessage = [this](const QString &message) { statusBar()->showMessage(message, 5000); };
    connect(m_schematic, &SchematicView::statusMessage, this, showMessage);
    connect(m_schematic, &SchematicView::showSchematicRequested,this,[this]{showEditor(m_schematic);});
    connect(m_layout->view(), &LayoutView::statusMessage, this, showMessage);
    connect(m_selection, &SelectionModel::selectionChanged, this, &MainWindow::showSelectionStatus);
    auto refreshSelectedLocation = [this] { if (!m_selection->selection().isEmpty()) showSelectionStatus(); };
    connect(model, &HarnessModel::placementChanged, this, refreshSelectedLocation);
    connect(model, &HarnessModel::entityChanged, this, refreshSelectedLocation);
    connect(model, &HarnessModel::infoChanged, this, refreshSelectedLocation);
    connect(m_schematic->schematicScene(), &SchematicScene::currentSheetChanged, this, refreshSelectedLocation);

    m_autosave = new Autosave(m_document, this);
    m_autosave->setIntervalMinutes(preferences::autosaveMinutes());
    m_autosaveStatus = new QLabel(this);
    m_autosaveStatus->setObjectName(QStringLiteral("autosaveStatus"));
    statusBar()->addPermanentWidget(m_autosaveStatus);
    connect(m_autosave, &Autosave::saved, this, [this](const QDateTime &when) {
        m_autosaveStatus->setText(tr("Autosaved %1").arg(QLocale().toString(when.time(), QLocale::ShortFormat)));
        m_autosaveStatus->setToolTip(tr("Unsaved changes are kept in a recovery file. If the application "
                                        "closes unexpectedly, File > Recover Unsaved Work opens them."));
    });
    connect(m_autosave, &Autosave::saveFailed, this, [this](const QString &error) {
        m_autosaveStatus->setText(tr("Autosave failed"));
        m_autosaveStatus->setToolTip(error);
        statusBar()->showMessage(tr("Autosave failed: %1. Save your work.").arg(error), 15000);
    });
    // Saved, new or opened: nothing unsaved is protected by the recovery file any more.
    connect(m_document, &Document::modifiedChanged, this, [this](bool modified) {
        if (!modified)
            m_autosaveStatus->clear();
    });
    QTimer::singleShot(0, this, [this] { offerRecovery(true); });
    qApp->installEventFilter(this);

    refreshProjectTree();
    updateTitle();
    statusBar()->showMessage(tr("Ready"));
    resize(1400, 860);
    QSettings windowSettings;
    if (windowSettings.contains(QStringLiteral("window/geometry")))
        m_restoredGeometry = restoreGeometry(windowSettings.value(QStringLiteral("window/geometry")).toByteArray());
    if (windowSettings.value(QStringLiteral("window/stateVersion")).toInt() == 1)
        restoreState(windowSettings.value(QStringLiteral("window/dockState")).toByteArray(), 1);
    syncToolbars();
    // A fresh untitled startup does not emit harnessReset. Schedule the same
    // deferred fit used when a project opens, once the maximized viewport has
    // its final size. CanvasView cancels the pending fit on deliberate input.
    m_schematic->fitWhenShown();
    m_layout->view()->fitWhenShown();
}

bool MainWindow::layoutActive() const
{
    if (m_tabs->currentWidget() == m_splitter)
        return m_lastCanvas == m_layout->view();
    return m_tabs->currentWidget() == m_layout;
}

CanvasView *MainWindow::currentCanvas() const
{
    if (m_tabs->currentWidget() == m_bundlePreview)
        return m_bundlePreview->mapCanvas();
    if (layoutActive())
        return m_layout->view();
    return m_schematic;
}

void MainWindow::showEditor(QWidget *editor)
{
    if (m_splitAction->isChecked()) {
        m_tabs->setCurrentWidget(m_splitter);
        CanvasView *canvas = editor == m_layout ? static_cast<CanvasView *>(m_layout->view()) : m_schematic;
        m_lastCanvas = canvas;
        canvas->setFocus();
    } else {
        m_tabs->setCurrentWidget(editor == m_schematic ? m_schematicPage : editor);
    }
}

void MainWindow::setSplitView(bool on)
{
    if (on == (m_tabs->indexOf(m_splitter) >= 0))
        return;
    QWidget *previousTab = m_tabs->currentWidget();
    const bool editorShown = previousTab != m_bom && previousTab != m_bundlePreview;
    // Taken before the tabs change: removing a tab moves the current index.
    QWidget *activeEditor = layoutActive() ? static_cast<QWidget *>(m_layout) : m_schematic;
    if (on) {
        m_tabs->removeTab(m_tabs->indexOf(m_schematicPage));
        m_tabs->removeTab(m_tabs->indexOf(m_layout));
        m_splitter->addWidget(m_schematicPage);
        m_splitter->addWidget(m_layout);
        // Resizing the window keeps the split proportional.
        m_splitter->setStretchFactor(0, 1);
        m_splitter->setStretchFactor(1, 1);
        // The tab stack hid them; the splitter does not show hidden children itself.
        m_schematicPage->show();
        m_layout->show();
        m_tabs->insertTab(0, m_splitter, tr("Schematic + Layout"));
        equalizeSplit();
    } else {
        m_tabs->removeTab(m_tabs->indexOf(m_splitter));
        m_tabs->insertTab(0, m_schematicPage, tr("Schematic"));
        m_tabs->insertTab(1, m_layout, tr("Layout"));
    }
    m_lastCanvas = activeEditor == m_layout ? static_cast<CanvasView *>(m_layout->view()) : m_schematic;
    if (editorShown)
        showEditor(activeEditor);
    else
        m_tabs->setCurrentWidget(previousTab);
    syncToolbars();
}

void MainWindow::setSplitStacked(bool stacked)
{
    m_splitter->setOrientation(stacked ? Qt::Vertical : Qt::Horizontal);
    equalizeSplit();
}

void MainWindow::equalizeSplit()
{
    // Deferred: the splitter only has its real size once the tab is laid out; proportional
    // sizes set before that drift as the layout editor's size hint takes the extra space.
    QTimer::singleShot(0, m_splitter, [splitter = m_splitter] {
        const int total = splitter->orientation() == Qt::Horizontal ? splitter->width() : splitter->height();
        splitter->setSizes({total / 2, total - total / 2});
    });
}

void MainWindow::styleButtons()
{
    const QPalette palette = QApplication::palette();
    // Toolbar buttons: a neutral outline (between text and background, visible in both themes);
    // the active tool gets the accent color.
    QColor outline = palette.color(QPalette::ButtonText);
    outline.setAlphaF(0.35);
    const QString toolbar =
        QStringLiteral("QToolButton { border: 1px solid %1; border-radius: 4px; padding: 2px 8px; margin: 2px 1px; }"
                       "QToolButton:hover { background: %2; }"
                       "QToolButton:checked { background: %2; border-color: %3; }")
            .arg(outline.name(QColor::HexArgb), palette.color(QPalette::Button).name(),
                 palette.color(QPalette::Highlight).name());
    for (QToolBar *bar : {m_schematicBar, m_layoutBar})
        bar->setStyleSheet(toolbar);
    // Split view: outlined in the accent color, filled with it while split view is on.
    m_splitButton->setStyleSheet(
        QStringLiteral("QToolButton { color: %1; border: 1px solid %2; border-radius: 4px; padding: 2px 10px;"
                       " margin: 2px; }"
                       "QToolButton:hover { background: %3; }"
                       "QToolButton:checked { background: %2; color: %4; }")
            .arg(palette.color(QPalette::ButtonText).name(), palette.color(QPalette::Highlight).name(),
                 palette.color(QPalette::Button).name(), palette.color(QPalette::HighlightedText).name()));
}

void MainWindow::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::PaletteChange && m_layoutBar) // built last
        styleButtons();
}

void MainWindow::syncToolbars()
{
    // Split view shows both editors, so it shows both toolbars.
    const bool split = m_tabs->currentWidget() == m_splitter;
    m_schematicBar->setVisible(m_tabs->currentWidget()!=m_bundlePreview && (split || !layoutActive()));
    m_layoutBar->setVisible(split || layoutActive());
}

void MainWindow::createDocks()
{
    setCorner(Qt::BottomLeftCorner, Qt::LeftDockWidgetArea);
    setCorner(Qt::BottomRightCorner, Qt::RightDockWidgetArea);

    m_projectTree = new QTreeWidget(this);
    m_projectTree->setHeaderHidden(true);
    m_projectTree->setAccessibleName(tr("Project contents"));
    auto *projectDock = new QDockWidget(tr("Project"), this);
    projectDock->setObjectName(QStringLiteral("projectDock"));
    projectDock->setWidget(m_projectTree);
    addDockWidget(Qt::LeftDockWidgetArea, projectDock);

    auto *properties = new PropertiesPanel(m_document, m_selection, this);
    connect(properties->connectorPanel(), &ConnectorPanel::displayChangeRequested, m_schematic,
            &SchematicView::setConnectorDisplay);
    connect(properties->connectorPanel(), &ConnectorPanel::deviceGroupRequested, m_schematic,
            &SchematicView::placeDeviceGroup);
    connect(properties->cablePanel(), &CablePanel::addShieldRequested, m_schematic, &SchematicView::addShieldWire);
    connect(properties->wirePanel(), &WirePanel::cableConstructionRequested, m_schematic, &SchematicView::makeCableFromSelection);
    auto *scroll = new PropertiesScrollArea(this);
    scroll->setWidget(properties);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *propertiesDock = new QDockWidget(tr("Properties"), this);
    propertiesDock->setObjectName(QStringLiteral("propertiesDock"));
    propertiesDock->setWidget(scroll);
    propertiesDock->setMinimumWidth(360);
    addDockWidget(Qt::RightDockWidgetArea, propertiesDock);
    connect(m_schematic, &SchematicView::propertiesRequested, propertiesDock, &QDockWidget::show);
    connect(m_schematic, &SchematicView::bootRequested, this, [=](const QString &id) {
        Selection selection;
        selection.connectors.insert(id);
        m_selection->setSelection(selection);
        propertiesDock->show();
        if (auto *panel = properties->connectorPanel()->findChild<HousingBootPanel *>()) {
            scroll->ensureWidgetVisible(panel);
            panel->focusBoot();
        }
    });

    auto *problems = new ProblemsPanel(m_document, this, m_schematic->schematicScene());
    problems->setAccessibleName(tr("Problems"));
    auto *problemsDock = new QDockWidget(tr("Problems"), this);
    problemsDock->setObjectName(QStringLiteral("problemsDock"));
    problemsDock->setWidget(problems);
    addDockWidget(Qt::BottomDockWidgetArea, problemsDock);
    resizeDocks({problemsDock}, {120}, Qt::Vertical);
    connect(problems, &ProblemsPanel::countChanged, problemsDock, [problemsDock](int count) {
        problemsDock->setWindowTitle(count ? tr("Problems (%1)").arg(count) : tr("Problems"));
    });
    connect(problems, &ProblemsPanel::problemActivated, this,
            [this](calc::Problem::Kind kind, const QString &id, const QString &layer) {
                auto *schematic = m_schematic->schematicScene();
                const auto target = locateProblem(*m_document->model(), {kind, id, {}, layer}, schematic);
                Selection selection;
                selection.ids(target.kind).insert(target.id);
                if (target.layout) {
                    showEditor(m_layout);
                    m_selection->setSelection(selection);
                    if (target.position) m_layout->view()->focusDrawingPoint(*target.position);
                } else {
                    showEditor(m_schematic);
                    if (!target.sheetId.isEmpty()) schematic->setCurrentSheet(target.sheetId);
                    m_selection->setSelection(selection);
                    QGraphicsItem *item = target.kind == EntityKind::Wire ? static_cast<QGraphicsItem *>(schematic->wireItem(target.id))
                        : static_cast<QGraphicsItem *>(schematic->placedItem(target.id));
                    if (item && item->isVisible()) m_schematic->focusDrawingPoint(item->sceneBoundingRect().center());
                    else if (target.position) m_schematic->focusDrawingPoint(*target.position);
                }
            });
    connect(problems, &ProblemsPanel::protectionReviewRequested, this, [this](const QString &branch, const QString &layer) {
        manageProtectionLayers(m_document, branch, this, false, layer);
    });
}

void MainWindow::createMenus()
{
    QMenu *file = menuBar()->addMenu(tr("&File"));
    file->addAction(tr("&New"), QKeySequence::New, this, &MainWindow::newFile);
    file->addAction(tr("&Open..."), QKeySequence::Open, this, &MainWindow::openWithDialog);
    m_recentMenu = file->addMenu(tr("Open &Recent"));
    connect(m_recentMenu, &QMenu::aboutToShow, this, &MainWindow::rebuildRecentMenu);
    rebuildRecentMenu();
    file->addSeparator();
    file->addAction(tr("&Save"), QKeySequence::Save, this, &MainWindow::save);
    file->addAction(tr("Save &As..."), QKeySequence::SaveAs, this, &MainWindow::saveAs);
    file->addSeparator();
    file->addAction(tr("Import Project Interchange (JSON)…"),this,[this] {
        const auto path = QFileDialog::getOpenFileName(this,tr("Import Project Interchange"),{},tr("JSON files (*.json)"));
        if (path.isEmpty()) return;
        QString error;
        const auto data = io::interchange::read(path,&error);
        auto project = error.isEmpty() ? io::interchange::importProject(data,&error) : std::nullopt;
        if (!project) {
            QMessageBox::warning(this,tr("Import Project Interchange"),error);
            return;
        }
        if (maybeSave()) m_document->importInterchange(std::move(*project));
    });
    file->addAction(tr("Export Project Interchange (JSON)…"),this,[this] {
        const auto path = QFileDialog::getSaveFileName(this,tr("Export Project Interchange"),
            QStringLiteral("harness-v3.json"),tr("JSON files (*.json)"));
        if (path.isEmpty()) return;
        QString error;
        if (!m_document->exportInterchange(path,&error))
            QMessageBox::warning(this,tr("Export Project Interchange"),error);
    });
    file->addAction(tr("&Export BOM (CSV)..."), this, [this] { m_bom->exportCsv(); });
    file->addAction(tr("Export Current Review (CSV)…"), this, [this] {
        const auto *model = m_document->model();
        const auto &harness = model->harness();
        const auto findings = calc::reviewOperatingCurrent(harness,&model->library());
        if (findings.empty()) {
            QMessageBox::information(this, tr("Current Review"), tr("No circuits have an operating load or a documented power station to review."));
            return;
        }
        const auto path = QFileDialog::getSaveFileName(this, tr("Export Current Review"),
            QStringLiteral("current-review.csv"), tr("CSV files (*.csv)"));
        if (path.isEmpty()) return;
        QByteArray csv = io::writeCsvRow({tr("Wire ID"), tr("Circuit path"), tr("Station"), tr("Running (A)"),
            tr("Starting / stall (A)"), tr("Duration (s)"), tr("Voltage (V)"), tr("Duty (%)"), tr("Ambient (°C)"),
            tr("Protection"), tr("Operating mode"), tr("Disposition"), tr("Finding"), tr("Source")});
        for (const auto &finding : findings) {
            const auto *wire = model->find<Wire>(finding.wireId);
            if (!wire) continue;
            const auto load = wire->extra.value(u"electricalLoad").toObject();
            const auto number = [&](QStringView key) {
                const auto value = load.value(key);
                return value.isDouble() ? QString::number(value.toDouble(), 'g', 16) : QString();
            };
            csv += io::writeCsvRow({finding.wireId, describeWire(harness, *wire), finding.station,
                number(u"runningA"), number(u"startingA"), number(u"startingDurationS"), number(u"voltageV"),
                number(u"dutyPercent"), number(u"ambientC"), load.value(u"protection").toString(),
                load.value(u"operatingMode").toString(), finding.overload ? tr("Over limit") : tr("Engineering review"),
                finding.message, finding.source});
        }
        QSaveFile output(path);
        if (!output.open(QIODevice::WriteOnly) || output.write(csv) != csv.size() || !output.commit())
            QMessageBox::warning(this, tr("Export Current Review"), output.errorString());
    });
    file->addAction(tr("Export Build Package (&PDF)..."), this, &MainWindow::exportPdf);
    file->addAction(tr("Recover &Unsaved Work..."), this, [this] { offerRecovery(false); });
    file->addSeparator();
    file->addAction(tr("&Quit"), QKeySequence(Qt::CTRL | Qt::Key_Q), this, &QWidget::close);

    SchematicView *view = m_schematic;
    LayoutView *layout = m_layout->view();
    QMenu *edit = menuBar()->addMenu(tr("&Edit"));
    QAction *undo = m_document->undoStack()->createUndoAction(this, tr("&Undo"));
    undo->setShortcut(QKeySequence::Undo);
    QAction *redo = m_document->undoStack()->createRedoAction(this, tr("&Redo"));
    redo->setShortcut(QKeySequence::Redo);
    edit->addAction(undo);
    edit->addAction(redo);
    edit->addSeparator();
    // Canvas actions: shortcuts only fire while an editor canvas has focus, so they never
    // steal keys (Delete, Ctrl+C...) from text fields and tables in the panels. From the
    // menu they act on the editor of the current tab (in split view, the one last focused);
    // `onLayout` may be empty.
    auto canvasAction = [&](QMenu *menu, const QString &text, const QKeySequence &key,
                            std::function<void()> onSchematic, std::function<void()> onLayout) {
        QAction *action = menu->addAction(text);
        action->setShortcut(key);
        action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        view->addAction(action);
        if (onLayout)
            layout->addAction(action);
        connect(action, &QAction::triggered, this, [this, onSchematic, onLayout] {
            if (m_tabs->currentWidget() == m_bundlePreview) return;
            if (!layoutActive())
                onSchematic();
            else if (onLayout)
                onLayout();
        });
        return action;
    };
    canvasAction(edit, tr("&Copy"), QKeySequence::Copy, [view] { view->copySelection(); }, {});
    canvasAction(edit, tr("&Paste"), QKeySequence::Paste, [view] { view->paste(); }, {});
    canvasAction(edit, tr("D&uplicate"), QKeySequence(Qt::CTRL | Qt::Key_D), [view] { view->duplicateSelection(); },
                 {});
    QAction *del = canvasAction(edit, tr("&Delete"), QKeySequence::Delete, [view] { view->deleteSelection(); },
                                [layout] { layout->deleteSelection(); });
    del->setShortcuts({QKeySequence::Delete, QKeySequence(Qt::Key_Backspace)});
    canvasAction(edit, tr("Re&name"), QKeySequence(Qt::Key_F2), [view] { view->renameSelection(); }, {});
    canvasAction(edit, tr("Select &All"), QKeySequence::SelectAll, [view] { view->selectAll(); },
                 [layout] { layout->selectAll(); });
    edit->addSeparator();
    edit->addAction(tr("&Find Pin..."), QKeySequence::Find, this, [this] {
        showEditor(m_schematic);
        m_find->setFocus();
        m_find->selectAll();
    });
    edit->addSeparator();
    edit->addAction(tr("Parts &Library..."), this, &MainWindow::editLibrary);
    QAction *preferences = edit->addAction(tr("&Preferences..."), QKeySequence(Qt::CTRL | Qt::Key_Comma), this,
                                           [this] {
                                               if (PreferencesDialog(m_document, this).exec() == QDialog::Accepted)
                                                   m_autosave->setIntervalMinutes(preferences::autosaveMinutes());
                                           });
    preferences->setMenuRole(QAction::PreferencesRole);

    // Tools of one editor: shortcuts bound to that editor only, so both can use V/W.
    auto toolAction = [this](QWidget *owner, QActionGroup *group, const QString &text, const QKeySequence &key,
                             const QString &tip, std::function<void()> slot) {
        QAction *action = new QAction(text, this);
        action->setShortcut(key);
        action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        action->setToolTip(tip);
        if (group) {
            action->setCheckable(true);
            group->addAction(action);
        }
        owner->addAction(action);
        connect(action, &QAction::triggered, this, slot);
        return action;
    };

    QMenu *place = menuBar()->addMenu(tr("&Place"));
    auto *schematicTools = new QActionGroup(this);
    QAction *selectTool = toolAction(view, schematicTools, tr("Select"), QKeySequence(Qt::Key_V),
                                     tr("Select and move items; drag from a pin to draw a wire, or "
                                        "drag a selected wire's end to re-attach it (V)"),
                                     [view] { view->setTool(SchematicView::Tool::Select); });
    QAction *wireTool = toolAction(view, schematicTools, tr("Wire"), QKeySequence(Qt::Key_W),
                                   tr("Draw wires from pins, splices, flying leads or eyelets (W)"),
                                   [view] { view->setTool(SchematicView::Tool::Wire); });
    selectTool->setChecked(true);
    connect(view, &SchematicView::toolChanged, this, [selectTool, wireTool](SchematicView::Tool tool) {
        (tool == SchematicView::Tool::Select ? selectTool : wireTool)->setChecked(true);
    });
    QAction *addConnector = toolAction(view, nullptr, tr("Add Connector"), QKeySequence(Qt::Key_C),
                                       tr("Add a connector (C)"), [view] { view->addConnector(); });
    QAction *addSensor = toolAction(view, nullptr, tr("Add Sensor"), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_S),
                                    tr("Add Sensor (Ctrl+Alt+S)"), [this,view] { showEditor(view); view->addSensor(); });
    addSensor->setObjectName(QStringLiteral("addSensor"));
    QAction *showAmperage = toolAction(view, nullptr, tr("Show amperage"), QKeySequence(),
                                       tr("Inspect the selected circuit"), [view] { view->inspectCircuit(); });
    QAction *addSplice = toolAction(view, nullptr, tr("Add Splice"), QKeySequence(Qt::Key_S),
                                    tr("Add a splice (S)"), [view] { view->addSplice(); });
    QAction *addFlyingLead = toolAction(view, nullptr, tr("Add Flying Lead"), QKeySequence(Qt::Key_F),
                                        tr("Add a flying lead; drag from its lead to wire it (F)"),
                                        [view] { view->addFreeEnd(FreeEndKind::FlyingLead); });
    QAction *addEyelet = toolAction(view, nullptr, tr("Add Eyelet"), QKeySequence(Qt::Key_E),
                                    tr("Add an eyelet; drag from its lead to wire it (E)"),
                                    [view] { view->addFreeEnd(FreeEndKind::Eyelet); });
    QAction *addGround = toolAction(view, nullptr, tr("Add Ground"), QKeySequence(Qt::Key_G),
                                    tr("Add a ground eyelet drawn with the ground symbol; set the symbol of "
                                       "any splice or free end in its properties (G)"),
                                    [view] { view->addFreeEnd(FreeEndKind::Eyelet, SchematicSymbol::Ground,
                                                              QStringLiteral("GND")); });
    auto *layoutTools = new QActionGroup(this);
    QAction *layoutSelect = toolAction(layout, layoutTools, tr("Select"), QKeySequence(Qt::Key_V),
                                       tr("Select and move layout points; double-click a segment to "
                                          "type its length (V)"),
                                       [layout] { layout->setTool(LayoutView::Tool::Select); });
    QAction *segmentTool = toolAction(layout, layoutTools, tr("Segment"), QKeySequence(Qt::Key_W),
                                      tr("Drag from a point to another point, or to empty space, to add "
                                         "a segment (W)"),
                                      [layout] { layout->setTool(LayoutView::Tool::Segment); });
    layoutSelect->setChecked(true);
    QAction *addBranch = toolAction(layout, nullptr, tr("Add Branch Point"), QKeySequence(Qt::Key_B),
                                    tr("Add a branch point (B)"), [layout] { layout->addBranchPoint(); });
    place->addSection(tr("Schematic"));
    QAction *addSchematicNote = toolAction(view, nullptr, tr("Add Note"), QKeySequence(Qt::Key_N),
                                           tr("Add a text note to the schematic (N)"), [view] { view->addNote(); });
    QAction *addOutline = toolAction(view, nullptr, tr("Add Outline"), QKeySequence(Qt::Key_O),
                                     tr("Draw a dashed outline around the selected items, e.g. the connectors "
                                        "of one assembly; dragging its edge moves everything inside (O)"),
                                     [view] { view->addOutline(); });
    auto *connectors = place->addMenu(tr("Add Connector"));
    connectors->addAction(addConnector);
    auto *keypads = connectors->addMenu(QStringLiteral("ECUMaster"))
        ->addMenu(tr("15-position CAN keypad with rotary switches"));
    const std::pair<QString, QString> variants[] = {
        {QStringLiteral("ecumaster.keypad15-amphenol"), tr("Amphenol")},
        {QStringLiteral("ecumaster.keypad15-b"), tr("Deutsch sealed B")},
        {QStringLiteral("ecumaster.keypad15-a"), tr("Molex A")}};
    for (const auto &[id, label] : variants) {
        const auto &definitions = io::deviceDefinitions();
        const auto it = std::find_if(definitions.begin(), definitions.end(), [&](const auto &d) { return d.id == id; });
        if (it == definitions.end()) continue;
        auto *action = keypads->addAction(label, this, [this, view, definition = *it] {
            showEditor(view);
            view->placeDeviceGroup({}, definition);
        });
        action->setObjectName(it->id + QStringLiteral(".complete"));
    }
    place->addActions({addSensor, addSplice, addFlyingLead, addEyelet, addGround, addSchematicNote, addOutline,
                       selectTool, wireTool});
    QMenu *existing = place->addMenu(tr("Add E&xisting Item to Sheet"));
    existing->setToolTip(tr("Show a connector, splice or free end from another sheet on this one: the same item, not a copy"));
    connect(existing, &QMenu::aboutToShow, view, [view, existing] {
        existing->clear();
        view->addExistingItemActions(existing);
    });
    place->addSection(tr("Layout"));
    QAction *addNote = toolAction(layout, nullptr, tr("Add Note"), QKeySequence(Qt::Key_N),
                                  tr("Add a text note to the layout (N)"), [layout] { layout->addNote(); });
    place->addActions({addBranch, addNote, layoutSelect, segmentTool});

    QMenu *arrange = menuBar()->addMenu(tr("&Arrange"));
    const std::pair<QString, Qt::Alignment> alignments[] = {
        {tr("Align &Left"), Qt::AlignLeft},       {tr("Align &Right"), Qt::AlignRight},
        {tr("Align &Top"), Qt::AlignTop},         {tr("Align &Bottom"), Qt::AlignBottom},
        {tr("Align Centers &Horizontally"), Qt::AlignHCenter},
        {tr("Align Centers &Vertically"), Qt::AlignVCenter}};
    for (const auto &[text, alignment] : alignments)
        arrange->addAction(text, view, [view, alignment] { view->align(alignment); });
    arrange->addSeparator();
    arrange->addAction(tr("Distribute Hori&zontally"), view, [view] { view->distribute(Qt::Horizontal); });
    arrange->addAction(tr("Distribute Verti&cally"), view, [view] { view->distribute(Qt::Vertical); });
    arrange->addSeparator();
    QMenu *moveToSheet = arrange->addMenu(tr("Move to &Sheet"));
    connect(moveToSheet, &QMenu::aboutToShow, view, [view, moveToSheet] {
        moveToSheet->clear();
        view->addMoveToSheetActions(moveToSheet);
    });
    QMenu *showOnSheet = arrange->addMenu(tr("Also Show on Sh&eet"));
    connect(showOnSheet, &QMenu::aboutToShow, view, [view, showOnSheet] {
        showOnSheet->clear();
        view->addShowOnSheetActions(showOnSheet);
    });

    m_viewMenu = menuBar()->addMenu(tr("&View"));
    m_viewMenu->addAction(tr("Zoom &In"), QKeySequence::ZoomIn, this, [this] { currentCanvas()->zoomIn(); });
    m_viewMenu->addAction(tr("Zoom &Out"), QKeySequence::ZoomOut, this, [this] { currentCanvas()->zoomOut(); });
    QAction *fit = m_viewMenu->addAction(tr("Zoom to &Fit"), QKeySequence(Qt::CTRL | Qt::Key_0), this,
                                         [this] { currentCanvas()->zoomToFit(); });
    QAction *snap = m_viewMenu->addAction(tr("&Snap to Grid"));
    snap->setCheckable(true);
    snap->setChecked(QSettings().value(QStringLiteral("view/snapToGrid"), true).toBool());
    view->setSnapToGrid(snap->isChecked());
    layout->setSnapToGrid(snap->isChecked());
    connect(snap, &QAction::toggled, this, [view, layout](bool on) {
        view->setSnapToGrid(on);
        layout->setSnapToGrid(on);
        QSettings().setValue(QStringLiteral("view/snapToGrid"), on);
    });
    auto *grid = m_viewMenu->addAction(tr("Show Workspace Grid"));
    grid->setCheckable(true);
    grid->setChecked(QSettings().value(QStringLiteral("view/workspaceGrid"), true).toBool());
    const auto refreshGrid = [this, view, layout, grid] {
        const Units units = m_document->model()->harness().info.units;
        view->setWorkspaceGrid(units, grid->isChecked());
        layout->setWorkspaceGrid(units, grid->isChecked());
    };
    connect(grid, &QAction::toggled, this, [refreshGrid](bool visible) {
        QSettings().setValue(QStringLiteral("view/workspaceGrid"), visible);
        refreshGrid();
    });
    connect(m_document->model(), &HarnessModel::infoChanged, this, refreshGrid);
    connect(m_document->model(), &HarnessModel::harnessReset, this, refreshGrid);
    refreshGrid();
    m_viewMenu->addAction(tr("Schematic Wire Clearance…"), this, [this] {
        Settings settings = m_document->model()->harness().settings;
        bool ok = false;
        const double clearance = QInputDialog::getDouble(this, tr("Schematic wire clearance"),
            tr("Visual distance from connector body (drawing units, not physical mm):"), settings.schematicWireClearance, 4, 60, 1, &ok);
        if (ok && clearance != settings.schematicWireClearance) {
            settings.schematicWireClearance = clearance;
            m_document->undoStack()->push(new SetHarnessSettingsCommand(m_document->model(), settings));
        }
    });
    QAction *highlight = m_viewMenu->addAction(tr("&Highlight Related Items"));
    highlight->setCheckable(true);
    highlight->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_H));
    highlight->setToolTip(tr("Selecting something highlights everything connected to it and dims the rest"));
    highlight->setChecked(QSettings().value(QStringLiteral("view/highlight"), true).toBool());
    m_highlighter->setEnabled(highlight->isChecked());
    connect(highlight, &QAction::toggled, this, [this](bool on) {
        QSettings().setValue(QStringLiteral("view/highlight"), on);
        m_highlighter->setEnabled(on);
    });
    QAction *diameters = m_viewMenu->addAction(tr("Show &Bundle Diameters"));
    diameters->setCheckable(true);
    diameters->setChecked(QSettings().value(QStringLiteral("view/bundleDiameters"), true).toBool());
    m_layout->view()->layoutScene()->setShowBundleDiameters(diameters->isChecked());
    connect(diameters, &QAction::toggled, this, [this](bool on) {
        QSettings().setValue(QStringLiteral("view/bundleDiameters"), on);
        m_layout->view()->layoutScene()->setShowBundleDiameters(on);
    });
    QAction *factory = m_viewMenu->addAction(tr("Show F&actory Harness"));
    factory->setCheckable(true);
    factory->setToolTip(tr("Draw the existing (factory) harness faded in the layout; off shows only the add-on"));
    factory->setChecked(QSettings().value(QStringLiteral("view/factoryHarness"), true).toBool());
    m_layout->view()->layoutScene()->setShowFactoryHarness(factory->isChecked());
    connect(factory, &QAction::toggled, this, [this](bool on) {
        QSettings().setValue(QStringLiteral("view/factoryHarness"), on);
        m_layout->view()->layoutScene()->setShowFactoryHarness(on);
    });
    m_viewMenu->addSeparator();
    m_splitAction = m_viewMenu->addAction(tr("S&plit Schematic and Layout"));
    m_splitAction->setCheckable(true);
    m_splitAction->setObjectName(QStringLiteral("splitViewAction"));
    m_splitAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Backslash));
    m_splitAction->setToolTip(tr("Show the schematic and the layout at the same time (Ctrl+\\)"));
    m_splitAction->setIconText(tr("Split View"));
    QMenu *splitDirection = m_viewMenu->addMenu(tr("Split &Direction"));
    auto *directionGroup = new QActionGroup(this);
    QAction *sideBySide = splitDirection->addAction(tr("&Side by Side"));
    QAction *stacked = splitDirection->addAction(tr("S&tacked"));
    stacked->setObjectName(QStringLiteral("splitStackedAction"));
    for (QAction *action : {sideBySide, stacked}) {
        action->setCheckable(true);
        directionGroup->addAction(action);
    }
    const bool stackedSaved = QSettings().value(QLatin1String(kSplitStackedKey), false).toBool();
    (stackedSaved ? stacked : sideBySide)->setChecked(true);
    setSplitStacked(stackedSaved);
    connect(stacked, &QAction::toggled, this, [this](bool on) {
        QSettings().setValue(QLatin1String(kSplitStackedKey), on);
        setSplitStacked(on);
    });
    m_splitButton = new QToolButton(m_tabs);
    m_splitButton->setDefaultAction(m_splitAction);
    m_splitButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_tabs->setCornerWidget(m_splitButton, Qt::TopRightCorner);
    m_viewMenu->addSeparator();
    for (QDockWidget *dock : findChildren<QDockWidget *>())
        m_viewMenu->addAction(dock->toggleViewAction());
    m_viewMenu->addSeparator();
    QMenu *themeMenu = m_viewMenu->addMenu(tr("&Theme"));
    auto *themeGroup = new QActionGroup(this);
    const std::pair<Theme::Mode, QString> modes[] = {{Theme::Mode::System, tr("&System")},
                                                     {Theme::Mode::Light, tr("&Light")},
                                                     {Theme::Mode::Dark, tr("&Dark")}};
    for (const auto &[mode, label] : modes) {
        QAction *action = themeMenu->addAction(label);
        action->setCheckable(true);
        action->setChecked(m_theme->mode() == mode);
        themeGroup->addAction(action);
        connect(action, &QAction::triggered, this, [this, mode] { m_theme->setMode(mode); });
    }

    auto *amperage = menuBar()->addMenu(tr("&Amperage"));
    amperage->addAction(showAmperage);
    amperage->addAction(tr("Circuit and sensor calculator…"), this, [this] {
        AmperageDialog dialog(m_document, this, {}, m_schematic);
        dialog.exec();
    });
    QMenu *help = menuBar()->addMenu(tr("&Help"));
    help->addAction(tr("&Getting Started"), QKeySequence::HelpContents, this,
                    [this] { showHelp(HelpDialog::Page::GettingStarted); });
    help->addAction(tr("&Keyboard Shortcuts"), QKeySequence(Qt::CTRL | Qt::Key_Slash), this,
                    [this] { showHelp(HelpDialog::Page::Shortcuts); });
    help->addAction(tr("&Mouse"), this, [this] { showHelp(HelpDialog::Page::Mouse); });
    help->addAction(tr("&Error Codes"), this, [this] { showHelp(HelpDialog::Page::ErrorCodes); });
    help->addAction(tr("&Best Workflow Practices"), this, [this] { showHelp(HelpDialog::Page::Workflow); });
    auto *diagnosticsMenu = help->addMenu(tr("Diagnostics"));
    diagnosticsMenu->addAction(tr("Open Debug Log"), this, [this] {
        const auto path = diagnostics::logPath();
        if (path.isEmpty() || !QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
            QMessageBox::information(this, tr("Diagnostics"), tr("The debug log could not be opened."));
    });
    diagnosticsMenu->addAction(tr("Open Recovery Folder"), this, [this] {
        if (!QDesktopServices::openUrl(QUrl::fromLocalFile(Autosave::recoveryDirectory())))
            QMessageBox::information(this, tr("Diagnostics"), tr("The recovery folder could not be opened."));
    });
    diagnosticsMenu->addAction(tr("Export Diagnostic Report"), this, [this] {
        const auto path = QFileDialog::getSaveFileName(this, tr("Export Diagnostic Report"), QStringLiteral("harness-diagnostics.txt"), tr("Text files (*.txt)"));
        if (path.isEmpty()) return;
        QString error;
        if (!diagnostics::exportReport(path, &error)) QMessageBox::warning(this, tr("Diagnostics"), error);
    });
    auto *performance = diagnosticsMenu->addAction(tr("Record Performance Problems"));
    performance->setCheckable(true);
    performance->setChecked(diagnostics::performanceRecording());
    connect(performance, &QAction::toggled, this, [](bool checked) { diagnostics::setPerformanceRecording(checked); });
    help->addSeparator();
    help->addAction(tr("Check for application updates…"), this, [this] {
        checkForUpdates(this, *m_document->model(), io::updates::Kind::Application);
    });
    help->addAction(tr("Check for catalog updates…"), this, [this] {
        checkForUpdates(this, *m_document->model(), io::updates::Kind::Catalog);
    });
    help->addAction(tr("View Releases on GitHub"), this, [this] {
        const QUrl releases(QStringLiteral("https://github.com/intuitivetuningllc-cmd/Twisted_Builds_Harness_Designer/releases"));
        if (!QDesktopServices::openUrl(releases))
            QMessageBox::information(this, tr("GitHub Releases"), releases.toString());
    });
    help->addAction(tr("&About"), this, &MainWindow::showAbout);

    // One toolbar per editor; the current tab decides which is shown (both in split view).
    QToolBar *schematicBar = addToolBar(tr("Schematic"));
    schematicBar->setObjectName(QStringLiteral("schematicToolbar"));
    schematicBar->setMovable(false);
    schematicBar->addActions({selectTool, wireTool});
    schematicBar->addSeparator();
    schematicBar->addActions({addConnector, addSensor, addSplice, addFlyingLead, addEyelet, addGround, showAmperage});
    schematicBar->addSeparator();
    schematicBar->addAction(fit);
    schematicBar->addSeparator();
    m_find = new QLineEdit(schematicBar);
    m_find->setPlaceholderText(tr("Find pin or circuit (Enter = next)"));
    m_find->setClearButtonEnabled(true);
    m_find->setAccessibleName(tr("Find pin or circuit"));
    m_find->setMaximumWidth(280);
    schematicBar->addWidget(m_find);
    connect(m_find, &QLineEdit::returnPressed, view, [this] { m_schematic->find(m_find->text()); });
    connect(m_find, &QLineEdit::textChanged, view, [this](const QString &text) {
        if (text.isEmpty())
            m_schematic->find({});
    });

    QToolBar *layoutBar = addToolBar(tr("Layout"));
    layoutBar->setObjectName(QStringLiteral("layoutToolbar"));
    layoutBar->setMovable(false);
    layoutBar->addActions({layoutSelect, segmentTool});
    layoutBar->addSeparator();
    layoutBar->addAction(addBranch);
    layoutBar->addSeparator();
    layoutBar->addAction(fit);

    for (QToolBar *bar : {schematicBar, layoutBar})
        bar->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_schematicBar = schematicBar;
    m_layoutBar = layoutBar;
    styleButtons();
    connect(m_tabs, &QTabWidget::currentChanged, this, &MainWindow::syncToolbars);
    connect(m_splitAction, &QAction::toggled, this, [this](bool on) {
        QSettings().setValue(QLatin1String(kSplitViewKey), on);
        setSplitView(on);
    });
    m_splitAction->setChecked(QSettings().value(QLatin1String(kSplitViewKey), false).toBool());
    syncToolbars();
}

void MainWindow::offerRecovery(bool quietIfNone)
{
    RecoveryDialog dialog(this);
    if (dialog.isEmpty()) {
        if (!quietIfNone)
            QMessageBox::information(this, tr("Recover Unsaved Work"), tr("There is no unsaved work to recover."));
        return;
    }
    if (dialog.exec() != QDialog::Accepted || !maybeSave())
        return;
    const RecoveryInfo info = dialog.chosen();
    QString error;
    if (dialog.choice() == RecoveryDialog::Choice::KeepExisting) {
        openFile(info.originalPath);
        return;
    }
    if (dialog.choice() == RecoveryDialog::Choice::RestoreBackup) {
        QString backup;
        if (!Autosave::restoreWithBackup(info, &backup, &error)) {
            QMessageBox::critical(this, tr("Restore with backup"), error);
            return;
        }
        if (openFile(info.originalPath)) {
            Autosave::removeRecovery(info);
            statusBar()->showMessage(tr("Recovered project restored. Original backup: %1").arg(backup), 15000);
        }
        return;
    }
    if (!m_document->openRecovered(info.recoveryFile, {}, &error)) {
        QMessageBox::critical(this, tr("Recover Unsaved Work"), error);
        return;
    }
    // Keep the work safe under this session before dropping the old copy.
    if (m_autosave->saveNow(&error))
        Autosave::removeRecovery(info);
    statusBar()->showMessage(tr("Recovered \u201c%1\u201d. Save it to keep the changes.").arg(info.harnessName), 8000);
}

void MainWindow::showHelp(HelpDialog::Page page)
{
    const auto shortcuts = HelpDialog::collectShortcuts(
        this, {{m_schematic, tr("Schematic")}, {m_layout->view(), tr("Layout")}});
    HelpDialog(shortcuts, page, this).exec();
}

void MainWindow::editLibrary()
{
    if(m_libraryEditing)return;
    const QScopedValueRollback editing(m_libraryEditing,true);
    auto before=m_document->model()->userLibrary();
    LibraryDialog dialog(before,this);
    for(;;){
        const int result=dialog.exec();
        if(result!=QDialog::Accepted&&result!=LibraryDialog::PlacementResult)return;
        if(dialog.library()!=before){
            QString error;
            if(!libraryStore::saveUserLibrary(dialog.library(),&error,&before)){
                QMessageBox::warning(this,tr("Parts Library"),error);
                if(result==LibraryDialog::PlacementResult){dialog.takePlacementRequest();continue;}
                return;
            }
            before=dialog.library();
            m_document->model()->setUserLibrary(before);
            dialog.markLibrarySaved();
            statusBar()->showMessage(tr("Parts library saved."),10000);
        }
        if(result==QDialog::Accepted)return;
        if(auto request=dialog.takePlacementRequest())placeCatalogRequest(*request);
    }
}

void MainWindow::placeCatalogRequest(const CatalogPlacementRequest &request)
{
    if (request.part.contains(u"sensorId")) {
        showEditor(m_schematic);
        m_schematic->addSensor(request.part.value(u"sensorId").toString());
        return;
    }
    auto *model=m_document->model();
    const auto matches=catalogPlacementMatches(model->harness(),request);
    QString existing;
    if(!matches.empty()){
        QStringList choices{tr("Create another independent instance")};
        for(const auto &match:matches)choices<<tr("Use existing: %1").arg(match.label);
        bool ok=false;const auto picked=QInputDialog::getItem(this,tr("Existing project matches"),
            tr("Locate or reuse an existing instance, add missing device ports, or create another instance."),choices,0,false,&ok);
        if(!ok)return;
        const int index=choices.indexOf(picked)-1;
        if(index>=0)existing=matches[size_t(index)].id;
    }
    QString sheet=m_schematic->schematicScene()->currentSheet();
    if(!request.layout&&model->harness().schematic.sheets.size()>1){
        QStringList labels;int current=0;
        const auto &sheets=model->harness().schematic.sheets;
        for(size_t i=0;i<sheets.size();++i){
            const auto &s=sheets[i];labels<<tr("%1 - %2").arg(i+1).arg(s.name.isEmpty()?tr("Sheet"):s.name);
            if(s.id==sheet)current=int(i);
        }
        bool ok=false;const auto picked=QInputDialog::getItem(this,tr("Schematic destination"),tr("Choose the target schematic sheet"),labels,current,false,&ok);
        if(!ok)return;sheet=sheets[size_t(labels.indexOf(picked))].id;
    }
    QString error;const auto plan=prepareCatalogPlacement(model->harness(),model->library(),request,sheet,existing,&error);
    if(!plan){QMessageBox::information(this,tr("Library placement"),error);return;}
    QStringList members;
    for(const auto &member:plan->members){
        const auto &c=member.connector;
        members<<tr("%1 | %2 %3 | %4 positions | %5").arg(c.label,c.manufacturer,c.partNumber).arg(c.pins.size())
            .arg(member.alreadyPlaced?tr("Locate existing"):member.existing?tr("Reuse existing"):tr("New connector"));
    }
    const QString destination=request.layout?tr("Layout"):tr("Schematic");
    QString review=tr("Destination: %1\n%2").arg(destination,members.join(u'\n'));
    if(request.device)review+=u'\n'+request.device->source.revision+u'\n'+request.device->installationWarning+u'\n'+request.device->coverageNote;
    if(QMessageBox::question(this,tr("Review library placement"),review,QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes)return;
    // Guard against project replacement while the cursor preview is active.
    const auto original=model->harness();const auto originalLibrary=model->library();
    CanvasView *canvas=request.layout?static_cast<CanvasView *>(m_layout->view()):static_cast<CanvasView *>(m_schematic);
    if(request.layout)showEditor(m_layout);else{m_schematic->schematicScene()->setCurrentSheet(sheet);showEditor(m_schematic);}
    const auto ghosts=plan->ghosts();
    const auto finish=[&](std::optional<QPointF> at){
        if(!at||model->harness()!=original||model->library()!=originalLibrary)return;
        QPointF origin=snapToCanvasGrid(*at);
        QRectF extent;for(const auto &ghost:ghosts)extent=extent.united(ghost.bounds);
        if(!ghosts.empty()){
            std::vector<QRectF> obstacles;
            for(auto *item:canvas->scene()->items())if(item->isVisible()&&
                (dynamic_cast<PlacedItem *>(item)||dynamic_cast<LayoutNodeItem *>(item)))
                obstacles.push_back(item->sceneBoundingRect().adjusted(-20,-20,20,20));
            std::sort(obstacles.begin(),obstacles.end(),[](const auto &a,const auto &b){return a.left()<b.left();});
            for(const auto &obstacle:obstacles)if(obstacle.intersects(extent.translated(origin)))
                origin.setX(obstacle.right()-extent.left()+kCanvasGrid);
            origin=snapToCanvasGrid(origin);
        }
        Selection selected;
        if(!commitCatalogPlacement(m_document,*plan,origin,&selected)){
            QMessageBox::information(this,tr("Library placement"),tr("The destination changed; review the selection and try again."));return;
        }
        m_selection->setSelection(selected);
        recordCatalogUse(catalogPlacementKey(request));
        if(ghosts.empty()&&!plan->members.empty()){
            const auto &id=plan->members.front().connector.id;
            if(!request.layout){const auto home=model->harness().schematic.sheetOf(id);
                if(!home.isEmpty())m_schematic->schematicScene()->setCurrentSheet(home);
                if(auto *item=m_schematic->schematicScene()->connectorItem(id))canvas->focusDrawingPoint(item->pos());
            }else for(const auto &node:model->harness().layoutNodes)if(node.refId==id){canvas->focusDrawingPoint(node.position);break;}
        }
        statusBar()->showMessage(tr("Library selection placed or located."),5000);
    };
    if(ghosts.empty()){finish(QPointF{});return;}
    QEventLoop placementLoop;
    const auto reset=connect(model,&HarnessModel::harnessReset,canvas,&CanvasView::cancelPlacement);
    statusBar()->showMessage(tr("Click to place the library selection. Escape cancels."));
    canvas->beginPlacement(ghosts,[&](std::optional<QPointF> at){finish(at);placementLoop.quit();});
    placementLoop.exec();disconnect(reset);
    statusBar()->clearMessage();
}

void MainWindow::showSelectionStatus()
{
    const Selection &s = m_selection->selection();
    const auto *model = m_document->model();
    const Harness &h = model->harness();
    const auto ref = [&](const QString &id) {
        return locateProblem(*model, {calc::Problem::Kind::DuplicateCircuitId, id, {}}, m_schematic->schematicScene()).location;
    };
    if (s.wires.size() == 1 && s.connectors.isEmpty() && s.splices.isEmpty() && s.freeEnds.isEmpty()) {
        if (const Wire *w = m_document->model()->find<Wire>(*s.wires.begin())) {
            const WireLengthText length =
                describeWireLength(h, *w, calc::wireLength(h, calc::LayoutGraph(h), *w, &m_document->model()->library()));
            statusBar()->showMessage(tr("Wire %1 — cut length %2. %3 · %4")
                                         .arg(describeWire(h, *w), length.headline, length.detail, ref(w->id)));
        }
    } else if (!s.isEmpty()) {
        const int count = int(s.wires.size() + s.connectors.size() + s.splices.size() + s.freeEnds.size()
            + s.layoutNodes.size() + s.layoutSegments.size() + s.notes.size() + s.accessories.size() + s.cables.size() + s.bomExtras.size());
        QString location;
        if (count == 1) {
            for (const auto *ids : {&s.connectors, &s.splices, &s.freeEnds, &s.layoutSegments, &s.accessories, &s.cables})
                if (!ids->isEmpty()) location = ref(*ids->begin());
            if (!s.layoutNodes.isEmpty()) {
                if (const auto *n = model->find<LayoutNode>(*s.layoutNodes.begin()))
                    location = tr("Layout · %1 · %2").arg(layoutWorkspaceGrid(h).location(n->position), layoutRefLabel(h,n->refId));
            }
            if (!s.notes.isEmpty()) if (const auto *n = model->find<Note>(*s.notes.begin())) {
                location = n->canvas == NoteCanvas::Layout ? tr("Layout · %1").arg(layoutWorkspaceGrid(h).location(n->position))
                    : tr("%1 · %2").arg(sheetDisplayName(h.schematic,h.schematic.sheetIndex(n->sheetId)),
                        schematicWorkspaceGrid(h,n->sheetId).location(n->position));
            }
        }
        statusBar()->showMessage(location.isEmpty() ? tr("%n item(s) selected", nullptr, count) : location);
    } else {
        statusBar()->clearMessage();
    }
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == qApp && event->type() == QEvent::FileOpen) {
        const QString path = static_cast<QFileOpenEvent *>(event)->file();
        if (!path.isEmpty() && maybeSave())
            openFile(path);
        return true;
    }
    return QMainWindow::eventFilter(watched, event);
}

bool MainWindow::openFile(const QString &path)
{
    QString error;
    if (!m_document->open(path, &error)) {
        QMessageBox::critical(this, tr("Open failed"), error);
        return false;
    }
    addRecentFile(path);
    statusBar()->showMessage(tr("Opened %1").arg(QDir::toNativeSeparators(path)), 5000);
    return true;
}

void MainWindow::newFile()
{
    if (maybeSave())
        m_document->newHarness();
}

void MainWindow::openWithDialog()
{
    const QString path = QFileDialog::getOpenFileName(this, tr("Open harness"), {}, fileFilter());
    if (!path.isEmpty() && maybeSave())
        openFile(path);
}

bool MainWindow::save()
{
    if (m_document->filePath().isEmpty())
        return saveAs();
    return saveTo(m_document->filePath());
}

bool MainWindow::saveAs()
{
    QString path = QFileDialog::getSaveFileName(this, tr("Save harness"), m_document->filePath(),
                                                fileFilter());
    if (path.isEmpty())
        return false;
    const QString suffix = QLatin1Char('.') + io::kFileExtension;
    if (!path.endsWith(suffix, Qt::CaseInsensitive))
        path += suffix;
    return saveTo(path);
}

void MainWindow::exportPdf()
{
    const Harness &harness = m_document->model()->harness();
    const QList<QPageSize::PageSizeId> sizes = {QPageSize::Letter, QPageSize::Tabloid, QPageSize::A4, QPageSize::A3};
    const QStringList names = {tr("Letter (8.5 \u00d7 11 in)"), tr("Tabloid (11 \u00d7 17 in)"), tr("A4"), tr("A3")};
    const auto defaultSize = harness.info.units == Units::Inches ? QPageSize::Letter : QPageSize::A4;
    QSettings settings;
    const auto stored = QPageSize::PageSizeId(settings.value(QStringLiteral("export/pdfPageSize"), int(defaultSize)).toInt());
    bool ok = false;
    const QString choice = QInputDialog::getItem(this, tr("Export Build Package"),
                                                 tr("Page size (printed in landscape):"), names,
                                                 int(std::max(qsizetype(0), sizes.indexOf(stored))), false, &ok);
    if (!ok)
        return;
    const QPageSize::PageSizeId size = sizes[names.indexOf(choice)];
    settings.setValue(QStringLiteral("export/pdfPageSize"), int(size));

    const QFileInfo file(m_document->filePath());
    QString base = m_document->filePath().isEmpty() ? harness.info.name : file.completeBaseName();
    base.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]")), QStringLiteral("_"));
    if (base.trimmed().isEmpty())
        base = QStringLiteral("harness");
    const QString startDir = m_document->filePath().isEmpty() ? QDir::homePath() : file.absolutePath();
    QString path = QFileDialog::getSaveFileName(this, tr("Export Build Package"),
                                                QDir(startDir).filePath(base + QStringLiteral(".pdf")),
                                                tr("PDF files (*.pdf)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QStringLiteral(".pdf"), Qt::CaseInsensitive))
        path += QStringLiteral(".pdf");

    PdfExportOptions options;
    options.pageSize = QPageSize(size);
    options.includeLengthAndSleeveReviews = true;
    options.constructionPreview = m_document->constructionPreview();
    options.showBundleDiameters = settings.value(QStringLiteral("view/bundleDiameters"), true).toBool();
    QString error;
    const int sheets = exportBuildPackage(*m_document->model(), path, options, &error);
    if (sheets == 0) {
        QMessageBox::critical(this, tr("Export failed"), withDiagnostic(DiagnosticCode::ExportBuildPackageFailed, error));
        return;
    }
    statusBar()->showMessage(tr("Exported %n sheet(s) to %1", nullptr, sheets).arg(QDir::toNativeSeparators(path)), 8000);
}

bool MainWindow::saveTo(const QString &path)
{
    QString error;
    if (!m_document->saveAs(path, &error)) {
        QMessageBox::critical(this, tr("Save failed"), withDiagnostic(DiagnosticCode::ProjectSaveFailed, error));
        return false;
    }
    addRecentFile(path);
    statusBar()->showMessage(tr("Saved %1").arg(QDir::toNativeSeparators(path)), 5000);
    return true;
}

bool MainWindow::maybeSave()
{
    if (!m_document->isModified())
        return true;
    const auto answer = QMessageBox::warning(
        this, tr("Unsaved changes"), tr("The harness has unsaved changes. Save them?"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (answer == QMessageBox::Save)
        return save();
    return answer == QMessageBox::Discard;
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (maybeSave()) {
        if (isVisible()) {
            QSettings settings;
            settings.setValue(QStringLiteral("window/geometry"), saveGeometry());
            settings.setValue(QStringLiteral("window/dockState"), saveState(1));
            settings.setValue(QStringLiteral("window/stateVersion"), 1);
        }
        event->accept();
    } else
        event->ignore();
}

void MainWindow::addRecentFile(const QString &path)
{
    QSettings settings;
    settings.setValue(recentHarnesses::key, recentHarnesses::merge(
        {QFileInfo(path).absoluteFilePath()}, settings.value(recentHarnesses::key).toStringList()));
    settings.sync();
    rebuildRecentMenu();
}

void MainWindow::rebuildRecentMenu()
{
    m_recentMenu->clear();
    const QStringList files = recentHarnesses::merge(QSettings().value(recentHarnesses::key).toStringList());
    for (const QString &path : files) {
        const bool missing = !QFileInfo::exists(path);
        auto *action = m_recentMenu->addAction(QDir::toNativeSeparators(path) + (missing ? tr(" (missing)") : QString()), this, [this, path] {
            if (!QFileInfo::exists(path)) {
                QMessageBox missingDialog(QMessageBox::Question, tr("Recent project moved or missing"),
                    tr("%1 could not be found.").arg(QDir::toNativeSeparators(path)), QMessageBox::Cancel, this);
                auto *locate = missingDialog.addButton(tr("Locate?"), QMessageBox::AcceptRole);
                auto *remove = missingDialog.addButton(tr("Remove from list"), QMessageBox::DestructiveRole);
                missingDialog.exec();
                if (missingDialog.clickedButton() == remove) {
                    QSettings settings; recentHarnesses::removePath(settings,path); rebuildRecentMenu();
                } else if (missingDialog.clickedButton() == locate) {
                    const auto replacement = QFileDialog::getOpenFileName(this,tr("Locate harness"),
                        QFileInfo(path).absolutePath(),tr("Harness files (*.tbh)"));
                    if (!replacement.isEmpty() && maybeSave() && openFile(replacement)) {
                        QSettings settings; recentHarnesses::removePath(settings,path); rebuildRecentMenu();
                    }
                }
                return;
            }
            if (maybeSave()) openFile(path);
        });
        action->setToolTip(QDir::toNativeSeparators(path));
    }
    if (!files.isEmpty()) {
        m_recentMenu->addSeparator();
        m_recentMenu->addAction(tr("&Clear list"), this, [this] {
            QSettings settings;
            recentHarnesses::clear(settings);
            rebuildRecentMenu();
        });
    }
    if (files.isEmpty()) {
        auto *empty = m_recentMenu->addAction(tr("No recent projects in this profile"));
        empty->setEnabled(false);
    }
    m_recentMenu->addAction(tr("Browse…"), this, &MainWindow::openWithDialog);
    m_recentMenu->addAction(tr("Import recent harnesses?"), this, [this] {
        const QString fileChoice = tr("Choose prior isolated-profile settings file (.ini)");
        const auto profiles = recentHarnesses::priorAcceptanceProfiles();
        const auto detected = recentHarnesses::detectedPriorIniFiles();
        QStringList choices{fileChoice};
        for (const auto &file : detected) choices << tr("Detected: %1").arg(QDir::toNativeSeparators(file));
        for (const auto &name : profiles) choices << name + tr(" (native settings)");
        choices << tr("Harness Designer (production native settings)");
        bool confirmed = false;
        const auto choice = QInputDialog::getItem(this, tr("Import recent harnesses"), tr("Select a prior profile"),
                                                  choices, 0, false, &confirmed);
        if (!confirmed) return;
        const int index = choices.indexOf(choice);
        if(index<0)return;
        QString sourceLocation;
        QStringList paths;
        if (index <= detected.size()) {
            const auto file = index == 0 ? QFileDialog::getOpenFileName(this, tr("Select the prior profile settings INI file"),
                isolatedProfileDirectory(), tr("Settings files (*.ini)")) : detected.at(index-1);
            if (file.isEmpty()) return;
            QSettings source(file, QSettings::IniFormat);
            source.setFallbacksEnabled(false);
            paths = source.value(recentHarnesses::key).toStringList();
            sourceLocation = source.fileName();
            if (source.status() != QSettings::NoError) {
                QMessageBox::warning(this, tr("Import recent harnesses"), tr("Unable to read the selected profile."));
                return;
            }
        } else {
            const auto origin = index - detected.size() - 1;
            const bool production = origin == profiles.size();
            QSettings source(QSettings::NativeFormat, QSettings::UserScope,
                production ? QStringLiteral("Twisted Builds") : QStringLiteral("Twisted Builds Test"),
                production ? QStringLiteral("Harness Designer") : profiles.at(origin));
            source.setFallbacksEnabled(false);
            paths = source.value(recentHarnesses::key).toStringList();
            sourceLocation = source.fileName();
            if (source.status() != QSettings::NoError) {
                QMessageBox::warning(this, tr("Import recent harnesses"), tr("Unable to read the selected profile."));
                return;
            }
        }
        QSettings destination;
        const auto existing = recentHarnesses::merge(destination.value(recentHarnesses::key).toStringList());
        QDialog preview(this);
        preview.setObjectName(QStringLiteral("recentHarnessReviewDialog"));
        preview.setWindowTitle(tr("Import recent harnesses ? review paths"));
        preview.resize(800,440);
        auto *layout = new QVBoxLayout(&preview);
        auto *sourceLabel = new QLabel(tr("Source: %1").arg(sourceLocation),&preview);
        sourceLabel->setWordWrap(true);
        sourceLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(sourceLabel);
        layout->addWidget(new QLabel(tr("Select paths to import. Current entries stay first; missing paths remain available for locating later."),&preview));
        auto *list = new QListWidget(&preview);
        list->setAccessibleName(tr("Recent harnesses to import"));
        for (const auto &path : recentHarnesses::merge(paths)) {
            const bool already = std::any_of(existing.begin(),existing.end(),[&](const QString &current){return recentHarnesses::equivalent(path,current);});
            const bool missing = !QFileInfo::exists(path);
            auto *item = new QListWidgetItem(QDir::toNativeSeparators(path)
                + (missing ? tr(" (missing)") : QString()) + (already ? tr(" (already in list)") : QString()),list);
            item->setData(Qt::UserRole,path);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(already ? Qt::Unchecked : Qt::Checked);
            if (already) item->setFlags(item->flags() & ~Qt::ItemIsEnabled);
        }
        layout->addWidget(list);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel,&preview);
        buttons->button(QDialogButtonBox::Ok)->setText(tr("Import selected"));
        buttons->button(QDialogButtonBox::Ok)->setEnabled(list->count() > 0);
        connect(buttons,&QDialogButtonBox::accepted,&preview,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,&preview,&QDialog::reject);
        layout->addWidget(buttons);
        if (preview.exec() != QDialog::Accepted) return;
        QStringList selected;
        for (int i=0; i<list->count(); ++i)
            if (list->item(i)->checkState() == Qt::Checked) selected << list->item(i)->data(Qt::UserRole).toString();
        if (!selected.isEmpty()) recentHarnesses::importPaths(destination, selected);
        rebuildRecentMenu();
    });
    m_recentMenu->setEnabled(true);
}

void MainWindow::refreshProjectTree()
{
    const Harness &h = m_document->model()->harness();
    m_projectTree->clear();
    auto *root = new QTreeWidgetItem(m_projectTree, {h.info.name.isEmpty() ? tr("(unnamed)") : h.info.name});

    auto *connectors = new QTreeWidgetItem(root, {tr("Connectors (%1)").arg(h.connectors.size())});
    for (const Connector &c : h.connectors)
        new QTreeWidgetItem(connectors, {tr("%1 - %n pin(s)", nullptr, int(c.pins.size())).arg(c.label)});
    new QTreeWidgetItem(root, {tr("Wires (%1)").arg(h.wires.size())});
    new QTreeWidgetItem(root, {tr("Splices (%1)").arg(h.splices.size())});
    new QTreeWidgetItem(root, {tr("Flying leads and eyelets (%1)").arg(h.freeEnds.size())});
    new QTreeWidgetItem(root, {tr("Layout: %1 node(s), %2 segment(s)")
                                   .arg(h.layoutNodes.size())
                                   .arg(h.layoutSegments.size())});
    m_projectTree->expandAll();
}

void MainWindow::updateTitle()
{
    const QString path = m_document->filePath();
    const QString name = path.isEmpty() ? tr("Untitled") : QFileInfo(path).fileName();
    setWindowFilePath(path);
    const auto display = buildInfo::displayName(developmentProfileActive());
    setWindowTitle(tr("%1[*] - %2").arg(name, display));
    setWindowModified(m_document->isModified());
}

void MainWindow::showAbout()
{
    QMessageBox::about(
        this, tr("About %1").arg(QApplication::applicationDisplayName()),
        tr("<h3>%1 v%2</h3><p>Application version: %3<br>CatalogReview%2 build revision<br>Build channel: %6<br>Build date: %4<br>Git revision: %5</p>"
           "<p>Free, open-source wiring harness design software.</p>"
           "<p>This application makes no network connections. Your designs never leave "
           "this computer.</p>"
           "<p>Licensed under the GNU General Public License v3 or later.</p>")
            .arg(tr("Twisted Builds Harness Designer"), QString::fromLatin1(buildInfo::catalogRevision),
                 QString::fromLatin1(buildInfo::applicationVersion), QString::fromLatin1(buildInfo::buildDate),
                 QString::fromLatin1(buildInfo::gitRevision), buildInfo::displayName(developmentProfileActive())));
}

} // namespace tbh::app
