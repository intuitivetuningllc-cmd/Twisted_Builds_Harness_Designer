// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/LibraryDialog.h"

#include "LibraryStore.h"
#include "io/PartsCsv.h"
#include "io/CatalogCsv.h"
#include "io/Interchange.h"
#include "io/Review151.h"
#include "model/Library.h"
#include "model/ConnectorCatalog.h"
#include "ui/BootPartsPage.h"
#include "ui/CatalogPage.h"
#include "ui/AmperageDialog.h"
#include <QCollator>
#include "ui/LibraryPartsPages.h"

#include <QComboBox>
#include <QGridLayout>
#include <QSettings>
#include <QTabBar>
#include <QTimer>
#include <QJsonDocument>
#include <QJsonArray>
#include <QRegularExpression>
#include <cmath>
#include <QTextBrowser>
#include <QUuid>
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
#include <QMenu>
#include <QPushButton>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <functional>

namespace tbh::app {

namespace {

class CategoryBar final : public QTabBar
{
public:
    explicit CategoryBar(QWidget *parent) : QTabBar(parent) {}
    std::function<void()> changed;
protected:
    void tabLayoutChange() override
    {
        if (changed) changed();
    }
};

class CategoryTabs final : public QTabWidget
{
public:
    explicit CategoryTabs(QWidget *parent) : QTabWidget(parent)
    {
        auto *bar = new CategoryBar(this);
        setTabBar(bar);
        // Only the visible category buttons should be tab stops. The hidden
        // bar must not intercept Tab from the last control on a page.
        bar->setFocusPolicy(Qt::NoFocus);
        setFocusPolicy(Qt::NoFocus);
        bar->hide();
        bar->changed = [this] { scheduleOrder(); };
        connect(this,&QTabWidget::currentChanged,this,[this] { updateButtons(); });
    }

    void updateButtons()
    {
        if (!currentWidget()) return;
        for (auto *button : buttons)
            button->setChecked(button->property("categoryId") == currentWidget()->property("categoryId"));
    }

    QGridLayout *strip = new QGridLayout;

    // Library interchange can name additional views of registered categories.
    // Keep the article registry and Full Catalog inventory independent of the views.
    void loadViews(const Library &library)
    {
        using namespace Qt::StringLiterals;
        const auto previous = currentWidget()->property("categoryId").toString();
        for (int i = count()-1; i >= 0; --i) {
            auto *page = widget(i);
            if (!page->property("viewCategory").isValid()) continue;
            if (page == currentWidget()) setCurrentIndex(0);
            removeTab(i);
            page->deleteLater();
        }

        QSet<QString> categories, ids;
        for (const auto &type : io::catalog::types())
            categories.insert(QString::fromLatin1(type.category));
        static const QRegularExpression validId(u"^[A-Za-z0-9_-]{1,48}$"_s);
        for (const auto &entry : library.libraryExtra.value(u"catalogCategoryViews151").toArray()) {
            const auto view = entry.toObject();
            const auto key = view.value(u"id").toString();
            const auto category = view.value(u"category").toString();
            const auto title = view.value(u"title").toString().trimmed();
            auto caption = title;
            caption.remove(u'&');
            caption = caption.trimmed();
            if (!validId.match(key).hasMatch() || ids.contains(key) || !categories.contains(category)
                || title.isEmpty() || title.size() > 64 || title.contains(u'\n') || title.contains(u'\r')
                || caption.isEmpty() || caption.compare(tr("Full Catalog"), Qt::CaseInsensitive) == 0)
                continue;
            ids.insert(key);
            auto *page = new QWidget(this);
            auto *layout = new QVBoxLayout(page);
            layout->setContentsMargins(0,0,0,0);
            page->setProperty("categoryId",u"view-"_s + key);
            page->setProperty("viewCategory",category);
            addTab(page,title);
        }
        orderCategories();
        for (int i = 0; i < count(); ++i)
            if (widget(i)->property("categoryId").toString() == previous) setCurrentIndex(i);
    }

    void orderCategories()
    {
        QCollator collator;
        collator.setCaseSensitivity(Qt::CaseInsensitive);
        const auto caption = [this](int i) { return tabText(i).remove(u'&').trimmed().toCaseFolded(); };
        const auto id = [this](int i) { return widget(i)->property("categoryId").toString(); };
        const QSignalBlocker blocker(this);
        for (int i=1;i<count();++i) {
            for (int pos=i;pos>0;--pos) {
                if (id(pos-1) == u"catalog") break;
                if (id(pos) == u"catalog") {
                    tabBar()->moveTab(pos,pos-1);
                    continue;
                }
                const int result = collator.compare(caption(pos),caption(pos-1));
                if (result > 0 || (result == 0 && id(pos) >= id(pos-1))) break;
                tabBar()->moveTab(pos,pos-1);
            }
        }
        QHash<QString,QPushButton *> existing;
        for (auto *button : buttons)
            existing.insert(button->property("categoryId").toString(),qobject_cast<QPushButton *>(button));
        for (int i=0;i<count();++i) {
            if (id(i).isEmpty()) continue;
            auto *button = existing.take(id(i));
            if (!button) {
                button = new QPushButton(parentWidget());
                button->setCheckable(true);
                button->setAutoDefault(false);
                button->setProperty("categoryId",id(i));
                buttons.append(button);
                connect(button,&QPushButton::clicked,this,[this,button] {
                    for (int i=0;i<count();++i)
                        if (widget(i)->property("categoryId") == button->property("categoryId")) setCurrentIndex(i);
                    updateButtons();
                });
            }
            const auto label = tabText(i);
            // A leading accelerator belongs to the caption, while the separated
            // ampersands in names such as Wires & Cables are literal.
            auto text = label;
            text.replace(QStringLiteral(" & "),QStringLiteral(" && "));
            if (button->text() != text) {
                button->setText(text);
                button->setAccessibleName(label.startsWith(u'&') ? label.mid(1) : label);
                button->setToolTip(label);
            }
            button->setChecked(widget(i)==currentWidget());
            if (strip->itemAtPosition(i/4,i%4) != nullptr && strip->itemAtPosition(i/4,i%4)->widget()==button) continue;
            strip->removeWidget(button);
            strip->addWidget(button,i/4,i%4);
        }
        // Keep focus traversal in the visible order even after a dynamic tab moves.
        QPushButton *previous = nullptr;
        for (int i=0;i<count();++i) {
            auto *item = strip->itemAtPosition(i/4,i%4);
            auto *button = item ? qobject_cast<QPushButton *>(item->widget()) : nullptr;
            if (!button) continue;
            if (previous) QWidget::setTabOrder(previous,button);
            previous = button;
        }
        for (auto *button : existing) {
            buttons.removeOne(button);
            strip->removeWidget(button);
            button->deleteLater();
        }
    }

protected:
    void tabInserted(int) override { scheduleOrder(); }
    void tabRemoved(int) override { scheduleOrder(); }
    void showEvent(QShowEvent *event) override
    {
        orderCategories();
        QTabWidget::showEvent(event);
    }

private:
    void scheduleOrder()
    {
        if (pending) return;
        pending = true;
        QTimer::singleShot(0,this,[this] { pending = false; orderCategories(); });
    }
    QList<QPushButton *> buttons;
    bool pending = false;
};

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
    , m_sensors(new SensorBrowser(library, this))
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

    auto *tabs = new CategoryTabs(this);
    tabs->setObjectName(QStringLiteral("partsCategoryTabs"));
    QHash<QString, QWidget *> catalogHosts;
    QStringList categories;
    auto addCategory = [&](const QString &title, const QString &category, QWidget *legacy = nullptr) {
        auto *host = new QWidget(tabs);
        auto *column = new QVBoxLayout(host);
        column->setContentsMargins(0, 0, 0, 0);
        catalogHosts.insert(category.isEmpty() ? QStringLiteral("catalog") : category,host);
        categories.append(category);
        if (legacy) {
            auto *group = new QTabWidget(tabs);
            group->addTab(host, tr("Catalog records"));
            group->addTab(legacy, tr("Legacy editor"));
            return tabs->addTab(group, title);
        }
        return tabs->addTab(host, title);
    };
    addCategory(tr("Full Catalog"), {});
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
                categories << QStringLiteral("devices-sets");
            }
        }
    }
    tabs->addTab(m_sensors,tr("Sensors"));
    categories << QStringLiteral("sensors");
    for (int i = 0; i < tabs->count(); ++i)
        tabs->widget(i)->setProperty("categoryId",categories[i].isEmpty() ? QStringLiteral("catalog") : categories[i]);
    tabs->loadViews(m_library);
    for (int i=0;i<tabs->count();++i)
        if (tabs->widget(i)->property("categoryId").toString()==u"catalog") tabs->setCurrentIndex(i);
    connect(m_catalog, &CatalogPage::deviceReferenceRequested, this, [this,tabs](const QString &id,const QString &port,bool mate) {
        tabs->setCurrentWidget(m_devices);
        m_devices->showDevice(id,port,mate);
    });
    connect(m_catalog, &CatalogPage::sensorReferenceRequested, this, [this,tabs](const QString &id) {
        tabs->setCurrentWidget(m_sensors);
        m_sensors->showSensor(id);
    });
    catalogHosts.value(QStringLiteral("catalog"))->layout()->addWidget(m_catalog);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel
                                             | QDialogButtonBox::RestoreDefaults,
                                         this);
    auto *importCsv = new QPushButton(tr("Import Legacy CSV…"), this);
    auto *recover = new QPushButton(tr("Recover Library…"), this);
    auto *exchange = new QPushButton(tr("Interchange"),this);
    auto *menu = new QMenu(exchange);
    exchange->setMenu(menu);
    menu->addAction(tr("Export library (schema 3)…"),this,[this] {
        const auto current = collectCatalog();
        if (!current) return;
        const auto path = QFileDialog::getSaveFileName(this,tr("Export library"),QStringLiteral("library-v3.json"),tr("JSON files (*.json)"));
        if (path.isEmpty()) return;
        QString error;
        if (!io::interchange::write(path,io::interchange::exportLibrary(*current),&error))
            QMessageBox::warning(this,tr("Export library"),error);
    });
    menu->addAction(tr("Review library import (schema 3)…"),this,[this] {
        const auto path = QFileDialog::getOpenFileName(this,tr("Import library"),{},tr("JSON files (*.json)"));
        if (path.isEmpty()) return;
        QString error;
        const auto data = io::interchange::read(path,&error);
        auto incoming = error.isEmpty() ? io::interchange::importLibrary(data,&error) : std::nullopt;
        if (!incoming) {
            QMessageBox::warning(this,tr("Import library"),error);
            return;
        }
        const auto current = collectCatalog();
        if (!current || *current==*incoming) return;
        const auto message = tr("Incoming library has %1 catalog articles, %2 wire types and %3 legacy housings. "
                                "Review individual catalog changes or explicitly replace the entire library. "
                                "The current file is backed up when you save.")
            .arg(incoming->catalogParts.size()).arg(incoming->wireTypes.size()).arg(incoming->connectorParts.size());
        QMessageBox review(QMessageBox::Question,tr("Review interchange"),message,QMessageBox::Cancel,this);
        auto *merge = review.addButton(tr("Review catalog changes"),QMessageBox::ActionRole);
        auto *replace = review.addButton(tr("Replace library"),QMessageBox::DestructiveRole);
        review.setDefaultButton(QMessageBox::Cancel);
        review.exec();
        if (review.clickedButton()==merge) m_catalog->reviewImport(io::catalog::exportCsv(*incoming));
        if (review.clickedButton()==replace) {
            const auto locked = std::any_of(current->catalogParts.begin(),current->catalogParts.end(),[&](const auto &record) {
                return record.value(u"locked").toBool()
                    && std::find(incoming->catalogParts.begin(),incoming->catalogParts.end(),record)==incoming->catalogParts.end();
            });
            if (locked) {
                QMessageBox::warning(this,tr("Review interchange"),tr("A locked article differs. Review individual changes."));
                return;
            }
            const auto incomingSensors = incoming->libraryExtra.value(u"sensorRecords").toArray();
            for (const auto &record : current->libraryExtra.value(u"sensorRecords").toArray()) {
                if (record.toObject().value(u"locked").toBool() && !incomingSensors.contains(record)) {
                    QMessageBox::warning(this,tr("Review interchange"),tr("A locked sensor differs. Review individual changes."));
                    return;
                }
            }
            replaceCatalog(*incoming);
            m_catalog->reload();
        }
    });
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
        const auto category = tabs->currentWidget()->property("categoryId").toString();
        exportBoots->setVisible(category == u"boots-backshells");
        if(tabs->currentWidget()==m_devices){m_devices->setLibrary(m_library);return;}
        if(tabs->currentWidget()==m_sensors){m_sensors->setLibrary(m_library);return;}
        const auto view = tabs->currentWidget()->property("viewCategory").toString();
        auto *host = view.isEmpty() ? catalogHosts.value(category) : tabs->currentWidget();
        if (!host) return;
        host->layout()->addWidget(m_catalog);
        const auto filter = category == u"catalog" ? QString() : category;
        m_catalog->restrictToCategory(view.isEmpty() ? filter : view,category);
        m_catalog->reload();
        m_catalog->show();
    });

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(notice);
    m_inventorySummary->setWordWrap(true);
    m_inventorySummary->setAccessibleName(tr("Library inventory and updates"));
    layout->addWidget(m_inventorySummary);
    layout->addLayout(tabs->strip);
    layout->addWidget(tabs, 1);
    auto *bottom = new QHBoxLayout;
    bottom->addWidget(importCsv);
    bottom->addWidget(recover);
    bottom->addWidget(exchange);
    auto *reviews = new QPushButton(tr("Evidence and sensors"),this);
    auto *reviewMenu = new QMenu(reviews);
    reviews->setMenu(reviewMenu);
    reviewMenu->addAction(tr("Review selected evidence…"),this,[this,tabs] {
        reviewSupplement(tabs->currentWidget()==m_sensors,tabs->currentWidget()==m_devices);
    });
    reviewMenu->addAction(tr("Review contact and material evidence…"),this,&LibraryDialog::reviewCarryover);
    reviewMenu->addAction(tr("Add custom sensor…"),this,[this,tabs] {
        tabs->setCurrentWidget(m_sensors);
        editCustomSensor(true);
    });
    reviewMenu->addAction(tr("Edit selected custom sensor…"),this,[this] { editCustomSensor(false); });
    reviewMenu->addAction(tr("Resolve sensor conflicts…"),this,&LibraryDialog::resolveSensorConflicts);
    bottom->addWidget(reviews);
    bottom->addWidget(csvTemplate);
    bottom->addWidget(exportBoots);
    bottom->addWidget(buttons, 1);
    layout->addLayout(bottom);

    connect(buttons, &QDialogButtonBox::accepted, this, &LibraryDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, this, [this,tabs] {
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
        const auto prior = m_library.libraryExtra;
        m_library = baseline;
        for (const auto key : {QStringLiteral("sensorRecords"),QStringLiteral("legacySensorSnapshots"),
                               QStringLiteral("sensorDecisions151"),QStringLiteral("sensorPreferred151")})
            if (prior.contains(key)) m_library.libraryExtra[key]=prior.value(key);
        m_original = m_library; // restored entries stay marked approximate
        m_currentType = -1;
        loadTypes();
        loadSleevings();
        m_connectorParts->load(m_library.connectorParts);
        m_pinParts->load(m_library.pinParts);
        m_bootParts->replace(m_library.bootParts, tr("Restore Default Boots"));
        tabs->loadViews(m_library);
        m_sensors->setLibrary(m_library);
        m_devices->setLibrary(m_library);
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
    QSettings settings;
    auto previous = settings.value(QStringLiteral("catalog/categoryId")).toString();
    if (previous.isEmpty())
        previous = settings.value(QStringLiteral("catalog/categoryIndex"),
                                  settings.value(QStringLiteral("catalog/tabIndex"))).toString();
    bool numeric = false;
    const int oldIndex = previous.toInt(&numeric);
    if (numeric) {
        // The original indices refer to the insertion order, before sorting.
        previous = categories.value(oldIndex);
        if (previous.isEmpty()) previous = QStringLiteral("catalog");
        settings.setValue(QStringLiteral("catalog/categoryId"),previous);
    }
    if (!previous.isEmpty())
        for (int i = 0; i < tabs->count(); ++i)
            if (tabs->widget(i)->property("categoryId").toString() == previous) tabs->setCurrentIndex(i);
    m_sensors->restoreView();
    m_devices->restoreView();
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
    m_catalog->saveView();
    m_devices->saveView();
    m_sensors->saveView();
    QSettings().setValue(QStringLiteral("catalog/dialogGeometry"), saveGeometry());
    if (auto *tabs = findChild<QTabWidget *>(QStringLiteral("partsCategoryTabs")); tabs && tabs->currentWidget())
        QSettings().setValue(QStringLiteral("catalog/categoryId"), tabs->currentWidget()->property("categoryId"));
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

void LibraryDialog::editCustomSensor(bool create)
{
    QJsonObject original;
    if (!create) {
        const auto records=m_library.libraryExtra.value(u"sensorRecords").toArray();
        for (const auto &item : records) {
            const auto saved=item.toObject();
            if (saved.value(u"id").toString()==m_sensors->selectedId() && saved.value(u"origin").toString()==u"user")
                original=saved;
        }
        if (original.isEmpty() || original.value(u"locked").toBool()) {
            QMessageBox::information(this,tr("Edit sensor"),tr("Select an editable custom sensor in the Sensors category."));
            return;
        }
    }
    QDialog dialog(this);
    dialog.setWindowTitle(create ? tr("Add custom sensor") : tr("Edit custom sensor"));
    dialog.resize(550,470);
    auto *form=new QFormLayout(&dialog);
    const std::vector<std::pair<QString,QString>> fields{
        {QStringLiteral("brand"),tr("Manufacturer")},{QStringLiteral("part"),tr("Full order code")},
        {QStringLiteral("kind"),tr("Sensor type")},{QStringLiteral("measurement_range"),tr("Range and units")},
        {QStringLiteral("mount_or_thread"),tr("Mounting and thread")},{QStringLiteral("termination"),tr("Factory interface")},
        {QStringLiteral("mate"),tr("Mate")},{QStringLiteral("source"),tr("Source or measurement reference")},
        {QStringLiteral("ownerMinV"),tr("Minimum supply (V)")},{QStringLiteral("ownerMaxV"),tr("Maximum supply (V)")},
        {QStringLiteral("ownerMaximumMa"),tr("Operating maximum (mA)")}};
    std::vector<QLineEdit *> edits;
    for (const auto &[key,label] : fields) {
        auto *edit=new QLineEdit(original.value(key).toVariant().toString(),&dialog);
        edit->setAccessibleName(label);
        edits.push_back(edit);
        form->addRow(label,edit);
    }
    QStringList aliases;
    for (const auto &value : original.value(u"aliases").toArray()) aliases << value.toString();
    auto *alias=new QLineEdit(aliases.join(QStringLiteral(", ")),&dialog);
    form->addRow(tr("Aliases (comma separated)"),alias);
    QStringList terminals;
    for (const auto &value : original.value(u"SensorTerminals").toArray()) {
        const auto pin=value.toObject();
        terminals << pin.value(u"terminal_or_wire").toString()+u'='+pin.value(u"function").toString();
    }
    auto *leads=new QLineEdit(terminals.join(QStringLiteral(", ")),&dialog);
    leads->setPlaceholderText(tr("brown=power, blue=return, black=signal"));
    form->addRow(tr("Terminal or wire assignments"),leads);
    auto *notes=new QLineEdit(original.value(u"notes").toString(),&dialog);
    form->addRow(tr("Notes"),notes);
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);
    form->addRow(buttons);
    connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    while (dialog.exec()==QDialog::Accepted) {
        auto record=original;
        if (create) record[u"id"]=QStringLiteral("user-")+QUuid::createUuid().toString(QUuid::WithoutBraces);
        bool valid=true;
        for (size_t i=0;i<fields.size();++i) {
            const auto key=fields[i].first;
            const auto value=edits[i]->text().trimmed();
            if (value.isEmpty()) record.remove(key);
            else if (key.startsWith(u"owner")) {
                bool ok=false;
                const auto n=QLocale().toDouble(value,&ok);
                valid &= ok && n>0 && std::isfinite(n);
                record[key]=n;
            } else record[key]=value;
        }
        record[u"notes"]=notes->text();
        QJsonArray pins;
        QSet<QString> labels;
        for (const auto &item : leads->text().split(u',',Qt::SkipEmptyParts)) {
            const auto pair=item.split(u'=');
            const auto label=pair.first().trimmed(), function=pair.last().trimmed();
            if (pair.size()!=2 || label.isEmpty() || function.isEmpty() || labels.contains(label)) {
                valid=false;
                break;
            }
            labels.insert(label);
            pins.append(QJsonObject{{QStringLiteral("terminal_or_wire"),label},{QStringLiteral("function"),function}});
        }
        if (leads->text()!=terminals.join(QStringLiteral(", "))) record[u"SensorTerminals"]=pins;
        QJsonArray names;
        for (const auto &name : alias->text().split(u',',Qt::SkipEmptyParts))
            if (!name.trimmed().isEmpty()) names.append(name.trimmed());
        record[u"aliases"]=names;
        if (record.contains(u"ownerMaximumMa"))
            valid &= record.value(u"ownerMinV").toDouble()>0
                && record.value(u"ownerMaxV").toDouble()>=record.value(u"ownerMinV").toDouble()
                && !record.value(u"source").toString().isEmpty();
        if (!valid || !io::review::saveCustomSensor(m_library,record,original)) {
            QMessageBox::warning(&dialog,tr("Custom sensor"),tr("Check the manufacturer, complete order, limits and source. Retired and locked identities are reserved."));
            continue;
        }
        m_sensors->setLibrary(m_library);
        m_sensors->select(record.value(u"id").toString());
        return;
    }
}

void LibraryDialog::resolveSensorConflicts()
{
    const auto pending=io::review::conflicts(m_library);
    if (pending.empty()) {
        QMessageBox::information(this,tr("Sensor conflicts"),tr("No unresolved sensor records."));
        return;
    }
    QStringList names;
    for (const auto &entry : pending)
        names << tr("%1 · %2 · %3").arg(entry.saved.value(u"brand").toString(),entry.saved.value(u"part").toString(),entry.reason);
    bool ok=false;
    const auto selected=QInputDialog::getItem(this,tr("Sensor conflicts"),tr("Select a conflict"),names,0,false,&ok);
    if (!ok) return;
    const auto &entry=pending[size_t(names.indexOf(selected))];
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Resolve sensor conflict"));
    dialog.resize(850,500);
    auto *layout=new QVBoxLayout(&dialog);
    auto *table=new QTableWidget(&dialog);
    table->setColumnCount(3);
    table->setHorizontalHeaderLabels({tr("Field"),tr("Saved"),tr("Reference")});
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    QStringList keys=entry.saved.keys()+entry.reference.keys();
    keys.removeDuplicates();
    keys.sort();
    table->setRowCount(int(keys.size()));
    for (int i=0;i<keys.size();++i) {
        table->setItem(i,0,new QTableWidgetItem(keys[i]));
        for (int j=0;j<2;++j) {
            const auto value=(j==0 ? entry.saved : entry.reference).value(keys[i]);
            const auto text=value.isUndefined() ? QString() : QString::fromUtf8(QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact));
            table->setItem(i,j+1,new QTableWidgetItem(text));
        }
    }
    layout->addWidget(table);
    auto *choice=new QComboBox(&dialog);
    choice->addItem(tr("Keep reference and archive saved record"),int(io::review::SensorDecision::KeepReference));
    choice->addItem(tr("Prefer local record"),int(io::review::SensorDecision::KeepLocal));
    choice->addItem(tr("Keep both under separate identities"),int(io::review::SensorDecision::KeepBoth));
    choice->setCurrentIndex(-1);
    layout->addWidget(choice);
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);
    layout->addWidget(buttons);
    connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    buttons->button(QDialogButtonBox::Ok)->setEnabled(false);
    connect(choice,&QComboBox::currentIndexChanged,&dialog,[buttons](int i){buttons->button(QDialogButtonBox::Ok)->setEnabled(i>=0);});
    if (dialog.exec()!=QDialog::Accepted) return;
    if (!io::review::resolveSensor(m_library,entry,io::review::SensorDecision(choice->currentData().toInt()))) {
        QMessageBox::warning(this,tr("Sensor conflicts"),tr("The record is locked, retired, incomplete or has changed."));
        return;
    }
    m_sensors->setLibrary(m_library);
}

void LibraryDialog::reviewSupplement(bool sensor,bool device)
{
    const auto selected=m_catalog->selectedArticle();
    auto section=sensor ? QStringLiteral("sensors") : selected.value(u"type").toString()==u"connector-boot"
        ? QStringLiteral("boots") : QStringLiteral("connectors");
    auto id=sensor ? m_sensors->selectedId() : catalogReference(selected);
    if (device) {
        section=QStringLiteral("ratings");
        const auto request=m_devices->selection();
        const auto selectedDevice=request.device ? request.device->id : QString{};
        const auto ratings=io::review::index().value(u"ratings").toObject();
        QStringList choices, keys;
        for (auto it=ratings.begin();it!=ratings.end();++it) {
            const auto value=it.value().toObject();
            if (!selectedDevice.isEmpty() && value.value(u"definition").toString()!=selectedDevice) continue;
            keys << it.key();
            choices << tr("%1 · %2 · %3 · %4").arg(value.value(u"definition").toString(),value.value(u"role").toString(),
                                                   value.value(u"label").toString(),value.value(u"function").toString());
        }
        if (choices.isEmpty()) {
            QMessageBox::information(this,tr("Review evidence"),tr("No exact terminal evidence for this device."));
            return;
        }
        bool ok=false;
        const auto text=QInputDialog::getItem(this,tr("Review pin evidence"),tr("Select terminal"),choices,0,false,&ok);
        if (!ok) return;
        id=keys.at(choices.indexOf(text));
    }
    reviewFields(section,id);
}

void LibraryDialog::reviewCarryover()
{
    const auto records=io::review::index().value(u"carryover").toObject();
    QDialog dialog(this);
    dialog.resize(1020,680);
    dialog.setWindowTitle(tr("Contact and material evidence"));
    auto *layout=new QVBoxLayout(&dialog);
    auto *search=new QLineEdit(&dialog);
    search->setPlaceholderText(tr("Search by article, maker, target, status or evidence ID"));
    auto *table=new QTableWidget(0,5,&dialog);
    table->setHorizontalHeaderLabels({tr("Evidence"),tr("Manufacturer"),tr("Article"),tr("Target"),tr("Status")});
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    auto *details=new QTextBrowser(&dialog);
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Close,&dialog);
    auto *review=buttons->addButton(tr("Review fields…"),QDialogButtonBox::ActionRole);
    layout->addWidget(search);
    layout->addWidget(table,2);
    layout->addWidget(details,1);
    layout->addWidget(buttons);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    const auto showRecord=[&](int row) {
        const auto id=row<0 ? QString() : table->item(row,0)->text();
        const auto record=records.value(id).toObject();
        const auto accepted=io::review::acceptedEvidence(m_library,u"carryover",id);
        const auto fields=io::review::evidenceFields(m_library,u"carryover",id);
        review->setEnabled(!fields.empty() && !fields.front().locked);
        QStringList lines;
        if (!record.isEmpty() && !record.contains(u"articleRef"))
            lines << tr("Review only. No exact stock article matches this manufacturer and order.");
        for (auto it=record.begin();it!=record.end();++it) {
            if (it.key()==u"articleRef") continue;
            const auto label=accepted.contains(it.key()) ? tr("Accepted · %1").arg(it.key()) : it.key();
            lines << label+QStringLiteral(" · ")+it.value().toString();
        }
        details->setPlainText(lines.join(u'\n'));
    };
    connect(table,&QTableWidget::currentCellChanged,&dialog,showRecord);
    connect(review,&QPushButton::clicked,&dialog,[&] {
        const auto row=table->currentRow();
        if (row<0) return;
        reviewFields(QStringLiteral("carryover"),table->item(row,0)->text());
        showRecord(row);
    });
    const auto filter=[&] {
        const auto text=search->text().trimmed();
        table->setRowCount(0);
        for (auto it=records.begin();it!=records.end();++it) {
            const auto r=it.value().toObject();
            const QStringList cells{it.key(),r.value(u"maker").toString(),r.value(u"article").toString(),
                                    r.value(u"target").toString(),r.value(u"status").toString()};
            if (!cells.join(u' ').contains(text,Qt::CaseInsensitive)) continue;
            const auto row=table->rowCount();
            table->insertRow(row);
            for (int col=0;col<cells.size();++col) table->setItem(row,col,new QTableWidgetItem(cells[col]));
        }
        if (table->rowCount()>0) table->setCurrentCell(0,0);
        else showRecord(-1);
    };
    connect(search,&QLineEdit::textChanged,&dialog,filter);
    search->setText(m_catalog->selectedArticle().value(u"partNumber").toString());
    if (search->text().isEmpty()) filter();
    dialog.exec();
}

void LibraryDialog::reviewFields(const QString &section,const QString &id)
{
    const auto fields=io::review::evidenceFields(m_library,section,id);
    if (fields.empty()) {
        QMessageBox::information(this,tr("Review evidence"),tr("Select an exact article with pending evidence."));
        return;
    }
    QDialog dialog(this);
    dialog.resize(970,540);
    dialog.setWindowTitle(tr("Review evidence · %1").arg(fields.front().part));
    auto *layout=new QVBoxLayout(&dialog);
    auto *table=new QTableWidget(int(fields.size()),3,&dialog);
    table->setHorizontalHeaderLabels({tr("Accept field"),tr("Current value"),tr("Incoming value")});
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    for (int i=0;i<int(fields.size());++i) {
        const auto &row=fields[size_t(i)];
        auto *item=new QTableWidgetItem(row.field);
        item->setCheckState(Qt::Unchecked);
        if (row.locked) item->setFlags(Qt::NoItemFlags);
        table->setItem(i,0,item);
        for (int column=1;column<=2;++column) {
            const auto value=column==1 ? row.existing : row.incoming;
            const auto text=value.isUndefined() ? QString() : QString::fromUtf8(QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact));
            table->setItem(i,column,new QTableWidgetItem(text));
        }
    }
    layout->addWidget(table);
    auto *preview=new QTextBrowser(&dialog);
    layout->addWidget(preview);
    connect(table,&QTableWidget::currentCellChanged,&dialog,[&](int i,int,int,int) {
        if (i<0) return;
        preview->setPlainText(fields[size_t(i)].source+u'\n'+table->item(i,2)->text());
    });
    table->setCurrentCell(0,0);
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);
    layout->addWidget(buttons);
    connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    if (dialog.exec()!=QDialog::Accepted) return;
    std::vector<io::review::EvidenceField> accepted;
    for (int i=0;i<int(fields.size());++i)
        if (table->item(i,0)->checkState()==Qt::Checked) accepted.push_back(fields[size_t(i)]);
    if (!io::review::acceptEvidence(m_library,accepted)) {
        QMessageBox::warning(this,tr("Review evidence"),tr("The evidence changed or the article is locked. Refresh and review again."));
        return;
    }
    m_sensors->setLibrary(m_library);
    m_devices->setLibrary(m_library);
    m_catalog->reload();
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
    if (auto *tabs = dynamic_cast<CategoryTabs *>(findChild<QTabWidget *>(QStringLiteral("partsCategoryTabs"))))
        tabs->loadViews(m_library);
    m_sensors->setLibrary(m_library);
    m_devices->setLibrary(m_library);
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
    const auto sensors=io::review::sensorSearch(m_library,{}).size();
    const auto devices=std::count_if(io::deviceDefinitions().begin(),io::deviceDefinitions().end(),
                                    [](const auto &device){return !device.legacyOnly;});
    const auto native = m_library.connectorParts.size() + m_library.pinParts.size() + m_library.bootParts.size()
        + m_library.wireTypes.size() + m_library.sleevings.size();
    m_inventorySummary->setText(tr("Installed catalog: %1 distinct articles (%2 custom, %3 conflicts, %4 locked). Native records: %5 (%6 housings). "
        "Effective housing choices: %7. Bundled catalog: %8 articles, %9 missing, %10 differing records for review. Supplier references: %11. "
        "Legacy cavity repairs: %12 (saved only when you accept the library). Full Catalog: %13 parts, %14 sensors, %15 devices.")
        .arg(installed.size()).arg(custom).arg(conflicts).arg(locked).arg(native).arg(m_library.connectorParts.size())
        .arg(std::count_if(effective.connectorParts.begin(), effective.connectorParts.end(), [](const ConnectorPart &part) {
            return validCavityLabels(part.cavityLabels) && !part.extra.value(u"cavityDefinitionConflict").toBool();
        })).arg(available.size()).arg(missing).arg(changed).arg(libraryStore::bundledSupplierReferences().size()).arg(repaired).arg(uniqueResults).arg(sensors).arg(devices));
}

} // namespace tbh::app
