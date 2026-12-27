// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/LibraryDialog.h"

#include "LibraryStore.h"
#include "io/PartsCsv.h"
#include "io/CatalogCsv.h"
#include "model/Library.h"
#include "model/ConnectorCatalog.h"
#include "ui/BootPartsPage.h"
#include "ui/CatalogPage.h"
#include "ui/LibraryPartsPages.h"

#include <QComboBox>
#include <QButtonGroup>
#include <QGridLayout>
#include <QSettings>
#include <QTabBar>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>

namespace tbh::app {

namespace {

enum OdColumn { OdGauge, OdSystem, OdValue };
enum SleevingColumn { SlFamily, SlKind, SlSize, SlInside, SlRecovered, SlApprox };

QString number(double value)
{
    return QLocale().toString(value, 'g', QLocale::FloatingPointShortest);
}

std::optional<double> parseNumber(const QString &text)
{
    bool ok = false;
    double value = QLocale().toDouble(text.trimmed(), &ok);
    if (!ok)
        value = QLocale::c().toDouble(text.trimmed(), &ok);
    return ok ? std::optional(value) : std::nullopt;
}

QComboBox *systemCombo(GaugeSystem system)
{
    auto *combo = new QComboBox;
    combo->addItem(QStringLiteral("AWG"), int(GaugeSystem::Awg));
    combo->addItem(QStringLiteral("mm²"), int(GaugeSystem::Mm2));
    combo->setCurrentIndex(combo->findData(int(system)));
    return combo;
}

QComboBox *kindCombo(SleevingKind kind)
{
    auto *combo = new QComboBox;
    combo->addItem(QCoreApplication::translate("tbh::app::LibraryDialog", "Braided"), int(SleevingKind::Braided));
    combo->addItem(QCoreApplication::translate("tbh::app::LibraryDialog", "Split loom"), int(SleevingKind::SplitLoom));
    combo->addItem(QCoreApplication::translate("tbh::app::LibraryDialog", "Heat shrink"), int(SleevingKind::HeatShrink));
    combo->addItem(QCoreApplication::translate("tbh::app::LibraryDialog", "Other"), int(SleevingKind::Other));
    combo->setCurrentIndex(combo->findData(int(kind)));
    return combo;
}

QPushButton *button(const QString &text, QWidget *parent)
{
    return new QPushButton(text, parent);
}

} // namespace

LibraryDialog::LibraryDialog(const Library &library, QWidget *parent)
    : QDialog(parent)
    , m_savedLibrary(library)
    , m_original(library)
    , m_library(library)
    , m_types(new QListWidget(this))
    , m_typeName(new QLineEdit(this))
    , m_ods(new QTableWidget(0, 3, this))
    , m_sleevings(new QTableWidget(0, 6, this))
    , m_connectorParts(new ConnectorPartsPage(this))
    , m_pinParts(new PinPartsPage(this))
    , m_bootParts(new BootPartsPage(library.bootParts, this))
    , m_catalog(new CatalogPage([this] { return collectCatalog(); },
                                [this](const Library &updated) { replaceCatalog(updated); }, this))
    , m_devices(new DeviceBrowser(this))
    , m_inventorySummary(new QLabel(this))
{
    setWindowTitle(tr("Parts Library"));
    repairLegacyConnectorCavities(m_library, libraryStore::defaultLibrary());
    m_original = m_library;
    setWindowFlags(windowFlags() | Qt::WindowMinMaxButtonsHint | Qt::WindowSystemMenuHint
                   | Qt::WindowCloseButtonHint);
    setSizeGripEnabled(true);
    resize(1120, 730);

    auto *notice = new QLabel(tr("<b>Reference catalog.</b> Manufacturer documents, supplier listings, user entries and estimates have different evidence. "
                                 "Review the exact documented fields before installation. Catalog redistribution permission is pending. Diameters are in millimeters."), this);
    notice->setWordWrap(true);

    // Wire types.
    auto *typesPage = new QWidget(this);
    auto *addType = button(tr("Add Type"), typesPage);
    auto *removeType = button(tr("Remove Type"), typesPage);
    auto *left = new QWidget(typesPage);
    auto *leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->addWidget(m_types, 1);
    auto *typeButtons = new QHBoxLayout;
    typeButtons->addWidget(addType);
    typeButtons->addWidget(removeType);
    leftLayout->addLayout(typeButtons);

    m_types->setAccessibleName(tr("Wire types"));
    m_typeName->setAccessibleName(tr("Wire type name"));
    m_ods->setAccessibleName(tr("Outer diameters by gauge"));
    m_sleevings->setAccessibleName(tr("Sleeving catalog"));
    m_ods->setHorizontalHeaderLabels({tr("Gauge"), tr("System"), tr("Outer Ø (mm)")});
    m_ods->horizontalHeader()->setStretchLastSection(true);
    m_ods->verticalHeader()->hide();
    auto *addOd = button(tr("Add Gauge"), typesPage);
    auto *removeOd = button(tr("Remove Gauge"), typesPage);
    auto *right = new QWidget(typesPage);
    auto *rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    auto *nameForm = new QFormLayout;
    nameForm->addRow(tr("Name:"), m_typeName);
    rightLayout->addLayout(nameForm);
    rightLayout->addWidget(m_ods, 1);
    auto *odButtons = new QHBoxLayout;
    odButtons->addWidget(addOd);
    odButtons->addWidget(removeOd);
    odButtons->addStretch();
    rightLayout->addLayout(odButtons);

    auto *splitter = new QSplitter(typesPage);
    splitter->addWidget(left);
    splitter->addWidget(right);
    splitter->setSizes({220, 560});
    auto *typesLayout = new QVBoxLayout(typesPage);
    typesLayout->addWidget(splitter);

    // Sleeving.
    auto *sleevingPage = new QWidget(this);
    m_sleevings->setHorizontalHeaderLabels(
        {tr("Type"), tr("Kind"), tr("Size label"), tr("Inside Ø (mm)"), tr("Recovered Ø (mm)"), QString()});
    m_sleevings->horizontalHeader()->setSectionResizeMode(SlFamily, QHeaderView::Stretch);
    m_sleevings->verticalHeader()->hide();
    m_sleevings->setToolTip(tr("Recovered Ø is the fully shrunk diameter of heat shrink; leave it empty "
                               "for other sleeving."));
    auto *addSleeving = button(tr("Add Sleeving"), sleevingPage);
    auto *removeSleeving = button(tr("Remove Sleeving"), sleevingPage);
    auto *sleevingLayout = new QVBoxLayout(sleevingPage);
    sleevingLayout->addWidget(m_sleevings, 1);
    auto *sleevingButtons = new QHBoxLayout;
    sleevingButtons->addWidget(addSleeving);
    sleevingButtons->addWidget(removeSleeving);
    sleevingButtons->addStretch();
    sleevingLayout->addLayout(sleevingButtons);

    auto *tabs = new QTabWidget(this);
    tabs->setObjectName(QStringLiteral("partsCategoryTabs"));
    std::vector<QWidget *> catalogHosts;
    QStringList categories;
    auto addCategory = [&](const QString &title, const QString &category, QWidget *legacy = nullptr) {
        auto *host = new QWidget(tabs);
        auto *column = new QVBoxLayout(host);
        column->setContentsMargins(0, 0, 0, 0);
        catalogHosts.push_back(host);
        categories.append(category);
        if (legacy) {
            auto *group = new QTabWidget(tabs);
            group->addTab(host, tr("Catalog records"));
            group->addTab(legacy, tr("Legacy editor"));
            return tabs->addTab(group, title);
        }
        return tabs->addTab(host, title);
    };
    addCategory(tr("Catalog"), {});
    const QHash<QString, QWidget *> legacyPages{
        {QStringLiteral("wires-cables"), typesPage}, {QStringLiteral("sleeving"), sleevingPage},
        {QStringLiteral("connectors"), m_connectorParts}, {QStringLiteral("contacts-seals-plugs"), m_pinParts},
        {QStringLiteral("boots-backshells"), m_bootParts}};
    for (const auto &type : io::catalog::types()) {
        const QString category = QString::fromLatin1(type.category);
        if (!categories.contains(category)) {
            addCategory(catalogCategoryLabel(category), category, legacyPages.value(category));
            if(category==u"connectors"){
                tabs->addTab(m_devices,tr("Devices & Sets"));
                catalogHosts.push_back(nullptr);categories<<QStringLiteral("devices-sets");
            }
        }
    }
    const int bootsTab = int(categories.indexOf(QStringLiteral("boots-backshells")));
    connect(m_catalog, &CatalogPage::deviceReferenceRequested, this, [this,tabs](const QString &id,const QString &port,bool mate) {
        tabs->setCurrentWidget(m_devices);
        m_devices->showDevice(id,port,mate);
    });
    catalogHosts.front()->layout()->addWidget(m_catalog);
    auto *categoryStrip = new QGridLayout;
    auto *categoryButtons = new QButtonGroup(this);
    tabs->tabBar()->hide();
    for (int i = 0; i < tabs->count(); ++i) {
        const QString name = tabs->tabText(i);
        QString caption = name;
        caption.replace(u'&', QStringLiteral("&&"));
        auto *button = new QPushButton(caption, this);
        button->setAccessibleName(name);
        button->setToolTip(name);
        button->setCheckable(true);
        button->setAutoDefault(false);
        button->setChecked(i == 0);
        categoryButtons->addButton(button, i);
        categoryStrip->addWidget(button, i / 4, i % 4);
    }
    connect(categoryButtons, &QButtonGroup::idClicked, tabs, &QTabWidget::setCurrentIndex);
    connect(tabs, &QTabWidget::currentChanged, this, [categoryButtons](int index) {
        if (auto *button = categoryButtons->button(index))
            button->setChecked(true);
    });

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel
                                             | QDialogButtonBox::RestoreDefaults,
                                         this);
    auto *importCsv = new QPushButton(tr("Import Legacy CSV…"), this);
    auto *recover = new QPushButton(tr("Recover Library…"), this);
    recover->setToolTip(tr("Review a historical or backup library without changing the source file."));
    connect(recover, &QPushButton::clicked, this, [this] {
        auto paths = libraryStore::historicalLibraryPaths();
        const QString browse = tr("Browse for another library…");
        paths << browse;
        bool accepted = false;
        QString path = QInputDialog::getItem(this, tr("Recover Library"), tr("Choose a historical library or backup"), paths, 0, false, &accepted);
        if (!accepted) return;
        if (path == browse) path = QFileDialog::getOpenFileName(this, tr("Open Historical Library"),
            QFileInfo(libraryStore::userLibraryPath()).absolutePath(), tr("Library JSON (*.json)"));
        if (!path.isEmpty()) m_catalog->reviewHistoricalLibrary(path);
    });
    auto *csvTemplate = new QPushButton(tr("Save Legacy CSV Template…"), this);
    auto *exportBoots = new QPushButton(tr("Export Boots CSV..."), this);
    importCsv->setToolTip(tr("Import connector housings, terminals, seals, plugs and boots from a spreadsheet. "
                             "Review replacements before applying them."));
    exportBoots->setToolTip(tr("Export the entire boot catalog, including currently filtered entries."));
    csvTemplate->setToolTip(tr("Save an example CSV file with every column, to fill in a spreadsheet."));
    connect(importCsv, &QPushButton::clicked, this, &LibraryDialog::importPartsCsvFile);
    connect(csvTemplate, &QPushButton::clicked, this, &LibraryDialog::saveCsvTemplate);
    connect(exportBoots, &QPushButton::clicked, this, &LibraryDialog::exportBootsCsv);
    exportBoots->hide();
    connect(tabs, &QTabWidget::currentChanged, this, [=, this](int index) {
        if (index < 0)
            return;
        exportBoots->setVisible(index == bootsTab);
        if(!catalogHosts.at(size_t(index))){m_devices->setLibrary(m_library);return;}
        catalogHosts.at(size_t(index))->layout()->addWidget(m_catalog);
        m_catalog->restrictToCategory(categories.at(index));
        m_catalog->reload();
        m_catalog->show();
    });

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(notice);
    m_inventorySummary->setWordWrap(true);
    m_inventorySummary->setAccessibleName(tr("Library inventory and updates"));
    layout->addWidget(m_inventorySummary);
    layout->addLayout(categoryStrip);
    layout->addWidget(tabs, 1);
    auto *bottom = new QHBoxLayout;
    bottom->addWidget(importCsv);
    bottom->addWidget(recover);
    bottom->addWidget(csvTemplate);
    bottom->addWidget(exportBoots);
    bottom->addWidget(buttons, 1);
    layout->addLayout(bottom);

    connect(buttons, &QDialogButtonBox::accepted, this, &LibraryDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, tr("Restore Defaults"),
                                  tr("Replace this library, including custom and imported parts, with the bundled reference catalog?"))
            != QMessageBox::Yes)
            return;
        QString error;
        const Library baseline = libraryStore::defaultLibrary(&error);
        if (!error.isEmpty()) {
            QMessageBox::warning(this, tr("Restore Defaults"), error);
            return;
        }
        m_library = baseline;
        m_original = m_library; // restored entries stay marked approximate
        m_currentType = -1;
        loadTypes();
        loadSleevings();
        m_connectorParts->load(m_library.connectorParts);
        m_pinParts->load(m_library.pinParts);
        m_bootParts->replace(m_library.bootParts, tr("Restore Default Boots"));
        m_catalog->reload();
        updateInventorySummary();
    });
    connect(m_types, &QListWidget::currentRowChanged, this, [this](int row) {
        QString error;
        if (m_currentType >= 0 && !storeType(m_currentType, &error))
            QMessageBox::warning(this, tr("Parts Library"), error);
        showType(row);
    });
    connect(addType, &QPushButton::clicked, this, [this] {
        QString error;
        if (m_currentType >= 0 && !storeType(m_currentType, &error)) {
            QMessageBox::warning(this, tr("Parts Library"), error);
            return;
        }
        m_library.wireTypes.push_back(WireType{newId(), tr("New wire type"), {}, false, {}});
        m_currentType = -1;
        loadTypes();
        m_types->setCurrentRow(m_types->count() - 1);
        m_typeName->setFocus();
        m_typeName->selectAll();
    });
    connect(removeType, &QPushButton::clicked, this, [this] {
        const int row = m_types->currentRow();
        if (row < 0)
            return;
        m_library.wireTypes.erase(m_library.wireTypes.begin() + row);
        m_currentType = -1;
        loadTypes();
    });
    connect(addOd, &QPushButton::clicked, this, [this] {
        if (m_currentType >= 0)
            addOdRow(WireOuterDiameter{Gauge{18, GaugeSystem::Awg}, 0.0});
    });
    connect(removeOd, &QPushButton::clicked, this, [this] {
        if (m_ods->currentRow() >= 0)
            m_ods->removeRow(m_ods->currentRow());
    });
    connect(addSleeving, &QPushButton::clicked, this, [this] {
        addSleevingRow(Sleeving{newId(), tr("New sleeving"), SleevingKind::Braided, {}, 0.0, std::nullopt, false, {}});
        m_sleevings->scrollToBottom();
    });
    connect(removeSleeving, &QPushButton::clicked, this, [this] {
        if (m_sleevings->currentRow() >= 0)
            m_sleevings->removeRow(m_sleevings->currentRow());
    });

    loadTypes();
    loadSleevings();
    m_connectorParts->load(m_library.connectorParts);
    m_pinParts->load(m_library.pinParts);
    m_catalog->reload();
    m_devices->setLibrary(m_library);
    connect(m_catalog,&CatalogPage::placementRequested,this,&LibraryDialog::requestPlacement);
    connect(m_devices,&DeviceBrowser::placementRequested,this,&LibraryDialog::requestPlacement);
    updateInventorySummary();
    restoreGeometry(QSettings().value(QStringLiteral("catalog/dialogGeometry")).toByteArray());
}

void LibraryDialog::requestPlacement(const CatalogPlacementRequest &request)
{
    if(!collectCatalog())return;
    if(m_library!=m_savedLibrary&&QMessageBox::question(this,tr("Pending library edits"),
        tr("Save the pending library edits before placing this selection?"),QMessageBox::Save|QMessageBox::Cancel,
        QMessageBox::Cancel)!=QMessageBox::Save)return;
    m_pendingPlacement=request;done(PlacementResult);
}

std::optional<CatalogPlacementRequest> LibraryDialog::takePlacementRequest()
{
    auto request=std::move(m_pendingPlacement);m_pendingPlacement.reset();return request;
}

void LibraryDialog::done(int result)
{
    QSettings().setValue(QStringLiteral("catalog/dialogGeometry"), saveGeometry());
    QDialog::done(result);
}

bool LibraryDialog::importPartsCsv(const QByteArray &data, QString *summary)
{
    const io::PartsCsv parts = io::readPartsCsv(data);
    if (parts.connectorParts.empty() && parts.pinParts.empty() && parts.bootParts.empty()) {
        *summary = tr("No parts were imported.");
        if (!parts.problems.isEmpty())
            *summary += u'\n' + parts.problems.join(u'\n');
        return false;
    }
    // Take the pages' current edits first, so the import adds to them.
    QString error;
    if (!m_connectorParts->store(&m_library.connectorParts, &error)
        || !m_pinParts->store(&m_library.pinParts, &error)) {
        *summary = tr("Fix this before importing: %1").arg(error);
        return false;
    }
    int added = 0;
    int replaced = 0;
    m_library.bootParts = m_bootParts->parts();
    io::mergeImportedParts(m_library, parts, &added, &replaced);
    repairLegacyConnectorCavities(m_library, libraryStore::defaultLibrary());
    m_connectorParts->load(m_library.connectorParts);
    m_pinParts->load(m_library.pinParts);
    m_bootParts->replace(m_library.bootParts, tr("Import Boots"));
    updateInventorySummary();
    QStringList lines{tr("Imported %1 new parts and replaced %2 matching entries.").arg(added).arg(replaced)};
    if (!parts.problems.isEmpty()) {
        constexpr qsizetype kShown = 20;
        lines << tr("Skipped lines:");
        lines << parts.problems.mid(0, kShown);
        if (parts.problems.size() > kShown)
            lines << tr("...and %1 more.").arg(parts.problems.size() - kShown);
    }
    lines << tr("Click OK to keep the imported parts.");
    *summary = lines.join(u'\n');
    return true;
}

void LibraryDialog::importPartsCsvFile()
{
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Import Parts CSV"), QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
        tr("CSV files (*.csv);;All files (*)"));
    if (path.isEmpty())
        return;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, tr("Import Parts CSV"),
                             tr("Could not open %1: %2").arg(QDir::toNativeSeparators(path), file.errorString()));
        return;
    }
    m_catalog->reviewImport(file.readAll(), false, true);
}

void LibraryDialog::saveCsvTemplate()
{
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Save CSV Template"),
        QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(tr("parts-template.csv")),
        tr("CSV files (*.csv)"));
    if (path.isEmpty())
        return;
    QSaveFile file(path);
    const QByteArray data = io::partsCsvTemplate();
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        QMessageBox::warning(this, tr("Save CSV Template"),
                             tr("Could not save %1: %2").arg(QDir::toNativeSeparators(path), file.errorString()));
}

void LibraryDialog::exportBootsCsv()
{
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Export Boots CSV"),
        QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(tr("boots.csv")),
        tr("CSV files (*.csv)"));
    if (path.isEmpty())
        return;
    QSaveFile file(path);
    const QByteArray data = io::writeBootPartsCsv(m_bootParts->parts());
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        QMessageBox::warning(this, tr("Export Boots CSV"),
                             tr("Could not save %1: %2").arg(QDir::toNativeSeparators(path), file.errorString()));
}

void LibraryDialog::loadTypes()
{
    const QSignalBlocker blocker(m_types);
    m_types->clear();
    for (const WireType &t : m_library.wireTypes)
        m_types->addItem(t.approximate ? tr("%1 (approx.)").arg(t.name) : t.name);
    m_currentType = -1;
    if (!m_library.wireTypes.empty()) {
        m_types->setCurrentRow(0);
        showType(0);
    } else {
        showType(-1);
    }
}

void LibraryDialog::showType(int index)
{
    m_currentType = index;
    m_ods->setRowCount(0);
    const bool valid = index >= 0 && index < int(m_library.wireTypes.size());
    m_typeName->setEnabled(valid);
    m_ods->setEnabled(valid);
    if (!valid) {
        m_typeName->clear();
        return;
    }
    const WireType &t = m_library.wireTypes[size_t(index)];
    m_typeName->setText(t.name);
    for (const WireOuterDiameter &od : t.outerDiameters)
        addOdRow(od);
}

void LibraryDialog::addOdRow(const WireOuterDiameter &od)
{
    const int row = m_ods->rowCount();
    m_ods->insertRow(row);
    m_ods->setItem(row, OdGauge, new QTableWidgetItem(number(od.gauge.value)));
    m_ods->setCellWidget(row, OdSystem, systemCombo(od.gauge.system));
    m_ods->setItem(row, OdValue, new QTableWidgetItem(od.odMm > 0 ? number(od.odMm) : QString()));
}

bool LibraryDialog::storeType(int index, QString *error)
{
    if (index < 0 || index >= int(m_library.wireTypes.size()))
        return true;
    WireType &t = m_library.wireTypes[size_t(index)];
    WireType updated = t;
    updated.name = m_typeName->text().trimmed();
    if (updated.name.isEmpty()) {
        *error = tr("A wire type needs a name.");
        return false;
    }
    updated.outerDiameters.clear();
    for (int row = 0; row < m_ods->rowCount(); ++row) {
        const auto gauge = parseNumber(m_ods->item(row, OdGauge) ? m_ods->item(row, OdGauge)->text() : QString());
        const auto od = parseNumber(m_ods->item(row, OdValue) ? m_ods->item(row, OdValue)->text() : QString());
        if (!gauge || !od || *od <= 0 || *gauge < 0) {
            *error = tr("%1, row %2: enter a gauge and a positive outer diameter.").arg(updated.name).arg(row + 1);
            return false;
        }
        const auto *system = static_cast<QComboBox *>(m_ods->cellWidget(row, OdSystem));
        updated.outerDiameters.push_back(
            WireOuterDiameter{Gauge{*gauge, GaugeSystem(system->currentData().toInt())}, *od});
    }
    t = updated;
    return true;
}

void LibraryDialog::loadSleevings()
{
    m_sleevings->setRowCount(0);
    for (const Sleeving &s : m_library.sleevings)
        addSleevingRow(s);
}

void LibraryDialog::addSleevingRow(const Sleeving &s)
{
    const int row = m_sleevings->rowCount();
    m_sleevings->insertRow(row);
    auto *family = new QTableWidgetItem(s.family);
    family->setData(Qt::UserRole, s.id);
    m_sleevings->setItem(row, SlFamily, family);
    m_sleevings->setCellWidget(row, SlKind, kindCombo(s.kind));
    m_sleevings->setItem(row, SlSize, new QTableWidgetItem(s.sizeLabel));
    m_sleevings->setItem(row, SlInside, new QTableWidgetItem(s.innerDiameterMm > 0 ? number(s.innerDiameterMm) : QString()));
    m_sleevings->setItem(row, SlRecovered,
                         new QTableWidgetItem(s.recoveredDiameterMm ? number(*s.recoveredDiameterMm) : QString()));
    auto *approx = new QTableWidgetItem(s.approximate ? tr("approx.") : QString());
    approx->setFlags(Qt::ItemIsEnabled);
    m_sleevings->setItem(row, SlApprox, approx);
}

bool LibraryDialog::storeSleevings(QString *error)
{
    std::vector<Sleeving> sleevings;
    for (int row = 0; row < m_sleevings->rowCount(); ++row) {
        auto text = [&](int column) { return m_sleevings->item(row, column) ? m_sleevings->item(row, column)->text().trimmed() : QString(); };
        Sleeving s;
        s.id = m_sleevings->item(row, SlFamily)->data(Qt::UserRole).toString();
        if (const Sleeving *old = m_library.sleeving(s.id)) {
            s.extra = old->extra;
            s.approximate = old->approximate;
        }
        s.family = text(SlFamily);
        s.kind = SleevingKind(static_cast<QComboBox *>(m_sleevings->cellWidget(row, SlKind))->currentData().toInt());
        s.sizeLabel = text(SlSize);
        const auto inside = parseNumber(text(SlInside));
        if (s.family.isEmpty() || !inside || *inside <= 0) {
            *error = tr("Sleeving row %1: enter a type and a positive inside diameter.").arg(row + 1);
            return false;
        }
        s.innerDiameterMm = *inside;
        if (!text(SlRecovered).isEmpty()) {
            const auto recovered = parseNumber(text(SlRecovered));
            if (!recovered || *recovered <= 0) {
                *error = tr("Sleeving row %1: the recovered diameter must be a positive number.").arg(row + 1);
                return false;
            }
            s.recoveredDiameterMm = *recovered;
        }
        sleevings.push_back(s);
    }
    m_library.sleevings = std::move(sleevings);
    return true;
}

void LibraryDialog::accept()
{
    if (!collectCatalog())
        return;
    m_library.bootParts = m_bootParts->parts();
    QDialog::accept();
}

std::optional<Library> LibraryDialog::collectCatalog()
{
    QString error;
    if (!storeType(m_currentType, &error) || !storeSleevings(&error)
        || !m_connectorParts->store(&m_library.connectorParts, &error)
        || !m_pinParts->store(&m_library.pinParts, &error)) {
        QMessageBox::warning(this, tr("Parts Library"), error);
        return std::nullopt;
    }
    // Entries the user changed are theirs now: no longer approximate.
    for (WireType &t : m_library.wireTypes) {
        const WireType *old = m_original.wireType(t.id);
        if (old && (old->name != t.name || old->outerDiameters != t.outerDiameters))
            t.approximate = false;
    }
    for (Sleeving &s : m_library.sleevings) {
        const Sleeving *old = m_original.sleeving(s.id);
        if (!old)
            continue;
        Sleeving compare = *old;
        compare.approximate = s.approximate;
        if (compare != s)
            s.approximate = false;
    }
    // Connector parts are matched by part number: a renamed one counts as edited.
    for (ConnectorPart &p : m_library.connectorParts) {
        const ConnectorPart *old = m_original.connectorPart(p.partNumber);
        if (!old) {
            p.approximate = false;
            continue;
        }
        ConnectorPart compare = *old;
        compare.approximate = p.approximate;
        compare.extra = p.extra;
        if (compare != p)
            p.approximate = false;
    }
    for (PinPart &p : m_library.pinParts) {
        const PinPart *old = m_original.pinPart(p.kind, p.partNumber);
        if (!old) {
            p.approximate = false;
            continue;
        }
        PinPart compare = *old;
        compare.approximate = p.approximate;
        compare.extra = p.extra;
        if (compare != p)
            p.approximate = false;
    }
    m_library.bootParts = m_bootParts->parts();
    return m_library;
}

void LibraryDialog::replaceCatalog(const Library &library)
{
    // Imported data already carries its own provenance. Only subsequent edits
    // to the loaded native fields may change their approximate status.
    m_original = library;
    m_library = library;
    repairLegacyConnectorCavities(m_library, libraryStore::defaultLibrary());
    m_original = m_library;
    m_currentType = -1;
    loadTypes();
    loadSleevings();
    m_connectorParts->load(m_library.connectorParts);
    m_pinParts->load(m_library.pinParts);
    m_bootParts->replace(m_library.bootParts, tr("Update Catalog"));
    updateInventorySummary();
}

void LibraryDialog::updateInventorySummary()
{
    const auto factory = libraryStore::defaultLibrary();
    QSet<QString> installed, available;
    QHash<QString, QJsonObject> installedRecords;
    int conflicts = 0, repaired = 0, locked = 0, changed = 0;
    for (const auto &part : m_library.catalogParts) {
        const auto id = catalogReference(part);
        installed.insert(id);
        installedRecords[id] = part;
        if (part.value(u"verification").toString() == u"conflict") ++conflicts;
        if (part.value(u"locked").toBool()) ++locked;
    }
    for (const auto &part : factory.catalogParts) {
        const auto id = catalogReference(part);
        available.insert(id);
        if (installedRecords.contains(id) && installedRecords.value(id) != part) ++changed;
    }
    int missing = 0, custom = 0;
    for (const auto &ref : available) if (!installed.contains(ref)) ++missing;
    for (const auto &ref : installed) if (!available.contains(ref)) ++custom;
    for (const auto &part : m_library.connectorParts) if (part.extra.contains(u"cavityCountMigration")) ++repaired;
    auto effective = m_library;
    addCatalogSelectorParts(effective);
    const auto uniqueResults = io::catalog::presentation(m_library).rows.size();
    const auto native = m_library.connectorParts.size() + m_library.pinParts.size() + m_library.bootParts.size()
        + m_library.wireTypes.size() + m_library.sleevings.size();
    m_inventorySummary->setText(tr("Installed catalog: %1 distinct articles (%2 custom, %3 conflicts, %4 locked). Native records: %5 (%6 housings). "
        "Effective housing choices: %7. Bundled catalog: %8 articles, %9 missing, %10 differing records for review. Supplier references: %11. "
        "Legacy cavity repairs: %12 (saved only when you accept the library). Unique catalog search rows: %13.")
        .arg(installed.size()).arg(custom).arg(conflicts).arg(locked).arg(native).arg(m_library.connectorParts.size())
        .arg(std::count_if(effective.connectorParts.begin(), effective.connectorParts.end(), [](const ConnectorPart &part) {
            return validCavityLabels(part.cavityLabels) && !part.extra.value(u"cavityDefinitionConflict").toBool();
        })).arg(available.size()).arg(missing).arg(changed).arg(libraryStore::bundledSupplierReferences().size()).arg(repaired).arg(uniqueResults));
}

} // namespace tbh::app
