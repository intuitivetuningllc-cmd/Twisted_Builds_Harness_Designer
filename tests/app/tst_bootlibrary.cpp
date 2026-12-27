// SPDX-License-Identifier: GPL-3.0-or-later
#include "../core/SampleHarness.h"
#include "Autosave.h"
#include "DevelopmentProfile.h"
#include "Preferences.h"
#include "ui/UnitsCombo.h"
#include "Document.h"
#include "SelectionModel.h"
#include "io/TbhFile.h"
#include "ui/properties/PropertiesPanel.h"
#include <QDockWidget>
#include "commands/EntityCommands.h"
#include "LibraryStore.h"
#include "io/PartsCsv.h"
#include "io/HarnessJson.h"
#include "io/CatalogCsv.h"
#include "model/Library.h"
#include "model/ConnectorCatalog.h"
#include "ui/BootPartsPage.h"
#include "ui/ConnectorPreview.h"
#include "ui/PinoutReference.h"
#include "ui/CatalogPage.h"
#include "ui/CatalogPhoto.h"
#include "ui/CatalogPicker.h"
#include "ui/LabelText.h"
#include "ui/Format.h"
#include "layout/LayoutItems.h"
#include "layout/LayoutView.h"
#include "layout/LayoutScene.h"
#include "ui/CatalogIllustration.h"
#include "ui/CatalogProductPicture.h"
#include "ui/LibraryDialog.h"
#include "ui/MainWindow.h"
#include "ui/ProblemsPanel.h"
#include "ui/ProtectionDialog.h"
#include "ui/properties/ConnectorPanel.h"
#include "ui/properties/CablePanel.h"
#include "ui/properties/HousingBootPanel.h"
#include "ui/properties/LayoutPanels.h"
#include "ui/properties/WirePanel.h"
#include "bom/BomView.h"
#include "bom/Bom.h"
#include "bom/BomCsv.h"
#include "calc/Protection.h"
#include "calc/Bundle.h"
#include "calc/PartFit.h"
#include "calc/LabelFit.h"
#include "calc/WireLength.h"
#include "print/PdfExport.h"

#include <QAction>
#include <QApplication>
#include <QAbstractItemView>
#include <QTextCursor>
#include <QAbstractButton>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QCryptographicHash>
#include <QPalette>
#include <QCompleter>
#include <QInputDialog>
#include <QListWidget>
#include <QDoubleSpinBox>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileDialog>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QJsonDocument>
#include <QImage>
#include <QHeaderView>
#include <QFont>
#include <QFontMetrics>
#include <QFormLayout>
#include <QFontDatabase>
#include <QClipboard>
#include <QPainter>
#include <QTextDocument>
#include <QLineEdit>
#include <QLocale>
#include <QMap>
#include <QMessageBox>
#include <QMenu>
#include <QMenuBar>
#include <QLabel>
#include <QGraphicsView>
#include <QGraphicsItem>
#include <QGraphicsScene>
#include <QPushButton>
#include <QSettings>
#include <QScrollArea>
#include <QScrollBar>
#include <QScreen>
#include <QSet>
#include <QStandardPaths>
#include <QSplitter>
#include <QTableWidget>
#include <QTableView>
#include <QToolButton>
#include <QWindow>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBrowser>
#include <QDesktopServices>
#include <QTimer>
#include <QUuid>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

using namespace tbh;
using namespace tbh::app;
using namespace Qt::StringLiterals;

namespace {

constexpr auto review135Version = u"catalog-review-1-35-2026-12.1";
constexpr auto review136Version = u"catalog-review-1-36-2026-12.1";
constexpr int currentStockCount = 1992;
constexpr int additionsSince134 = 140;
constexpr int currentWireCount = 1031;

Library beforeFactoryPack(Library library, QStringView version)
{
    for (auto &part : library.catalogParts) {
        if (part.value(u"packVersion").toString() != version) continue;
        const auto history = libraryStore::factoryRecordHistory(part);
        const auto incoming = std::find(history.cbegin(), history.cend(), part);
        if (incoming != history.cbegin() && incoming != history.cend())
            part = *std::prev(incoming);
    }
    std::erase_if(library.catalogParts, [&](const auto &part) {
        return part.value(u"packVersion").toString() == version;
    });
    library.catalogVersions.removeAll(version.toString());
    return library;
}

Library beforeCatalogReview136()
{
    return beforeFactoryPack(libraryStore::defaultLibrary(), review136Version);
}

Library beforeCatalogReview135()
{
    return beforeFactoryPack(beforeCatalogReview136(), review135Version);
}

int pendingFactoryChanges(const Library &existing)
{
    const auto review = io::catalog::previewCsv(io::catalog::exportCsv(libraryStore::defaultLibrary()), existing);
    return int(std::count_if(review.rows.begin(), review.rows.end(), [](const auto &row) {
        return row.change == io::catalog::Change::Conflict;
    }));
}

Library beforeCatalogReview134()
{
    auto library = beforeCatalogReview135();
    const auto version = u"m22759-wire-designations-2026-12.1"_s;
    std::erase_if(library.catalogParts, [&](const auto &part) {
        return part.value(u"packVersion").toString() == version;
    });
    library.catalogVersions.removeAll(version);
    return library;
}

Library beforeCatalogReview133()
{
    auto library = beforeCatalogReview134();
    const QStringList versions{u"bmw-e30-connectors-2026-12.1"_s, u"verified-wires-cables-2026-12.1"_s};
    const auto corrected = std::find_if(library.catalogParts.begin(), library.catalogParts.end(), [](const auto &part) {
        return part.value(u"partNumber").toString() == u"2160313004";
    });
    if (corrected == library.catalogParts.end()) qFatal("Missing SPEC 55 wire");
    const auto history = libraryStore::factoryRecordHistory(*corrected);
    const auto predecessor = std::find_if(history.cbegin(), history.cend(), [](const auto &part) {
        return part.value(u"packVersion").toString() == u"reviewed-starter-2026-12.1";
    });
    if (predecessor == history.cend()) qFatal("Missing SPEC 55 wire predecessor");
    *corrected = *predecessor;
    std::erase_if(library.catalogParts, [&](const auto &part) {
        return versions.contains(part.value(u"packVersion").toString());
    });
    for (const auto &version : versions) library.catalogVersions.removeAll(version);
    return library;
}

Library beforeCatalogReview132()
{
    auto library = beforeCatalogReview133();
    const QStringList newVersions{u"souriau-8sta-2026-12.1"_s, u"autosport-review-2026-12.1"_s,
                                  u"te-cut-length-materials-2026-12.1"_s};
    std::erase_if(library.catalogParts, [&](const auto &part) {
        return newVersions.contains(part.value(u"packVersion").toString());
    });
    for (const auto &version : newVersions) library.catalogVersions.removeAll(version);
    return library;
}

// Reproduce the 622-record stock immediately before the 1.30 updates.
Library beforeCatalogReview130()
{
    auto library = beforeCatalogReview132();
    for (auto &part : library.catalogParts) {
        if (part.value(u"packVersion").toString() != u"dtm-product-references-2026-12.1") continue;
        const auto versions = libraryStore::factoryRecordHistory(part);
        const auto predecessor = part.value(u"partNumber").toString() == u"DTM04-4P"
            ? u"te-connectors-2026-12.2"_s : u"catalog-review-1-24-2026-12.1"_s;
        const auto old = std::find_if(versions.cbegin(), versions.cend(), [&](const auto &version) {
            return version.value(u"packVersion") == predecessor;
        });
        if (old == versions.cend()) qFatal("Missing stock 1.30 predecessor");
        part = *old;
    }
    for (const auto &version : {u"dtm-product-references-2026-12.1"_s, u"te-dtp-boots-2026-12.1"_s,
                                u"eaton-8sta-public-2026-12.1"_s, u"te-selector-boot-references-2026-12.1"_s,
                                u"te-superseal-flange-backshells-2026-12.1"_s, u"prowire-superseal-references-2026-12.1"_s,
                                u"deutsch-adapter-housings-and-rubber-boots-2026-12.1"_s}) {
        library.catalogVersions.removeAll(version);
        std::erase_if(library.catalogParts, [&](const auto &part) { return part.value(u"packVersion") == version; });
    }
    return library;
}

// Reproduce the 497-record stock catalog shipped in previews 1.28 and 1.29.
Library catalogReview129()
{
    auto library = beforeCatalogReview130();
    const auto version = u"amphenol-radlok-2026-12.1"_s;
    library.catalogVersions.removeAll(version);
    std::erase_if(library.catalogParts, [&](const auto &part) { return part.value(u"packVersion") == version; });
    return library;
}

Library catalogReview127()
{
    auto library = catalogReview129();
    const QStringList newVersions{u"dt-family-variants-and-locks-2026-12.1"_s,
                                  u"superseal-autosport-hdp20-2026-12.1"_s};
    for (const auto &version : newVersions) library.catalogVersions.removeAll(version);
    const auto originalPacks = QStringList{libraryStore::bundledCatalogPaths().at(2)}
        + libraryStore::bundledCatalogReview125Paths();
    for (const auto &path : originalPacks) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            qFatal("Missing 1.27 catalog fixture resource");
        const auto original = io::catalog::previewPack(file.readAll(), {});
        if (!original.error.isEmpty()) qFatal("Invalid 1.27 catalog fixture resource");
        for (auto &part : library.catalogParts) {
            if (!newVersions.contains(part.value(u"packVersion").toString())) continue;
            const auto id = io::catalog::identity(part);
            const auto match = std::find_if(original.rows.begin(), original.rows.end(), [&](const auto &row) {
                return io::catalog::identity(row.incoming) == id;
            });
            if (match != original.rows.end()) part = match->incoming;
        }
    }
    std::erase_if(library.catalogParts, [&](const auto &part) {
        return newVersions.contains(part.value(u"packVersion").toString());
    });
    return library;
}

Library catalogReview126()
{
    auto library = catalogReview127();
    const auto version = u"dtm-boot-options-2026-12.1"_s;
    library.catalogVersions.removeAll(version);
    std::erase_if(library.catalogParts, [&](const auto &part) { return part.value(u"packVersion") == version; });
    return library;
}

Library catalogReview124()
{
    Library library = catalogReview126();
    for (const auto &version : {u"hd30-hdp20-reviewed-2026-12.1"_s, u"solid-jiffy-ecumaster-reviewed-2026-12.1"_s}) {
        library.catalogVersions.removeAll(version);
        std::erase_if(library.catalogParts, [&](const auto &part) { return part.value(u"packVersion") == version; });
    }
    return library;
}

Library catalogReview123()
{
    Library library = catalogReview124();
    for (const auto &version : {u"catalog-review-1-24-2026-12.1"_s, u"lacing-materials-2026-12.1"_s,
                                u"te-dtm-12-key-d-2026-12.1"_s}) {
        library.catalogVersions.removeAll(version);
        std::erase_if(library.catalogParts, [&](const auto &part) { return part.value(u"packVersion") == version; });
    }
    const QSet<QString> restore{u"4-1437290-1"_s, u"4-1437290-0"_s, u"DTM04-12PD"_s,
        u"DTM06-12SD"_s, u"DTM06-4S"_s, u"0413-204-2005"_s};
    const auto base = libraryStore::bundledCatalogPaths();
    for (const auto &path : {base.at(2), base.at(4), libraryStore::bundledPro8UpdatePath()}) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            qFatal("Missing 1.23 catalog fixture resource");
        const auto pack = io::catalog::previewPack(file.readAll(), {});
        for (const auto &row : pack.rows) {
            if (!restore.contains(row.incoming.value(u"partNumber").toString()))
                continue;
            const auto id = io::catalog::identity(row.incoming);
            std::erase_if(library.catalogParts, [&](const auto &part) { return io::catalog::identity(part) == id; });
            library.catalogParts.push_back(row.incoming);
        }
    }
    return library;
}
BootPart testBoot()
{
    BootPart part;
    part.manufacturer = u"Test maker"_s;
    part.partNumber = u"TEST-1"_s;
    part.family = u"Series A"_s;
    part.openings = {{u"A"_s, {}, {}, {}}, {u"B"_s, {}, {}, {}}};
    return part;
}

template<typename Widget>
Widget *named(QWidget &parent, const QString &name)
{
    for (Widget *widget : parent.findChildren<Widget *>()) {
        if (widget->accessibleName() == name)
            return widget;
    }
    return nullptr;
}
QListWidget *results(CatalogPicker &picker)
{
    return named<QListWidget>(picker,u"Catalog choice results"_s);
}
QListWidgetItem *choiceItem(CatalogPicker &picker,const QString &id)
{
    auto *list=results(picker);
    if(!list)return nullptr;
    for(int i=0;i<list->count();++i)
        if(list->item(i)->data(Qt::UserRole).toString()==id)return list->item(i);
    return nullptr;
}
bool selectChoice(CatalogPicker &picker,const QString &id)
{
    auto *item=choiceItem(picker,id);
    if(!item)return false;
    results(picker)->setCurrentItem(item);
    QTest::keyClick(results(picker),Qt::Key_Return);
    return picker.canApply()&&picker.chosenId()==id;
}
bool chooseHousingField(QLineEdit *field,const QString &pn)
{
    auto *completer=field->completer();
    if(!completer)return false;
    auto *model=completer->model();
    for(int row=0;row<model->rowCount();++row){
        const auto index=model->index(row,0);
        if(index.data(Qt::UserRole).toString()==pn){
            emit completer->activated(index);
            return true;
        }
    }
    return false;
}
} // namespace

class CatalogLinkRecorder : public QObject
{
    Q_OBJECT
public:
    QList<QUrl> opened;
public slots:
    void open(const QUrl &url) { opened.append(url); }
};

class TestBootLibrary : public QObject
{
    Q_OBJECT

    QTemporaryDir m_settingsDirectory;

private slots:
    void initTestCase()
    {
        QVERIFY(m_settingsDirectory.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDirectory.path());
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(u"tbh-tests"_s);
        QCoreApplication::setApplicationName(QUuid::createUuid().toString(QUuid::WithoutBraces));
    }

    void developmentProfileUsesSeparatePaths()
    {
        const QString testOrganization = QCoreApplication::organizationName();
        const QString testName = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(u"Twisted Builds"_s);
        QCoreApplication::setApplicationName(u"Harness Designer"_s);
        const QString stableLibrary = libraryStore::userLibraryPath();
        const QString stableRecovery = Autosave::recoveryDirectory();
        const QString stableCache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        const QString stableSettings = QSettings().fileName();
        configureDevelopmentProfile();
        const QString devLibrary = libraryStore::userLibraryPath();
        const QString devRecovery = Autosave::recoveryDirectory();
        const QString devCache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        const QString devSettings = QSettings().fileName();
        // Write only under the disposable test identity.
        QCoreApplication::setOrganizationName(testOrganization);
        QCoreApplication::setApplicationName(testName);
        QVERIFY(devLibrary != stableLibrary);
        QVERIFY(devRecovery != stableRecovery);
        QVERIFY(devCache != stableCache);
        QVERIFY(devSettings != stableSettings);

        Library original;
        original.bootParts = {testBoot()};
        WireType wire;
        wire.id = u"legacy"_s;
        wire.name = u"Legacy wire"_s;
        original.wireTypes = {wire};
        QString error;
        QVERIFY2(libraryStore::saveUserLibrary(original, &error), qPrintable(error));
        const Library loaded = libraryStore::loadUserLibrary(&error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(loaded.bootParts == original.bootParts);
        QVERIFY(loaded.wireTypes == original.wireTypes);
        QVERIFY(QFile::remove(libraryStore::userLibraryPath()));
    }

    void failedSaveLeavesActiveCatalogAlone()
    {
        Theme theme;
        MainWindow window(&theme);
        auto *document = window.findChild<Document *>();
        QVERIFY(document);
        const Library before = document->model()->userLibrary();
        const QString libraryPath = libraryStore::userLibraryPath();
        // A directory at the destination makes the atomic replacement fail on every OS.
        QVERIFY(!QFile::exists(libraryPath));
        QVERIFY(QDir().mkpath(libraryPath));
        QAction *libraryAction = nullptr;
        for (auto *action : window.findChildren<QAction *>()) {
            if (action->text() == u"Parts &Library..."_s)
                libraryAction = action;
        }
        bool imported = false;
        bool warned = false;
        QTimer modalDriver;
        connect(&modalDriver, &QTimer::timeout, &window, [&] {
            auto *modal = QApplication::activeModalWidget();
            if (auto *dialog = qobject_cast<LibraryDialog *>(modal)) {
                QString summary;
                imported = dialog->importPartsCsv(io::writeBootPartsCsv({testBoot()}), &summary);
                dialog->accept();
            } else if (auto *warning = qobject_cast<QMessageBox *>(modal)) {
                warned = warning->text().contains(u"Could not save"_s);
                warning->accept();
            }
        });
        QVERIFY(libraryAction);
        modalDriver.start(10);
        libraryAction->trigger();
        modalDriver.stop();
        QVERIFY(QDir().rmdir(libraryPath));
        QVERIFY(imported);
        QVERIFY(warned);
        QVERIFY(document->model()->userLibrary() == before);
    }

    void catalogFiltersAndSourceDetails()
    {
        Library input;
        input.bootParts = {testBoot()};
        input.catalogParts.push_back({
            {u"schemaVersion"_s, 1}, {u"category"_s, u"sleeving"_s}, {u"type"_s, u"protective-sleeve"_s},
            {u"manufacturer"_s, u"Fixture manufacturer"_s}, {u"partNumber"_s, u"0007"_s},
            {u"verification"_s, u"source-backed"_s}, {u"serviceMinC"_s, -50}, {u"serviceMaxC"_s, 150},
            {u"applicationMinMm"_s, 3.3}, {u"applicationMaxMm"_s, 6.4},
            {u"sources"_s, QJsonArray{QJsonObject{{u"title"_s, u"Fixture drawing"_s},
                {u"revision"_s, u"B"_s}, {u"url"_s, u"https://example.com/drawing.pdf"_s}}}}
        });
        LibraryDialog dialog(input);
        auto *page = dialog.findChild<CatalogPage *>();
        QVERIFY(page);
        auto *table = named<QTableWidget>(*page, u"Catalog results"_s);
        auto *search = named<QLineEdit>(*page, u"Search parts and sources"_s);
        auto *temperature = named<QLineEdit>(*page, u"Service temperature includes (°C)"_s);
        auto *details = named<QTextBrowser>(*page, u"Catalog part details"_s);
        QVERIFY(table && search && temperature && details);
        QCOMPARE(table->rowCount(), 2);
        search->setText(u"Fixture drawing"_s);
        QCOMPARE(table->rowCount(), 1);
        temperature->setText(u"151"_s);
        QCOMPARE(table->rowCount(), 0);
        temperature->setText(u"150"_s);
        QCOMPARE(table->rowCount(), 1);
        table->selectRow(0);
        QVERIFY(details->toPlainText().contains(u"Fixture drawing"_s));
        QVERIFY(details->toHtml().contains(u"https://example.com/drawing.pdf"_s));
        QVERIFY(details->toPlainText().indexOf(u"Specifications"_s)
                < details->toPlainText().indexOf(u"Technical documentation"_s));
        QVERIFY(details->toPlainText().contains(u"6.4"_s));
        QVERIFY(!details->toPlainText().contains(u"6.4000000000000004"_s));
        QCOMPARE(table->item(0, 2)->text(), u"0007"_s);
        auto *tabs = dialog.findChild<QTabWidget *>();
        QVERIFY(tabs);
        QCOMPARE(tabs->count(), 14);
        QVERIFY(dialog.windowFlags().testFlag(Qt::WindowMaximizeButtonHint));
        QVERIFY(dialog.windowFlags().testFlag(Qt::WindowMinimizeButtonHint));
        int sleeveTab = -1;
        for (int i = 0; i < tabs->count(); ++i) {
            if (tabs->tabText(i) == u"Sleeving"_s)
                sleeveTab = i;
        }
        QVERIFY(sleeveTab >= 0);
        search->clear();
        temperature->clear();
        tabs->setCurrentIndex(sleeveTab);
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(table->item(0, 2)->text(), u"0007"_s);
        tabs->setCurrentIndex(0);
        QCOMPARE(table->rowCount(), 2);
    }

    void bundledCatalogAndExistingProfile()
    {
        const auto original = libraryStore::loadUserLibrary(nullptr);
        QCOMPARE(original.catalogParts.size(), size_t(currentStockCount));
        QCOMPARE(original.catalogVersions, (QStringList{u"nomex-2026-12.1"_s, u"te-components-2026-12.1"_s,
                                                        u"te-connectors-2026-12.2"_s, u"tesa-tape-2026-12.1"_s, u"hardware-2026-12.1"_s,
                                                        u"reviewed-starter-2026-12.1"_s, u"te-pro8-abc-termination-2026-12.1"_s, u"label-materials-2026-12.1"_s,u"dr25-2026-12.1"_s,u"dr25-expanded-2026-12.1"_s,
                                                        u"te-dtm-12-key-d-2026-12.1"_s, u"lacing-materials-2026-12.1"_s, u"catalog-review-1-24-2026-12.1"_s,
                                                        u"hd30-hdp20-reviewed-2026-12.1"_s, u"solid-jiffy-ecumaster-reviewed-2026-12.1"_s,
                                                        u"dtm-boot-options-2026-12.1"_s, u"dt-family-variants-and-locks-2026-12.1"_s,
                                                        u"superseal-autosport-hdp20-2026-12.1"_s,
                                                        u"amphenol-radlok-2026-12.1"_s, u"dtm-product-references-2026-12.1"_s,
                                                        u"te-dtp-boots-2026-12.1"_s, u"eaton-8sta-public-2026-12.1"_s, u"te-selector-boot-references-2026-12.1"_s,
                                u"te-superseal-flange-backshells-2026-12.1"_s, u"prowire-superseal-references-2026-12.1"_s,
                                u"deutsch-adapter-housings-and-rubber-boots-2026-12.1"_s, u"souriau-8sta-2026-12.1"_s,
                                u"autosport-review-2026-12.1"_s, u"te-cut-length-materials-2026-12.1"_s,
                                u"bmw-e30-connectors-2026-12.1"_s, u"verified-wires-cables-2026-12.1"_s,
                                u"m22759-wire-designations-2026-12.1"_s, QString(review135Version), QString(review136Version)}));
        const auto *dtm = documentedConnector(original, u"DEUTSCH"_s, u"DTM04-4P"_s);
        QVERIFY(dtm);
        const auto terminals = compatibleConnectorAccessories(original, *dtm, u"contact");
        QCOMPARE(terminals.size(), size_t(1));
        QCOMPARE(terminals.front()->value(u"partNumber").toString(), u"0460-202-2031"_s);
        const auto plugs = compatibleConnectorAccessories(original, *dtm, u"cavity-plug");
        QCOMPARE(plugs.size(), size_t(1));
        QCOMPARE(plugs.front()->value(u"partNumber").toString(), u"0413-204-2005"_s);
        const auto conflict = std::find_if(original.catalogParts.begin(), original.catalogParts.end(), [](const auto &p) {
            return p.value(u"partNumber").toString() == u"151-01457";
        });
        QVERIFY(conflict != original.catalogParts.end());
        QCOMPARE(conflict->value(u"verification").toString(), u"source-backed"_s);
        QCOMPARE(calc::clampDiameterFit(*conflict, {12.0, 12.0, false}, u"hard"), calc::SleevingFit::Fits);
        QCOMPARE(calc::clampDiameterFit(*conflict, {12.0, 12.0, false}, u"soft"), calc::SleevingFit::BelowApplicationRange);
        QCOMPARE(calc::clampDiameterFit(*conflict, {12.0, 12.0, false}, {}), calc::SleevingFit::Unknown);
        const auto csv = io::catalog::exportCsv(original);
        const auto preview = io::catalog::previewCsv(csv, Library{});
        QVERIFY2(preview.error.isEmpty(), qPrintable(preview.error));
        const auto reimported = io::catalog::apply(Library{}, preview);
        QCOMPARE(reimported.catalogParts.size(), original.catalogParts.size());
        for (const auto &p : original.catalogParts) {
            const auto same = std::find_if(reimported.catalogParts.begin(), reimported.catalogParts.end(), [&](const auto &other) {
                return catalogReference(other) == catalogReference(p);
            });
            QVERIFY(same != reimported.catalogParts.end());
            QVERIFY(*same == p);
        }
        const auto rt = std::find_if(original.catalogParts.begin(), original.catalogParts.end(), [](const auto &part) {
            return part.value(u"partNumber").toString() == u"NB17592001";
        });
        QVERIFY(rt != original.catalogParts.end());
        const QJsonObject unrelated{{u"manufacturer"_s, u"Another maker"_s}, {u"partNumber"_s, u"OTHER-1"_s},
                                    {u"description"_s, u"Related documentation RT 375"_s}};
        for (const QString &query : {u"rt"_s, u"375"_s, u"RT-375"_s, u"RT375"_s, u"rt 375"_s,
                                     u"te connectivity rt 375"_s, u"nb17592001"_s}) {
            QVERIFY2(io::catalog::searchRelevance(*rt, query).has_value(), qPrintable(query));
        }
        QVERIFY(io::catalog::searchRelevance(*rt, u"rt"_s) < io::catalog::searchRelevance(unrelated, u"rt"_s));
        LibraryDialog dialog(original);
        auto *page = dialog.findChild<CatalogPage *>();
        QVERIFY(page);
        auto *search = named<QLineEdit>(*page, u"Search parts and sources"_s);
        auto *table = named<QTableWidget>(*page, u"Catalog results"_s);
        QVERIFY(search && table);
        search->setText(u"rt"_s);
        QVERIFY(table->rowCount() > 0);
        QStringList found;
        for (int row = 0; row < table->rowCount(); ++row) found << table->item(row, 2)->text();
        QVERIFY(found.contains(u"NB17592001"_s));
        QVERIFY(found.contains(u"RT125-DS-050"_s));
        page->restrictToCategory(u"heat-shrink"_s);
        search->setText(u"RT375"_s);
        QCOMPARE(table->rowCount(), 7);
        QVERIFY(table->item(0, 2)->text().startsWith(u"NB"));

        // Simulate an existing 1.3 library with an override and deliberate deletions.
        Library customized = original;
        customized.catalogParts = {*rt};
        customized.catalogParts[0][u"notes"] = u"User note"_s;
        customized.catalogParts[0][u"locked"] = true;
        customized.bootParts.push_back(testBoot());
        QString error;
        QVERIFY2(libraryStore::saveUserLibrary(customized, &error), qPrintable(error));
        QVERIFY(libraryStore::loadUserLibrary(&error) == customized);
        Library changed = customized;
        changed.catalogParts[0][u"notes"] = u"Changed user note"_s;
        QVERIFY2(libraryStore::saveUserLibrary(changed, &error), qPrintable(error));
        QFile backup(libraryStore::userLibraryBackupPath());
        QVERIFY(backup.open(QIODevice::ReadOnly));
        const auto previous = io::deserializeLibrary(backup.readAll(), &error);
        QVERIFY(previous && *previous == customized);
        backup.close();
        QVERIFY(libraryStore::loadUserLibrary(&error) == changed);
        QVERIFY2(libraryStore::saveUserLibrary(changed, &error), qPrintable(error));
        QVERIFY(backup.open(QIODevice::ReadOnly));
        QCOMPARE(io::deserializeLibrary(backup.readAll(), &error)->catalogParts[0].value(u"notes").toString(), u"User note"_s);
        backup.close();
        QVERIFY(QFile::remove(libraryStore::userLibraryPath()));
    }

    void unreadableLibraryCannotBeOverwritten()
    {
        const auto path = libraryStore::userLibraryPath();
        QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        const QByteArray bytes("{broken file");
        QCOMPARE(file.write(bytes), bytes.size());
        file.close();
        QString warning;
        QCOMPARE(libraryStore::loadUserLibrary(&warning).catalogParts.size(), size_t(currentStockCount));
        QVERIFY(!warning.isEmpty());
        QVERIFY(!libraryStore::saveUserLibrary({}, &warning));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), bytes);
        file.close();
        QVERIFY(QFile::remove(path));
    }

    void cleanReviewedCatalogVariantsAndRestore()
    {
        const Library baseline = libraryStore::defaultLibrary();
        QVERIFY(baseline.wireTypes.empty() && baseline.sleevings.empty()
                && baseline.connectorParts.empty() && baseline.pinParts.empty() && baseline.bootParts.empty());
        QCOMPARE(baseline.catalogParts.size(), size_t(currentStockCount));
        QSet<QString> categories;
        for (const auto &part : baseline.catalogParts) {
            categories.insert(part.value(u"category").toString());
            QVERIFY(!part.value(u"sources").toArray().isEmpty());
            QVERIFY2(io::catalog::recordError(part).isEmpty(), qPrintable(io::catalog::recordError(part)));
        }
        QCOMPARE(categories.size(), 13);
        LibraryDialog dialog(baseline);
        auto *page = dialog.findChild<CatalogPage *>();
        auto *search = named<QLineEdit>(*page, u"Search parts and sources"_s);
        auto *table = named<QTableWidget>(*page, u"Catalog results"_s);
        QVERIFY(search && table);
        page->restrictToCategory(u"connectors"_s);
        for (const QString &family : {u"DTM"_s, u"DT"_s, u"DTP"_s}) {
            const QList<int> counts = family == u"DTP" ? QList<int>{2,4} : QList<int>{2,3,4,6,8,12};
            for (const int count : counts) {
                QSet<QString> expected;
                const QString positions = count >= 8 ? QStringLiteral("%1").arg(count, 2, 10, QLatin1Char('0')) : QString::number(count);
                const QStringList keys = count >= 8 ? QStringList{u"A"_s,u"B"_s,u"C"_s,u"D"_s} : QStringList{QString()};
                for (const auto &key : keys) for (const auto &end : {u"04-"_s + positions + u"P"_s, u"06-"_s + positions + u"S"_s}) {
                    expected.insert(family + end + key);
                    if (family != u"DTM") expected.insert(family + end + key + u"-C015"_s);
                }
                if (family == u"DTM" && count == 4) {
                    expected.insert(u"2298287-1"_s);
                    expected.insert(u"DTM06-4S-E007"_s);
                }
                if (family == u"DTM" && count == 2)
                    expected.unite({u"DTM04-2P-E007"_s,u"DTM06-2S-E007"_s});
                if (family == u"DTM" && count == 3)
                    expected.unite({u"DTM06-3S-E004"_s,u"DTM06-3S-E007"_s});
                if (family == u"DT" && (count == 2 || count == 4 || count == 6))
                    expected.insert(u"DT06-"_s + positions + u"S-E008"_s);
                if (family == u"DT" && (count == 8 || count == 12))
                    expected.insert(u"DT06-"_s + positions + u"SA-E008"_s);
                if (family == u"DT" && count == 3) expected.insert(u"DT04-3P-E008"_s);
                if (family == u"DTM" && count == 6) expected.insert(u"DTM06-6S-E007"_s);
                if (family == u"DTM" && (count == 8 || count == 12))
                    expected.insert(u"DTM06-"_s + positions + u"SA-E007"_s);
                if (family == u"DTP" && count == 2)
                    expected.unite({u"DTP06-2S-CE09"_s, u"DTP06-2S-EE01"_s});
                if (family == u"DTP" && count == 4) expected.insert(u"DTP06-4S-EE01"_s);
                search->setText(family + QString::number(count));
                QSet<QString> actual;
                for (int row=0; row<table->rowCount(); ++row) actual.insert(table->item(row,2)->text());
                QCOMPARE(actual, expected);
                search->setText(QString::number(count) + u", "_s + family);
                QCOMPARE(table->rowCount(), expected.size());
            }
        }
        search->setText(u"TE, 8 dtm"_s);
        QCOMPARE(table->rowCount(), 9);
        search->setText(u"key B, TE, dtm8"_s);
        QCOMPARE(table->rowCount(), 2);
        search->setText(u"DTM 8 key B"_s);
        QCOMPARE(table->rowCount(), 2);
        for (int row=0; row<2; ++row) QVERIFY(table->item(row,7)->text().contains(u"Key B"_s));
        search->setText(u"DTM04-08PA"_s);
        QCOMPARE(table->rowCount(), 4);
        QCOMPARE(table->item(0,2)->text(), u"DTM04-08PA"_s);
        search->setText(u"DTM6 key A"_s);
        QCOMPARE(table->rowCount(), 0);
        auto invalidDefault = *documentedConnector(baseline, u"TE Connectivity"_s, u"DTM04-08PA"_s);
        invalidDefault[u"keyCode"] = u"A (default)"_s;
        QVERIFY(!io::catalog::recordError(invalidDefault).isEmpty());
        const auto repeat = io::catalog::previewCsv(io::catalog::exportCsv(baseline), baseline);
        QVERIFY(repeat.error.isEmpty());
        QCOMPARE(repeat.rows.size(), baseline.catalogParts.size());
        for (const auto &row : repeat.rows) QCOMPARE(row.change, io::catalog::Change::Duplicate);
        QVERIFY(io::catalog::apply(baseline, repeat) == baseline);
        Library projected = baseline;
        addCatalogSelectorParts(projected);
        QCOMPARE(projected.connectorParts.size(), size_t(462));
        QVERIFY(projected.connectorPart(u"DTM04-08PB"_s)->extra.value(u"cavityLabelsUnverified").toBool());
        QVERIFY(!projected.connectorPart(u"DTM04-4P"_s)->extra.value(u"cavityLabelsUnverified").toBool());
        QCOMPARE(projected.wireTypes.size(), size_t(1020));
        for (const auto &pn : {u"4-1437290-1"_s, u"1473416-1"_s, u"4-1437290-0"_s})
            QVERIFY(projected.connectorPart(pn));
        Library custom = baseline;
        custom.bootParts = {testBoot()};
        LibraryDialog restore(custom);
        auto *buttons = restore.findChild<QDialogButtonBox *>();
        QVERIFY(buttons && buttons->button(QDialogButtonBox::RestoreDefaults));
        QTimer::singleShot(0, &restore, [] {
            if (auto *message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                message->button(QMessageBox::Yes)->click();
        });
        buttons->button(QDialogButtonBox::RestoreDefaults)->click();
        restore.accept();
        QVERIFY(restore.library() == baseline);
    }

    void catalogImagesAndCategoryHeaderPersistence()
    {
#ifdef Q_OS_WIN
        // Render evidence using the actual native Qt Windows font engine,
        // not offscreen's runner-dependent missing font fallback.
        if (!qEnvironmentVariable("TBH_CATALOG_SCREENSHOT_DIR").isEmpty())
            QApplication::setFont(QFont(QStringLiteral("Segoe UI"), 9));
#endif
        const auto baseline = libraryStore::defaultLibrary();
        QCOMPARE(baseline.catalogParts.size(), size_t(currentStockCount));
        const QSet<QString> mapped{u"DTM04-4P"_s, u"DTM06-12SD"_s, u"4-1437290-1"_s, u"4-1437290-0"_s,
            u"DTM04-12PD"_s, u"DTM06-4S"_s, u"2298287-1"_s, u"DTM06-4S-E007"_s,
            u"DT06-2S"_s, u"DT06-2S-E008"_s, u"DT06-4S"_s, u"DT06-4S-E008"_s, u"DTM06-2S-E007"_s};
        QSet<QString> faces;
        for (const auto &record : baseline.catalogParts) {
            const auto image = catalogConnectorFaceIllustration(record);
            if (image.isNull()) continue;
            faces.insert(record.value(u"partNumber").toString());
            QVERIFY(image.width() > 100 && image.height() > 100);
        }
        QCOMPARE(faces, mapped);
        {
            LibraryDialog dialog(baseline);
            dialog.resize(1250,800);
            dialog.show();
            auto *page = dialog.findChild<CatalogPage *>();
            auto *table = named<QTableWidget>(*page, u"Catalog results"_s);
            auto *search = named<QLineEdit>(*page, u"Search parts and sources"_s);
            auto *details = named<QTextBrowser>(*page, u"Catalog part details"_s);
            QVERIFY(table && search && details);
            const QString screenshots = qEnvironmentVariable("TBH_CATALOG_SCREENSHOT_DIR");
            const auto snapshot = [&](const QString &name) {
                if (screenshots.isEmpty()) return;
                QVERIFY(QDir().mkpath(screenshots));
                QTest::qWait(30);
                QVERIFY(dialog.grab().save(QDir(screenshots).filePath(name)));
            };
            QVERIFY(!table->isColumnHidden(7));
            table->setColumnWidth(2, 215);
            table->setColumnWidth(7, 195);
            const auto selectCategory = [&](const QString &label) {
                auto *button = named<QPushButton>(dialog,label);
                QVERIFY(button);
                button->click();
            };
            selectCategory(u"Connectors"_s);
            QVERIFY(!table->isColumnHidden(7));
            search->setText(u"DTM04-4P"_s);
            table->selectRow(0);
            QVERIFY(details->toPlainText().contains(u"Mates with"_s));
            QVERIFY(details->toPlainText().contains(u"Product page · ProWire USA"_s));
            const auto enlarge = details->document()->find(u"Enlarge verified pinout"_s);
            QVERIFY(!enlarge.isNull());
            QCOMPARE(enlarge.charFormat().anchorHref(), u"tbh:catalog-pinout"_s);
            snapshot(u"exact-dtm04-4p.png"_s);
            // Enter the actual catalog link's handler, inspect the live scene in
            // the modal detail window, and close without altering the library.
            bool opened = false, orientation = false, source = false, resizes = false, snapshotSaved = screenshots.isEmpty();
            QMap<QString, QPointF> callouts;
            QMap<QString, int> fontSizes;
            QTimer::singleShot(0, &dialog, [&] {
                auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!modal || modal == &dialog) return;
                opened = modal->windowTitle().contains(u"DTM04-4P"_s);
                auto *label = modal->findChild<QLabel *>(u"catalogPinoutOrientation"_s);
                orientation = label && label->text().contains(u"Wire-entry view (not mating face)"_s)
                    && label->text().contains(u"Latch / retainer at top"_s);
                auto *links = modal->findChild<QLabel *>(u"catalogPinoutSources"_s);
                source = links && links->text().contains(u"DTM04-4P"_s) && links->text().contains(u"revision A"_s)
                    && links->text().contains(u"https://www.te.com/"_s) && links->text().contains(u"https://conectoresdeutsch.com.br/"_s)
                    && links->text().contains(u"not a dimensional drawing"_s);
                auto *view = named<QGraphicsView>(*modal, u"Documented bare-housing pinout"_s);
                if (view) {
                    for (auto *item : view->scene()->items()) {
                        if (auto *number = qgraphicsitem_cast<QGraphicsSimpleTextItem *>(item)) {
                            callouts.insert(number->text(), number->sceneBoundingRect().center());
                            fontSizes.insert(number->text(), number->font().pixelSize());
                        }
                    }
                    modal->resize(610, 460);
                    QTest::qWait(30);
                    const qreal small = view->transform().m11();
                    modal->resize(860, 690);
                    QTest::qWait(30);
                    resizes = view->transform().m11() > small
                        && qFuzzyCompare(view->transform().m11(), view->transform().m22());
                    if (!screenshots.isEmpty())
                        snapshotSaved = modal->grab().save(QDir(screenshots).filePath(u"enlarged-dtm04-4p.png"_s));
                }
                modal->reject();
            });
            QVERIFY(QMetaObject::invokeMethod(details, "anchorClicked", Qt::DirectConnection, Q_ARG(QUrl, QUrl(u"tbh:catalog-pinout"_s))));
            QVERIFY(opened && orientation && source && resizes && snapshotSaved);
            QCOMPARE(callouts.size(), 4);
            // The exact rev A wire-entry arrangement: 1 / 4 above 2 / 3.
            // Callouts stay outside the normalized housing (x = 0..280).
            QVERIFY(callouts.value(u"1"_s).x() < 0 && callouts.value(u"2"_s).x() < 0);
            QVERIFY(callouts.value(u"4"_s).x() > 280 && callouts.value(u"3"_s).x() > 280);
            QVERIFY(callouts.value(u"1"_s).y() < callouts.value(u"2"_s).y());
            QVERIFY(callouts.value(u"4"_s).y() < callouts.value(u"3"_s).y());
            QCOMPARE(fontSizes.value(u"1"_s), 26);
            QCOMPARE(fontSizes.value(u"4"_s), 26);
            search->setText(u"DTM04-12PD"_s);
            table->selectRow(0);
            QVERIFY(!details->document()->find(u"Enlarge verified pinout"_s).isNull());
            QVERIFY(details->toPlainText().contains(u"Technical documentation"_s));
            QVERIFY(dialog.library() == baseline);
            search->clear();
            selectCategory(u"Heat Shrink"_s);
            QVERIFY(table->isColumnHidden(7));
            QCOMPARE(table->columnWidth(2), 215);
            search->setText(u"DR-25"_s);
            QCOMPARE(table->rowCount(),11);
            search->setText(u"5039264026"_s);QCOMPARE(table->rowCount(),1);
            table->selectRow(0);
            QVERIFY(details->toPlainText().contains(u"Product images"_s));
            QVERIFY(details->toPlainText().contains(u"Technical documentation"_s));
            QVERIFY(details->document()->find(u"View technical reference illustration"_s).isNull());
            auto *pinoutPane = named<QWidget>(*page, u"Pinout pane"_s);
            QVERIFY(pinoutPane && pinoutPane->isHidden());
            QVERIFY(!named<QLabel>(*page, u"Product photo status"_s));
            snapshot(u"130-dr25-text-references.png"_s);
            search->clear();
            selectCategory(u"Tape & Wrap"_s);
            QVERIFY(table->isColumnHidden(7) && table->isColumnHidden(8));
            table->selectRow(0);
            QVERIFY(pinoutPane->isHidden());
            // Persist a resized width with the unrelated key column hidden.
            table->setColumnWidth(2, 217);
        }
        LibraryDialog reopened(baseline);
        auto *page = reopened.findChild<CatalogPage *>();
        auto *table = named<QTableWidget>(*page, u"Catalog results"_s);
        QVERIFY(table && !table->isColumnHidden(7));
        QCOMPARE(table->columnWidth(2), 217);
        QCOMPARE(table->columnWidth(7), 195);
        page->restrictToCategory(u"sleeving"_s);
        QVERIFY(table->isColumnHidden(7));
        page->restrictToCategory(u"connectors"_s);
        QVERIFY(!table->isColumnHidden(7));
        QCOMPARE(table->columnWidth(7), 195);
    }

    void catalogBootabilityAndPublicLinks()
    {
        const auto testProfile = QCoreApplication::applicationName();
        QCoreApplication::setApplicationName(testProfile + u"-bootability"_s);
        const auto restoreProfile = qScopeGuard([&] { QCoreApplication::setApplicationName(testProfile); });
        const auto stock = libraryStore::defaultLibrary();
        const ConnectorBootIndex boots(stock);
        const auto exact = [&](const QString &pn) {
            return documentedConnector(stock, u"TE Connectivity"_s, pn);
        };
        const auto *dtm = exact(u"DTM06-4S"_s);
        const auto *dtp = exact(u"DTP06-4S"_s);
        const auto *suffix = exact(u"DTP06-4S-C015"_s);
        const auto *eaton = documentedConnector(stock, u"SOURIAU"_s, u"8STA60103PN"_s);
        const auto *header = documentedConnector(stock, u"Eaton"_s, u"8STA21626PA499"_s);
        QVERIFY(dtm && dtp && suffix && eaton && header);
        QCOMPARE(boots.status(*dtm), ConnectorBootStatus::Exact);
        QCOMPARE(boots.status(*dtp), ConnectorBootStatus::Exact);
        QCOMPARE(boots.status(*suffix), ConnectorBootStatus::Unverified);
        QCOMPARE(boots.status(*eaton), ConnectorBootStatus::Unverified);
        QCOMPARE(boots.status(*header), ConnectorBootStatus::Excluded);
        QCOMPARE(boots.exact(*dtp).size(), size_t(2));
        QVERIFY(boots.exact(*suffix).empty());
        QVERIFY(boots.exact(*eaton).empty());
        QVERIFY(catalogConnectorFaceIllustration(*eaton).isNull());
        QVERIFY(catalogDescriptionLinks(stock, *eaton).contains(u"Adapter documented"));
        auto mismatchedExclusion = *header;
        mismatchedExclusion[u"partNumber"] = u"8STA21626PN499"_s;
        QCOMPARE(boots.status(mismatchedExclusion), ConnectorBootStatus::Inapplicable);

        const auto product = u"https://www.prowireusa.com/p-38-dtm06-4s.html"_s;
        QVERIFY(isCatalogPublicLink(product));
        CatalogLinkRecorder recorder;
        QDesktopServices::setUrlHandler(u"https"_s, &recorder, "open");
        const auto restore = qScopeGuard([] { QDesktopServices::unsetUrlHandler(u"https"_s); });
        const QStringList invalid{u"file:///secret.png"_s, u"javascript:alert(1)"_s,
            u"data:image/png,a"_s, u"https://user:pass@www.te.com/"_s, u"https://127.0.0.1/"_s,
            u"https://www.te.com:8080/"_s, u"https://service.local/a"_s,
            u"https://www.buydeutsch.com/products/DTM06-4S"_s, u"http://www.te.com/"_s};
        for (const auto &url : invalid) {
            QVERIFY2(!isCatalogPublicLink(url), qPrintable(url));
            QVERIFY(!openCatalogPublicLink(QUrl(url)));
        }
        auto unsafe = *dtm;
        auto details = unsafe.value(u"details").toObject();
        auto urls = details.value(u"imageLinks").toArray();
        auto image = urls.at(0).toObject();
        image[u"label"] = u"<img src=\"https://www.te.com/prefetch\">"_s;
        urls[0] = image;
        details[u"imageLinks"] = urls;
        unsafe[u"details"] = details;
        const auto rendered = catalogDescriptionLinks(stock, unsafe);
        QVERIFY(rendered.contains(u"&lt;img"));
        QVERIFY(!rendered.contains(u"<img"));
        image[u"url"] = invalid.front();
        urls[0] = image;
        details[u"imageLinks"] = urls;
        unsafe[u"details"] = details;
        QVERIFY(!io::catalog::recordError(unsafe).isEmpty());

        LibraryDialog dialog(stock);
        auto *page = dialog.findChild<CatalogPage *>();
        QVERIFY(page);
        auto *search = named<QLineEdit>(*page, u"Search parts and sources"_s);
        auto *table = named<QTableWidget>(*page, u"Catalog results"_s);
        auto *browser = named<QTextBrowser>(*page, u"Catalog part details"_s);
        auto *filter = named<QComboBox>(*page, u"Bootability filter"_s);
        QVERIFY(search && table && browser && filter);
        dialog.resize(1024, 720);
        dialog.show();
        page->restrictToCategory(u"connectors"_s);
        const auto *headerView = table->horizontalHeader();
        QCOMPARE(headerView->visualIndex(8), headerView->visualIndex(7) + 1);
        QVERIFY(headerView->sectionViewportPosition(8) + headerView->sectionSize(8) <= table->viewport()->width());
        filter->setCurrentIndex(filter->findText(u"Yes"_s));
        search->setText(u"DTM06-4S"_s);
        QCOMPARE(table->item(0, 2)->text(), u"DTM06-4S"_s);
        QCOMPARE(table->item(0, 8)->text(), u"Yes"_s);
        table->selectRow(0);
        const auto content = browser->toPlainText();
        const auto mateAt = content.indexOf(u"Mates with");
        const auto bootAt = content.indexOf(u"Boot options");
        const auto imageAt = content.indexOf(u"Product images");
        const auto docsAt = content.indexOf(u"Technical documentation");
        QVERIFY(mateAt >= 0 && mateAt < bootAt && bootAt < imageAt && imageAt < docsAt);
        QVERIFY(content.contains(u"DTM04-4P") && content.contains(u"DTM4S-BT"));
        QVERIFY(recorder.opened.isEmpty());
        const auto link = browser->document()->find(u"Product page · ProWire USA"_s);
        QCOMPARE(link.charFormat().anchorHref(), product);
        QVERIFY(QMetaObject::invokeMethod(browser, "anchorClicked", Q_ARG(QUrl, QUrl(product))));
        QCOMPARE(recorder.opened, QList<QUrl>{QUrl(product)});
        search->clear();
        page->restrictToCategory(u"heat-shrink"_s);
        QVERIFY(filter->isHidden() && table->isColumnHidden(7) && table->isColumnHidden(8));
        QCOMPARE(table->rowCount(), 48);
        LibraryDialog reopened(stock);
        QCOMPARE(named<QComboBox>(reopened, u"Bootability filter"_s)->currentText(), u"Yes"_s);
    }

    void drawingLabelsRequireAnExplicitChoice()
    {
        Document doc;
        doc.model()->setUserLibrary(libraryStore::defaultLibrary());
        Harness h;
        auto c = testing::connector(u"c"_s, 3);
        c.pins[0].label = u"custom"_s;
        h.connectors = {c, testing::connector(u"d"_s, 1)};
        h.wires = {testing::wire(u"wire"_s, PinRef{c.id, c.pins[0].id},
                                 PinRef{h.connectors[1].id, h.connectors[1].pins[0].id})};
        doc.model()->reset(h);
        ConnectorPanel panel(&doc);
        panel.setConnector(c.id);
        auto *pn = named<QLineEdit>(panel, u"Connector part number"_s);
        QVERIFY(pn);
        const auto choose = [&](const QString &action) {
            QTimer::singleShot(0, &panel, [action] {
                auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                QVERIFY(box);
                for (auto *button : box->buttons()) {
                    if (button->text() == action) { button->click(); return; }
                }
                box->reject();
                QFAIL("Expected label action missing");
            });
            QVERIFY(chooseHousingField(pn, u"DT06-3S"_s));
        };
        choose(u"Use schematic positions"_s);
        QCOMPARE(doc.model()->find<Connector>(c.id)->pins.front().label, u"custom"_s);
        QVERIFY(doc.model()->find<Connector>(c.id)->extra.value(u"cavityLabelsUnverified").toBool());
        const auto logical = *doc.model()->find<Connector>(c.id);
        choose(u"Use drawing labels"_s);
        const auto *used = doc.model()->find<Connector>(c.id);
        QVERIFY(!used->extra.value(u"cavityLabelsUnverified").toBool());
        QCOMPARE(used->pins.at(0).label, u"A"_s);
        QCOMPARE(used->pins.at(1).label, u"B"_s);
        QCOMPARE(used->pins.at(2).label, u"C"_s);
        QCOMPARE(used->pins.at(0).id, c.pins.at(0).id);
        QCOMPARE(doc.model()->harness().wires, h.wires);
        const auto preview = connectorPreviewTooltip(&doc, c.id);
        QVERIFY(preview.contains(u"data:image/png;base64"));
        QVERIFY(preview.contains(u"href='show-face'"));
        QVERIFY(!preview.contains(u"Reference only"));
        doc.undoStack()->undo();
        QCOMPARE(*doc.model()->find<Connector>(c.id), logical);
        QVERIFY(connectorPreviewTooltip(&doc, c.id).contains(u"Reference only"));
        doc.undoStack()->undo();
        QCOMPARE(*doc.model()->find<Connector>(c.id), c);
        doc.undoStack()->redo();
        doc.undoStack()->redo();
        QCOMPARE(doc.model()->find<Connector>(c.id)->pins.front().label, u"A"_s);
        QCOMPARE(doc.model()->harness().wires, h.wires);
    }

    void catalogCustomNameEditingAndProjectSnapshot()
    {
        namespace cat = io::catalog;
        Library library;
        const auto stock = libraryStore::defaultLibrary();
        auto first = *documentedConnector(stock, u"TE Connectivity"_s, u"DTM06-08SA"_s);
        first[u"locked"] = true;
        const auto second = *documentedConnector(stock, u"TE Connectivity"_s, u"DTM06-08SB"_s);
        library.catalogParts = {first, second};
        ConnectorPart native{u"NATIVE-1"_s, u"Fixture maker"_s};
        native.cavityLabels = {u"1"_s};
        library.connectorParts = {native};
        const auto edit = [&](LibraryDialog &dialog, const QString &part, const QString &name, Qt::Key exit) {
            auto *page = dialog.findChild<CatalogPage *>();
            auto *table = named<QTableWidget>(*page, u"Catalog results"_s);
            auto *search = named<QLineEdit>(*page, u"Search parts and sources"_s);
            search->setText(part);
            int column = -1;
            for (int i = 0; i < table->columnCount(); ++i)
                if (table->horizontalHeaderItem(i)->text() == u"Custom name") column = i;
            QVERIFY(column >= 0);
            QCOMPARE(table->horizontalHeader()->visualIndex(column), table->horizontalHeader()->visualIndex(2) + 1);
            QCOMPARE(table->item(0, 2)->text(), part);
            table->setCurrentCell(0, column);
            dialog.activateWindow();
            table->setFocus();
            QTest::keyClick(table, Qt::Key_F2);
            QLineEdit *editor = nullptr;
            for (auto *field : table->findChildren<QLineEdit *>())
                if (field->isVisible()) editor = field;
            QVERIFY(editor);
            editor->setText(name);
            QTest::keyClick(editor, exit);
            if (exit == Qt::Key_Return) {
                const auto committed = [&] {
                    const auto records = cat::records(dialog.library());
                    return std::any_of(records.begin(), records.end(), [&](const auto &record) {
                        return record.value(u"partNumber").toString() == part
                            && record.value(u"userLabel").toString() == name;
                    });
                };
                QTRY_VERIFY_WITH_TIMEOUT(committed(), 1500);
            }
        };
        LibraryDialog canceled(library);
        canceled.show();
        edit(canceled, u"DTM06-08SA"_s, u"Discard on Cancel"_s, Qt::Key_Return);
        canceled.reject();
        LibraryDialog accepted(library);
        accepted.show();
        edit(accepted, u"DTM06-08SA"_s, u"Discard on Escape"_s, Qt::Key_Escape);
        QCOMPARE(accepted.library(), library);
        edit(accepted, u"DTM06-08SA"_s, u"S54 PPS"_s, Qt::Key_Return);
        edit(accepted, u"NATIVE-1"_s, u"Workshop"_s, Qt::Key_Return);
        accepted.accept();
        const auto result = accepted.library();
        QCOMPARE(result.catalogParts, library.catalogParts);
        QCOMPARE(result.connectorParts, library.connectorParts);
        QCOMPARE(cat::withUserLabel(result, first).value(u"userLabel").toString(), u"S54 PPS"_s);
        QVERIFY(cat::withUserLabel(result, second).value(u"userLabel").isUndefined());
        QCOMPARE(cat::records(result).back().value(u"userLabel").toString(), u"Workshop"_s);

        Document doc;
        doc.model()->setUserLibrary(result);
        Harness harness;
        harness.info.name = u"CatalogReview1.32 custom name"_s;
        auto connector = testing::connector(u"C101"_s, 8);
        connector.partNumber = u"DTM06-08SA"_s;
        connector.manufacturer = u"TE Connectivity"_s;
        connector.extra[u"catalogRef"] = catalogReference(first);
        harness.connectors = {connector};
        harness.library.catalogParts = {first};
        doc.model()->reset(harness);
        QTemporaryDir temp;
        const QDir output(qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR", temp.path()));
        const auto project = output.filePath(u"CatalogReview132_Custom_Name.tbh"_s);
        QString error;
        QVERIFY2(doc.saveAs(project, &error), qPrintable(error));
        Document reopened;
        QVERIFY2(reopened.open(project, &error), qPrintable(error));
        QCOMPARE(reopened.model()->harness().connectors, harness.connectors);
        const auto *part = catalogPartByReference(reopened.model()->library(), catalogReference(first));
        QVERIFY(part && cat::searchRelevance(*part, u"pps, s54"_s));
        QCOMPARE(pinoutReference(*part).views, pinoutReference(first).views);
    }

    void catalogReview134Inventory()
    {
        namespace cat = io::catalog;
        QString error;
        libraryStore::defaultLibrary(&error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const auto stock = beforeCatalogReview135();
        QCOMPARE(stock.catalogParts.size(), size_t(1852));
        QCOMPARE(stock.catalogVersions.size(), 32);
        QCOMPARE(libraryStore::bundledReviewPaths().size(), 34);
        QStringList orders, mappings;
        QHash<QString, int> counts;
        QHash<QString, QString> suppliers;
        QSet<QString> holdRefs, identities;
        for (const auto &part : stock.catalogParts) {
            const auto identity = cat::identity(part);
            QVERIFY(!identities.contains(identity));
            identities.insert(identity);
            const auto order = wireOrderingDesignation(part);
            if (order.isEmpty()) continue;
            orders << order;
            counts[order.section(u'-', 0, 0)]++;
            auto ref = catalogReference(part);
            suppliers.insert(order, ref);
            const auto status = part.value(u"verification").toString();
            if (status == u"conflict") {
                holdRefs.insert(ref);
                QVERIFY(!part.value(u"details").toObject().value(u"selectionHold").toString().isEmpty());
            } else if (part.value(u"manufacturer") == u"TE Connectivity"_s) {
                mappings << order + u'=' + part.value(u"partNumber").toString();
            }
        }
        QCOMPARE(counts.value(u"M22759/18"_s), 260);
        QCOMPARE(counts.value(u"M22759/32"_s), 592);
        QCOMPARE(mappings.size(), 108);
        QCOMPARE(holdRefs.size(), 4);
        auto verifyDigest = [](QStringList lines, QByteArray expected) {
            const auto count = lines.size();
            lines.removeDuplicates();
            QCOMPARE(lines.size(), count);
            lines.sort(Qt::CaseSensitive);
            auto bytes = lines.join(u'\n').toLatin1() + '\n';
            QCOMPARE(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex(), expected);
        };
        verifyDigest(orders, "21ef6daade0eee3a23a2f03c5857df3d152af1221ea6429c6b2b2de5794d0745");
        verifyDigest(mappings, "92ff6fee7f00d6a9d173ab951e9cce0fc121ccc54a2d4ee107c556c3925bdb3f");
        int linked = 0, unresolved = 0;
        for (const auto &listing : libraryStore::bundledSupplierReferences()) {
            const auto ref = listing.toObject();
            const auto code = ref.value(u"supplierCode").toString();
            if (!code.startsWith(u"M22759/32")) continue;
            const auto match = suppliers.value(code);
            if (match.isEmpty()) {
                ++unresolved;
                QVERIFY(ref.value(u"matchedCatalogRef").toString().isEmpty());
            } else {
                ++linked;
                QCOMPARE(ref.value(u"matchedCatalogRef").toString(), match);
            }
        }
        QCOMPARE(linked, 410);
        QCOMPARE(unresolved, 44);
        Library projected = stock;
        addCatalogSelectorParts(projected);
        int eligible = 0;
        for (const auto &order : orders) {
            const auto ref = suppliers.value(order);
            const auto *type = projected.wireType(ref);
            if (holdRefs.contains(ref)) {
                QVERIFY(!type);
                continue;
            }
            QVERIFY(type);
            ++eligible;
        }
        QCOMPARE(eligible, 848);

        LibraryDialog dialog(stock);
        dialog.resize(1150, 760);
        auto *page = dialog.findChild<CatalogPage *>();
        QVERIFY(page);
        auto *table = named<QTableWidget>(*page, u"Catalog results"_s);
        auto *query = named<QLineEdit>(*page, u"Search parts and sources"_s);
        auto *details = named<QTextBrowser>(*page, u"Catalog part details"_s);
        QVERIFY(table && query && details);
        QCheckBox *supplierCheck = nullptr;
        for (auto *box : page->findChildren<QCheckBox *>())
            if (box->text().contains(u"Supplier references")) supplierCheck = box;
        QVERIFY(supplierCheck && !supplierCheck->isChecked());
        const auto evidence = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR");
        const auto capture = [&](QWidget &widget, const QString &name) {
            QApplication::processEvents();
            return evidence.isEmpty() || widget.grab().save(QDir(evidence).filePath(u"134-"_s + name + u".png"_s));
        };
        dialog.show();
        page->restrictToCategory(u"wires-cables"_s);
        QCOMPARE(table->rowCount(), 1007);
        QVERIFY(capture(dialog, u"wire-inventory"_s));
        for (const auto &scope : {QString(), u"wires-cables"_s}) {
            page->restrictToCategory(scope);
            for (const auto &prefix : {u"M22759/"_s, u"AS22759/"_s}) {
                query->setText(prefix + u"18"_s);
                QCOMPARE(table->rowCount(), 260);
                if (prefix.startsWith(u'M') && !scope.isEmpty()) QVERIFY(capture(dialog, u"m22759-18-results"_s));
                query->setText(prefix + u"32"_s);
                QCOMPARE(table->rowCount(), 592);
                if (prefix.startsWith(u'M') && !scope.isEmpty()) QVERIFY(capture(dialog, u"m22759-32-results"_s));
            }
        }
        query->setText(u"Tefzel"_s);
        const int tefzelCount = table->rowCount();
        QVERIFY(tefzelCount >= 852);
        QVERIFY(capture(dialog, u"tefzel-supplier-unchecked"_s));
        query->setText(u"TEFZEL"_s);
        QCOMPARE(table->rowCount(), tefzelCount);
        query->setText(u"ETFE"_s);
        QVERIFY(table->rowCount() >= 852);
        for (const auto &term : {u"20AWG"_s, u"20 ga"_s, u"M22759/32 20AWG"_s, u"20 AWG M22759/32"_s}) {
            query->setText(term);
            QVERIFY(table->rowCount() >= 99);
        }
        QCOMPARE(table->rowCount(), 99);
        query->setText(u"M22759/32 23AWG"_s);
        QCOMPARE(table->rowCount(), 0);
        query->setText(u"white stripe red 20"_s);
        QCOMPARE(table->rowCount(), 2);
        for (int row = 0; row < table->rowCount(); ++row)
            QVERIFY(table->item(row, 2)->text().endsWith(u"-20-29"));
        query->setText(u"Tefzel red white 20"_s);
        QCOMPARE(table->rowCount(), 4);
        query->setText(u"M22759322029"_s);
        QCOMPARE(table->item(0, 2)->text(), u"M22759/32-20-29"_s);
        query->setText(u"M22759/32-20-2"_s);
        QVERIFY(table->rowCount() > 1);
        QCOMPARE(table->item(0, 2)->text(), u"216285-000"_s);

        for (const auto &family : {u"32"_s, u"18"_s}) {
            const auto code = u"M22759/"_s + family + u"-20-29"_s;
            query->setText(code);
            QCOMPARE(table->rowCount(), 1);
            table->selectRow(0);
            QCOMPARE(details->verticalScrollBar()->value(), 0);
            const auto description = details->toPlainText();
            QVERIFY(description.startsWith(u"Specifications"));
            QVERIFY(description.indexOf(u"Gauge"_s) < description.indexOf(u"Description"_s));
            QVERIFY(description.contains(family == u"32" ? u"1.27 mm"_s : u"1.2954 mm"_s));
            QVERIFY(capture(dialog, u"m22759-"_s + family + u"-20-29-specs"_s));
            details->verticalScrollBar()->setValue(details->verticalScrollBar()->maximum());
        }
        query->setText(u"M22759/32-14-10"_s);
        table->selectRow(0);
        QVERIFY(details->toPlainText().contains(u"Selection held"));
        QVERIFY(details->toPlainText().contains(u"200"));
        QVERIFY(capture(dialog, u"conflicting-wire-hold"_s));

        auto *update = [&]() -> QPushButton * {
            for (auto *candidate : page->findChildren<QPushButton *>())
                if (candidate->menu() && candidate->text() == u"Update Library") return candidate;
            return nullptr;
        }();
        QVERIFY(update);
        QCOMPARE(update->menu()->actions().size(), 3);
        QCOMPARE(update->menu()->actions().at(0)->text(), u"Review All Missing Library Updates"_s);
        QCOMPARE(update->menu()->actions().at(1)->text(), u"Import an offline pack or CSV\u2026"_s);
        QCOMPARE(update->menu()->actions().at(2)->text(), u"Library storage and backup location\u2026"_s);
        update->menu()->popup(update->mapToGlobal(QPoint(0, 0)));
        QVERIFY(capture(*update->menu(), u"update-library-menu"_s));
        update->menu()->hide();
    }

    void catalogReview136ProfileUpgrade()
    {
        namespace cat = io::catalog;
        const auto countWires = [](const Library &library) {
            return std::count_if(library.catalogParts.cbegin(), library.catalogParts.cend(), [](const auto &p) {
                return p.value(u"category") == u"wires-cables"_s;
            });
        };
        const auto evidence = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR");
        QString error;
        for (const auto &old : {beforeCatalogReview133(), beforeCatalogReview134(), beforeCatalogReview135(), beforeCatalogReview136()}) {
            const int stockCount = int(old.catalogParts.size());
            const int adds = currentStockCount - stockCount;
            const int wireAdds = currentWireCount - int(countWires(old));
            const auto earlier = stockCount == 845;
            QCOMPARE(old.catalogParts.size(), size_t(stockCount));
            QCOMPARE(countWires(old), earlier ? 5 : stockCount == 1001 ? 156 : stockCount == 1852 ? 1007 : 1031);
            QVERIFY2(libraryStore::saveUserLibrary(old, &error), qPrintable(error));
            LibraryDialog dialog(libraryStore::loadUserLibrary(&error));
            auto *page = dialog.findChild<CatalogPage *>();
            QVERIFY(page);
            auto *query = named<QLineEdit>(*page, u"Search parts and sources"_s);
            QVERIFY(query);
            dialog.show();
            QPushButton *notification = nullptr;
            for (auto *button : page->findChildren<QPushButton *>())
                if (button->text().startsWith(u"Review updates")) notification = button;
            QVERIFY(notification);
            if (wireAdds > 0) {
                QVERIFY(notification->isVisible());
                QVERIFY(notification->text().contains(QString::number(wireAdds)));
            }
            page->restrictToCategory(u"wires-cables"_s);
            query->setText(u"unrelated search"_s);
            bool sawReview = false, sawSummary = false;
            QTimer driver;
            connect(&driver, &QTimer::timeout, &dialog, [&] {
                if (auto *notice = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                    sawSummary = notice->text().contains(u"%1 record(s) added, 0 changed"_s.arg(adds))
                        && notice->text().contains(u"0 rejected");
                    if (earlier && !evidence.isEmpty())
                        QVERIFY(notice->grab().save(QDir(evidence).filePath(u"135-profile-upgrade-results.png"_s)));
                    notice->accept();
                    return;
                }
                auto *review = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!review || sawReview) return;
                const auto close = qScopeGuard([&] { if (!sawReview) review->reject(); });
                auto *rows = named<QTableWidget>(*review, u"Import decisions"_s);
                auto *buttons = review->findChild<QDialogButtonBox *>();
                QVERIFY(rows && buttons);
                int missing = 0;
                for (int i = 0; i < rows->rowCount(); ++i) {
                    const bool add = rows->item(i,2)->text() == u"Missing";
                    QCOMPARE(rows->item(i,0)->checkState(), add ? Qt::Checked : Qt::Unchecked);
                    missing += add ? 1 : 0;
                }
                QCOMPARE(missing, adds);
                sawReview = true;
                QTimer::singleShot(0, buttons->button(QDialogButtonBox::Apply), &QPushButton::click);
            });
            driver.start(10);
            if (notification->isVisible()) {
                notification->click();
            } else {
                QAction *update = nullptr;
                for (auto *button : page->findChildren<QPushButton *>())
                    if (button->menu()) update = button->menu()->actions().front();
                QVERIFY(update);
                update->trigger();
            }
            driver.stop();
            QVERIFY(sawReview && sawSummary);
            QCOMPARE(libraryStore::loadUserLibrary(&error), old);
            QCOMPARE(dialog.library().catalogParts.size(), size_t(currentStockCount));
            QCOMPARE(countWires(dialog.library()), currentWireCount);
            dialog.accept();
            QVERIFY2(libraryStore::saveUserLibrary(dialog.library(), &error), qPrintable(error));
            const auto saved = libraryStore::loadUserLibrary(&error);
            QCOMPARE(saved, dialog.library());
            QSet<QString> ids;
            for (const auto &part : saved.catalogParts) ids.insert(cat::identity(part));
            QCOMPARE(ids.size(), currentStockCount);
            LibraryDialog reopened(saved);
            auto *reopenedPage = reopened.findChild<CatalogPage *>();
            QVERIFY(reopenedPage);
            QAction *action = nullptr;
            for (auto *button : reopenedPage->findChildren<QPushButton *>())
                if (button->menu()) action = button->menu()->actions().front();
            QVERIFY(action);
            for (int repeat = 0; repeat < 2; ++repeat) {
                bool noNew = false;
                QTimer::singleShot(0, &reopened, [&] {
                    auto *review = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                    QVERIFY(review);
                    const auto close = qScopeGuard([&] { review->reject(); });
                    if (auto *notice = qobject_cast<QMessageBox *>(review)) {
                        noNew = notice->text().contains(u"0 records added") && notice->text().contains(u"0 rejected");
                        if (!earlier && repeat == 1 && !evidence.isEmpty())
                            QVERIFY(notice->grab().save(QDir(evidence).filePath(u"135-repeat-zero.png"_s)));
                        return;
                    }
                    auto *rows = named<QTableWidget>(*review, u"Import decisions"_s);
                    QVERIFY(rows);
                    QCOMPARE(rows->rowCount(), pendingFactoryChanges(saved));
                    noNew = true;
                    for (int i = 0; i < rows->rowCount(); ++i)
                        noNew &= rows->item(i, 2)->text() == u"Changed" && rows->item(i, 0)->checkState() == Qt::Unchecked;
                    if (stockCount == 1852 && repeat == 1 && !evidence.isEmpty())
                        QVERIFY(review->grab().save(QDir(evidence).filePath(u"135-repeat-zero.png"_s)));
                });
                action->trigger();
                QVERIFY(noNew);
            }
        }
        QVERIFY(QFile::remove(libraryStore::userLibraryPath()));
    }

    void catalogReview135BootsAndBreakout()
    {
        QString error;
        const auto stock = libraryStore::defaultLibrary(&error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(stock.catalogParts.size(), size_t(currentStockCount));
        QCOMPARE(stock.catalogParts.size() - beforeCatalogReview135().catalogParts.size(), size_t(additionsSince134));
        const auto find = [&](QStringView number) -> const QJsonObject * {
            for (const auto &record : stock.catalogParts)
                if (record.value(u"partNumber").toString() == number) return &record;
            return nullptr;
        };
        const auto *plain = find(u"878495-000");
        const auto *coated = find(u"259472-000");
        QVERIFY(plain && coated && catalogReference(*plain) != catalogReference(*coated));
        QCOMPARE(plain->value(u"openings").toArray().size(), 2);
        QVERIFY(coated->value(u"openings").toArray().isEmpty());
        QCOMPARE(find(u"090186-000")->value(u"bootKind").toString(), u"45-degree"_s);
        const auto *breakout = find(u"820055-000");
        QVERIFY(breakout);
        QCOMPARE(breakoutOpeningLabels(*breakout), (QStringList{u"H"_s, u"J"_s, u"K"_s, u"L"_s}));
        size_t previous = 0;
        for (const auto &ref : libraryStore::bundledSupplierReferences()) {
            const auto target = ref.toObject().value(u"matchedCatalogRef").toString();
            if (target.isEmpty()) continue;
            QVERIFY2(catalogPartByReference(stock, target), qPrintable(ref.toObject().value(u"referenceKey").toString()));
            ++previous;
        }
        QCOMPARE(previous, size_t(596));
        const auto *rectangular = find(u"214A521-25-0");
        QVERIFY(rectangular);
        const auto axes = rectangular->value(u"openings").toArray();
        QCOMPARE(axes.size(), 3);
        QVERIFY(axes.at(1).toObject().value(u"recoveredIdMm").isUndefined());
        QCOMPARE(axes.at(1).toObject().value(u"recoveredNominalMm").toDouble(), 10.7);
        QVERIFY(rectangular->value(u"details").toObject().value(u"applicationHold").toString().contains(u"12.446 mm"));

        ConnectorBootIndex index(stock);
        const auto *dtm = documentedConnector(stock, u"TE Connectivity"_s, u"DTM06-4S-E007"_s);
        const auto *dtp = documentedConnector(stock, u"TE Connectivity"_s, u"DTP04-2P"_s);
        const auto *eaton = find(u"8STA61620PN");
        QVERIFY(dtm && dtp && eaton);
        const auto suggested = index.applications(*dtm);
        QVERIFY(std::any_of(suggested.cbegin(), suggested.cend(), [](const auto &entry) {
            return entry.boot->value(u"partNumber").toString() == u"806786-000" && entry.evidence.value(u"basis").toString() == u"supplier";
        }));
        const auto dtpChoices = index.exact(*dtp);
        QVERIFY(std::none_of(dtpChoices.cbegin(), dtpChoices.cend(), [](const auto *entry) {
            return entry->value(u"partNumber").toString() == u"DTP2P-BT";
        }));
        QVERIFY(eaton->value(u"details").toObject().value(u"bootApplicationHold").toString().contains(u"222K153"));
        for (const auto &app : index.applications(*eaton))
            QVERIFY(app.boot->value(u"partNumber").toString() != u"878514-000");
        const auto *autosport = find(u"AS612-04SN");
        QVERIFY(autosport);
        QCOMPARE(index.exact(*autosport).size(), size_t(2));
        QCOMPARE(index.exact(*eaton).size(), size_t(1));

        const auto evidence = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR");
        LibraryDialog libraryDialog(stock);
        libraryDialog.resize(1100, 760);
        auto *search = named<QLineEdit>(libraryDialog, u"Search parts and sources"_s);
        auto *table = named<QTableWidget>(libraryDialog, u"Catalog results"_s);
        auto *spec = named<QTextBrowser>(libraryDialog, u"Catalog part details"_s);
        QVERIFY(search && table && spec);
        libraryDialog.show();
        for (const auto &query : {u"202A"_s, u"202A111"_s, u"202D"_s, u"202K"_s, u"202K132"_s, u"202K232"_s,
                                  u"222K"_s, u"222K152"_s, u"224W"_s, u"301A"_s, u"322A"_s, u"382A"_s, u"462A"_s,
                                  u"Raychem"_s, u"DTM06-4S-E007"_s, u"DT06-4S-E008"_s, u"SUPERSEAL"_s, u"RT-375"_s}) {
            search->setText(query);
            QVERIFY2(table->rowCount() > 0, qPrintable(query));
        }
        auto *supplier = [&] {
            for (auto *box : libraryDialog.findChildren<QCheckBox *>())
                if (box->text().contains(u"Supplier references")) return box;
            return static_cast<QCheckBox *>(nullptr);
        }();
        QVERIFY(supplier && !supplier->isChecked());
        search->setText(u"RT-564"_s);
        QCOMPARE(table->rowCount(), 0);
        supplier->setChecked(true);
        QVERIFY(table->rowCount() > 0);
        supplier->setChecked(false);
        search->setText(u"202K132-25-0"_s);
        QVERIFY(table->rowCount() >= 1);
        QCOMPARE(table->item(0,2)->text(), u"878495-000"_s);
        table->selectRow(0);
        QVERIFY(spec->toPlainText().contains(u"30 mm (1.18110236 in)"));
        QVERIFY(spec->toPlainText().contains(u"freely recovered maximum"));
        if (!evidence.isEmpty()) QVERIFY(libraryDialog.grab().save(QDir(evidence).filePath(u"135-raychem-boot-details.png"_s)));
        libraryDialog.hide();

        Harness harness;
        harness.info.name = u"CatalogReview1.35 four-leg breakout"_s;
        LayoutNode junction;
        junction.id = u"branch"_s;
        junction.type = LayoutNodeType::Branch;
        harness.layoutNodes.push_back(junction);
        const std::array positions{QPointF(-220, 0), QPointF(220, 0), QPointF(0, -170), QPointF(0, 170)};
        for (int i = 0; i < 4; ++i) {
            LayoutNode end;
            end.id = u"end-%1"_s.arg(i + 1);
            end.type = LayoutNodeType::Branch;
            end.position = positions.at(size_t(i));
            harness.layoutNodes.push_back(end);
            LayoutSegment segment;
            segment.id = u"leg-%1"_s.arg(i + 1);
            segment.label = u"Leg %1"_s.arg(i + 1);
            segment.nodeA = junction.id;
            segment.nodeB = end.id;
            segment.lengthMm = 100;
            harness.layoutSegments.push_back(segment);
        }
        Document doc;
        doc.model()->setUserLibrary(stock);
        doc.model()->reset(harness);
        LayoutNodePanel panel(&doc);
        panel.setNode(junction.id);
        panel.resize(580, 265);
        panel.show();
        auto *choose = [&] {
            for (auto *button : panel.findChildren<QPushButton *>())
                if (button->text().startsWith(u"Choose Breakout Boot")) return button;
            return static_cast<QPushButton *>(nullptr);
        }();
        QVERIFY(choose && choose->isEnabled());
        const auto assign = [&](bool include) {
            QTimer driver;
            int phase = 0;
            connect(&driver, &QTimer::timeout, &panel, [&] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!dialog) return;
                const auto close = qScopeGuard([&] { if (phase < 0) dialog->reject(); });
                if (dialog->windowTitle() == u"Choose Breakout Boot" && phase == 0) {
                    phase = -1;
                    auto *query = named<QLineEdit>(*dialog, u"Search catalog choices"_s);
                    auto *results = named<QListWidget>(*dialog, u"Catalog choice results"_s);
                    auto *buttons = dialog->findChild<QDialogButtonBox *>();
                    QVERIFY(query && results && buttons);
                    query->setText(u"462A011-25-0"_s);
                    QCOMPARE(results->count(), 1);
                    QTest::mouseClick(results->viewport(), Qt::LeftButton, Qt::NoModifier, results->visualItemRect(results->item(0)).center());
                    auto *ok = buttons->button(QDialogButtonBox::Ok);
                    QVERIFY(ok && ok->isEnabled());
                    phase = 1;
                    ok->click();
                } else if (dialog->windowTitle() == u"Map Breakout Openings" && phase == 1) {
                    phase = -1;
                    auto *box = dialog->findChild<QCheckBox *>();
                    auto *buttons = dialog->findChild<QDialogButtonBox *>();
                    QVERIFY(box && buttons && !box->isChecked());
                    auto *ok = buttons->button(QDialogButtonBox::Ok);
                    QVERIFY(ok);
                    int i = 0;
                    for (auto *open : dialog->findChildren<QComboBox *>()) open->setCurrentIndex(++i);
                    QCOMPARE(i, 4);
                    QVERIFY(ok->isEnabled());
                    if (include) {
                        auto *min = named<QDoubleSpinBox>(*dialog, u"Minimum finished OD for Leg 2"_s);
                        auto *max = named<QDoubleSpinBox>(*dialog, u"Maximum finished OD for Leg 2"_s);
                        QVERIFY(min && max);
                        min->setValue(7.5);
                        QVERIFY(!ok->isEnabled());
                        max->setValue(8.0);
                        QVERIFY(ok->isEnabled());
                    }
                    box->setChecked(include);
                    if (include && !evidence.isEmpty())
                        QVERIFY(dialog->grab().save(QDir(evidence).filePath(u"135-breakout-opening-map.png"_s)));
                    phase = 2;
                    ok->click();
                }
            });
            driver.start(15);
            choose->click();
            driver.stop();
            QCOMPARE(phase, 2);
        };
        const auto quantity = [](const Harness &project, const Library &library) {
            int result = 0;
            for (const auto &item : bom::buildBom(project, library).parts)
                if (item.category == bom::PartCategory::Boot && item.partNumber == u"820055-000") result += item.quantity;
            return result;
        };
        assign(false);
        QCOMPARE(quantity(doc.model()->harness(), doc.model()->library()), 0);
        const auto *assigned = doc.model()->find<LayoutNode>(junction.id);
        QVERIFY(assigned);
        QCOMPARE(assigned->extra.value(u"breakoutOpenings").toObject().size(), 4);
        QCOMPARE(calc::evaluateBreakoutBoot(doc.model()->harness(), doc.model()->library(), *assigned, *breakout).status,
                 calc::InstalledBootStatus::Unknown);
        assign(true);
        QCOMPARE(quantity(doc.model()->harness(), doc.model()->library()), 1);
        auto changed = doc.model()->harness();
        changed.layoutSegments.pop_back();
        QCOMPARE(quantity(changed, doc.model()->library()), 0);
        const QTemporaryDir temp;
        const auto project = QDir(qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR", temp.path())).filePath(u"CatalogReview1.35_Breakout_Test.tbh"_s);
        QVERIFY2(doc.saveAs(project, &error), qPrintable(error));
        Document reopened;
        QVERIFY2(reopened.open(project, &error), qPrintable(error));
        QVERIFY(catalogPartByReference(reopened.model()->library(), catalogReference(*breakout)));
        QCOMPARE(quantity(reopened.model()->harness(), reopened.model()->library()), 1);
        const auto *saved = reopened.model()->find<LayoutNode>(junction.id);
        QVERIFY(saved);
        const auto fit = calc::evaluateBreakoutBoot(reopened.model()->harness(), reopened.model()->library(), *saved, *breakout);
        QCOMPARE(fit.status, calc::InstalledBootStatus::Conditional);
        QVERIFY(fit.condition.contains(u"at J"));
    }

    void catalogReview134Pro8WireProperties()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const auto original = QDir(temporary.path()).filePath(u"Pro8_Partly_Wired_Test.tbh"_s);
        QVERIFY(QFile::copy(u":/test-projects/Pro8_Partly_Wired_Test.tbh"_s, original));
        QString error;
        Theme theme;
        MainWindow window(&theme);
        auto *document = window.findChild<Document *>();
        auto *selection = window.findChild<SelectionModel *>();
        auto *dock = window.findChild<QDockWidget *>(u"propertiesDock"_s);
        QVERIFY(document && selection && dock);
        auto *scroll = qobject_cast<QScrollArea *>(dock->widget());
        QVERIFY(scroll);
        auto *properties = qobject_cast<PropertiesPanel *>(scroll->widget());
        QVERIFY(properties);
        document->model()->setUserLibrary(libraryStore::defaultLibrary());
        QVERIFY2(document->open(original, &error), qPrintable(error));
        const auto loaded = document->model()->harness().wires.front();
        QVERIFY(describeWireEnd(document->model()->harness(), loaded.endA).endsWith(u"A2"));
        QVERIFY(describeWireEnd(document->model()->harness(), loaded.endB).endsWith(u"B2"));
        Selection chosen;
        chosen.wires.insert(loaded.id);
        selection->setSelection(chosen);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        if (qEnvironmentVariableIsSet("TBH_134_EXPECTED_DPR")) {
            const auto expected = qEnvironmentVariable("TBH_134_EXPECTED_DPR").toDouble();
            QVERIFY(std::abs(window.devicePixelRatioF() - expected) < 0.01);
        }
        qInfo("PRO 8 Properties device pixel ratio %.3f", double(window.devicePixelRatioF()));
        qInfo("First frame dock %d, content %d, viewport %d", dock->width(), properties->width(), scroll->viewport()->width());
        QCOMPARE(scroll->horizontalScrollBar()->maximum(), 0);
        QVERIFY(properties->width() <= scroll->viewport()->width());
        QCOMPARE(document->model()->harness().wires.front(), loaded);

        auto *panel = qobject_cast<WirePanel *>(properties->currentWidget());
        QVERIFY(panel);
        auto *family = named<QComboBox>(*panel, u"Wire type"_s);
        auto *gauge = named<QComboBox>(*panel, u"Gauge size"_s);
        auto *number = named<QLineEdit>(*panel, u"Part number"_s);
        QVERIFY(family && gauge && number && number->isReadOnly());
        for (const auto &label : {u"TXL"_s, u"GXL"_s, u"SXL"_s, u"M22759/18"_s, u"M22759/32"_s})
            QVERIFY(family->findText(label) >= 0 && family->findText(label) == family->findData(label));
        const auto evidence = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR");
        const auto capture = [&](const QString &filename) {
            QApplication::processEvents();
            return evidence.isEmpty() || window.grab().save(QDir(evidence).filePath(filename));
        };
        QVERIFY(capture(u"134-properties-first-frame.png"_s));
        const auto selectFamily = [&](const QString &name) {
            const int index = family->findData(name);
            QVERIFY(index >= 0);
            family->setCurrentIndex(index);
            emit family->activated(index);
        };
        selectFamily(u"M22759/32"_s);
        QCOMPARE(document->model()->harness().wires.front().gauge, loaded.gauge);
        QVERIFY(number->text().isEmpty());
        gauge->setEditText(u"20"_s);
        emit gauge->lineEdit()->editingFinished();
        QCOMPARE(number->text(), u"M22759/32-20-29"_s);
        QCOMPARE(calc::wireOuterDiameter(document->model()->library(), document->model()->harness().wires.front()).odMm, 1.27);
        QVERIFY(capture(u"134-wire-properties.png"_s));
        selectFamily(u"M22759/18"_s);
        const auto assigned = document->model()->harness().wires.front();
        QCOMPARE(assigned.gauge, (Gauge{20, GaugeSystem::Awg}));
        QCOMPARE(assigned.baseColor, loaded.baseColor);
        QCOMPARE(assigned.stripeColor, loaded.stripeColor);
        QCOMPARE(number->text(), u"M22759/18-20-29"_s);
        const auto diameter = calc::wireOuterDiameter(document->model()->library(), assigned);
        QCOMPARE(diameter.odMm, 1.2954);
        QVERIFY(diameter.estimated);
        const auto bundle = calc::bundleDiameter(document->model()->harness(), document->model()->library(), {assigned.id});
        QCOMPARE(bundle.estimatedWireIds, std::vector<QString>{assigned.id});
        auto fitLibrary = document->model()->library();
        auto fitHarness = document->model()->harness();
        const auto pin = std::get<PinRef>(assigned.endA);
        auto housing = std::find_if(fitHarness.connectors.begin(), fitHarness.connectors.end(), [&](const auto &c) {
            return c.id == pin.connectorId;
        });
        QVERIFY(housing != fitHarness.connectors.end());
        auto cavity = std::find_if(housing->pins.begin(), housing->pins.end(), [&](const auto &p) { return p.id == pin.pinId; });
        QVERIFY(cavity != housing->pins.end());
        cavity->sealPartNumber = u"TEST-SEAL-RANGE"_s;
        PinPart seal;
        seal.kind = PinPartKind::Seal;
        seal.partNumber = cavity->sealPartNumber;
        seal.insulationMinMm = 1.0;
        seal.insulationMaxMm = 1.5;
        fitLibrary.pinParts.push_back(seal);
        std::vector<calc::Problem> problems;
        calc::addPartProblems(fitHarness, fitLibrary, problems);
        QVERIFY(std::any_of(problems.cbegin(), problems.cend(), [](const auto &problem) {
            return problem.code == DiagnosticCode::SealInsulationDiameter
                && problem.message.contains(u"estimated family insulation diameter");
        }));
        const auto bill = bom::buildBom(document->model()->harness(), document->model()->library());
        QCOMPARE(bill.cutList.front().wireTypeName, u"M22759/18-20-29"_s);
        QCOMPARE(bill.wires.front().wireTypeId, assigned.wireTypeId);
        gauge->setEditText(u"10"_s);
        emit gauge->lineEdit()->editingFinished();
        QVERIFY(number->text().isEmpty());
        QVERIFY(document->model()->harness().wires.front().wireTypeId.isEmpty());
        QCOMPARE(family->currentText(), u"M22759/18"_s);
        document->undoStack()->undo();
        QCOMPARE(number->text(), u"M22759/18-20-29"_s);
        document->undoStack()->redo();
        QVERIFY(number->text().isEmpty());
        document->undoStack()->undo();
        const QDir output(evidence.isEmpty() ? temporary.path() : evidence);
        const auto project = output.filePath(u"CatalogReview134_Pro8_Tefzel.tbh"_s);
        QVERIFY2(document->saveAs(project, &error), qPrintable(error));
        Document reopened;
        reopened.model()->setUserLibrary({});
        QVERIFY2(reopened.open(project, &error), qPrintable(error));
        QCOMPARE(reopened.model()->harness().wires.front(), assigned);
        QVERIFY(calc::wireOuterDiameter(reopened.model()->library(), assigned).estimated);

        const auto priorFont = QApplication::font();
        const auto restore = qScopeGuard([&] { QApplication::setFont(priorFont); });
        window.resize(1450, 820);
        for (const bool enlarged : {false, true}) {
            if (enlarged) {
                auto font = priorFont;
                font.setPointSizeF(priorFont.pointSizeF() * 1.4);
                QApplication::setFont(font);
            }
            for (int width : {360, 390, 540, 360}) {
                dock->setFixedWidth(width);
                QApplication::processEvents();
                QCOMPARE(dock->width(), width);
                QCOMPARE(scroll->horizontalScrollBar()->maximum(), 0);
                QVERIFY(properties->width() <= scroll->viewport()->width());
                QVERIFY(number->isVisible() && number->width() > 0);
            }
        }

        auto testHarness = document->model()->harness();
        auto &connector = testHarness.connectors.front();
        connector.label = QString(95, u'W');
        connector.description = u"Diagnostic wiring description. "_s.repeated(12);
        const auto connectorId = connector.id;
        FreeEnd lead;
        lead.id = u"width-lead"_s;
        lead.label = QString(150, u'W');
        FreeEnd eyelet = lead;
        eyelet.id = u"width-eyelet"_s;
        eyelet.kind = FreeEndKind::Eyelet;
        eyelet.terminalPartNumber = QString(150, u'A');
        testHarness.freeEnds.insert(testHarness.freeEnds.end(), {lead, eyelet});
        const auto a = testing::node(u"width-a"_s, LayoutNodeType::Branch, {});
        const auto b = testing::node(u"width-b"_s, LayoutNodeType::Branch, {});
        testHarness.layoutNodes.insert(testHarness.layoutNodes.end(), {a, b});
        const auto branch = testing::segment(u"width-branch"_s, a.id, b.id, 100);
        testHarness.layoutSegments.push_back(branch);
        document->model()->reset(testHarness);
        Selection connectorSelection, leadSelection, eyeletSelection, branchSelection;
        connectorSelection.connectors.insert(connectorId);
        leadSelection.freeEnds.insert(lead.id);
        eyeletSelection.freeEnds.insert(eyelet.id);
        branchSelection.layoutSegments.insert(branch.id);
        for (const auto &item : {connectorSelection, leadSelection, eyeletSelection, branchSelection}) {
            selection->setSelection(item);
            QApplication::processEvents();
            QCOMPARE(scroll->horizontalScrollBar()->maximum(), 0);
            QVERIFY(properties->currentWidget()->width() <= scroll->viewport()->width());
        }
    }

    void catalogReview134DeliberateArticle()
    {
        Library library = libraryStore::defaultLibrary();
        const auto existing = std::find_if(library.catalogParts.cbegin(), library.catalogParts.cend(), [](const auto &part) {
            return wireOrderingDesignation(part) == u"M22759/32-20-29";
        });
        QVERIFY(existing != library.catalogParts.cend());
        auto alternate = *existing;
        alternate[u"manufacturer"] = u"Regression fixture"_s;
        alternate[u"partNumber"] = u"TEST-EXACT-20-29"_s;
        const auto alternateId = catalogReference(alternate);
        library.catalogParts.push_back(alternate);
        Document doc;
        doc.model()->setUserLibrary(library);
        auto harness = testing::sample();
        auto &w = harness.wires.front();
        w.gauge = {20, GaugeSystem::Awg};
        w.baseColor = u"RED"_s;
        w.stripeColor = u"WHT"_s;
        w.wireTypeId.clear();
        doc.model()->reset(harness);
        WirePanel panel(&doc);
        panel.setWires({w.id});
        auto *family = named<QComboBox>(panel, u"Wire type"_s);
        auto *article = named<QComboBox>(panel, u"Wire article"_s);
        auto *number = named<QLineEdit>(panel, u"Part number"_s);
        QVERIFY(family && article && number);
        family->setCurrentIndex(family->findData(u"M22759/32"_s));
        emit family->activated(family->currentIndex());
        QCOMPARE(article->count(), 3);
        QVERIFY(doc.model()->harness().wires.front().wireTypeId.isEmpty() && number->text().isEmpty());
        article->setCurrentIndex(article->findData(alternateId));
        emit article->activated(article->currentIndex());
        QCOMPARE(doc.model()->harness().wires.front().wireTypeId, alternateId);
        QCOMPARE(number->text(), u"M22759/32-20-29"_s);
        doc.undoStack()->undo();
        QVERIFY(number->text().isEmpty());
        doc.undoStack()->redo();
        QCOMPARE(article->currentData().toString(), alternateId);
    }

    void catalogReview133CatalogAndFixtures()
    {
        namespace cat = io::catalog;
        QString error;
        const auto stock = beforeCatalogReview134();
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(stock.catalogParts.size(), size_t(1001));
        const auto *yellow = documentedConnector(stock, u"BMW"_s, u"61131378419"_s);
        const auto *white = documentedConnector(stock, u"BMW"_s, u"61131378417"_s);
        QVERIFY(yellow && white);
        const auto yellowName = u"E30 Euro ellipsoid • Outer low beam • yellow right-angle two-way housing"_s;
        const auto whiteName = u"E30 Euro ellipsoid • Inner high beam • white right-angle two-way housing"_s;
        const auto *eaton = documentedConnector(stock, u"Eaton"_s, u"8STA61620PN"_s);
        QVERIFY(eaton);

        LibraryDialog dialog(stock);
        auto *page = dialog.findChild<CatalogPage *>();
        QVERIFY(page);
        auto *search = named<QLineEdit>(*page, u"Search parts and sources"_s);
        auto *table = named<QTableWidget>(*page, u"Catalog results"_s);
        auto *verification = named<QComboBox>(*page, u"Verification filter"_s);
        auto *split = page->findChild<QSplitter *>();
        QVERIFY(search && table && verification && split);
        QTemporaryDir temporary;
        const auto evidence = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR");
        const QDir output(evidence.isEmpty() ? temporary.path() : evidence);
        const auto capture = [&](QWidget &widget, const QString &name) {
            return evidence.isEmpty() || widget.grab().save(output.filePath(name));
        };
        const QMap<QString, QString> names{{u"61131378419"_s, yellowName}, {u"61131378417"_s, whiteName}};
        const auto results = [&] {
            QMap<QString, QString> visible;
            for (int row = 0; row < table->rowCount(); ++row)
                visible[table->item(row, 2)->text()] = table->item(row, 9)->text();
            return visible;
        };
        dialog.show();
        for (const auto &category : {QString(), u"connectors"_s}) {
            page->restrictToCategory(category);
            for (const auto &query : {u"E30"_s, u"smiley"_s}) {
                search->setText(query);
                QCOMPARE(results(), names);
            }
            for (const auto &query : {u"E30 yellow"_s, u"yellow E30"_s, u"E30, low"_s, u"outer low"_s, u"61131378419"_s}) {
                search->setText(query);
                QCOMPARE(results(), (QMap<QString, QString>{{u"61131378419"_s, yellowName}}));
            }
            for (const auto &query : {u"E30 inside"_s, u"E30 high beam"_s, u"61131378417"_s}) {
                search->setText(query);
                QCOMPARE(results(), (QMap<QString, QString>{{u"61131378417"_s, whiteName}}));
            }
            search->setText(u"white high"_s);
            QCOMPARE(table->item(0, 2)->text(), u"61131378417"_s);
            QVERIFY(!results().contains(u"61131378419"_s));
        }
        search->setText(u"E30"_s);
        table->horizontalHeader()->resizeSection(9, 525);
        table->horizontalHeader()->moveSection(table->horizontalHeader()->visualIndex(2), 0);
        table->horizontalHeader()->moveSection(table->horizontalHeader()->visualIndex(9), 1);
        split->setSizes({760, 330});
        table->horizontalScrollBar()->setValue(0);
        table->selectRow(0);
        QVERIFY(capture(dialog, u"133-bmw-e30-connectors.png"_s));

        search->clear();
        page->restrictToCategory(u"wires-cables"_s);
        QCOMPARE(table->rowCount(), 156);
        QVERIFY(capture(dialog, u"133-wire-inventory.png"_s));
        const int referenceFilter = verification->findData(u"supplier-reference"_s);
        QVERIFY(referenceFilter >= 0);
        verification->setCurrentIndex(referenceFilter);
        QCOMPARE(table->rowCount(), 513);
        QVERIFY(capture(dialog, u"133-supplier-wires.png"_s));
        search->setText(u"M22759/33-26-06"_s);
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(table->item(0, 2)->text(), u"M22759/33-26-06"_s);
        verification->setCurrentIndex(0);
        search->setText(u"216375-002"_s);
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(table->item(0, 2)->text(), u"216375-002"_s);

        const auto bmwPack = [](const Library &library) {
            QFile file(u":/catalog/updates/bmw-e30-connectors-2026-12.json"_s);
            if (!file.open(QIODevice::ReadOnly)) qFatal("Missing BMW update");
            return cat::previewPack(file.readAll(), library);
        };
        auto legacy = beforeCatalogReview133();
        QCOMPARE(legacy.catalogParts.size(), size_t(845));
        const auto add = bmwPack(legacy);
        QVERIFY2(add.error.isEmpty(), qPrintable(add.error));
        legacy = cat::apply(legacy, add);
        QCOMPARE(cat::withUserLabel(legacy, *yellow).value(u"userLabel").toString(), yellowName);
        cat::setUserLabel(legacy, *yellow, QString());
        cat::setUserLabel(legacy, *white, u"Workshop • high beam"_s);
        const auto repeat = bmwPack(legacy);
        QVERIFY(repeat.error.isEmpty());
        for (const auto &row : repeat.rows) QCOMPARE(row.change, cat::Change::Duplicate);
        const auto restored = io::deserializeLibrary(io::serializeLibrary(cat::apply(legacy, repeat)), &error);
        QVERIFY2(restored, qPrintable(error));
        QVERIFY(cat::withUserLabel(*restored, *yellow).value(u"userLabel").toString().isEmpty());
        QCOMPARE(cat::withUserLabel(*restored, *white).value(u"userLabel").toString(), u"Workshop • high beam"_s);

        Document document;
        document.model()->setUserLibrary(stock);
        Harness harness;
        harness.info.name = u"CatalogReview1.33 BMW housings, Eaton pinout and metric wire"_s;
        harness.info.units = Units::Millimeters;
        for (const auto *part : {yellow, white, eaton}) {
            auto connector = testing::connector(u"c"_s + QString::number(harness.connectors.size() + 1),
                                                part->value(u"cavityCount").toInt());
            connector.partNumber = part->value(u"partNumber").toString();
            connector.manufacturer = part->value(u"manufacturer").toString();
            connector.extra[u"catalogRef"] = catalogReference(*part);
            if (part == eaton) {
                const auto labels = pinoutReference(*part).labels;
                for (qsizetype i = 0; i < labels.size(); ++i) connector.pins[size_t(i)].label = labels.at(i).toString();
            } else {
                for (auto &pin : connector.pins) {
                    pin.label = u""_s;
                    pin.terminalPartNumber = part == yellow ? u"61130007445"_s : u"61130007446"_s;
                }
            }
            harness.connectors.push_back(connector);
            harness.library.catalogParts.push_back(*part);
        }
        harness.schematic.placements[u"c1"_s].position = {80, 80};
        harness.schematic.placements[u"c2"_s].position = {560, 80};
        harness.schematic.placements[u"c3"_s].position = {80, 300};
        for (int i = 0; i < 6; ++i) {
            const auto id = u"lead"_s + QString::number(i);
            FreeEnd lead;
            lead.id = id;
            lead.label = i < 2 ? u"Metric sample"_s : u"Cable sample"_s;
            harness.freeEnds.push_back(lead);
            harness.schematic.placements[id].position = {i % 2 == 0 ? 340.0 : 560.0, 330.0 + 48.0 * (i / 2)};
        }
        auto wire = testing::wire(u"metric"_s, FreeEndRef{u"lead0"_s}, FreeEndRef{u"lead1"_s});
        wire.gauge = {0.35, GaugeSystem::Mm2};
        wire.baseColor = u"ORN"_s;
        harness.wires.push_back(wire);
        const Gauge boundary{1.0, GaugeSystem::Mm2};
        for (const auto &label : {u"1"_s, u"2"_s}) {
            auto connection = testing::wire(u"boundary"_s + label, PinRef{u"c1"_s, u"c1"_s + label},
                                            PinRef{u"c2"_s, u"c2"_s + label});
            connection.gauge = boundary;
            harness.wires.push_back(connection);
        }
        harness.wires.push_back(testing::wire(u"can-a"_s, FreeEndRef{u"lead2"_s}, FreeEndRef{u"lead3"_s}));
        harness.wires.push_back(testing::wire(u"can-b"_s, FreeEndRef{u"lead4"_s}, FreeEndRef{u"lead5"_s}));
        const std::vector<QString> conductors{u"can-a"_s, u"can-b"_s};
        auto cable = testing::cable(u"can"_s, u"Shielded CAN pair"_s, conductors);
        cable.source = CableSource::Bought;
        harness.cables.push_back(cable);
        document.model()->reset(harness);
        const auto wirePart = std::find_if(stock.catalogParts.cbegin(), stock.catalogParts.cend(), [](const auto &part) {
            return part.value(u"partNumber").toString() == u"28487"
                && part.value(u"manufacturer").toString() == u"HELUKABEL";
        });
        QVERIFY(wirePart != stock.catalogParts.cend());
        WirePanel panel(&document);
        panel.setWires({wire.id});
        auto *type = named<QComboBox>(panel, u"Wire type"_s);
        QVERIFY(type);
        const auto &library = document.model()->library();
        const auto *projected = library.wireType(catalogReference(*wirePart));
        QVERIFY(projected);
        const int wireIndex = type->findData(projected->extra.value(u"wireFamily").toString());
        QVERIFY(wireIndex >= 0);
        QVERIFY(!type->itemText(wireIndex).contains(u"approx."));
        type->setCurrentIndex(wireIndex);
        QVERIFY(QMetaObject::invokeMethod(type, "activated", Q_ARG(int, wireIndex)));
        const auto &selected = document.model()->harness().wires.front();
        QCOMPARE(selected.gauge, (Gauge{0.35, GaugeSystem::Mm2}));
        const auto diameter = calc::wireOuterDiameter(document.model()->library(), selected);
        QCOMPARE(diameter.odMm, 1.3);
        QVERIFY(!diameter.estimated);
        panel.show();
        QVERIFY(capture(panel, u"133-wire-selection.png"_s));
        const auto cables = catalogCables(document.model()->library(), 2);
        QCOMPARE(cables.size(), size_t(2));
        QMap<QString, double> cableDiameters;
        for (const auto *choice : cables)
            cableDiameters[choice->value(u"partNumber").toString()] = choice->value(u"jacketMm").toDouble();
        QCOMPARE(cableDiameters, (QMap<QString, double>{{u"CB3729-000"_s, 3.63}, {u"325411-000"_s, 3.43}}));
        QVERIFY(catalogCables(document.model()->library(), 0).empty());
        QVERIFY(catalogCables(document.model()->library(), 3).empty());
        CablePanel cablePanel(&document);
        cablePanel.setCable(cable.id);
        auto *chooseCable = named<QPushButton>(cablePanel, u"Choose Cable from Catalog…"_s);
        QVERIFY(chooseCable && chooseCable->isEnabled());
        bool selectedCable = false;
        QTimer::singleShot(0, [&] {
            if (auto *picker = qobject_cast<QInputDialog *>(QApplication::activeModalWidget())) {
                const auto cableItems = picker->comboBoxItems();
                const auto can = std::find_if(cableItems.cbegin(), cableItems.cend(), [](const auto &item) {
                    return item.contains(u"CB3729-000");
                });
                selectedCable = cableItems.size() == 2 && can != cableItems.cend();
                if (selectedCable) picker->setTextValue(*can);
                picker->accept();
            }
        });
        chooseCable->click();
        QVERIFY(selectedCable);
        const auto &built = document.model()->harness();
        QCOMPARE(built.cables.front().partNumber, u"CB3729-000"_s);
        QCOMPARE(built.cables.front().jacketOdMm, std::optional(3.63));
        const auto bundle = calc::bundleDiameter(built, document.model()->library(), conductors);
        QCOMPARE(bundle.wireCount, 2);
        QVERIFY(bundle.estimatedWireIds.empty());
        QVERIFY(std::abs(bundle.diameterMm - 3.63 / std::sqrt(built.settings.packingFactor)) < 1e-9);
        const auto choices = pinPartChoices(document.model()->library(), u"61131378419"_s,
                                            PinPartKind::Terminal, catalogReference(*yellow));
        for (const auto &number : {u"61130007445"_s, u"61130007446"_s}) {
            const auto choice = std::find_if(choices.cbegin(), choices.cend(), [&](const auto &item) {
                return item.partNumber == number;
            });
            QVERIFY(choice != choices.cend() && choice->madeForHousing && choice->part);
            QCOMPARE(calc::wireSizeFit(*choice->part, boundary), calc::Fit::Fits);
        }
        const auto project = output.filePath(u"CatalogReview133_Library.tbh"_s);
        QVERIFY2(document.saveAs(project, &error), qPrintable(error));
        Document reopened;
        QVERIFY2(reopened.open(project, &error), qPrintable(error));
        QCOMPARE(reopened.model()->harness().connectors, harness.connectors);
        QCOMPARE(reopened.model()->harness().wires.front().wireTypeId, catalogReference(*wirePart));
        QCOMPARE(reopened.model()->harness().cables.front().jacketOdMm, std::optional(3.63));
        QMap<QString, int> repairLeads;
        int seals = 0;
        for (const auto &part : bom::buildBom(reopened.model()->harness(), reopened.model()->library()).parts) {
            if (part.category == bom::PartCategory::Terminal) repairLeads[part.partNumber] += part.quantity;
            if (part.category == bom::PartCategory::Seal) seals += part.quantity;
        }
        QCOMPARE(repairLeads, (QMap<QString, int>{{u"61130007445"_s, 2}, {u"61130007446"_s, 2}}));
        QCOMPARE(seals, 0);
        const auto *savedHousing = catalogPartByReference(reopened.model()->library(), catalogReference(*yellow));
        QVERIFY(savedHousing);
        QCOMPARE(savedHousing->value(u"userLabel").toString(), yellowName);
    }

    void catalogReview133MixedContactRendering()
    {
        const auto stock = libraryStore::defaultLibrary();
        const auto *part = documentedConnector(stock, u"Eaton"_s, u"8STA61620PN"_s);
        QVERIFY(part);
        const auto ref = pinoutReference(*part);
        QCOMPARE(ref.kind, PinoutKind::Physical);
        const auto face = ref.views.first().toObject();
        QCOMPARE(face.value(u"view").toString(), u"mating"_s);
        QVERIFY(face.value(u"contactSizingSource").toString().contains(u"page=48"_s));
        const auto points = face.value(u"cavities").toArray();
        QJsonObject expected;
        for (int i = 1; i <= 16; ++i) expected[QString::number(i)] = u"22D"_s;
        for (const auto label : u"ABCD"_s) expected[QString(label)] = u"12"_s;
        QVERIFY(pinoutContactClassesMatch(face, expected));

        QMap<QString, QPointF> centers;
        QJsonArray swapped;
        for (const auto &point : points) {
            auto cavity = point.toObject();
            const auto label = cavity.value(u"label").toString();
            const bool large = expected.value(label).toString() == u"12";
            centers[label] = {cavity.value(u"x").toDouble(), cavity.value(u"y").toDouble()};
            QCOMPARE(cavity.value(u"contactDiameterMaxMm").toDouble(), large ? 2.40 : 0.76);
            QCOMPARE(cavity.value(u"contactMaxA").toDouble(), large ? 23.0 : 5.0);
            QCOMPARE(cavity.value(u"contactGender").toString(), u"male"_s);
            if (label == u"1" || label == u"A") {
                cavity[u"contactSize"] = large ? u"22D"_s : u"12"_s;
                cavity[u"displayRadius"] = large ? 0.38 : 1.20;
            }
            swapped.append(cavity);
        }
        QVERIFY(centers[u"A"_s].y() < centers[u"B"_s].y());
        QVERIFY(centers[u"B"_s].x() > centers[u"A"_s].x());
        QVERIFY(centers[u"C"_s].y() > centers[u"D"_s].y());
        QVERIFY(centers[u"D"_s].x() < centers[u"C"_s].x());
        auto wrong = face;
        wrong[u"cavities"] = swapped;
        QVERIFY(!pinoutContactClassesMatch(wrong, expected));

        QMap<QString, double> renderedWidths;
        QString renderedCaption;
        const auto out = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR");
        bool captured = out.isEmpty();
        QTimer::singleShot(0, [&] {
            auto *viewer = QApplication::activeModalWidget();
            if (!viewer) return;
            const auto close = qScopeGuard([&] { if (auto *modal = qobject_cast<QDialog *>(viewer)) modal->reject(); });
            auto *graphics = viewer->findChild<QGraphicsView *>();
            if (!graphics || !graphics->scene()) return;
            if (const auto *caption = viewer->findChild<QLabel *>(u"catalogPinoutOrientation"_s))
                renderedCaption = caption->text();
            for (auto *item : graphics->scene()->items()) {
                const auto *ellipse = qgraphicsitem_cast<QGraphicsEllipseItem *>(item);
                if (ellipse && !item->data(0).toString().isEmpty())
                    renderedWidths[item->data(0).toString()] = ellipse->rect().width();
            }
            if (!out.isEmpty()) captured = viewer->grab().save(QDir(out).filePath(u"133-eaton-8sta61620pn.png"_s));
        });
        showCatalogConnectorFace(*part, nullptr);
        QVERIFY(captured);
        QVERIFY(renderedCaption.contains(u"Proportional to published contact diameters"));
        QCOMPARE(renderedWidths.size(), expected.size());
        const double small = renderedWidths.value(u"1"_s);
        QVERIFY(small > 0);
        for (auto it = expected.constBegin(); it != expected.constEnd(); ++it) {
            const double ratio = it.value().toString() == u"12" ? 2.40 / 0.76 : 1.0;
            QVERIFY2(std::abs(renderedWidths.value(it.key()) / small - ratio) < 0.001, qPrintable(it.key()));
        }
    }

    void catalogReview132PinoutCoverage()
    {
        const Library stock = beforeCatalogReview133();
        QMap<PinoutKind, int> counts;
        int records = 0;
        for (const auto &part : stock.catalogParts) {
            const auto ref = pinoutReference(part);
            if (part.value(u"category").toString() != u"connectors") {
                QVERIFY(ref.kind == PinoutKind::Unverified);
                continue;
            }
            ++records;
            ++counts[ref.kind];
            if (ref.kind == PinoutKind::Unverified) continue;
            const auto pn = part.value(u"partNumber").toString();
            QVERIFY2(isCatalogPublicLink(ref.source.value(u"url").toString()), qPrintable(pn));
            if (ref.kind == PinoutKind::Pole) {
                QCOMPARE(part.value(u"family").toString(), u"RADLOK"_s);
                QVERIFY(ref.labels.isEmpty() && ref.views.isEmpty());
                QCOMPARE(part.value(u"cavityCount").toInt(), 1);
                continue;
            }
            QCOMPARE(ref.labels.size(), part.value(u"cavityCount").toInt());
            if (ref.kind == PinoutKind::Labels) continue;
            QVERIFY2(!ref.views.isEmpty(), qPrintable(pn));
            const auto face = ref.views.first().toObject();
            QVERIFY2(!face.value(u"keying").toString().isEmpty(), qPrintable(pn));
            const auto points = face.value(u"cavities").toArray();
            QCOMPARE(points.size(), ref.labels.size());
            QSet<QString> labels;
            for (qsizetype i = 0; i < points.size(); ++i) {
                const auto a = points.at(i).toObject();
                labels.insert(a.value(u"label").toString());
                for (qsizetype j = 0; j < i; ++j) {
                    const auto b = points.at(j).toObject();
                    QVERIFY2(a.value(u"x") != b.value(u"x") || a.value(u"y") != b.value(u"y"), qPrintable(pn));
                }
            }
            QCOMPARE(labels.size(), points.size());
            if (ref.kind == PinoutKind::Insert) {
                QVERIFY2(part.value(u"physicalFaces").toArray().isEmpty(), qPrintable(pn));
                QVERIFY(catalogPinoutCaption(part).startsWith(u"Insert only"));
            }
        }
        QCOMPARE(records, 458);
        QCOMPARE(counts[PinoutKind::Pole], 125);
        QCOMPARE(counts[PinoutKind::Physical], 128);
        QCOMPARE(counts[PinoutKind::Insert], 166);
        QCOMPARE(counts[PinoutKind::Labels], 4);
        QCOMPARE(counts[PinoutKind::Unverified], 35);
        const auto get = [&](const QString &number) {
            const auto *p = documentedConnector(stock, u"TE Connectivity"_s, number);
            return p ? *p : QJsonObject{};
        };
        const auto checkReference = [&](const QString &pn, PinoutKind kind, int count, const QString &view = {}) {
            const auto part = get(pn);
            const auto ref = pinoutReference(part);
            QVERIFY2(ref.kind == kind, qPrintable(pn));
            QVERIFY2(part.value(u"physicalFaces").toArray().isEmpty(), qPrintable(pn));
            QJsonArray expected;
            for (int i = 1; i <= count; ++i) expected.append(QString::number(i));
            QCOMPARE(ref.labels, expected);
            if (kind == PinoutKind::Labels) {
                QVERIFY2(ref.views.isEmpty(), qPrintable(pn));
            } else {
                QCOMPARE(ref.views.size(), 1);
                const auto face = ref.views.first().toObject();
                QCOMPARE(face.value(u"view").toString(), view);
                QJsonArray positions;
                for (const auto &p : face.value(u"cavities").toArray())
                    positions.append(p.toObject().value(u"label"));
                QCOMPARE(positions, expected);
            }
        };
        checkReference(u"DTM04-2P"_s, PinoutKind::Insert, 2, u"mating"_s);
        checkReference(u"DTM06-3S"_s, PinoutKind::Insert, 3, u"wire-entry"_s);
        checkReference(u"6473418-1"_s, PinoutKind::Insert, 26, u"mating"_s);
        checkReference(u"6437288-2"_s, PinoutKind::Insert, 34, u"mating"_s);
        checkReference(u"2-6447232-3"_s, PinoutKind::Insert, 34, u"mating"_s);
        checkReference(u"6437288-1"_s, PinoutKind::Labels, 34);
        checkReference(u"6437288-6"_s, PinoutKind::Labels, 26);
        checkReference(u"9-6437287-8"_s, PinoutKind::Labels, 26);
        checkReference(u"9-6437287-9"_s, PinoutKind::Labels, 26);
        checkReference(u"AS610-35SN"_s, PinoutKind::Insert, 13, u"mating"_s);
        checkReference(u"AS612-35SN"_s, PinoutKind::Insert, 22, u"mating"_s);
        for (const auto &number : {u"AS610-98SN"_s, u"AS612-98SN"_s, u"AS614-97SN"_s}) {
            const auto ref = pinoutReference(get(number));
            QCOMPARE(ref.kind, PinoutKind::Insert);
            const auto cavities = ref.views.first().toObject().value(u"cavities").toArray();
            const auto left = cavities.at(1).toObject();
            QCOMPARE(left.value(u"label").toString(), u"B"_s);
            QVERIFY(left.value(u"x").toDouble() < 0.5);
            if (number == u"AS614-97SN") {
                QSet<QString> large;
                for (const auto &cavity : cavities)
                    if (cavity.toObject().value(u"contactSize").toString() == u"16")
                        large.insert(cavity.toObject().value(u"label").toString());
                QCOMPARE(large, (QSet<QString>{u"C"_s, u"G"_s, u"L"_s, u"M"_s}));
            }
        }
        const auto current = libraryStore::defaultLibrary();
        const auto *exactHermetic = documentedConnector(current, u"TE Connectivity"_s, u"AS07PT14-97PN"_s);
        QVERIFY(exactHermetic);
        const auto hermetic = pinoutReference(*exactHermetic);
        QCOMPARE(hermetic.kind, PinoutKind::Insert);
        QCOMPARE(hermetic.labels.size(), 12);
        const auto maleCavities = hermetic.views.first().toObject().value(u"cavities").toArray();
        const auto femaleCavities = pinoutReference(get(u"AS614-97SN"_s)).views.first().toObject().value(u"cavities").toArray();
        for (qsizetype i = 0; i < maleCavities.size(); ++i) {
            const auto male = maleCavities.at(i).toObject();
            const auto female = femaleCavities.at(i).toObject();
            QCOMPARE(male.value(u"label"), female.value(u"label"));
            QVERIFY(std::abs(male.value(u"x").toDouble() + female.value(u"x").toDouble() - 1) < 1e-6);
            QCOMPARE(male.value(u"y"), female.value(u"y"));
        }
        const auto *eaton = documentedConnector(stock, u"Eaton"_s, u"8STA62039PN"_s);
        QVERIFY(eaton);
        const auto eatonRef = pinoutReference(*eaton);
        QCOMPARE(eatonRef.kind, PinoutKind::Insert);
        const auto eatonPoints = eatonRef.views.first().toObject().value(u"cavities").toArray();
        QSet<QString> large;
        for (const auto &cavity : eatonPoints)
            if (cavity.toObject().value(u"contactSize").toString() == u"16")
                large.insert(cavity.toObject().value(u"label").toString());
        QCOMPARE(large, (QSet<QString>{u"m"_s, u"r"_s}));
        const auto *sicma = documentedConnector(stock, u"FCI"_s, u"211PC249S8033"_s);
        QVERIFY(sicma);
        const auto sicmaFace = pinoutReference(*sicma).views.first().toObject();
        QCOMPARE(sicmaFace.value(u"view").toString(), u"wire-entry"_s);
        const QSet<QString> largeSicma{u"1"_s, u"8"_s, u"9"_s, u"16"_s, u"17"_s, u"24"_s};
        const auto sicmaCavities = sicmaFace.value(u"cavities").toArray();
        QCOMPARE(sicmaCavities.size(), 24);
        for (const auto &point : sicmaCavities) {
            const auto cavity = point.toObject();
            const bool largeTerminal = largeSicma.contains(cavity.value(u"label").toString());
            QCOMPARE(cavity.value(u"contactWidthMm").toDouble(), largeTerminal ? 2.8 : 1.5);
            QVERIFY(cavity.value(u"contactDiameterMaxMm").isUndefined());
        }
        // In mating views, the socket has B on the left. The pin insert has B on the right.
        const QJsonArray letters{u"A"_s, u"B"_s, u"C"_s, u"D"_s};
        for (const auto &pn : {u"AS012-04PN"_s, u"AS112-04PN"_s, u"AS212-04PN"_s, u"AS612-04SN"_s}) {
            const auto part = get(pn);
            const auto ref = pinoutReference(part);
            QVERIFY2(ref.kind == PinoutKind::Insert, qPrintable(pn));
            QCOMPARE(ref.labels, letters);
            QCOMPARE(ref.views.size(), 1);
            const auto face = ref.views.first().toObject();
            QCOMPARE(face.value(u"view").toString(), u"mating"_s);
            const auto points = face.value(u"cavities").toArray();
            QCOMPARE(points.size(), 4);
            const bool socket = pn == u"AS612-04SN";
            QCOMPARE(part.value(u"contacts").toString(), socket ? u"female"_s : u"male"_s);
            const double x[] = {0.5, socket ? 0.2664 : 0.7336, 0.5, socket ? 0.7336 : 0.2664};
            const double y[] = {0.26, 0.444, 0.6328, 0.444};
            for (int i = 0; i < 4; ++i) {
                const auto p = points.at(i).toObject();
                QCOMPARE(p.value(u"label"), letters.at(i));
                QCOMPARE(p.value(u"x").toDouble(), x[i]);
                QCOMPARE(p.value(u"y").toDouble(), y[i]);
            }
        }
        auto mixed = get(u"HDP26-24-9SN"_s);
        QVERIFY(pinoutReference(mixed).kind == PinoutKind::Insert);
        mixed[u"partNumber"] = u"HDP26-24-91SN-P064"_s;
        QVERIFY(pinoutReference(mixed).kind == PinoutKind::Unverified);
        auto previous = get(u"DTM04-4P"_s);
        QVERIFY(pinoutReference(previous).kind == PinoutKind::Physical);
        auto sources = previous.value(u"sources").toArray();
        const int index = previous.value(u"physicalFaces").toArray().first().toObject().value(u"sourceIndex").toInt();
        auto drawing = sources.at(index).toObject();
        drawing[u"status"] = u"superseded"_s;
        sources[index] = drawing;
        previous[u"sources"] = sources;
        QVERIFY(pinoutReference(previous).kind == PinoutKind::Unverified);
        const auto topLeft = [&](const QString &pn) {
            const auto ref = pinoutReference(get(pn));
            return ref.views.at(0).toObject().value(u"cavities").toArray().at(0).toObject().value(u"label").toString();
        };
        QCOMPARE(topLeft(u"DT04-3P"_s), u"A"_s);
        QCOMPARE(topLeft(u"DT06-3S"_s), u"B"_s);
        // TE DTM06-08SX A2, sheet 1. Two ribs up, 1–4 above 8–5.
        const auto eight = pinoutReference(get(u"DTM06-08SA"_s)).views.at(0).toObject().value(u"cavities").toArray();
        QStringList byRow;
        for (const auto &point : eight) byRow << point.toObject().value(u"label").toString();
        QCOMPARE(byRow.join(u','), u"1,2,3,4,8,7,6,5"_s);
        QVERIFY(eight.at(0).toObject().value(u"y").toDouble() < eight.at(4).toObject().value(u"y").toDouble());
        QCOMPARE(topLeft(u"DTM06-08SA-E007"_s), u"4"_s);
        QCOMPARE(topLeft(u"1473416-1"_s), u"1"_s);
        const auto plug = get(u"DTM06-08SA"_s);
        const auto insert = get(u"HD36-18-6SN"_s);
        QVERIFY(pinoutReference(plug).kind == PinoutKind::Physical);
        QVERIFY(pinoutReference(insert).kind == PinoutKind::Insert);
        QVERIFY(!catalogPinoutIllustration(plug).isNull());
        QVERIFY(!catalogPinoutIllustration(insert).isNull());
        for (const auto &field : {u"manufacturer"_s, u"family"_s, u"contacts"_s, u"type"_s,
                                  u"partNumber"_s, u"keyCode"_s, u"verification"_s, u"cavityCount"_s}) {
            auto bad = plug;
            bad[field] = u"mismatch"_s;
            QVERIFY2(pinoutReference(bad).kind == PinoutKind::Unverified, qPrintable(field));
        }
        auto wrongLabels = plug;
        wrongLabels[u"cavities"] = QJsonArray{u"X"_s};
        QVERIFY(pinoutReference(wrongLabels).kind == PinoutKind::Unverified);
        LibraryDialog dialog(stock);
        dialog.show();
        auto *page = dialog.findChild<CatalogPage *>();
        QVERIFY(page);
        auto *result = named<QTableWidget>(*page, u"Catalog results"_s);
        auto *filter = named<QComboBox>(*page, u"Pinout filter"_s);
        auto *boot = named<QComboBox>(*page, u"Bootability filter"_s);
        auto *search = named<QLineEdit>(*page, u"Search parts and sources"_s);
        QVERIFY(result && filter && boot && search);
        boot->setCurrentIndex(0);
        page->restrictToCategory(u"connectors"_s);
        for (const auto kind : {PinoutKind::Physical, PinoutKind::Insert, PinoutKind::Pole,
                                PinoutKind::Labels, PinoutKind::Unverified}) {
            filter->setCurrentIndex(filter->findData(int(kind)));
            QCOMPARE(result->rowCount(), counts[kind]);
        }
        filter->setCurrentIndex(filter->findData(int(PinoutKind::Insert)));
        search->setText(u"HD36-18-6SN"_s);
        int chosen = -1;
        for (int i = 0; i < result->rowCount(); ++i)
            if (result->item(i, 2)->text() == u"HD36-18-6SN") chosen = i;
        QVERIFY(chosen >= 0);
        result->selectRow(chosen);
        auto *picture = named<QPushButton>(*page, u"Enlarge insert reference"_s);
        QVERIFY(picture && !picture->isHidden());
        bool opened = false;
        QTimer::singleShot(0, page, [&] {
            auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(modal);
            const auto close = qScopeGuard([&] { modal->reject(); });
            const auto *text = modal->findChild<QLabel *>(u"catalogPinoutOrientation"_s);
            QVERIFY(text && text->text().contains(u"Insert only"));
            QVERIFY(text->text().contains(u"unverified"));
            opened = true;
        });
        picture->click();
        QVERIFY(opened);
        filter->setCurrentIndex(filter->findData(int(PinoutKind::Physical)));
        QCOMPARE(result->rowCount(), 0);
        QVERIFY(picture->isHidden());
        search->clear();
        page->restrictToCategory(u"heat-shrink"_s);
        QVERIFY(filter->isHidden() && result->rowCount() > 0);
        QCOMPARE(dialog.library(), stock);
    }

    void catalogReview130CompositionAndSelectors()
    {
        const auto before = beforeCatalogReview130();
        const auto stock = beforeCatalogReview133();
        QCOMPARE(before.catalogParts.size(), size_t(622));
        QCOMPARE(stock.catalogParts.size(), size_t(845));
        const QStringList newVersions{u"dtm-product-references-2026-12.1"_s, u"te-dtp-boots-2026-12.1"_s,
            u"eaton-8sta-public-2026-12.1"_s, u"te-selector-boot-references-2026-12.1"_s,
            u"te-superseal-flange-backshells-2026-12.1"_s, u"prowire-superseal-references-2026-12.1"_s,
            u"deutsch-adapter-housings-and-rubber-boots-2026-12.1"_s};
        int missing = 0, replaced = 0;
        QSet<QString> identities;
        QSet<QString> priorIdentities;
        for (const auto &part : before.catalogParts) priorIdentities.insert(io::catalog::identity(part));
        for (const auto &part : stock.catalogParts) {
            const auto id = io::catalog::identity(part);
            QVERIFY(!identities.contains(id));
            identities.insert(id);
            if (!priorIdentities.contains(id)) ++missing;
            else if (newVersions.contains(part.value(u"packVersion").toString())) ++replaced;
        }
        QCOMPARE(missing, 223);
        QCOMPARE(replaced, 2);
        const auto repeat = io::catalog::previewCsv(io::catalog::exportCsv(stock), stock);
        QVERIFY2(repeat.error.isEmpty(), qPrintable(repeat.error));
        QCOMPARE(repeat.rows.size(), stock.catalogParts.size());
        for (const auto &row : repeat.rows) QCOMPARE(row.change, io::catalog::Change::Duplicate);

        Library projected = stock;
        addCatalogSelectorParts(projected);
        QVERIFY(projected.connectorPart(u"2389578-2"_s));
        QVERIFY(projected.connectorPart(u"2384723-4"_s));
        QVERIFY(projected.connectorPart(u"DTP06-2S-CE09"_s));
        QMap<QString, QPair<int, int>> counts;
        int faces = 0, mates = 0, directBoots = 0, links = 0;
        const ConnectorBootIndex boots(projected);
        for (const auto &part : projected.catalogParts) {
            auto &total = counts[part.value(u"category").toString()];
            ++total.first;
            if (catalogSelection(projected, part).path != CatalogSelectionPath::None) ++total.second;
            faces += int(part.value(u"physicalFaces").toArray().size());
            mates += int(part.value(u"compatibleMates").toArray().size());
            directBoots += int(boots.exact(part).size());
            if (isCatalogPublicLink(part.value(u"productUrl").toString())
                || !part.value(u"details").toObject().value(u"imageLinks").toArray().isEmpty()) ++links;
        }
        QCOMPARE(counts.size(), 13);
        QCOMPARE(faces, 13);
        QCOMPARE(mates, 269);
        QCOMPARE(directBoots, 22); // Two historical gray DTP receptacle assignments are on hold.
        for (auto it = counts.cbegin(); it != counts.cend(); ++it)
            qInfo().noquote() << "Stock" << it.key() << it->first << "selectable" << it->second;
        qInfo() << "Stock documented faces" << faces << "directed mate relationships" << mates
                << "direct boot pairs" << directBoots << "parts with public product links" << links;
    }

    void catalogReview130InstalledDtpBoot()
    {
        Document doc;
        const auto stock = libraryStore::defaultLibrary();
        doc.model()->setUserLibrary(stock);
        Harness h;
        h.info.name = u"CatalogReview1.30 standard DTP boot"_s;
        auto c = testing::connector(u"c101"_s, 4);
        c.label = u"C101"_s;
        c.manufacturer = u"TE Connectivity"_s;
        c.partNumber = u"DTP06-4S"_s;
        const auto *housing = documentedConnector(stock, c.manufacturer, c.partNumber);
        QVERIFY(housing);
        c.extra[u"catalogRef"] = catalogReference(*housing);
        h.connectors.push_back(c);
        auto end = testing::connector(u"c102"_s, 4);
        end.label = u"C102"_s;
        h.connectors.push_back(end);
        h.wires = {testing::wire(u"installed-dtp"_s, PinRef{c.id, c.pins.front().id}, PinRef{end.id, end.pins.front().id})};
        doc.model()->reset(h);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QDir out(qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR", directory.path()));
        QString error;
        QVERIFY2(doc.saveAs(out.filePath(u"CatalogReview130_DTP_Boot.tbh"_s), &error), qPrintable(error));
        HousingBootPanel panel(&doc);
        panel.setConnector(c.id);
        auto *boot = named<QComboBox>(panel, u"Connector boot"_s);
        QVERIFY(boot);
        QCOMPARE(boot->count(), 3); // None, standard length and extended length.
        QCOMPARE(boot->currentText(), u"None"_s);
        const int row = boot->findText(u"DTP4S-BT-EN"_s, Qt::MatchStartsWith);
        QVERIFY(row > 0);
        emit boot->activated(row);
        const auto *current = doc.model()->find<Connector>(c.id);
        QVERIFY(current);
        QCOMPARE(current->partNumber, c.partNumber);
        QCOMPARE(current->extra.value(u"bootPartNumber").toString(), u"DTP4S-BT-EN"_s);
        QCOMPARE(doc.model()->harness().wires, h.wires);
        if (!qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR").isEmpty()) {
            panel.resize(440, 150);
            panel.show();
            QTest::qWait(30);
            QVERIFY(panel.grab().save(out.filePath(u"130-dtp-boot-properties.png"_s)));
        }
        doc.undoStack()->undo();
        QCOMPARE(*doc.model()->find<Connector>(c.id), c);
        doc.undoStack()->redo();
        const auto path = directory.filePath(u"reopened-dtp.tbh"_s);
        QVERIFY2(doc.saveAs(path, &error), qPrintable(error));
        Document reopened;
        reopened.model()->setUserLibrary({});
        QVERIFY2(reopened.open(path, &error), qPrintable(error));
        const auto result = bom::buildBom(reopened.model()->harness(), reopened.model()->library());
        const auto number = [&](QStringView value) {
            return std::find_if(result.parts.begin(), result.parts.end(), [&](const auto &line) {
                return line.partNumber == value;
            });
        };
        auto plug = number(u"DTP06-4S"), installed = number(u"DTP4S-BT-EN");
        QVERIFY(plug != result.parts.end() && installed != result.parts.end());
        QCOMPARE(plug->quantity, 1);
        QCOMPARE(installed->quantity, 1);
        QVERIFY(number(u"DTP4S-BT") == result.parts.end());
        const auto parts = bom::sectionToCsv(result, bom::CsvSection::Parts, Units::Millimeters);
        QVERIFY(parts.contains(u"DTP06-4S") && parts.contains(u"DTP4S-BT-EN"));
    }

    void exactHousingEvidencePreservesAcceptedProfile()
    {
        const auto baseline = catalogReview123();
        const auto *revised = documentedConnector(baseline, u"TE Connectivity"_s, u"DTM04-12PD"_s);
        QVERIFY(revised);
        QCOMPARE(revised->value(u"cavityCount").toInt(), 12);
        QCOMPARE(revised->value(u"details").toObject().value(u"documentedRows").toInt(), 2);
        QCOMPARE(revised->value(u"keyCode").toString(), u"D"_s);
        QVERIFY(revised->value(u"cavities").toArray().isEmpty());
        QVERIFY(revised->value(u"physicalFaces").toArray().isEmpty());
        QFile predecessor(QStringLiteral(":/catalog/dtm04-12pd-accepted-1.6.json"));
        QVERIFY(predecessor.open(QIODevice::ReadOnly));
        const auto prior = QJsonDocument::fromJson(predecessor.readAll()).object();
        QVERIFY(!prior.isEmpty());
        Library accepted = baseline;
        const auto at = std::find(accepted.catalogParts.begin(), accepted.catalogParts.end(), *revised);
        QVERIFY(at != accepted.catalogParts.end());
        const size_t index = size_t(std::distance(accepted.catalogParts.begin(), at));
        *at = prior;
        accepted.bootParts = {testBoot()};
        QString error;
        QVERIFY2(libraryStore::saveUserLibrary(accepted, &error), qPrintable(error));
        const auto savedBytes = [] {
            QFile file(libraryStore::userLibraryPath());
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
        };
        const auto originalBytes = savedBytes();
        QVERIFY(!originalBytes.isEmpty());
        auto expected = accepted;
        expected.catalogParts[index] = *revised;
        QVERIFY(libraryStore::loadUserLibrary(&error) == expected);
        QVERIFY(error.isEmpty());
        QVERIFY(libraryStore::loadUserLibrary(&error) == expected); // idempotent
        QCOMPARE(savedBytes(), originalBytes);
        accepted.catalogParts[index][u"userLabel"] = u"Private customer label"_s;
        accepted.catalogParts[index][u"locked"] = true;
        QVERIFY2(libraryStore::saveUserLibrary(accepted, &error), qPrintable(error));
        QVERIFY(libraryStore::loadUserLibrary(&error) == accepted);
        accepted.catalogParts.erase(accepted.catalogParts.begin() + index);
        QVERIFY2(libraryStore::saveUserLibrary(accepted, &error), qPrintable(error));
        QVERIFY(libraryStore::loadUserLibrary(&error) == accepted); // deliberate deletion stays deleted
        QVERIFY(QFile::remove(libraryStore::userLibraryPath()));
    }

    void countOnlyTwelvePositionPendingCancelAndAccept()
    {
        Document doc;
        doc.model()->setUserLibrary(catalogReview123());
        Harness h;
        auto first = testing::connector(u"a"_s, 2);
        first.pins.front().label = u"Custom label"_s;
        auto second = testing::connector(u"b"_s, 2);
        h.connectors = {first,second};
        h.wires = {testing::wire(u"w"_s, PinRef{first.id,first.pins.front().id},
            PinRef{second.id,second.pins.front().id})};
        doc.model()->reset(h);
        ConnectorPanel panel(&doc);
        panel.setConnector(first.id);
        auto *pn = named<QLineEdit>(panel,u"Connector part number"_s);
        auto *status = named<QLabel>(panel,u"Physical connector preview"_s);
        QVERIFY(pn && status);
        bool pending = false, warned = false;
        const auto choose = [&](bool accept) {
            QTimer::singleShot(0, &panel, [&,accept] {
                if (auto *message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                    pending = status->text().contains(u"Housing selection pending: DTM04-12PD"_s)
                        && doc.model()->find<Connector>(first.id)->partNumber.isEmpty();
                    warned = message->text().contains(u"12 positions documented"_s)
                        && message->text().contains(u"physical cavity map not yet available"_s);
                    if (!accept) { message->button(QMessageBox::Cancel)->click(); return; }
                    for (auto *button : message->buttons()) {
                        if (button->text() == u"Use schematic positions") { button->click(); return; }
                    }
                    message->reject();
                }
            });
            QVERIFY(chooseHousingField(pn,u"DTM04-12PD"_s));
        };
        choose(false);
        QVERIFY(pending && warned);
        QCOMPARE(*doc.model()->find<Connector>(first.id), first);
        QCOMPARE(doc.undoStack()->count(),0);
        pending = warned = false;
        choose(true);
        QVERIFY(pending && warned);
        const auto *chosen = doc.model()->find<Connector>(first.id);
        QVERIFY(chosen);
        QCOMPARE(chosen->partNumber,u"DTM04-12PD"_s);
        QCOMPARE(chosen->manufacturer,u"TE Connectivity"_s);
        QCOMPARE(chosen->pins.size(), size_t(12));
        QCOMPARE(chosen->pins.front().label, first.pins.front().label);
        QVERIFY(chosen->extra.value(u"cavityLabelsUnverified").toBool());
        QCOMPARE(doc.model()->harness().wires, h.wires);
        QVERIFY(status->text().contains(u"exact catalog record found"_s));
        QVERIFY(status->text().contains(u"12 positions documented"_s));
        QVERIFY(status->text().contains(u"Key D"_s));
        QVERIFY(!status->text().contains(u"selection pending"_s));
        QCOMPARE(doc.undoStack()->count(),1);
        doc.undoStack()->undo();
        QCOMPARE(*doc.model()->find<Connector>(first.id),first);
        QCOMPARE(doc.model()->harness().wires,h.wires);
    }

    void documentedConnectorsAndAliases()
    {
        const Library library = libraryStore::defaultLibrary();
        const auto *record = documentedConnector(library, u"Deutsch"_s, u"DTM04-4P"_s);
        QVERIFY(record);
        QVERIFY(connectorCatalogError(*record).isEmpty());
        QVERIFY(!documentedConnector(library, u"Deutsch"_s, u"DTM06-4P"_s));
        const auto *plug = documentedConnector(library, u"TE Connectivity"_s, u"DTM06-4S"_s);
        QVERIFY(plug);
        const auto boots = compatibleConnectorAccessories(library, *plug, u"connector-boot");
        QCOMPARE(boots.size(), size_t(1));
        QCOMPARE(boots.front()->value(u"partNumber").toString(), u"DTM4S-BT"_s);
        QCOMPARE(compatibleConnectorAccessories(library, *record, u"backshell").size(), size_t(1));
        const auto *superseal = documentedConnector(library, u"AMP"_s, u"4-1437290-1"_s);
        QVERIFY(superseal);
        QCOMPARE(superseal->value(u"compatibleMates").toArray().size(), qsizetype(3));
        QJsonObject custom = *superseal;
        custom[u"userLabel"] = u"ECU main plug"_s;
        custom[u"applicationAliases"] = QJsonArray{u"Engine control"_s};
        QVERIFY(io::catalog::searchRelevance(custom, u"amp engine 414372901 main"_s));
        const auto imported = io::catalog::apply({}, io::catalog::previewCsv(io::catalog::exportCsv(library), {}));
        QCOMPARE(imported.catalogParts.size(), library.catalogParts.size());
        const auto *copy = documentedConnector(imported, u"Deutsch"_s, u"DTM04-4P"_s);
        QVERIFY(copy);
        QVERIFY(copy->value(u"physicalFaces") == record->value(u"physicalFaces"));
        Document doc;
        doc.model()->setUserLibrary(library);
        Harness harness;
        Connector connector;
        connector.id = u"J1"_s;
        connector.label = u"J1"_s;
        connector.manufacturer = u"Deutsch"_s;
        connector.partNumber = u"DTM04-4P"_s;
        harness.connectors.push_back(connector);
        doc.model()->reset(harness);
        const auto tooltip = connectorPreviewTooltip(&doc, connector.id);
        QVERIFY(tooltip.contains(u"data:image/png;base64,"));
        QVERIFY(tooltip.contains(u"Wire-entry face"));
        connector.partNumber = u"DTM06-4P"_s;
        harness.connectors.front() = connector;
        doc.model()->reset(harness);
        QVERIFY(connectorPreviewTooltip(&doc, connector.id).contains(u"physical pinout unavailable"));
    }

    void existingCatalogSelectionCoverage()
    {
        const Library raw = catalogReview127();
        Library resolved = raw;
        addCatalogSelectorParts(resolved);
        using Path = CatalogSelectionPath;
        QSet<QString> withheld;
        QMap<int,int> counts;
        int sourceBacked = 0, conflicts = 0;
        for (const auto &part : raw.catalogParts) {
            const auto path = catalogSelection(resolved, part).path;
            ++counts[int(path)];
            if (path == Path::None) withheld.insert(part.value(u"partNumber").toString());
            if (part.value(u"verification").toString() == u"source-backed") ++sourceBacked;
            if (part.value(u"verification").toString() == u"conflict") ++conflicts;
        }
        QCOMPARE(raw.catalogParts.size(),size_t(436));
        QCOMPARE(sourceBacked,433);
        QCOMPARE(conflicts,3);
        QCOMPARE(counts.value(int(Path::None)),30);
        QCOMPARE(int(raw.catalogParts.size()) - counts.value(int(Path::None)),406);
        const QSet<QString> expected{u"2160313004"_s,u"259472-000"_s,u"975754-000"_s,
            u"090186-000"_s,u"346656-000"_s,u"775210-000"_s,u"DTM12P-BT"_s,u"DTM12S-BT"_s,
            u"HD30-18BT"_s,u"HD30-18BT-BK"_s,u"HD30-18BT-90-BK"_s,u"LC-90BT-HT"_s,
            u"HD30-24BT"_s,u"HD30-24BT-BK"_s,u"HD30-24BT-90-BK"_s,u"MT-90BT-HT-24"_s,
            u"WHDS-18-1"_s,u"WHDS-24-1"_s,u"WHDS-18-2"_s,u"WHDS-24-2"_s,
            u"2428-016-1805"_s,u"2428-015-1805"_s,u"2428-008-2405"_s,u"2428-004-2405"_s,
            u"2428-010-2405"_s,u"2428-011-2405"_s,u"M902-2243"_s,u"M902-2244"_s,
            u"2428-025-1805"_s,u"2428-024-2405"_s};
        QCOMPARE(withheld,expected);
        LibraryDialog library(raw);
        auto *page = library.findChild<CatalogPage *>();
        QVERIFY(page);
        auto *table = named<QTableWidget>(*page,u"Catalog results"_s);
        auto *search = named<QLineEdit>(*page,u"Search parts and sources"_s);
        auto *details = named<QTextBrowser>(*page,u"Catalog part details"_s);
        QVERIFY(table && search && details);
        const auto check = [&](const QString &pn, const QString &path, bool unavailable = false) {
            search->setText(pn);
            for (int row = 0; row < table->rowCount(); ++row) {
                if (table->item(row,2)->text() != pn) continue;
                table->selectRow(row);
                const auto text = details->toPlainText();
                return text.contains(path) && text.contains(u"Catalog only"_s) == unavailable;
            }
            return false;
        };
        for (const auto &pn : {u"51036-00060-02"_s,u"51036-01266-02"_s,u"7000050064"_s,u"7000050121"_s,u"7010350130"_s,u"7100005959"_s})
            QVERIFY2(check(pn,u"Add Tape / Wrap"_s),qPrintable(pn));
        for (const auto &pn : {u"151-01439"_s,u"151-01457"_s,u"151-01493"_s})
            QVERIFY2(check(pn,u"Review Clamp Size"_s),qPrintable(pn));
        QVERIFY(check(u"151-01457"_s,u"Review Clamp Size"_s));
        QVERIFY(details->toPlainText().contains(u"Conflicting source evidence"_s));
        QVERIFY(details->toPlainText().contains(u"fit remains unknown"_s));
        if (const auto out=qEnvironmentVariable("TBH_CATALOG_SCREENSHOT_DIR"); !out.isEmpty()) {
            library.resize(1250,800); library.show();
            QTest::qWait(30);
            QVERIFY(library.grab().save(QDir(out).filePath(u"clamp-availability-1.9.png"_s)));
        }
        QVERIFY(check(u"1028-027-0405"_s,u"TE Connectivity DTM04-4P"_s));
        for (const auto &pn : {u"6437288-2"_s,u"2-6437285-6"_s,u"2-6447232-4"_s})
            QVERIFY2(check(pn,u"library dropdown for connectors and headers"_s),qPrintable(pn));
        QVERIFY(check(u"5273550001"_s,u"Choose Label Stock from Catalog"_s));
        QVERIFY(check(u"0173830001"_s,u"Choose Label Stock from Catalog"_s));
        QVERIFY(check(u"111-01914"_s,u"Choose Cable Tie from Catalog"_s));
        QVERIFY(check(u"2160313004"_s,u"Missing or disputed dimensions"_s,true));
        for (const auto &pn : expected) {
            if (pn == u"2160313004") continue;
            QVERIFY2(check(pn,u"Catalog only"_s,true),qPrintable(pn));
        }
        // Actual existing controls expose all six tape records, all three clamps
        // including the conflict, and the exact compatible backshell.
        Document doc;
        doc.model()->setUserLibrary(raw);
        Harness h = testing::sample();
        h.connectors.front().partNumber = u"DTM04-4P"_s;
        h.connectors.front().manufacturer = u"TE Connectivity"_s;
        LayoutAccessory tie;
        tie.id=u"tie-test"_s; tie.kind=AccessoryKind::Tie; tie.segmentId=u"seg1"_s; tie.offsetMm=30;
        h.accessories = {tie};
        doc.model()->reset(h);
        QWidget owner;
        bool tapeChoices = false;
        QTimer::singleShot(0,&owner,[&] {
            if (auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                if (auto *parts = named<CatalogPicker>(*modal,u"Protection library part"_s)) {
                    auto *search=named<QLineEdit>(*parts,u"Search catalog choices"_s);
                    auto *ok=modal->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
                    tapeChoices=results(*parts)->count()==6&&!ok->isEnabled();
                    QString target;
                    for(const auto *part:catalogTapeParts(doc.model()->library())){
                        const auto ref=catalogReference(*part);
                        tapeChoices &= choiceItem(*parts,ref)!=nullptr;
                        if(part->value(u"partNumber").toString()==u"51036-01266-02")target=ref;
                    }
                    for(const auto &query:{u"tesa"_s,u"TESA"_s,u"51036"_s,u"tesa 51036"_s,u"51036, tesa"_s}){
                        search->clear();QTest::keyClicks(search,query);
                        tapeChoices &= results(*parts)->count()==2&&choiceItem(*parts,target)&&!ok->isEnabled()&&parts->chosenId().isEmpty();
                    }
                    tapeChoices &= selectChoice(*parts,target)&&ok->isEnabled();
                    search->setText(u"no-such-tape"_s);
                    tapeChoices &= results(*parts)->count()==0&&parts->chosenId().isEmpty()&&!ok->isEnabled();
                    search->clear();
                    tapeChoices &= results(*parts)->count()==6&&!ok->isEnabled()&&selectChoice(*parts,target);
                    if(const auto out=qEnvironmentVariable("TBH_CATALOG_SCREENSHOT_DIR");!out.isEmpty()){
                        search->setText(u"tesa"_s);QTest::qWait(30);
                        tapeChoices &= modal->grab().save(QDir(out).filePath(u"search-tesa-1.10.png"_s));
                    }
                }
                modal->reject();
            }
        });
        manageProtectionLayers(&doc,u"seg1"_s,&owner,true,{},true);
        QVERIFY(tapeChoices);
        QCOMPARE(doc.undoStack()->count(),0);
        AccessoryPanel accessory(&doc);
        accessory.setAccessory(tie.id);
        QPushButton *clampButton = nullptr;
        for (auto *button : accessory.findChildren<QPushButton *>())
            if (button->text().startsWith(u"Review Clamp Size"_s)) clampButton=button;
        QVERIFY(clampButton);
        bool clampChoices=false, clampConflict=false, clampApplied=false;
        QTimer::singleShot(0,&accessory,[&]{
            auto *modal=qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if(!modal)return;
            auto *parts=named<CatalogPicker>(*modal,u"Clamp catalog choices"_s);
            auto *info=named<QTextBrowser>(*modal,u"Clamp catalog source and fit information"_s);
            if(parts&&info){
                auto *search=named<QLineEdit>(*parts,u"Search catalog choices"_s);
                auto *ok=modal->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
                clampChoices=results(*parts)->count()==3&&!ok->isEnabled();
                for(const auto *p:catalogClampParts(doc.model()->library())){
                    const auto pn=p->value(u"partNumber").toString();
                    search->setText(pn);
                    auto *item=choiceItem(*parts,catalogReference(*p));
                    clampChoices &= item&&results(*parts)->count()==1&&!ok->isEnabled();
                }
                search->setText(u"151-01457"_s);
                auto *item=results(*parts)->item(0);
                if(item){
                    clampConflict=item->text().contains(u"Fit unknown"_s);
                    clampApplied=selectChoice(*parts,item->data(Qt::UserRole).toString())&&info->toPlainText().contains(u"151-01457"_s);
                    if(clampApplied&&ok->isEnabled()){ok->click();return;}
                }
            }
            modal->reject();
        });
        clampButton->click();
        QVERIFY(clampChoices && clampConflict && clampApplied);
        QCOMPARE(doc.model()->find<LayoutAccessory>(tie.id)->partNumber,u"151-01457"_s);
        doc.undoStack()->undo();
        QCOMPARE(*doc.model()->find<LayoutAccessory>(tie.id),tie);
        ConnectorPanel connector(&doc);
        connector.setConnector(h.connectors.front().id);
        auto *backshell=named<QLineEdit>(connector,u"Backshell part number"_s);
        QVERIFY(backshell && backshell->completer());
        auto *choices=backshell->completer()->model();
        QCOMPARE(choices->rowCount(),1);
        QCOMPARE(choices->index(0,0).data().toString(),u"1028-027-0405"_s);
        backshell->setText(u"1028-027-0405"_s);
        emit backshell->editingFinished();
        const auto bom=bom::buildBom(doc.model()->harness(),doc.model()->library());
        QVERIFY(std::any_of(bom.parts.begin(),bom.parts.end(),[](const auto &p) {
            return p.category==bom::PartCategory::Backshell && p.partNumber==u"1028-027-0405" && p.quantity==1;
        }));
    }

    void selectionsHeadersLabelsTiesRoundTrip()
    {
        const Library starter=libraryStore::defaultLibrary();
        Document doc;
        doc.model()->setUserLibrary(starter);
        auto h=testing::sample();
        // Wire w1 links the first two selected board headers. Their fixed
        // pins must not produce phantom loose-terminal requirements.
        h.wires.resize(1);
        const auto cover=std::find_if(starter.catalogParts.begin(),starter.catalogParts.end(),[](const auto &p) {
            return p.value(u"partNumber").toString()==u"NB17592001";
        });
        QVERIFY(cover!=starter.catalogParts.end());
        LayoutAccessory label;
        label.id=u"label-stock"_s; label.kind=AccessoryKind::Label; label.segmentId=u"seg1"_s;
        label.offsetMm=123.456789; label.text=u"ECU A"_s; label.partNumber=u"USER-MARKER"_s;
        label.coverSleevingId=catalogReference(*cover); label.coverLengthMm=42.123456;
        label.notes=u"Keep notes"_s; label.extra[u"labelSizing"]=QJsonObject{{u"labelMm"_s,32.12345},{u"legendText"_s,label.text}};
        LayoutAccessory tie;
        tie.id=u"tie-stock"_s; tie.kind=AccessoryKind::Tie; tie.segmentId=u"seg1"_s; tie.offsetMm=222.123456; tie.notes=u"Keep tie notes"_s;
        h.accessories={label,tie};
        doc.model()->reset(h);
        ConnectorPanel connector(&doc);
        auto *pn=named<QLineEdit>(connector,u"Connector part number"_s);
        auto *status=named<QLabel>(connector,u"Physical connector preview"_s);
        auto *mates=named<QComboBox>(connector,u"Documented mating options"_s);
        QVERIFY(pn && pn->completer() && status && mates);
        const QStringList headers{u"6437288-2"_s,u"2-6437285-6"_s,u"2-6447232-4"_s};
        for (qsizetype i=0;i<headers.size();++i) {
            const QString part=headers[i];
            const QString id=h.connectors[size_t(i)].id;
            connector.setConnector(id);
            const Connector before=*doc.model()->find<Connector>(id);
            const auto *record=documentedConnector(starter,u"TE Connectivity"_s,part);
            QVERIFY(record && record->value(u"type").toString()==u"header");
            auto *items=pn->completer()->model();
            bool offered=false;
            for(int row=0;row<items->rowCount();++row)
                if(items->index(row,0).data(Qt::UserRole).toString()==part)
                    offered=items->index(row,0).data().toString().contains(u"Board header"_s);
            QVERIFY(offered);
            auto choose=[&](bool accept) {
                bool warned=false;
                QTimer::singleShot(0,&connector,[&] {
                    if(auto *message=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                        warned = message->text().contains(u"34 positions documented"_s);
                        if (part == u"6437288-2") {
                            warned = warned && message->text().contains(u"Insert only"_s)
                                && message->text().contains(u"Only schematic positions"_s);
                            for (auto *button : message->buttons())
                                if (button->text() == u"Use drawing labels") warned = false;
                        } else {
                            warned = warned && message->text().contains(u"physical cavity map not yet available"_s);
                        }
                        if (accept && i==0) {
                            if (const auto out=qEnvironmentVariable("TBH_CATALOG_SCREENSHOT_DIR"); !out.isEmpty())
                                warned=warned && message->grab().save(QDir(out).filePath(u"header-warning-1.9.png"_s));
                        }
                        if(!accept) {message->button(QMessageBox::Cancel)->click(); return;}
                        for(auto *button:message->buttons()) if(button->text()==u"Use schematic positions") {button->click();return;}
                        message->reject();
                    }
                });
                if(!chooseHousingField(pn,part))return false;
                return warned;
            };
            const int count=doc.undoStack()->count();
            QVERIFY(choose(false));
            QCOMPARE(*doc.model()->find<Connector>(id),before);
            QCOMPARE(doc.undoStack()->count(),count);
            QVERIFY(choose(true));
            const Connector selected=*doc.model()->find<Connector>(id);
            QCOMPARE(selected.partNumber,part); QCOMPARE(selected.manufacturer,u"TE Connectivity"_s);
            QCOMPARE(selected.pins.size(),size_t(34)); QVERIFY(!selected.factory);
            QCOMPARE(selected.extra.value(u"catalogRef").toString(),catalogReference(*record));
            QCOMPARE(selected.extra.value(u"catalogType").toString(),u"header"_s);
            QVERIFY(selected.extra.value(u"cavityLabelsUnverified").toBool());
            if (part == u"6437288-2") {
                QVERIFY(status->text().contains(u"Insert only"_s));
                QVERIFY(status->text().contains(u"Reference only"_s));
                QVERIFY(status->text().contains(u"href='show-face'"_s));
            } else {
                QVERIFY(status->text().contains(u"exact catalog record found"_s));
                QVERIFY(status->text().contains(u"34 positions documented"_s));
            }
            QVERIFY(mates->findData(u"4-1437290-1"_s)>=0);
            QCOMPARE(doc.model()->harness().connectors.size(),h.connectors.size());
            QCOMPARE(doc.model()->harness().wires,h.wires);
            for(const auto &pin:selected.pins) QVERIFY(pin.terminalPartNumber.isEmpty());
            QCOMPARE(doc.undoStack()->count(),count+1);
            doc.undoStack()->undo(); QCOMPARE(*doc.model()->find<Connector>(id),before);
            doc.undoStack()->redo(); QCOMPARE(*doc.model()->find<Connector>(id),selected);
        }
        AccessoryPanel accessory(&doc);
        const auto chooseStock=[&](const QString &id,const QString &part,bool accept) {
            accessory.setAccessory(id);
            const auto kind=doc.model()->find<LayoutAccessory>(id)->kind;
            auto *button=named<QPushButton>(accessory,kind==AccessoryKind::Label?u"Choose Label Stock from Catalog…"_s:u"Choose Cable Tie from Catalog…"_s);
            if(!button) return false;
            bool offered=false;
            QTimer::singleShot(0,&accessory,[&] {
                auto *modal=qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if(!modal) return;
                auto *parts=named<CatalogPicker>(*modal,u"Accessory catalog stock"_s);
                auto *info=named<QTextBrowser>(*modal,u"Accessory catalog source and stock information"_s);
                if(parts && info) {
                    for(const auto *p:catalogAccessoryParts(doc.model()->library(),kind)) {
                        if(p->value(u"partNumber").toString()!=part) continue;
                        auto *search=named<QLineEdit>(*parts,u"Search catalog choices"_s);
                        auto *ok=modal->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
                        search->setText(part);
                        if(!choiceItem(*parts,catalogReference(*p)))continue;
                        offered=selectChoice(*parts,catalogReference(*p))&&ok->isEnabled()&&info->toPlainText().contains(part)&&info->toHtml().contains(u"https://"_s);
                        search->setText(kind==AccessoryKind::Tie?u"Hellermann cable"_s:u"TE 017383"_s);
                        if(kind==AccessoryKind::Tie)offered &= choiceItem(*parts,catalogReference(*p))!=nullptr;
                        search->setText(u"no-such-part"_s);
                        offered &= !ok->isEnabled()&&parts->chosenId().isEmpty();
                        search->setText(part);
                        offered &= !ok->isEnabled()&&selectChoice(*parts,catalogReference(*p))&&ok->isEnabled();
                        if(kind==AccessoryKind::Tie) offered=offered && info->toPlainText().contains(u"Package quantity: 100"_s);
                        if (accept) {
                            if (const auto out=qEnvironmentVariable("TBH_CATALOG_SCREENSHOT_DIR"); !out.isEmpty()) {
                                QTest::qWait(30);
                                const auto imageName=kind==AccessoryKind::Label ? u"label-stock-1.9.png"_s : u"tie-stock-1.9.png"_s;
                                offered=offered && modal->grab().save(QDir(out).filePath(imageName));
                            }
                        }
                        if(accept && offered) {ok->click(); return;}
                    }
                }
                modal->reject();
            });
            button->click();
            return offered;
        };
        QVERIFY(chooseStock(label.id,u"5273550001"_s,false));
        QCOMPARE(*doc.model()->find<LayoutAccessory>(label.id),label);
        QVERIFY(chooseStock(label.id,u"5273550001"_s,true));
        const auto first=*doc.model()->find<LayoutAccessory>(label.id);
        auto expectedLabel=label; expectedLabel.partNumber=u"5273550001"_s;
        expectedLabel.extra[u"catalogRef"]=first.extra.value(u"catalogRef");
        QVERIFY(catalogPartByReference(doc.model()->library(),first.extra.value(u"catalogRef").toString()));
        QCOMPARE(first,expectedLabel);
        QVERIFY(chooseStock(label.id,u"0173830001"_s,false)); QCOMPARE(*doc.model()->find<LayoutAccessory>(label.id),first);
        QVERIFY(chooseStock(label.id,u"0173830001"_s,true));
        const auto second=*doc.model()->find<LayoutAccessory>(label.id);
        expectedLabel.partNumber=u"0173830001"_s; expectedLabel.extra[u"catalogRef"]=second.extra.value(u"catalogRef");
        QCOMPARE(second,expectedLabel);
        QVERIFY(second.extra.value(u"catalogRef")!=first.extra.value(u"catalogRef"));
        doc.undoStack()->undo(); QCOMPARE(*doc.model()->find<LayoutAccessory>(label.id),first);
        doc.undoStack()->redo(); QCOMPARE(*doc.model()->find<LayoutAccessory>(label.id),second);
        auto *manual=named<QLineEdit>(accessory,u"Accessory part number"_s);
        QVERIFY(manual); manual->setText(u"CUSTOM-2"_s); emit manual->editingFinished();
        QCOMPARE(doc.model()->find<LayoutAccessory>(label.id)->partNumber,u"CUSTOM-2"_s);
        QVERIFY(!doc.model()->find<LayoutAccessory>(label.id)->extra.contains(u"catalogRef"));
        doc.undoStack()->undo(); QCOMPARE(*doc.model()->find<LayoutAccessory>(label.id),second);
        QVERIFY(chooseStock(tie.id,u"111-01914"_s,false)); QCOMPARE(*doc.model()->find<LayoutAccessory>(tie.id),tie);
        QVERIFY(chooseStock(tie.id,u"111-01914"_s,true));
        const auto selectedTie=*doc.model()->find<LayoutAccessory>(tie.id);
        const auto *tieRecord=catalogPartByReference(doc.model()->library(),selectedTie.extra.value(u"catalogRef").toString());
        QVERIFY(tieRecord); QCOMPARE(tieRecord->value(u"packageQuantity").toInt(),100);
        auto expectedTie=tie; expectedTie.partNumber=u"111-01914"_s; expectedTie.extra[u"catalogRef"]=selectedTie.extra.value(u"catalogRef");
        QCOMPARE(selectedTie,expectedTie);
        doc.undoStack()->undo(); QCOMPARE(*doc.model()->find<LayoutAccessory>(tie.id),tie);
        doc.undoStack()->redo(); QCOMPARE(*doc.model()->find<LayoutAccessory>(tie.id),selectedTie);
        const auto expectedHarness=doc.model()->harness();
        const auto problems=calc::findProblems(expectedHarness,doc.model()->library());
        QVERIFY(std::any_of(problems.begin(),problems.end(),[](const auto &problem){
            return problem.kind==calc::Problem::Kind::AccessoryReview&&problem.message.contains(u"Cable tie 111-01914"_s);
        }));
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QString error;
        QVERIFY2(doc.saveAs(temp.filePath(u"header-label-tie.tbh"_s),&error),qPrintable(error));
        Document reopened;
        reopened.model()->setUserLibrary({});
        QVERIFY2(reopened.open(temp.filePath(u"header-label-tie.tbh"_s),&error),qPrintable(error));
        QCOMPARE(reopened.model()->harness().connectors,expectedHarness.connectors);
        QCOMPARE(reopened.model()->harness().accessories,expectedHarness.accessories);
        QCOMPARE(reopened.model()->harness().wires,expectedHarness.wires);
        for(const auto &c:reopened.model()->harness().connectors) {
            const auto *record=catalogConnectorRecord(reopened.model()->library(),c);
            QVERIFY(record && record->value(u"type").toString()==u"header");
        }
        const auto result=bom::buildBom(reopened.model()->harness(),reopened.model()->library());
        const auto has=[&](bom::PartCategory category,const QString &part) {
            return std::any_of(result.parts.begin(),result.parts.end(),[&](const auto &line) {
                return line.category==category && line.partNumber==part && line.quantity==1;
            });
        };
        for(const auto &part:headers) QVERIFY(has(bom::PartCategory::Connector,part));
        QVERIFY(has(bom::PartCategory::Label,u"0173830001"_s)); QVERIFY(has(bom::PartCategory::Tie,u"111-01914"_s));
        QVERIFY(std::none_of(result.parts.begin(),result.parts.end(),[](const auto &line) {return line.category==bom::PartCategory::Terminal;}));
        const auto csv=bom::sectionToCsv(result,bom::CsvSection::Parts,Units::Millimeters);
        QVERIFY(csv.contains(u"Label,0173830001,TE Connectivity"_s));
        QVERIFY(csv.contains(u"Tie / strain relief,111-01914,HellermannTyton"_s));
        for(const auto &part:headers) QVERIFY(csv.contains(part));
        QVERIFY(exportBuildPackage(*reopened.model(),temp.filePath(u"header-label-tie.pdf"_s),PdfExportOptions{},&error)>0);
    }

    void radlokFeedThroughCatalog()
    {
        namespace cat = io::catalog;
        const auto stock = beforeCatalogReview130();
        const auto before = catalogReview129();
        QCOMPARE(before.catalogParts.size(), size_t(497));
        QFile file(u":/catalog/updates/amphenol-radlok-2026-12.json"_s);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto bytes = file.readAll();
        const auto preview = cat::previewPack(bytes, before);
        QVERIFY2(preview.error.isEmpty(), qPrintable(preview.error));
        QCOMPARE(preview.rows.size(), size_t(125)); // 54 F1 + 39 tubular + 24 stamped + 8 pins
        QSet<QString> numbers, aliases;
        for (const auto &row : preview.rows) {
            QCOMPARE(row.change, cat::Change::Add);
            const auto &part = row.incoming;
            QCOMPARE(part.value(u"manufacturer").toString(), u"Amphenol"_s);
            QCOMPARE(part.value(u"cavityCount").toInt(), 1);
            QVERIFY(!part.contains(u"cavities") && !part.contains(u"physicalFaces"));
            const auto number = part.value(u"partNumber").toString();
            const auto alias = part.value(u"details").toObject().value(u"gecPartNumber").toString();
            QVERIFY(!number.isEmpty() && !alias.isEmpty());
            QVERIFY(cat::searchRelevance(part, number) == 0);
            QVERIFY(cat::searchRelevance(part, alias).has_value());
            numbers.insert(number);
            aliases.insert(alias);
        }
        QCOMPARE(numbers.size(), 125);
        QCOMPARE(aliases.size(), 125);
        QCOMPARE(cat::apply(before, preview), stock);
        const auto repeat = cat::previewPack(bytes, stock);
        QVERIFY(repeat.error.isEmpty());
        QCOMPARE(repeat.rows.size(), preview.rows.size());
        for (const auto &row : repeat.rows) QCOMPARE(row.change, cat::Change::Duplicate);
        const auto hits = [&](const QString &query) {
            return std::count_if(stock.catalogParts.begin(), stock.catalogParts.end(),
                [&](const auto &part) { return cat::searchRelevance(part, query).has_value(); });
        };
        QCOMPARE(hits(u"RADLOK"_s), 125);
        QCOMPARE(hits(u"bulk head, Radlok"_s), 54);
        for (auto end : {u"pin-to-pin"_s, u"pin-to-thread"_s, u"pin-to-lug"_s})
            QCOMPARE(hits(u"radlok bulkhead "_s + end), 18); // 6 interfaces x 3 colors
        QCOMPARE(hits(u"radlok screw pin"_s), 8);
        QCOMPARE(hits(u"radlok plug"_s), 63);
        QCOMPARE(hits(u"AC-HA001636"_s), 1);
        const auto *pass = documentedConnector(stock, u"Amphenol"_s, u"RL9080-301-F1OR"_s);
        QVERIFY(pass);
        QVERIFY(pinoutReference(*pass).kind == PinoutKind::Pole);
        QVERIFY(!catalogPinoutIllustration(*pass).isNull());
        QVERIFY(catalogPinoutCaption(*pass).contains(u"One electrical path"));
        const auto details = pass->value(u"details").toObject();
        QCOMPARE(details.value(u"gecPartNumber").toString(), u"AC-HA001636"_s);
        QCOMPARE(details.value(u"panelFastener").toString(), u"M4"_s);
        QCOMPARE(details.value(u"mountingPitchMm").toDouble(), 21.0);
        for (const auto &row : preview.rows) {
            const auto data = row.incoming.value(u"details").toObject();
            if (data.contains(u"currentStatus"))
                QVERIFY(!data.contains(u"drawingCurrentA") && !data.contains(u"ratedCurrentAt40C_A"));
        }
    }

    void catalogReview128ManufacturerUpdate()
    {
        namespace cat = io::catalog;
        using Path = CatalogSelectionPath;
        const auto stock = catalogReview129();
        const auto before = catalogReview127();
        QCOMPARE(before.catalogParts.size(), size_t(436));
        auto updated = before;
        auto paths = libraryStore::bundledCatalogReview128Paths();
        const std::array adds{49,12};
        const std::array revisions{2,8};
        for (qsizetype i = 0; i < paths.size(); ++i) {
            QFile file(paths.at(i));
            QVERIFY(file.open(QIODevice::ReadOnly));
            const auto bytes = file.readAll();
            const auto preview = cat::previewPack(bytes, updated);
            QVERIFY2(preview.error.isEmpty(), qPrintable(preview.error));
            QList<int> replace;
            for (const auto &row : preview.rows) {
                if (row.change == cat::Change::Conflict) replace.append(row.line);
                else QCOMPARE(row.change, cat::Change::Add);
            }
            QCOMPARE(replace.size(), revisions.at(i));
            QCOMPARE(qsizetype(preview.rows.size()) - replace.size(), adds.at(i));
            updated = cat::apply(updated, preview, replace);
            const auto again = cat::previewPack(bytes, updated);
            QVERIFY(again.error.isEmpty());
            for (const auto &row : again.rows) QCOMPARE(row.change, cat::Change::Duplicate);
        }
        QCOMPARE(updated, stock);
        addCatalogSelectorParts(updated);
        QMap<QString, int> count, selectable;
        int drawings = 0;
        for (const auto &part : stock.catalogParts) {
            const auto category = part.value(u"category").toString();
            ++count[category];
            if (catalogSelection(updated, part).path != Path::None) ++selectable[category];
            if (!part.value(u"physicalFaces").toArray().isEmpty()) ++drawings;
            if (part.value(u"type").toString() == u"secondary-lock")
                QCOMPARE(catalogSelection(updated, part).path, Path::None);
        }
        QCOMPARE(count.size(), 13);
        QCOMPARE(count.value(u"connectors"_s), 232);
        QCOMPARE(count.value(u"contacts-seals-plugs"_s), 128);
        QCOMPARE(count.value(u"boots-backshells"_s), 44);
        int assignable = 0;
        for (auto n : selectable) assignable += n;
        QCOMPARE(assignable, 447);
        QCOMPARE(drawings, 13);

        const auto record = [&](const QString &number) {
            return documentedConnector(updated, u"TE Connectivity"_s, number);
        };
        const auto mateNumbers = [](const QJsonObject &part) {
            QSet<QString> result;
            for (const auto &entry : part.value(u"compatibleMates").toArray())
                result.insert(entry.toObject().value(u"partNumber").toString());
            return result;
        };
        for (const auto &number : {u"DT06-2S"_s, u"DT06-2S-E008"_s, u"DT06-4S"_s,
                                   u"DT06-4S-E008"_s, u"DTM06-2S-E007"_s}) {
            const auto *part = record(number);
            QVERIFY(part);
            const auto face = part->value(u"physicalFaces").toArray().at(0).toObject();
            QCOMPARE(face.value(u"view").toString(), u"wire-entry"_s);
            QVERIFY(face.value(u"keying").toString().startsWith(u"Latch up"));
            const auto positions = face.value(u"cavities").toArray();
            const QStringList expected = number.startsWith(u"DT06-4")
                ? QStringList{u"4"_s,u"1"_s,u"3"_s,u"2"_s} : QStringList{u"1"_s,u"2"_s};
            QCOMPARE(positions.size(), expected.size());
            for (qsizetype i = 0; i < positions.size(); ++i)
                QCOMPARE(positions.at(i).toObject().value(u"label").toString(), expected.at(i));
            QVERIFY(positions.at(0).toObject().value(u"x").toDouble() < positions.at(1).toObject().value(u"x").toDouble());
        }
        const auto *key1 = record(u"3-1437290-7"_s);
        const auto *key2 = record(u"3-1437290-8"_s);
        QVERIFY(key1 && key2);
        QCOMPARE(mateNumbers(*key1), (QSet<QString>{u"6437288-6"_s,u"5-6447223-0"_s,u"9-6437287-8"_s}));
        QCOMPARE(mateNumbers(*key2), (QSet<QString>{u"6437288-4"_s,u"6473418-1"_s,u"9-6437287-9"_s}));
        const auto *as = record(u"AS612-04SN"_s);
        QVERIFY(as);
        QCOMPARE(mateNumbers(*as), (QSet<QString>{u"AS012-04PN"_s,u"AS112-04PN"_s,u"AS212-04PN"_s}));
        for (const auto &[suffix, accessoryCount] : {std::pair{u"L015"_s,2}, std::pair{u"L017"_s,4}}) {
            const auto *housing = record(u"HDP26-24-9SN-"_s + suffix);
            QVERIFY(housing);
            QVERIFY(housing->value(u"physicalFaces").toArray().isEmpty());
            QCOMPARE(compatibleConnectorAccessories(updated, *housing, u"backshell").size(), size_t(accessoryCount));
        }
        const auto *otherInsert = record(u"HDP26-24-91SN-P064"_s);
        QVERIFY(otherInsert);
        QVERIFY(compatibleConnectorAccessories(updated, *otherInsert, u"backshell").empty());
        const auto *dtAdapter = record(u"DT06-4S-E008"_s);
        QVERIFY(dtAdapter);
        QCOMPARE(compatibleConnectorAccessories(updated, *dtAdapter, u"contact").size(), size_t(2));
        QCOMPARE(dtAdapter->value(u"plugs").toArray(), (QJsonArray{u"114017"_s}));
        const auto lockScope = dtAdapter->value(u"details").toObject().value(u"lockQualification").toString();
        QVERIFY(lockScope.contains(u"W4S for the standard-type"));
        QVERIFY(lockScope.contains(u"W4S-P012 for the retention-type"));
        const auto terminals = pinPartChoices(updated, u"DT06-4S-E008"_s, PinPartKind::Terminal);
        QVERIFY(terminals.size() >= 2);
        QCOMPARE(terminals.at(0).partNumber, u"0462-201-16141"_s);
        QCOMPARE(terminals.at(1).partNumber, u"0462-201-1631"_s);

        auto existing = before;
        const auto original = documentedConnector(before, u"TE Connectivity"_s, u"DT06-2S"_s);
        QVERIFY(original);
        const auto lock = std::find(existing.catalogParts.begin(), existing.catalogParts.end(), *original);
        QVERIFY(lock != existing.catalogParts.end());
        (*lock)[u"locked"] = true;
        (*lock)[u"notes"] = u"Keep custom seal notes"_s;
        const auto locked = *lock;
        const QJsonObject custom{{u"schemaVersion"_s,1},{u"category"_s,u"contacts-seals-plugs"_s},
            {u"type"_s,u"contact"_s},{u"manufacturer"_s,u"Fixture"_s},{u"partNumber"_s,u"CR128-LOCAL"_s}};
        existing.catalogParts.push_back(custom);
        QString error;
        QVERIFY2(libraryStore::saveUserLibrary(existing, &error), qPrintable(error));
        LibraryDialog dialog(libraryStore::loadUserLibrary(&error));
        auto *page = dialog.findChild<CatalogPage *>();
        QVERIFY(page);

        const auto review = [&](bool first) {
            bool observed = false;
            bool applied = false;
            QTimer::singleShot(0, &dialog, [&] {
                auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                QVERIFY(modal);
                const auto close = qScopeGuard([&] { if (!observed) modal->reject(); });
                auto *rows = named<QTableWidget>(*modal, u"Import decisions"_s);
                auto *buttons = modal->findChild<QDialogButtonBox *>();
                QVERIFY(rows && buttons);
                int missing = 0;
                int optIn = 0;
                bool lockedSeen = false;
                for (int i = 0; i < rows->rowCount(); ++i) {
                    const auto status = rows->item(i,2)->text();
                    auto *check = rows->item(i,0);
                    if (status == u"Missing") {
                        ++missing;
                        QCOMPARE(check->checkState(), Qt::Checked);
                    } else {
                        QCOMPARE(check->checkState(), Qt::Unchecked);
                        const auto label = rows->item(i,3)->text();
                        if (label.endsWith(u"DT06-2S")) {
                            lockedSeen = rows->item(i,4)->text().contains(u"locked", Qt::CaseInsensitive);
                        } else if (first && label.endsWith(u"DT06-4S")) {
                            check->setCheckState(Qt::Checked);
                            rows->setCurrentCell(i, 3);
                            ++optIn;
                        }
                    }
                }
                QCOMPARE(missing, first ? 61 : 0);
                QCOMPARE(optIn, first ? 1 : 0);
                QVERIFY(lockedSeen);
                observed = true;
                if (!first) { modal->reject(); return; }
                if (const auto out = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR"); !out.isEmpty())
                    QVERIFY(modal->grab().save(QDir(out).filePath(u"catalog-128-update-review.png"_s)));
                QTimer::singleShot(0, &dialog, [&] {
                    auto *notice = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                    if (!notice) return;
                    applied = notice->text().contains(u"61 record(s) added, 1 changed");
                    notice->accept();
                });
                buttons->button(QDialogButtonBox::Apply)->click();
            });
            page->reviewMissingPacks(libraryStore::bundledCatalogReview128Paths(), true);
            return observed && (!first || applied);
        };
        QVERIFY(review(true));
        QCOMPARE(libraryStore::loadUserLibrary(&error), existing);
        const auto saved = dialog.library();
        QCOMPARE(saved.catalogParts.size(), size_t(498));
        QVERIFY(std::find(saved.catalogParts.begin(), saved.catalogParts.end(), locked) != saved.catalogParts.end());
        QVERIFY(std::find(saved.catalogParts.begin(), saved.catalogParts.end(), custom) != saved.catalogParts.end());
        QVERIFY(review(false));
        QCOMPARE(dialog.library(), saved);
        QVERIFY2(libraryStore::saveUserLibrary(saved, &error), qPrintable(error));
        QCOMPARE(libraryStore::loadUserLibrary(&error), saved);
        QVERIFY(QFile::remove(libraryStore::userLibraryPath()));
    }

    void linkedHousingAndBootProperties_data()
    {
        QTest::addColumn<QString>("standard");
        QTest::addColumn<QString>("adapter");
        QTest::addColumn<QString>("standardBoot");
        QTest::addColumn<QString>("adapterBoot");
        QTest::addColumn<QString>("fixture");
        QTest::addColumn<QString>("statePrefix");
        QTest::addColumn<int>("positions");
        QTest::newRow("DTM4") << u"DTM06-4S"_s << u"DTM06-4S-E007"_s << u"DTM4S-BT"_s << u"RBT-DTM4"_s
            << u"CatalogReview127_DTM"_s << u"dtm"_s << 4;
        QTest::newRow("DT2") << u"DT06-2S"_s << u"DT06-2S-E008"_s << u"DT2S-BT"_s << u"RBT-DT2"_s
            << u"CatalogReview128_DT2"_s << u"dt2"_s << 2;
        QTest::newRow("DT4") << u"DT06-4S"_s << u"DT06-4S-E008"_s << u"DT4S-BT"_s << u"RBT-DT4"_s
            << u"CatalogReview128_DT4"_s << u"dt4"_s << 4;
    }

    void linkedHousingAndBootProperties()
    {
        QFETCH(QString, standard);
        QFETCH(QString, adapter);
        QFETCH(QString, standardBoot);
        QFETCH(QString, adapterBoot);
        QFETCH(QString, fixture);
        QFETCH(QString, statePrefix);
        QFETCH(int, positions);
        const bool nonNative = QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restore = qScopeGuard([=] { QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nonNative); });
        Document doc;
        doc.model()->setUserLibrary(libraryStore::defaultLibrary());
        auto harness = testing::sample();
        harness.info.name = standard + u" housing and boot selection example"_s;
        harness.schematic.placements[u"ecu"_s].position = {80, 180};
        harness.schematic.placements[u"lamp"_s].position = {680, 40};
        harness.schematic.placements[u"sensor"_s].position = {680, 310};
        harness.schematic.placements[u"sp"_s].position = {480, 185};
        harness.schematic.placements[u"fl"_s].position = {720, 185};
        harness.layoutNodes[0].position = {40, 120};
        harness.layoutNodes[1].position = {340, 120};
        harness.layoutNodes[2].position = {790, 120};
        harness.layoutNodes[3].position = {340, 240};
        harness.layoutNodes[4].position = {340, 320};
        harness.layoutNodes.push_back(testing::node(u"n6"_s, LayoutNodeType::Connector, u"lamp"_s));
        harness.layoutNodes.back().position = {340, -100};
        harness.layoutSegments.push_back(testing::segment(u"seg5"_s, u"n2"_s, u"n6"_s, 220));
        const QStringList colors{u"RED"_s, u"BLK"_s, u"BLK"_s, u"WHT"_s, u"BLU"_s};
        for (size_t i = 0; i < harness.wires.size(); ++i) {
            auto &wire = harness.wires[i];
            wire.baseColor = colors.at(qsizetype(i));
            wire.gauge = Gauge{20, GaugeSystem::Awg};
            wire.lengthOverrideMm.reset();
        }
        auto &plug = harness.connectors.front();
        if (positions == 2) {
            plug.pins.resize(2);
            harness.wires.resize(3);
        }
        plug.manufacturer = u"TE Connectivity"_s;
        plug.partNumber = standard;
        const auto *housing = documentedConnector(doc.model()->library(), plug);
        QVERIFY(housing);
        plug.extra[u"catalogRef"] = catalogReference(*housing);
        plug.extra[u"catalogType"] = housing->value(u"type");
        plug.gender = Gender::Female;
        plug.label = u"C101"_s;
        plug.description = u"Engine harness interface"_s;
        plug.notes = u"Example wiring only. Select and verify contacts separately."_s;
        plug.pins[0].circuitText = u"Sensor supply"_s;
        plug.pins[1].circuitText = u"Return"_s;
        if (positions == 4) {
            plug.pins[2].circuitText = u"Sensor signal"_s;
            plug.pins[3].circuitText = u"Lamp"_s;
        }
        std::reverse(plug.pins.begin(), plug.pins.end());
        doc.model()->reset(harness);
        ConnectorPanel schematic(&doc);
        LayoutNodePanel layout(&doc);
        schematic.setConnector(plug.id);
        layout.setNode(harness.layoutNodes.front().id);
        auto *variant = named<QComboBox>(schematic, u"Housing variant"_s);
        auto *boot = named<QComboBox>(schematic, u"Connector boot"_s);
        auto *layoutVariant = named<QComboBox>(layout, u"Housing variant"_s);
        auto *layoutBoot = named<QComboBox>(layout, u"Connector boot"_s);
        auto *status = named<QLabel>(layout, u"Boot compatibility"_s);
        auto *number = named<QLineEdit>(schematic, u"Connector part number"_s);
        QVERIFY(variant && boot && layoutVariant && layoutBoot && status && number);
        auto output = qEnvironmentVariable("TBH_SCREENSHOT_DIR");
        if (output.isEmpty()) output = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR");
        const auto capture = [&](const QString &state) {
            if (output.isEmpty()) return true;
            schematic.resize(880, 870);
            layout.resize(570, layout.sizeHint().height());
            // Render the property sheets directly. No activation or focus transfer.
            const QDir dir(output);
            return schematic.grab().save(dir.filePath(u"schematic-"_s + statePrefix + u'-' + state + u".png"_s))
                && layout.grab().save(dir.filePath(u"layout-"_s + statePrefix + u'-' + state + u".png"_s));
        };
        QString error;
        const auto example = [&](const QString &name) {
            if (output.isEmpty()) return true;
            return doc.writeCopy(QDir(output).filePath(name), &error);
        };
        const auto current = [&] { return *doc.model()->find<Connector>(plug.id); };
        QCOMPARE(variant->count(), 2);
        QCOMPARE(boot->count(), 2);
        QCOMPARE(variant->currentData().toString(), plug.partNumber);
        QVERIFY(boot->itemText(1).contains(standardBoot));
        QVERIFY(variant->isEnabled());
        QVERIFY(capture(u"standard"_s));
        QVERIFY2(example(fixture + u".tbh"_s), qPrintable(error));
        emit boot->activated(1);
        QCOMPARE(current().extra.value(u"bootPartNumber").toString(), standardBoot);
        QCOMPARE(layoutBoot->currentIndex(), 1);
        QVERIFY(!layoutVariant->isEnabled());
        QVERIFY(capture(u"standard-booted"_s));
        const auto withStandardBoot = current();
        QVERIFY(chooseHousingField(number, adapter));
        QCOMPARE(current(), withStandardBoot);
        QCOMPARE(doc.undoStack()->count(), 1);
        doc.undoStack()->undo();
        QCOMPARE(current(), plug);
        QVERIFY(layoutVariant->isEnabled());

        bool answered = false;
        const auto answer = [&](const QString &choice, int delay = 0) {
            answered = false;
            QTimer::singleShot(delay, &doc, [&,choice] {
                auto *message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                if (!message) return;
                for (auto *button : message->buttons()) {
                    if (button->text() == choice) {
                        answered = true;
                        button->click();
                        return;
                    }
                }
                message->reject();
            });
        };
        answer(u"Stay with "_s + standard, 20);
        emit variant->activated(variant->findData(adapter));
        QTRY_VERIFY(answered);
        QCOMPARE(current(), plug);
        QCOMPARE(doc.undoStack()->index(), 0);
        answer(u"Switch to "_s + adapter, 20);
        emit layoutVariant->activated(layoutVariant->findData(adapter));
        QTRY_VERIFY(answered);
        QCOMPARE(current().partNumber, adapter);
        QCOMPARE(current().pins, plug.pins);
        QCOMPARE(current().description, plug.description);
        QCOMPARE(current().notes, plug.notes);
        QCOMPARE(doc.model()->harness().wires, harness.wires);
        QCOMPARE(number->text(), adapter);
        QCOMPARE(boot->count(), 2);
        QCOMPARE(boot->currentIndex(), 0);
        QVERIFY(!current().extra.contains(u"bootPartNumber"));
        QVERIFY(boot->itemText(1).contains(adapterBoot));
        QVERIFY(status->text().contains(u"adapter"_s));
        const auto switched = statePrefix == u"dtm" ? u"e007"_s : u"e008"_s;
        QVERIFY(capture(switched));
        emit layoutBoot->activated(1);
        const auto booted = current();
        QCOMPARE(booted.extra.value(u"bootPartNumber").toString(), adapterBoot);
        QCOMPARE(booted.extra.value(u"bootCatalogRef").toString(), boot->currentData().toString());
        QCOMPARE(doc.undoStack()->index(), 2);
        QVERIFY(!variant->isEnabled());
        QVERIFY(capture(switched + u"-booted"_s));
        const auto bootedFixture = statePrefix == u"dtm" ? u"CatalogReview127"_s : fixture;
        QVERIFY2(example(bootedFixture + u"_Booted.tbh"_s), qPrintable(error));
        doc.undoStack()->undo();
        QVERIFY(!current().extra.contains(u"bootPartNumber"));
        QCOMPARE(current().partNumber, adapter);
        doc.undoStack()->undo();
        QCOMPARE(current(), plug);
        doc.undoStack()->redo();
        doc.undoStack()->redo();
        QCOMPARE(current(), booted);

        QTemporaryDir temp;
        const auto path = temp.filePath(u"booted.tbh"_s);
        QVERIFY2(doc.saveAs(path, &error), qPrintable(error));
        Document reopened;
        reopened.model()->setUserLibrary({});
        QVERIFY2(reopened.open(path, &error), qPrintable(error));
        QCOMPARE(*reopened.model()->find<Connector>(plug.id), booted);
        const auto bill = bom::buildBom(reopened.model()->harness(), reopened.model()->library());
        QCOMPARE(std::count_if(bill.parts.begin(), bill.parts.end(), [&](const auto &line) {
            return line.category == bom::PartCategory::Boot && line.partNumber == adapterBoot && line.quantity == 1;
        }), 1);
        const auto csv = bom::sectionToCsv(bill, bom::CsvSection::Parts, Units::Millimeters);
        QVERIFY(csv.contains(u"Connector,"_s + adapter + u','));
        QVERIFY(csv.contains(u',' + adapterBoot + u','));
        QVERIFY(!csv.contains(u',' + standard + u','));
        QVERIFY(!csv.contains(u',' + standardBoot + u','));
        QCOMPARE(reopened.model()->harness().wires, harness.wires);
        emit boot->activated(0);
        QVERIFY(!current().extra.contains(u"bootCatalogRef"));
        QCOMPARE(layoutBoot->currentIndex(), 0);
        answer(u"Switch to "_s + standard);
        QVERIFY(chooseHousingField(number, plug.partNumber));
        QVERIFY(answered);
        QCOMPARE(current().partNumber, plug.partNumber);
        QCOMPARE(current().pins, plug.pins);
        QCOMPARE(doc.model()->harness().wires, harness.wires);

        Connector nonstandard = current();
        nonstandard.pins.front().label = u"Custom"_s;
        doc.model()->update(nonstandard);
        QVERIFY(!variant->isEnabled());
        QVERIFY(chooseHousingField(number, adapter));
        QCOMPARE(current(), nonstandard);
        layout.setNode(u"n2"_s); // Branch, no connector.
        QCOMPARE(layoutVariant->count(), 0);
        QCOMPARE(layoutBoot->count(), 0);
        schematic.setConnector(harness.connectors.back().id);
        QCOMPARE(variant->count(), 0);
        QCOMPARE(boot->count(), 0);
    }

    void layoutDt4MouseSwitch_data()
    {
        QTest::addColumn<bool>("partial");
        QTest::newRow("stock") << false;
        QTest::newRow("partly-updated") << true;
    }

    void layoutDt4MouseSwitch()
    {
        const auto stock = libraryStore::defaultLibrary();
        QFETCH(bool, partial);
        auto profile = stock;
        if (partial) {
            profile = catalogReview127();
            for (const auto &part : stock.catalogParts) {
                const auto number = part.value(u"partNumber").toString();
                if (number == u"DT06-4S-E008" || number == u"RBT-DT4") profile.catalogParts.push_back(part);
            }
        }
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto evidence = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR");
        const auto out = partial ? QString() : evidence;
        const auto source = qEnvironmentVariable("TBH_128_DT4_FIXTURE",
            QDir(evidence).filePath(u"CatalogReview128_DT4.tbh"_s));
        const auto fixture = temp.filePath(u"CatalogReview128_DT4.tbh"_s);
        QString error;
        if (QFile::exists(source)) {
            QVERIFY(QFile::copy(source, fixture));
        } else {
            auto harness = testing::sample();
            auto &connector = harness.connectors.front();
            connector.label = u"C101"_s;
            connector.manufacturer = u"TE Connectivity"_s;
            connector.partNumber = u"DT06-4S"_s;
            connector.gender = Gender::Female;
            const auto *sourcePart = documentedConnector(stock, connector);
            QVERIFY(sourcePart);
            connector.extra[u"catalogRef"] = catalogReference(*sourcePart);
            connector.pins.front().circuitText = u"Sensor supply"_s;
            connector.notes = u"Keep original connector notes"_s;
            std::reverse(connector.pins.begin(), connector.pins.end());
            harness.layoutNodes[0].position = {40,120};
            harness.layoutNodes[1].position = {340,120};
            harness.layoutNodes[2].position = {790,120};
            harness.layoutNodes[3].position = {340,240};
            harness.layoutNodes[4].position = {340,320};
            harness.library.catalogParts = {*sourcePart};
            QVERIFY2(io::writeTbhFile(fixture, harness, &error), qPrintable(error));
        }

        Theme theme;
        MainWindow window(&theme);
        auto *doc = window.findChild<Document *>();
        auto *layout = window.findChild<LayoutEditor *>();
        auto *properties = window.findChild<PropertiesPanel *>();
        QVERIFY(doc && layout && properties);
        doc->model()->setUserLibrary(profile);
        QVERIFY(window.openFile(fixture));
        for (auto *tabs : window.findChildren<QTabWidget *>())
            if (tabs->indexOf(layout) >= 0) tabs->setCurrentWidget(layout);
        auto *projectDock = window.findChild<QDockWidget *>(u"projectDock"_s);
        auto *problemsDock = window.findChild<QDockWidget *>(u"problemsDock"_s);
        QVERIFY(projectDock && problemsDock);
        const bool showProject = !projectDock->isHidden(), showProblems = !problemsDock->isHidden();
        const auto restoreDocks = qScopeGuard([&] {
            projectDock->setVisible(showProject);
            problemsDock->setVisible(showProblems);
        });
        projectDock->hide();
        problemsDock->hide();
        window.showMaximized();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto *view = layout->view();
        QTRY_VERIFY(view->isVisible());
        QCoreApplication::processEvents();
        view->zoomToFit();
        const auto before = doc->model()->harness().connectors.front();
        const auto wires = doc->model()->harness().wires;
        const auto *node = doc->model()->find<LayoutNode>(u"n1"_s);
        QVERIFY(node);
        const auto *scene = qobject_cast<const LayoutScene *>(view->scene());
        QVERIFY(scene);
        auto *item = scene->nodeItem(node->id);
        QVERIFY(item);
        const auto targetPoint = view->mapFromScene(item->mapToScene(item->labelRect().center()));
        const bool offscreen = QGuiApplication::platformName() == u"offscreen";
        const auto viewport = view->viewport()->rect();
        if (!offscreen) {
            const auto coordinates = u"C101 at (%1, %2) in a %3 × %4 viewport at Qt scale %5"_s
                .arg(targetPoint.x()).arg(targetPoint.y()).arg(viewport.width()).arg(viewport.height()).arg(view->devicePixelRatioF());
            QVERIFY2(viewport.contains(targetPoint), qPrintable(coordinates));
        }
        if (!out.isEmpty()) {
            const auto point = view->viewport()->mapTo(view, targetPoint);
            const double scale = view->devicePixelRatioF();
            const QJsonObject location{{u"offsetX"_s, point.x() - view->width() / 2.0},
                {u"offsetY"_s, point.y() - view->height() / 2.0},
                {u"width"_s, view->width()}, {u"height"_s, view->height()}, {u"scale"_s, scale}};
            QFile calibration(QDir(out).filePath(u"129-dt4-click-position.json"_s));
            QVERIFY(calibration.open(QIODevice::WriteOnly));
            QVERIFY(calibration.write(QJsonDocument(location).toJson()) > 0);
        }
        if (offscreen) {
            // The macOS offscreen plugin does not give the canvas a real pointer target.
            // The portable Windows check exercises the actual canvas hit on both scales.
            Selection selected;
            selected.layoutNodes.insert(node->id);
            auto *selection = window.findChild<SelectionModel *>();
            QVERIFY(selection);
            selection->setSelection(selected);
        } else {
            QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, targetPoint);
        }
        auto *variant = named<QComboBox>(*properties->currentWidget(), u"Housing variant"_s);
        auto *boot = named<QComboBox>(*properties->currentWidget(), u"Connector boot"_s);
        QVERIFY(variant && boot && variant->isVisible() && variant->isEnabled());
        QCOMPARE(boot->currentText(), u"None"_s);
        const auto current = [&] { return *doc->model()->find<Connector>(before.id); };
        const auto adapter = u"DT06-4S-E008"_s;
        const auto pick = [&](QComboBox *combo, int row) {
            QVERIFY(row >= 0);
            if (offscreen) {
                combo->setCurrentIndex(row);
                emit combo->activated(row);
                return;
            }
            QTest::mouseClick(combo, Qt::LeftButton, {}, QPoint(combo->width()-8, combo->height()/2));
            QTRY_VERIFY(combo->view()->isVisible());
            const auto index = combo->model()->index(row, combo->modelColumn(), combo->rootModelIndex());
            QTRY_VERIFY(combo->view()->visualRect(index).isValid());
            const auto point = combo->view()->visualRect(index).center();
            QCOMPARE(combo->view()->indexAt(point), index);
            auto *popup = combo->view()->window()->windowHandle();
            QVERIFY(popup);
            const auto popupPoint = popup->mapFromGlobal(combo->view()->viewport()->mapToGlobal(point));
            QTest::mouseMove(popup, popupPoint);
            QTest::qWait(QApplication::doubleClickInterval() + 50);
            QTest::mouseClick(popup, Qt::LeftButton, {}, popupPoint);
        };
        enum class Action { Stay, Escape, Switch };
        for (const auto action : {Action::Stay, Action::Escape, Action::Switch}) {
            bool prompted = false;
            QTimer driver;
            connect(&driver, &QTimer::timeout, &window, [&] {
                auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                if (!box) return;
                driver.stop();
                const auto close = qScopeGuard([&] { if (box->isVisible()) box->reject(); });
                const auto choice = action == Action::Switch ? u"Switch to DT06-4S-E008"_s : u"Stay with DT06-4S"_s;
                for (auto *button : box->findChildren<QPushButton *>()) {
                    if (button->text() != choice) continue;
                    prompted = true;
                    if (!offscreen) {
                        QCOMPARE(box->defaultButton(), action == Action::Switch ? box->escapeButton() : button);
                        QVERIFY(box->defaultButton() && box->defaultButton()->text() == u"Stay with DT06-4S");
                    }
                    if (action == Action::Escape) {
                        if (offscreen) box->reject();
                        else QTest::keyClick(box, Qt::Key_Escape);
                        return;
                    }
                    if (action == Action::Switch && !out.isEmpty())
                        QVERIFY(box->grab().save(QDir(out).filePath(u"129-dt4-switch-confirmation.png"_s)));
                    if (offscreen) button->click();
                    else QTest::mouseClick(button, Qt::LeftButton);
                    return;
                }
            });
            QSignalSpy activation(variant, &QComboBox::activated);
            driver.start(10);
            pick(variant, variant->findData(adapter));
            QTRY_COMPARE(activation.count(), 1);
            QTRY_VERIFY(prompted);
            if (action != Action::Switch) {
                QTRY_COMPARE(variant->currentData().toString(), before.partNumber);
                QCOMPARE(current(), before);
                QCOMPARE(doc->undoStack()->index(), 0);
            }
        }
        QTRY_COMPARE(current().partNumber, adapter);
        QCOMPARE(variant->currentData().toString(), adapter);
        QCOMPARE(current().pins, before.pins);
        QCOMPARE(current().notes, before.notes);
        QCOMPARE(doc->model()->harness().wires, wires);
        QCOMPARE(doc->undoStack()->index(), 1);
        QCOMPARE(boot->currentText(), u"None"_s);
        if (!out.isEmpty())
            QVERIFY(window.grab().save(QDir(out).filePath(u"129-dt4-switched-layout.png"_s)));
        doc->undoStack()->undo();
        QCOMPARE(current(), before);
        doc->undoStack()->redo();
        QCOMPARE(current().partNumber, adapter);
        const auto bootRow = boot->findText(u"RBT-DT4"_s, Qt::MatchStartsWith);
        pick(boot, bootRow);
        QTRY_COMPARE(current().extra.value(u"bootPartNumber").toString(), u"RBT-DT4"_s);
        const auto copy = temp.filePath(u"Switched.tbh"_s);
        QVERIFY2(doc->saveAs(copy, &error), qPrintable(error));
        QVERIFY(window.openFile(copy));
        QCOMPARE(current().partNumber, adapter);
        QCOMPARE(current().pins, before.pins);
        QCOMPARE(doc->model()->harness().wires, wires);
        QCOMPARE(doc->model()->harness().layoutNodes.front().refId, before.id);
        const auto *snapshot = catalogPartByReference(doc->model()->harness().library,
            current().extra.value(u"catalogRef").toString());
        QVERIFY(snapshot && snapshot->value(u"partNumber").toString() == adapter);
        ConnectorPanel schematic(doc);
        schematic.setConnector(before.id);
        QCOMPARE(named<QLineEdit>(schematic, u"Connector part number"_s)->text(), adapter);
        LayoutNodePanel reopenedLayout(doc);
        reopenedLayout.setNode(u"n1"_s);
        QCOMPARE(named<QComboBox>(reopenedLayout, u"Housing variant"_s)->currentData().toString(), adapter);
        const auto parts = bom::buildBom(doc->model()->harness(), doc->model()->library());
        const auto csv = bom::sectionToCsv(parts, bom::CsvSection::Parts, Units::Millimeters);
        QVERIFY(csv.contains(u"Connector,DT06-4S-E008,"));
        QVERIFY(csv.contains(u",RBT-DT4,"));
        QVERIFY(!csv.contains(u",DT06-4S,") && !csv.contains(u",DT4S-BT,"));
    }

    void safeFactoryCatalogUpdates()
    {
        namespace cat = io::catalog;
        const auto stock = libraryStore::defaultLibrary();
        const QSet<QString> fifteen{u"4-1437290-1"_s, u"AS612-04SN"_s, u"DTM04-12PD"_s,
            u"DT06-2S"_s, u"DT06-4S"_s, u"1473416-1"_s, u"4-1437290-0"_s, u"5039274019"_s,
            u"2428-008-2405"_s, u"2428-004-2405"_s, u"2428-010-2405"_s, u"2428-011-2405"_s,
            u"M902-2243"_s, u"M902-2244"_s, u"3-1437290-7"_s};
        auto older = stock;
        QSet<QString> staged;
        QJsonObject noFace;
        for (auto &part : older.catalogParts) {
            const auto pn = part.value(u"partNumber").toString();
            if (!fifteen.contains(pn) && pn != u"DTM06-4S") continue;
            const auto definitions = libraryStore::factoryRecordHistory(part);
            for (auto it = definitions.crbegin(); it != definitions.crend(); ++it) {
                if (*it == part) continue;
                if (pn == u"DTM06-4S") {
                    if (!it->value(u"physicalFaces").toArray().isEmpty()) continue;
                    noFace = *it;
                } else {
                    part = *it;
                    staged.insert(pn);
                }
                break;
            }
        }
        QCOMPARE(staged, fifteen);
        QVERIFY(!noFace.isEmpty());
        const auto byNumber = [](Library &lib, QStringView pn) -> QJsonObject & {
            return *std::find_if(lib.catalogParts.begin(), lib.catalogParts.end(), [&](const auto &p) {
                return p.value(u"partNumber").toString() == pn;
            });
        };
        const auto review = [&](LibraryDialog &dialog, int missing, int changed, int locked, int selected,
                                bool apply, bool decline = false, bool screenshot = false) {
            auto *page = dialog.findChild<CatalogPage *>();
            QVERIFY(page);
            QAction *action = nullptr;
            for (auto *button : page->findChildren<QPushButton *>()) {
                if (!button->menu()) continue;
                for (auto *candidate : button->menu()->actions())
                    if (candidate->text() == u"Review All Missing Library Updates") action = candidate;
            }
            QVERIFY(action);
            bool seen = false, applied = false;
            QTimer::singleShot(0, &dialog, [&] {
                auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                QVERIFY(modal);
                const auto finish = qScopeGuard([&] { modal->reject(); });
                if (const auto *notice = qobject_cast<QMessageBox *>(modal)) {
                    QCOMPARE(missing + changed + locked, 0);
                    QVERIFY(notice->text().contains(u"0 records added, 0 changed"));
                    seen = true;
                    return;
                }
                auto *rows = named<QTableWidget>(*modal, u"Import decisions"_s);
                auto *totals = named<QLabel>(*modal, u"Library update totals"_s);
                auto *buttonBox = modal->findChild<QDialogButtonBox *>();
                QVERIFY(rows && totals && buttonBox);
                QCOMPARE(totals->text(), u"Missing: %1   Changed: %2   Locked: %3"_s.arg(missing).arg(changed).arg(locked));
                QPushButton *safe = nullptr;
                for (auto *button : modal->findChildren<QPushButton *>())
                    if (button->text() == u"Select All Safe Updates") safe = button;
                QVERIFY(safe);
                QTest::mouseClick(safe, Qt::LeftButton);
                int optedIn = 0;
                for (int i = 0; i < rows->rowCount(); ++i)
                    if (rows->item(i,0)->checkState() == Qt::Checked) ++optedIn;
                QCOMPARE(optedIn, selected);
                if (decline) {
                    for (int i = 0; i < rows->rowCount(); ++i)
                        if (rows->item(i,3)->text().endsWith(u"DTM04-12PD")) rows->item(i,0)->setCheckState(Qt::Unchecked);
                }
                const auto out = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR");
                if (screenshot && !out.isEmpty())
                    QVERIFY(modal->grab().save(QDir(out).filePath(u"129-safe-factory-updates.png"_s)));
                seen = true;
                if (!apply) return;
                QTimer::singleShot(0, &dialog, [&] {
                    auto *notice = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                    if (!notice) return;
                    applied = notice->text().contains(u"rejected");
                    notice->accept();
                });
                buttonBox->button(QDialogButtonBox::Apply)->click();
            });
            action->trigger();
            QVERIFY(seen && (!apply || applied));
        };
        LibraryDialog exact(older);
        review(exact, 0, 15, 0, 15, false);
        QCOMPARE(exact.library(), older);
        review(exact, 0, 15, 0, 15, true, false, true);
        QCOMPARE(exact.library().catalogParts, stock.catalogParts);
        auto *history = exact.findChild<CatalogPage *>()->findChild<QUndoStack *>();
        QVERIFY(history && history->canUndo());
        history->undo();
        QCOMPARE(exact.library(), older);
        history->redo();
        QCOMPARE(exact.library().catalogParts, stock.catalogParts);
        review(exact, 0, 0, 0, 0, false);
        const auto updated = exact.library();
        QString error;
        QVERIFY2(libraryStore::saveUserLibrary(updated, &error), qPrintable(error));
        const auto cleanup = qScopeGuard([] { QFile::remove(libraryStore::userLibraryPath()); });
        QCOMPARE(libraryStore::loadUserLibrary(&error), updated);
        LibraryDialog reopened(libraryStore::loadUserLibrary(&error));
        review(reopened, 0, 0, 0, 0, false);

        auto pinout = stock;
        byNumber(pinout, u"DTM06-4S") = noFace;
        LibraryDialog recovery(pinout);
        review(recovery, 0, 1, 0, 1, true);
        QCOMPARE(recovery.library().catalogParts, stock.catalogParts);

        auto mixed = older;
        auto &alias = byNumber(mixed, u"DT06-4S");
        alias[u"applicationAliases"] = QJsonArray{u"Customer alias"_s};
        const auto custom = alias;
        auto &lock = byNumber(mixed, u"4-1437290-1");
        lock[u"locked"] = true;
        const auto lockedPart = lock;
        const auto imported = byNumber(mixed, u"AS612-04SN");
        mixed.libraryExtra[u"importedCatalogIdentities"] = QJsonArray{cat::identity(imported)};
        const auto deleted = cat::identity(byNumber(mixed, u"DT06-2S"));
        mixed.libraryExtra[u"deletedCatalogIdentities"] = QJsonArray{deleted};
        std::erase_if(mixed.catalogParts, [&](const auto &part) { return cat::identity(part) == deleted; });
        LibraryDialog protectedReview(mixed);
        review(protectedReview, 1, 13, 1, 11, true, true);
        auto saved = protectedReview.library();
        QCOMPARE(byNumber(saved, u"DT06-4S"), custom);
        QCOMPARE(byNumber(saved, u"4-1437290-1"), lockedPart);
        QCOMPARE(byNumber(saved, u"AS612-04SN"), imported);
        QCOMPARE(byNumber(saved, u"DTM04-12PD"), byNumber(older, u"DTM04-12PD"));
        QCOMPARE(saved.catalogParts.size(), stock.catalogParts.size() - 1);
        review(protectedReview, 1, 3, 1, 0, false);

        for (const auto &prior : {catalogReview126(), catalogReview127()}) {
            LibraryDialog old(prior);
            const int missing = int(stock.catalogParts.size() - prior.catalogParts.size());
            const int revisions = pendingFactoryChanges(prior);
            review(old, missing, revisions, 0, missing + revisions, true);
            QCOMPARE(old.library().catalogParts, stock.catalogParts);
        }
    }

    void offlineProductPhotoBatch()
    {
        const auto stock = libraryStore::defaultLibrary();
        QTemporaryDir local;
        QVERIFY(local.isValid());
        QUndoStack history;
        QWidget owner;
        owner.show();
        const auto hash = [](const QByteArray &bytes) {
            return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
        };
        const auto photo = [&](const QJsonObject &part, int id, const QString &view = u"three-quarter"_s) {
            const auto file = u"fixture-%1.png"_s.arg(id);
            const auto path = local.filePath(file);
            QImage image(44, 26, QImage::Format_RGB32);
            image.fill(QColor::fromHsv(id * 7, 195, 220));
            if (!image.save(path)) return QJsonObject{};
            return QJsonObject{{u"category"_s, part.value(u"category")}, {u"manufacturer"_s, part.value(u"manufacturer")},
                {u"partNumber"_s, part.value(u"partNumber")}, {u"file"_s, file},
                {u"sha256"_s, hash(photoFile::read(path))}, {u"credit"_s, u"Automated fixture"_s},
                {u"permission"_s, u"owned"_s}, {u"scope"_s, u"Test profile only"_s}, {u"view"_s, view}};
        };
        QMap<QString, QJsonObject> categories;
        for (const auto &part : stock.catalogParts) categories.insert(part.value(u"category").toString(), part);
        QCOMPARE(categories.size(), 13);
        const auto dtm = *documentedConnector(stock, u"TE Connectivity"_s, u"DTM04-4P"_s);
        categories[u"connectors"_s] = dtm;
        const auto key = catalogPhotoKey(dtm);
        const auto overridePath = photoFile::root() + u'/' + key + u".png"_s;
        const auto remove = qScopeGuard([&] { QFile::remove(overridePath); });
        QVERIFY(catalogBatchPhotos(key).isEmpty());
        QJsonArray initial;
        int fileId = 1;
        for (const auto &part : categories) initial.append(photo(part, fileId++));
        initial.append(photo(dtm, fileId++, u"wire-entry"_s));
        auto malformed = photo(dtm, fileId++);
        malformed[u"partNumber"] = u"DTM04-4P-NONEXISTENT"_s;
        initial.append(malformed);
        malformed = photo(dtm, fileId++);
        malformed[u"file"] = u"../another-part.png"_s;
        initial.append(malformed);
        malformed = photo(dtm, fileId++);
        malformed[u"sha256"] = QString(64, u'0');
        initial.append(malformed);
        malformed = photo(dtm, fileId++, u"mating"_s);
        QFile broken(local.filePath(malformed.value(u"file").toString()));
        QVERIFY(broken.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(broken.write("invalid", 7), 7);
        broken.close();
        malformed[u"sha256"] = hash("invalid");
        initial.append(malformed);
        malformed = photo(dtm, fileId++, u"mating"_s);
        QFile large(local.filePath(malformed.value(u"file").toString()));
        QVERIFY(large.open(QIODevice::WriteOnly));
        QVERIFY(large.resize(photoFile::maxBytes + 1));
        large.close();
        initial.append(malformed);
        initial.append(initial.at(0));
        const auto manifest = local.filePath(u"catalog-photos.json"_s);
        const auto review = [&](const QJsonArray &rows, const Library &library, int ready, int rejected, bool apply,
                                bool replace = false) {
            QFile file(manifest);
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            QVERIFY(file.write(QJsonDocument(QJsonObject{{u"version"_s,1},{u"photos"_s,rows}}).toJson()) > 0);
            file.close();
            bool seen = false;
            QTimer::singleShot(0, &owner, [&] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                const auto close = qScopeGuard([&] { if (!seen || !apply) dialog->reject(); });
                auto *table = named<QTableWidget>(*dialog, u"Photo batch decisions"_s);
                auto *buttons = dialog->findChild<QDialogButtonBox *>();
                QVERIFY(table && buttons);
                QCOMPARE(table->rowCount(), int(rows.size()));
                int checked = 0, invalid = 0;
                for (int i = 0; i < table->rowCount(); ++i) {
                    auto *check = table->item(i,0);
                    const auto decision = table->item(i,4)->text();
                    if (check->checkState() == Qt::Checked) ++checked;
                    if (!check->flags().testFlag(Qt::ItemIsEnabled) && !decision.startsWith(u"Duplicate")) ++invalid;
                    if (replace && decision.startsWith(u"Replace")) check->setCheckState(Qt::Checked);
                }
                QCOMPARE(checked, ready);
                QCOMPARE(invalid, rejected);
                seen = true;
                if (apply) QTest::mouseClick(buttons->button(QDialogButtonBox::Apply), Qt::LeftButton);
            });
            reviewCatalogPhotoBatch(manifest, library, &history, &owner, {});
            QVERIFY(seen);
        };
        review(initial, stock, 14, 5, false);
        QVERIFY(catalogBatchPhotos(key).isEmpty());
        const auto personal = photo(dtm, fileId++);
        QVERIFY(photoFile::store(overridePath, photoFile::read(local.filePath(personal.value(u"file").toString()))).isEmpty());
        review(initial, stock, 14, 5, true);
        QCOMPARE(history.count(), 1);
        for (const auto &part : categories) QVERIFY(catalogPhoto(part).local);
        QVERIFY(!catalogPhoto(dtm).batch);
        QCOMPARE(catalogBatchPhotos(key).size(), 2);
        QCOMPARE(catalogBatchPhotos(key).first().view, u"Three-quarter view"_s);
        QVERIFY(QFile::remove(overridePath));
        QVERIFY(catalogPhoto(dtm).batch);
        review(initial, stock, 0, 5, true);
        QCOMPARE(history.count(), 1);
        history.undo();
        QVERIFY(catalogBatchPhotos(key).isEmpty());
        history.redo();
        auto before = catalogPhoto(dtm).image;
        const auto replacement = photo(dtm, fileId++);
        review(QJsonArray{replacement}, stock, 0, 0, true);
        QCOMPARE(catalogPhoto(dtm).image, before);
        review(QJsonArray{replacement}, stock, 0, 0, true, true);
        QVERIFY(catalogPhoto(dtm).image != before);
        const auto other = *documentedConnector(stock, u"TE Connectivity"_s, u"DTM06-4S"_s);
        auto conflicting = replacement;
        conflicting[u"partNumber"] = other.value(u"partNumber");
        review(QJsonArray{conflicting}, stock, 0, 1, true);
        auto ambiguous = stock;
        ambiguous.catalogParts.push_back(dtm);
        review(QJsonArray{replacement}, ambiguous, 0, 1, true);
        removeCatalogBatchPhotos(key, &history, &owner, {});
        QVERIFY(catalogBatchPhotos(key).isEmpty());
        history.undo();
        QCOMPARE(catalogBatchPhotos(key).size(), 2);
        const auto csv = io::catalog::exportCsv(stock);
        QVERIFY(!csv.contains("Automated fixture") && !csv.contains(local.path().toUtf8()));
        while (history.canUndo()) history.undo();
        for (const auto &part : categories) QVERIFY(catalogBatchPhotos(catalogPhotoKey(part)).isEmpty());
    }

    void exactMatePreviews()
    {
        const auto stock = libraryStore::defaultLibrary();
        const auto *receptacle = documentedConnector(stock, u"TE Connectivity"_s, u"DTM04-4P"_s);
        const auto *plug = documentedConnector(stock, u"TE Connectivity"_s, u"DTM06-4S"_s);
        QVERIFY(receptacle && plug);
        QCOMPARE(receptacle->value(u"physicalFaces").toArray().at(0).toObject().value(u"view").toString(), u"wire-entry"_s);
        QCOMPARE(plug->value(u"physicalFaces").toArray().at(0).toObject().value(u"view").toString(), u"wire-entry"_s);
        QVERIFY(receptacle->value(u"physicalFaces") != plug->value(u"physicalFaces"));
        auto absent = stock;
        std::erase(absent.catalogParts, *plug);
        auto ambiguous = stock;
        ambiguous.catalogParts.push_back(*plug);
        for (const auto *unresolved : {&absent, &ambiguous}) {
            const auto unavailable = catalogMateLinks(*unresolved, *receptacle);
            QVERIFY(unavailable.contains(u"DTM06-4S") && unavailable.contains(u"catalog preview unavailable"));
            QVERIFY(!unavailable.contains(u"tbh:mate/"));
        }
        const auto *autosport = documentedConnector(stock, u"TE Connectivity"_s, u"AS612-04SN"_s);
        QVERIFY(autosport);
        const auto links = catalogMateLinks(stock, *autosport);
        for (const auto &mate : {u"AS012-04PN"_s, u"AS112-04PN"_s, u"AS212-04PN"_s}) QVERIFY(links.contains(mate));
        QCOMPARE(links.count(u"tbh:mate/"), 3);

        Theme theme;
        const auto original = theme.mode();
        const auto reset = qScopeGuard([&] { theme.setMode(original); });
        const auto clickMate = [](QTextBrowser *browser, const QString &number) {
            browser->moveCursor(QTextCursor::Start);
            QVERIFY(browser->find(u"TE Connectivity "_s + number));
            auto cursor = browser->textCursor();
            cursor.setPosition(cursor.selectionStart() + 3);
            browser->setTextCursor(cursor);
            browser->ensureCursorVisible();
            const auto point = browser->cursorRect().center() + QPoint(2, 0);
            QVERIFY(browser->anchorAt(point).startsWith(u"tbh:mate/"));
            QTest::mouseClick(browser->viewport(), Qt::LeftButton, {}, point);
        };
        const auto inspectMate = [&](const QString &number, const QJsonObject &record, bool narrow, bool screenshot) {
            auto *preview = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(preview);
            const auto close = qScopeGuard([&] { preview->reject(); });
            QVERIFY(preview->windowTitle().endsWith(number));
            auto *pinout = named<QLabel>(*preview, u"Pinout status"_s);
            auto *details = named<QTextBrowser>(*preview, u"Mating connector sources"_s);
            QVERIFY(pinout && details);
            QVERIFY(!preview->findChild<CatalogPhotoPane *>());
            QCOMPARE(pinout->text(), catalogPinoutCaption(record));
            QVERIFY(!catalogConnectorFaceIllustration(record).isNull());
            QVERIFY(details->toHtml().contains(record.value(u"productUrl").toString().toHtmlEscaped()));
            if (narrow) {
                preview->resize(420, 670);
                QCoreApplication::processEvents();
                auto *pinoutPane = named<QWidget>(*preview, u"Pinout pane"_s);
                QVERIFY(pinoutPane && pinoutPane->width() > 300);
            }
            const auto out = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR");
            if (screenshot && !out.isEmpty())
                QVERIFY(preview->grab().save(QDir(out).filePath(u"129-mate-preview.png"_s)));
            if (narrow) QTest::keyClick(preview, Qt::Key_Escape);
            else {
                QPushButton *back = nullptr;
                for (auto *button : preview->findChildren<QPushButton *>())
                    if (button->text() == u"Back") back = button;
                QVERIFY(back);
                QTest::mouseClick(back, Qt::LeftButton);
            }
        };

        Theme::Mode mode = Theme::Mode::Light;
        theme.setMode(mode);
        LibraryDialog library(stock);
        auto *page = library.findChild<CatalogPage *>();
        auto *search = named<QLineEdit>(*page, u"Search parts and sources"_s);
        auto *rows = named<QTableWidget>(*page, u"Catalog results"_s);
        auto *browser = named<QTextBrowser>(*page, u"Catalog part details"_s);
        QVERIFY(search && rows && browser);
        if (auto *tabs = library.findChild<QTabWidget *>()) tabs->setCurrentWidget(page);
        library.show();
        search->setText(u"DTM04-4P"_s);
        auto row = -1;
        for (int i = 0; i < rows->rowCount(); ++i)
            if (rows->item(i, 2)->text() == u"DTM04-4P") row = i;
        QVERIFY(row >= 0);
        rows->selectRow(row);
        QTimer::singleShot(40, &library, [&] { inspectMate(u"DTM06-4S"_s, *plug, false, true); });
        clickMate(browser, u"DTM06-4S"_s);
        QCOMPARE(rows->currentRow(), row);
        QCOMPARE(search->text(), u"DTM04-4P"_s);
        QCOMPARE(library.library(), stock);

        theme.setMode(Theme::Mode::Dark);
        Document doc;
        doc.model()->setUserLibrary(stock);
        auto harness = testing::sample();
        auto &connector = harness.connectors.front();
        connector.manufacturer = u"TE Connectivity"_s;
        connector.partNumber = u"DTM06-4S"_s;
        connector.extra[u"catalogRef"] = catalogReference(*plug);
        doc.model()->reset(harness);
        QTimer::singleShot(0, &library, [&] {
            auto *face = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(face);
            const auto close = qScopeGuard([&] { face->reject(); });
            auto *compatibility = named<QTextBrowser>(*face, u"Connector compatibility and sources"_s);
            QVERIFY(compatibility);
            QTimer::singleShot(40, face, [&] { inspectMate(u"DTM04-4P"_s, *receptacle, true, false); });
            clickMate(compatibility, u"DTM04-4P"_s);
            QCOMPARE(QApplication::activeModalWidget(), face);
        });
        showConnectorPreview(&doc, connector.id, &library);
        QCOMPARE(doc.model()->harness(), harness);
        QCOMPARE(doc.undoStack()->count(), 0);
    }

    void catalogPickerExactIdentityAndBackshell()
    {
        // The same display/P/N can refer to distinct manufacturers.
        CatalogPicker picker(u"Test picker"_s);
        QJsonObject a{{u"partNumber"_s,u"AB-12"_s},{u"manufacturer"_s,u"Maker Alpha"_s},{u"description"_s,u"Protection test"_s},{u"userLabel"_s,u"Workshop stock"_s}};
        QJsonObject b=a;b[u"manufacturer"]=u"Maker Bravo"_s;b[u"partNumber"]=u"AB-123"_s;b[u"applicationAliases"]=QJsonArray{u"samplealias"_s};
        QJsonObject c=a;c[u"manufacturer"]=u"Maker Cobalt"_s;
        picker.setChoices({{u"b"_s,u"AB-123"_s,b},{u"a"_s,u"AB-12"_s,a},{u"c"_s,u"AB-12"_s,c}});
        auto *search=named<QLineEdit>(picker,u"Search catalog choices"_s);
        QVERIFY(search);QCOMPARE(results(picker)->count(),3);
        search->setText(u"AB-12"_s);
        QCOMPARE(results(picker)->item(0)->data(Qt::UserRole).toString(),u"a"_s);
        QVERIFY(picker.chosenId().isEmpty()&&!picker.canApply());
        results(picker)->setCurrentRow(1);
        QVERIFY(picker.chosenId().isEmpty()&&!picker.canApply());
        QVERIFY(selectChoice(picker,u"c"_s));
        search->setText(u"test, alpha"_s);
        QCOMPARE(results(picker)->count(),1);QVERIFY(!picker.canApply() && picker.chosenId().isEmpty());
        search->setText(u"samplealias, workshop"_s);
        QCOMPARE(results(picker)->count(),1);QVERIFY(choiceItem(picker,u"b"_s)&&!picker.canApply()&&picker.chosenId().isEmpty());
        search->clear();QVERIFY(!picker.canApply());QVERIFY(selectChoice(picker,u"c"_s));
        results(picker)->setCurrentItem(choiceItem(picker,u"b"_s));
        QVERIFY(!picker.canApply());QCOMPARE(picker.chosenId(),u"c"_s);

        Document doc;
        const auto library=libraryStore::defaultLibrary();
        doc.model()->setUserLibrary(library);
        auto h=testing::sample();
        h.connectors.front().partNumber=u"DTM04-4P"_s;
        h.connectors.front().manufacturer=u"TE Connectivity"_s;
        doc.model()->reset(h);
        const auto original=h.connectors.front();
        const auto *housing=documentedConnector(doc.model()->library(),original);
        QVERIFY(housing);
        const auto compatible=compatibleConnectorAccessories(doc.model()->library(),*housing,u"backshell");
        QCOMPARE(compatible.size(),size_t(1));
        const QJsonObject compatibleRecord=*compatible.front();
        const auto ref=catalogReference(compatibleRecord);
        ConnectorPanel panel(&doc);panel.setConnector(original.id);
        auto *browse=named<QPushButton>(panel,u"Choose Compatible Backshell from Catalog…"_s);
        auto *manual=named<QLineEdit>(panel,u"Backshell part number"_s);
        QVERIFY(browse&&manual);
        auto choose=[&](bool accept) {
            bool observed=false;
            QTimer::singleShot(0,&panel,[&]{
                auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if(!dialog)return;
                auto *choices=named<CatalogPicker>(*dialog,u"Compatible backshell choices"_s);
                auto *info=named<QTextBrowser>(*dialog,u"Backshell source information"_s);
                auto *buttons=dialog->findChild<QDialogButtonBox *>();
                if(choices&&info&&buttons){
                    auto *ok=buttons->button(QDialogButtonBox::Ok);
                    observed=choiceItem(*choices,ref)&&!ok->isEnabled()&&selectChoice(*choices,ref);
                    observed &= info->toPlainText().contains(u"1028-027-0405"_s)&&info->toHtml().contains(u"https://"_s);
                    if(const auto out=qEnvironmentVariable("TBH_CATALOG_SCREENSHOT_DIR");!out.isEmpty()&&accept){
                        QTest::qWait(30);
                        observed &= dialog->grab().save(QDir(out).filePath(u"backshell-1.10.png"_s));
                    }
                    if(accept&&observed){ok->click();return;}
                }
                dialog->reject();
            });
            browse->click();return observed;
        };
        QVERIFY(choose(false));QCOMPARE(*doc.model()->find<Connector>(original.id),original);
        QVERIFY(choose(true));
        auto expected=original;expected.backshellPartNumber=u"1028-027-0405"_s;expected.extra[u"backshellCatalogRef"]=ref;
        QCOMPARE(*doc.model()->find<Connector>(original.id),expected);
        QCOMPARE(doc.model()->harness().wires,h.wires);
        doc.undoStack()->undo();QCOMPARE(*doc.model()->find<Connector>(original.id),original);
        doc.undoStack()->redo();QCOMPARE(*doc.model()->find<Connector>(original.id),expected);
        QTemporaryDir temp;QVERIFY(temp.isValid());QString error;
        QVERIFY2(doc.saveAs(temp.filePath(u"backshell.tbh"_s),&error),qPrintable(error));
        Document reopened;reopened.model()->setUserLibrary({});
        QVERIFY2(reopened.open(temp.filePath(u"backshell.tbh"_s),&error),qPrintable(error));
        QCOMPARE(*reopened.model()->find<Connector>(original.id),expected);
        QVERIFY(catalogPartByReference(reopened.model()->library(),ref));
        const auto bom=bom::buildBom(reopened.model()->harness(),reopened.model()->library());
        QVERIFY(std::any_of(bom.parts.begin(),bom.parts.end(),[](const auto &line){
            return line.category==bom::PartCategory::Backshell&&line.partNumber==u"1028-027-0405"&&line.description.contains(u"TE Connectivity"_s)&&line.quantity==1;
        }));
        const auto exported=bom::sectionToCsv(bom,bom::CsvSection::Parts,Units::Millimeters);
        QVERIFY(exported.contains(u"1028-027-0405,TE Connectivity"_s));
        manual->setText(u"CUSTOM-BACK"_s);emit manual->editingFinished();
        QVERIFY(!doc.model()->find<Connector>(original.id)->extra.contains(u"backshellCatalogRef"));
        doc.undoStack()->undo();QCOMPARE(*doc.model()->find<Connector>(original.id),expected);
        // Synthetic test record only, never exported with the shipped catalog.
        Library ambiguous=library;
        QJsonObject alternative=compatibleRecord;
        alternative[u"manufacturer"]=u"Test alias manufacturer"_s;
        alternative[u"manufacturerAliases"]=QJsonArray{u"TE Connectivity"_s};
        const auto alternativeRef=catalogReference(alternative);
        ambiguous.catalogParts.push_back(alternative);
        Document collision;collision.model()->setUserLibrary(ambiguous);collision.model()->reset(h);
        ConnectorPanel collisionPanel(&collision);collisionPanel.setConnector(original.id);
        auto *collisionBrowse=named<QPushButton>(collisionPanel,u"Choose Compatible Backshell from Catalog…"_s);
        QVERIFY(collisionBrowse);
        bool distinct=false;
        QTimer::singleShot(0,&collisionPanel,[&]{
            auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if(!dialog)return;
            auto *choices=named<CatalogPicker>(*dialog,u"Compatible backshell choices"_s);
            if(choices&&choiceItem(*choices,ref)&&choiceItem(*choices,alternativeRef)){
                distinct=selectChoice(*choices,alternativeRef);
                if(distinct){dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();return;}
            }
            dialog->reject();
        });
        collisionBrowse->click();QVERIFY(distinct);
        QCOMPARE(collision.model()->find<Connector>(original.id)->extra.value(u"backshellCatalogRef").toString(),alternativeRef);
        auto other=collision.model()->harness();
        other.connectors.front().partNumber=u"UNKNOWN-HOUSING"_s;
        collision.model()->reset(other);collisionPanel.setConnector(original.id);
        auto *status=named<QLabel>(collisionPanel,u"Backshell compatibility"_s);
        QVERIFY(status&&status->text().contains(u"unknown"_s,Qt::CaseInsensitive));
        bool noChoices=false;
        QTimer::singleShot(0,&collisionPanel,[&]{
            if(auto *message=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){
                noChoices=message->text().contains(u"No documented compatible backshell choices"_s);
                message->accept();
            }else if(auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget()))dialog->reject();
        });
        collisionBrowse->click();QVERIFY(noChoices);
        QCOMPARE(collision.model()->harness().connectors,other.connectors);
    }

    void labelSizingActualDialogRoundTrip()
    {
        const auto library=libraryStore::defaultLibrary();
        Document doc;doc.model()->setUserLibrary(library);
        auto h=testing::sample();h.info.units=Units::Millimeters;
        LayoutAccessory label;label.id=u"size-label"_s;label.kind=AccessoryKind::Label;label.segmentId=u"seg1"_s;
        label.offsetMm=150;label.text=u"Club racing Conn"_s;label.notes=u"Keep"_s;
        for(const auto &p:library.catalogParts){
            if(p.value(u"partNumber").toString()==u"18057"){label.partNumber=u"18057"_s;label.extra[u"catalogRef"]=catalogReference(p);}
            if(p.value(u"partNumber").toString()==u"NB17592001")label.coverSleevingId=catalogReference(p);
        }
        QVERIFY(!label.coverSleevingId.isEmpty()&&!label.partNumber.isEmpty());
        h.accessories={label};doc.model()->reset(h);
        const auto exercise=[&](Document &d,int step,bool accept){
            AccessoryPanel panel(&d);panel.setAccessory(label.id);
            QPushButton *button=nullptr;
            for(auto *b:panel.findChildren<QPushButton *>())if(b->text().startsWith(u"Size Label / Clear Cover"))button=b;
            if(!button)return false;
            bool checked=false;
            QTimer driver;driver.setInterval(10);
            QTimer deadline;deadline.setSingleShot(true);
            connect(&deadline,&QTimer::timeout,&panel,[&]{if(auto *m=qobject_cast<QDialog *>(QApplication::activeModalWidget()))m->reject();});
            connect(&driver,&QTimer::timeout,&panel,[&]{
                if(auto *message=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){
                    if(message->findChild<QPushButton *>(u"applyLabelSettings"_s))message->findChild<QPushButton *>(u"applyLabelSettings"_s)->click();else message->reject();
                    return;
                }
                auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if(!dialog)return;
                auto *printed=named<QLineEdit>(*dialog,u"Printed text length"_s);
                auto *source=named<QComboBox>(*dialog,u"Printed length source"_s);
                auto *factor=named<QDoubleSpinBox>(*dialog,u"Label multiplier"_s);
                auto *coverFactor=named<QDoubleSpinBox>(*dialog,u"Clear-cover multiplier"_s);
                auto *lm=named<QComboBox>(*dialog,u"Label length mode"_s);
                auto *cm=named<QComboBox>(*dialog,u"Cover length mode"_s);
                auto *manualLabel=named<QLineEdit>(*dialog,u"Manual finished label length"_s);
                auto *manualCover=named<QLineEdit>(*dialog,u"Manual finished cover length"_s);
                auto *finished=named<QLabel>(*dialog,u"Finished label length"_s);
                auto *cover=named<QLabel>(*dialog,u"Finished cover length"_s);
                auto *end=named<QLabel>(*dialog,u"Cover overhang per end"_s);
                auto *stock=named<QLabel>(*dialog,u"Label stock capacity"_s);
                auto *fit=named<QLabel>(*dialog,u"Independent cover fit status"_s);
                auto *ok=dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
                if(!printed||!source||!factor||!coverFactor||!lm||!cm||!manualLabel||!manualCover||!finished||!cover||!end||!stock||!fit){dialog->reject();return;}
                if(checked)return;
                driver.stop();
                // The existing measured-length regression explicitly selects
                // measured/manual instead of the new unsized font default.
                source->setCurrentIndex(1);
                const auto number=[](QLabel *v){return QLocale().toDouble(v->text().section(u' ',0,0));};
                bool valid=factor->value()==1.25&&coverFactor->value()==1.25;
                if(step==0){
                    valid &= lm->currentIndex()==0&&cm->currentIndex()==0;
                    printed->setText(u"-"_s);valid &= !ok->isEnabled();
                    printed->setText(u"32"_s);
                    valid &= number(finished)==40&&number(cover)==50&&number(end)==5;
                    valid &= stock->text().contains(u"unknown"_s,Qt::CaseInsensitive)&&fit->text().contains(u"Unknown"_s,Qt::CaseInsensitive);
                    if(const auto out=qEnvironmentVariable("TBH_CATALOG_SCREENSHOT_DIR");!out.isEmpty()&&accept){
                        QTest::qWait(30);
                        valid &= dialog->grab().save(QDir(out).filePath(u"label-sizing-1.10.png"_s));
                    }
                }else if(step==1){
                    valid &= lm->currentIndex()==0&&cm->currentIndex()==0&&number(finished)==40;
                    printed->setText(u"40"_s);
                    valid &= number(finished)==50&&number(cover)==62.5;
                    lm->setCurrentIndex(1);manualLabel->setText(u"60"_s);
                    valid &= number(cover)==75;
                    cm->setCurrentIndex(1);manualCover->setText(u"59"_s);
                    valid &= !ok->isEnabled();
                    manualCover->setText(u"85"_s);
                    valid &= number(finished)==60&&number(cover)==85;
                }else if(step==2){
                    valid &= lm->currentIndex()==1&&cm->currentIndex()==1&&number(finished)==60&&number(cover)==85;
                    printed->setText(u"45"_s);valid &= number(finished)==60&&number(cover)==85;
                }else if(step==3){
                    printed->setText(u"2"_s);
                    valid &= lm->currentIndex()==0&&cm->currentIndex()==0&&number(finished)==2.5&&number(cover)==3.125&&number(end)==0.3125;
                    printed->setText(u"12"_s);
                    valid &= !ok->isEnabled();
                    printed->setText(u"2"_s);
                }else if(step==4){
                    valid &= lm->currentIndex()==1&&cm->currentIndex()==1&&number(finished)==40&&number(cover)==50;
                    printed->setText(u"36"_s);valid &= number(finished)==40&&number(cover)==50;
                    lm->setCurrentIndex(0);cm->setCurrentIndex(0);
                    valid &= number(finished)==45&&number(cover)==56.25;
                }else if(step==5){
                    auto *projectLabel=named<QDoubleSpinBox>(*dialog,u"Project label multiplier"_s);
                    auto *projectCover=named<QDoubleSpinBox>(*dialog,u"Project clear-cover multiplier"_s);
                    auto *useDefault=named<QCheckBox>(*dialog,u"Use project label multiplier"_s);
                    if(!projectLabel||!projectCover||!useDefault){dialog->reject();return;}
                    printed->setText(u"32"_s);
                    projectLabel->setValue(1.5);projectCover->setValue(1.5);
                    valid &= factor->value()==1.5&&coverFactor->value()==1.5&&number(finished)==48&&number(cover)==72;
                    useDefault->setChecked(false);factor->setValue(1.125);
                    valid &= number(finished)==36&&number(cover)==54;
                }else if(step==6){
                    valid=factor->value()==1.125&&coverFactor->value()==1.5&&lm->currentIndex()==0&&cm->currentIndex()==0;
                    valid &= number(finished)==36&&number(cover)==54;
                    printed->setText(u"48"_s);valid &= number(finished)==54&&number(cover)==81;
                }
                checked=valid&&ok->isEnabled();
                driver.stop();
                if(accept&&checked){QTimer confirm;confirm.setInterval(10);
                    connect(&confirm,&QTimer::timeout,&panel,[&]{if(auto *m=qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))if(auto *yes=m->findChild<QPushButton *>(u"applyLabelSettings"_s))yes->click();});
                    confirm.start();ok->click();confirm.stop();
                }else dialog->reject();
            });
            deadline.start(8000);driver.start();button->click();driver.stop();deadline.stop();return checked;
        };
        QVERIFY(exercise(doc,0,false));QCOMPARE(*doc.model()->find<LayoutAccessory>(label.id),label);
        QVERIFY(exercise(doc,0,true));
        auto sized=*doc.model()->find<LayoutAccessory>(label.id);
        QCOMPARE(sized.coverLengthMm,50.0);QCOMPARE(sized.partNumber,label.partNumber);QCOMPARE(sized.notes,label.notes);
        QVERIFY(calc::labelSizingState(sized).labelAutomatic&&calc::labelSizingState(sized).coverAutomatic);
        doc.undoStack()->undo();QCOMPARE(*doc.model()->find<LayoutAccessory>(label.id),label);
        doc.undoStack()->redo();QCOMPARE(*doc.model()->find<LayoutAccessory>(label.id),sized);
        QTemporaryDir temp;QVERIFY(temp.isValid());QString error;
        const auto path=temp.filePath(u"label.tbh"_s);
        QVERIFY2(doc.saveAs(path,&error),qPrintable(error));
        Document reopened;reopened.model()->setUserLibrary({});
        QVERIFY2(reopened.open(path,&error),qPrintable(error));
        QCOMPARE(*reopened.model()->find<LayoutAccessory>(label.id),sized);
        QVERIFY(exercise(reopened,1,true));
        auto manual=*reopened.model()->find<LayoutAccessory>(label.id);
        QCOMPARE(manual.coverLengthMm,85.0);
        QVERIFY(!calc::labelSizingState(manual).labelAutomatic&&!calc::labelSizingState(manual).coverAutomatic);
        QVERIFY2(reopened.saveAs(path,&error),qPrintable(error));
        Document again;again.model()->setUserLibrary({});
        QVERIFY2(again.open(path,&error),qPrintable(error));
        QCOMPARE(*again.model()->find<LayoutAccessory>(label.id),manual);
        QVERIFY(exercise(again,2,false));QCOMPARE(*again.model()->find<LayoutAccessory>(label.id),manual);
        Document imperial;imperial.model()->setUserLibrary(library);
        auto inches=h;inches.info.units=Units::Inches;imperial.model()->reset(inches);
        QVERIFY(exercise(imperial,3,true));
        QVERIFY(std::abs(imperial.model()->find<LayoutAccessory>(label.id)->coverLengthMm-3.125*25.4)<1e-9);
        Document legacy;legacy.model()->setUserLibrary(library);
        auto legacyHarness=h;auto legacyLabel=sized;
        auto oldInfo=legacyLabel.extra.value(u"labelSizing").toObject();
        oldInfo.remove(u"labelMode");oldInfo.remove(u"coverMode");legacyLabel.extra[u"labelSizing"]=oldInfo;
        legacyHarness.accessories={legacyLabel};legacy.model()->reset(legacyHarness);
        QVERIFY(exercise(legacy,4,false));QCOMPARE(*legacy.model()->find<LayoutAccessory>(label.id),legacyLabel);
        QVERIFY(exercise(legacy,4,true));
        QCOMPARE(legacy.model()->find<LayoutAccessory>(label.id)->coverLengthMm,56.25);

        Document defaultsDoc;defaultsDoc.model()->setUserLibrary(library);
        auto multi=h;
        auto dependent=sized;dependent.id=u"dependent"_s;dependent.offsetMm=75;
        auto legacyOther=legacyLabel;legacyOther.id=u"legacy"_s;legacyOther.offsetMm=225;
        auto overrideOther=sized;overrideOther.id=u"override"_s;overrideOther.offsetMm=225;
        auto overrideInfo=overrideOther.extra.value(u"labelSizing").toObject();
        overrideInfo[u"labelMultiplier"]=1.25;overrideInfo[u"coverMultiplier"]=1.25;
        overrideOther.extra[u"labelSizing"]=overrideInfo;
        multi.accessories={label,dependent,legacyOther,overrideOther};defaultsDoc.model()->reset(multi);
        QVERIFY(exercise(defaultsDoc,5,true));
        QCOMPARE(calc::labelSizingDefaults(defaultsDoc.model()->harness().settings),(calc::LabelSizingFactors{1.5,1.5}));
        QCOMPARE(defaultsDoc.model()->find<LayoutAccessory>(dependent.id)->coverLengthMm,72.0);
        QCOMPARE(*defaultsDoc.model()->find<LayoutAccessory>(legacyOther.id),legacyOther);
        QCOMPARE(*defaultsDoc.model()->find<LayoutAccessory>(overrideOther.id),overrideOther);
        const auto updated=*defaultsDoc.model()->find<LayoutAccessory>(label.id);
        QCOMPARE(updated.coverLengthMm,54.0);
        QCOMPARE(calc::labelSizingState(updated).labelFactor,std::optional(1.125));
        defaultsDoc.undoStack()->undo();QCOMPARE(defaultsDoc.model()->harness().accessories,multi.accessories);
        QCOMPARE(calc::labelSizingDefaults(defaultsDoc.model()->harness().settings),calc::LabelSizingFactors{});
        defaultsDoc.undoStack()->redo();
        const auto defaultsPath=temp.filePath(u"defaults.tbh"_s);
        QVERIFY2(defaultsDoc.saveAs(defaultsPath,&error),qPrintable(error));
        Document defaultsReopened;defaultsReopened.model()->setUserLibrary({});
        QVERIFY2(defaultsReopened.open(defaultsPath,&error),qPrintable(error));
        QVERIFY(exercise(defaultsReopened,6,false));
        AccessoryPanel sidebar(&defaultsReopened);sidebar.setAccessory(label.id);
        QVERIFY(!named<QLineEdit>(sidebar,u"Cover length"_s));
        auto *part=named<QLineEdit>(sidebar,u"Accessory part number"_s);
        QVERIFY(part);part->setText(u"OTHER-STOCK"_s);emit part->editingFinished();
        const auto sidebarState=calc::labelSizingState(*defaultsReopened.model()->find<LayoutAccessory>(label.id));
        QVERIFY(sidebarState.coverAutomatic&&sidebarState.labelAutomatic);
        QCOMPARE(sidebarState.coverMm,std::optional(54.0));
    }

    void labelSizingBoundedCorrections()
    {
        auto library=libraryStore::defaultLibrary();
        QString coverRef,stockRef;
        for(const auto &part:library.catalogParts){
            if(part.value(u"partNumber").toString()==u"NB17592001")coverRef=catalogReference(part);
            if(part.value(u"partNumber").toString()==u"0173830001")stockRef=catalogReference(part);
        }
        QVERIFY(!coverRef.isEmpty()&&!stockRef.isEmpty());
        Document doc;doc.model()->setUserLibrary(library);
        auto h=testing::sample();h.info.units=Units::Inches;
        h.wires.clear(); // isolated measured fit: no derived underlay to disagree
        LayoutAccessory fresh;fresh.id=u"cr112-label"_s;fresh.kind=AccessoryKind::Label;fresh.segmentId=u"seg1"_s;
        fresh.offsetMm=150;fresh.text=u"This\nis the\narea"_s;fresh.partNumber=u"0173830001"_s;fresh.extra[u"catalogRef"]=stockRef;
        h.accessories={fresh};doc.model()->reset(h);
        const auto before=doc.model()->harness();
        const int undoBefore=doc.undoStack()->count();
        AccessoryPanel panel(&doc);panel.setAccessory(fresh.id);
        QPushButton *sizeButton=nullptr;
        for(auto *b:panel.findChildren<QPushButton *>())if(b->text().startsWith(u"Size Label / Clear Cover"))sizeButton=b;
        QVERIFY(sizeButton&&!named<QLineEdit>(panel,u"Cover length"_s));
        bool checked=false;double expectedWidth=0;
        const QString screenshotDir=qEnvironmentVariable("TBH_CATALOG_SCREENSHOT_DIR");
        QTimer::singleShot(0,&panel,[&]{
            auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if(!dialog)return;
            auto *tabs=dialog->findChild<QTabWidget *>();
            auto *parts=named<QComboBox>(*dialog,u"Clear heat-shrink part"_s);
            auto *source=named<QComboBox>(*dialog,u"Printed length source"_s);
            auto *lm=named<QComboBox>(*dialog,u"Label length mode"_s);
            auto *cm=named<QComboBox>(*dialog,u"Cover length mode"_s);
            auto *font=named<QComboBox>(*dialog,u"Font"_s);
            auto *points=named<QDoubleSpinBox>(*dialog,u"Size (pt)"_s);
            auto *manual=named<QLineEdit>(*dialog,u"Manual finished label length"_s);
            auto *finished=named<QLabel>(*dialog,u"Finished label length"_s);
            auto *finishedCover=named<QLabel>(*dialog,u"Finished cover length"_s);
            auto *warning=named<QLabel>(*dialog,u"Label sizing validation"_s);
            auto *badge=named<QLabel>(*dialog,u"Independent cover fit status"_s);
            auto *stock=named<QLabel>(*dialog,u"Label stock capacity"_s);
            auto *max=named<QLineEdit>(*dialog,u"Measured maximum OD over label"_s);
            auto *min=named<QLineEdit>(*dialog,u"Measured minimum OD at cover ends"_s);
            auto *clearance=named<QLineEdit>(*dialog,u"Maximum OD tube must pass"_s);
            auto *temp=named<QLineEdit>(*dialog,u"Expected service temperature"_s);
            auto *build=named<QLineEdit>(*dialog,u"Maximum radial label build including overlap"_s);
            auto *ok=dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
            if(!tabs||!parts||!source||!lm||!cm||!font||!points||!manual||!finished||!finishedCover||!warning||!badge||!stock||!max||!min||!clearance||!temp||!build){dialog->reject();return;}
            auto *lengthScroll=qobject_cast<QScrollArea *>(tabs->widget(0));
            auto *fitScroll=qobject_cast<QScrollArea *>(tabs->widget(1));
            if(!lengthScroll||!fitScroll){dialog->reject();return;}
            bool valid=true;
            const auto check=[&](bool result,const char *step){
                if(!result)qWarning()<<"CR112 dialog check failed:"<<step;
                valid &= result;
            };
            check(lengthScroll->isAncestorOf(parts)&&fitScroll->isAncestorOf(max)&&fitScroll->isAncestorOf(min)&&fitScroll->isAncestorOf(clearance)&&fitScroll->isAncestorOf(temp)&&fitScroll->isAncestorOf(build),"tab ownership");
            check(tabs->currentIndex()==0&&source->currentIndex()==0&&lm->currentIndex()==0&&cm->currentIndex()==0&&parts->currentData().toString().isEmpty(),"fresh modes");
            check(parts->findData(coverRef)>=0&&badge->text().contains(u"no cover fit check applies"_s),"unassigned cover");
            const auto number=[](QLabel *v){return QLocale().toDouble(v->text().section(u' ',0,0));};
            const auto checkAutomatic=[&]{
                const auto measured=suggestLabelText(fresh.text,font->currentData().toString(),points->value());
                expectedWidth=measured.sizeMm.width();
                return measured.usable&&std::abs(number(finished)-expectedWidth/25.4*1.25)<1e-5
                    &&std::abs(number(finishedCover)-expectedWidth/25.4*1.25*1.25)<1e-5;
            };
            check(checkAutomatic(),"initial font calculation");const double initial=expectedWidth;
            points->setValue(15);check(checkAutomatic()&&expectedWidth>initial,"updated font calculation");
            // Screenshot-like near boundary: 0.00084 mm (~0.000033 in) below
            // current font-derived width, then a substantial mismatch.
            lm->setCurrentIndex(1);
            manual->setText(QLocale().toString((expectedWidth-0.00084)/25.4,'g',17));
            check(!ok->isEnabled()&&warning->text().contains(u"The text is longer than the fixed label length"_s)
                &&warning->text().contains(u"Required text length:"_s)&&warning->text().contains(u"available fixed label length:"_s)
                &&warning->text().contains(u"along the harness"_s)&&!warning->text().contains(u"circumference"_s),"near-equal axial warning");
            const QString nearWarning=warning->text();
            manual->setText(QLocale().toString(expectedWidth/25.4/2,'g',17));
            check(!ok->isEnabled()&&warning->text()!=nearWarning&&warning->text().contains(u"fixed label length"_s),"short manual length warning");
            manual->setText(QLocale().toString((expectedWidth-0.00084)/25.4,'g',17));
            if(!screenshotDir.isEmpty()){
                lengthScroll->ensureWidgetVisible(warning);QTest::qWait(30);
                valid &= dialog->grab().save(QDir(screenshotDir).filePath(u"label-axial-warning-1.12.png"_s));
            }
            lm->setCurrentIndex(0);check(ok->isEnabled()&&manual->text().isEmpty()&&checkAutomatic(),"return to Automatic");
            // A confirmation has its own nested event loop. Back retains all
            // draft state and does not push a command.
            const auto confirm=[&](const QString &expectedCover,const QString &reason,bool apply,const QString &image=QString()){
                if(!ok->isEnabled())return false;
                bool observed=false;
                QTimer driver;driver.setSingleShot(true);
                connect(&driver,&QTimer::timeout,dialog,[&]{
                    auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                    if(!box)return;
                    auto *yes=box->findChild<QPushButton *>(u"applyLabelSettings"_s);
                    auto *back=box->findChild<QPushButton *>(u"backToLabelEdit"_s);
                    // QMessageBox ignores the window title on macOS by design.
                    // Assert the visible question text on every platform.
                    // https://doc.qt.io/qt-6/qmessagebox.html#setWindowTitle
                    observed=yes&&back&&box->text()==u"Apply label and cover settings?"&&yes->text()==u"Apply settings"&&back->text()==u"Back to edit"
                        &&box->informativeText().contains(expectedCover)&&box->informativeText().contains(reason)
                        &&!box->informativeText().contains(u"Unknown or incompatible fits remain"_s);
#ifndef Q_OS_MACOS
                    observed &= box->windowTitle()==u"Apply label and cover settings?";
#endif
                    if(!observed)qWarning()<<"Confirmation content mismatch:"<<box->windowTitle()<<box->text()<<box->informativeText()
                        <<(yes?yes->text():QStringLiteral("missing Apply"))<<(back?back->text():QStringLiteral("missing Back"));
                    if(!image.isEmpty()&&observed){QTest::qWait(20);observed &= box->grab().save(QDir(screenshotDir).filePath(image));}
                    if(yes&&back)(apply&&observed?yes:back)->click();else box->reject();
                });
                driver.start(0);ok->click();driver.stop();
                if(!apply){
                    const bool retained=dialog->isVisible()&&doc.model()->harness()==before&&doc.undoStack()->count()==undoBefore;
                    if(!retained)qWarning()<<"Back draft/document mismatch:"<<dialog->isVisible()<<doc.undoStack()->count()<<undoBefore;
                    observed &= retained;
                }
                return observed;
            };
            check(confirm(u"None (unassigned)"_s,u"no cover fit check applies"_s,false),"unassigned confirmation and Back");
            parts->setCurrentIndex(parts->findData(coverRef));emit parts->activated(parts->currentIndex());
            check(parts->currentData().toString()==coverRef&&badge->text().contains(u"NB17592001"_s)&&badge->text().contains(u"Unknown"_s),"exact selection and unknown fit");
            check(confirm(u"NB17592001"_s,u"Unknown:"_s,false),"unknown confirmation and Back");
            // Both supported sizes fit horizontally. Tab changes and live
            // measurements must retain exact selected identity.
            dialog->resize(650,600);tabs->setCurrentIndex(1);QTest::qWait(30);
            check(fitScroll->horizontalScrollBar()->maximum()==0&&max->isVisible()&&parts->currentData().toString()==coverRef,"Fit details at narrow size");
            // Verify complete caption geometry as well as absence of horizontal
            // scrolling; inspecting first Windows screenshots caught clipped
            // second lines in side-by-side wrapped captions.
            auto *form=qobject_cast<QFormLayout *>(fitScroll->widget()->layout());
            check(form!=nullptr,"Fit details form");
            if(form)for(auto *field:{build,max,min,clearance,temp}){
                auto *caption=qobject_cast<QLabel *>(form->labelForField(field));
                // Use the actual QLabel's layout metrics (including rounding,
                // mnemonics and style margins), rather than a separate font
                // advance/height estimate that varies by platform style.
                const bool fits=caption&&caption->width()>=caption->sizeHint().width()
                    &&caption->height()>=caption->sizeHint().height();
                if(!fits&&caption)qWarning()<<caption->text()<<caption->size()<<caption->sizeHint();
                check(fits,"unclipped Fit details caption");
            }
            const auto inches=[](double mm){return QLocale().toString(mm/25.4,'g',17);};
            max->setText(inches(12));min->setText(inches(10));clearance->setText(inches(13));temp->setText(u"25"_s);
            auto *slide=named<QLineEdit>(*dialog,u"Documented diametrical slide allowance"_s);
            auto *grip=named<QLineEdit>(*dialog,u"Documented diametrical grip allowance"_s);
            QCheckBox *process=nullptr;for(auto *c:dialog->findChildren<QCheckBox *>())if(c->text().startsWith(u"Installation process reviewed"_s))process=c;
            if(!slide||!grip||!process){dialog->reject();return;}
            slide->setText(inches(0.25));grip->setText(inches(0.25));process->setChecked(true);
            check(parts->currentData().toString()==coverRef,"measurements retain exact cover");
            if(!screenshotDir.isEmpty()){
                fitScroll->verticalScrollBar()->setValue(0);QTest::qWait(30);
                valid &= dialog->grab().save(QDir(screenshotDir).filePath(u"label-fit-details-1.12.png"_s));
            }
            tabs->setCurrentIndex(0);lengthScroll->ensureWidgetVisible(parts);QTest::qWait(30);
            check(lengthScroll->horizontalScrollBar()->maximum()==0&&parts->currentData().toString()==coverRef
                &&badge->text().contains(u"Documented sizing checks pass"_s),"Lengths at narrow size and documented fit");
            if(!screenshotDir.isEmpty()){
                QTest::qWait(30);valid &= dialog->grab().save(QDir(screenshotDir).filePath(u"label-cover-lengths-1.12.png"_s));
            }
            check(confirm(u"NB17592001"_s,u"Documented sizing checks pass"_s,false),"documented fit confirmation and Back");
            clearance->setText(inches(25));
            check(badge->text().contains(u"Outside guaranteed sizing window"_s),"incompatible cover fit");
            check(confirm(u"NB17592001"_s,u"Outside guaranteed sizing window"_s,false,
                screenshotDir.isEmpty()?QString():u"label-apply-back-1.12.png"_s),"incompatible confirmation and Back");
            clearance->setText(inches(13));
            checked=valid&&ok->isEnabled();
            if(checked){
                checked=confirm(u"NB17592001"_s,u"Documented sizing checks pass"_s,true);
                if(!checked)qWarning()<<"CR112 dialog check failed: Apply settings confirmation";
            }
            if(!ok->isEnabled())qWarning()<<"CR112 dialog check failed: final lengths or fit inputs invalid"<<warning->text()<<badge->text();
            if(dialog->isVisible()){checked=false;dialog->reject();}
        });
        sizeButton->click();QVERIFY(checked);
        const auto applied=*doc.model()->find<LayoutAccessory>(fresh.id);
        const auto state=calc::labelSizingState(applied);
        QVERIFY(state.labelAutomatic&&state.coverAutomatic&&state.printedMm);
        QCOMPARE(applied.coverSleevingId,coverRef);
        QCOMPARE(*state.printedMm,expectedWidth);
        QCOMPARE(applied.coverLengthMm,expectedWidth*1.25*1.25);
        QCOMPARE(doc.undoStack()->count(),undoBefore+1);
        doc.undoStack()->undo();QCOMPARE(doc.model()->harness(),before);
        doc.undoStack()->redo();QCOMPARE(*doc.model()->find<LayoutAccessory>(fresh.id),applied);
        QTemporaryDir tempDir;QVERIFY(tempDir.isValid());QString error;
        auto path=tempDir.filePath(u"cr112.tbh"_s);
        QVERIFY2(doc.saveAs(path,&error),qPrintable(error));
        Document reopened;reopened.model()->setUserLibrary({});
        QVERIFY2(reopened.open(path,&error),qPrintable(error));
        QCOMPARE(*reopened.model()->find<LayoutAccessory>(fresh.id),applied);
        AccessoryPanel again(&reopened);again.setAccessory(fresh.id);
        QPushButton *againButton=nullptr;
        for(auto *b:again.findChildren<QPushButton *>())if(b->text().startsWith(u"Size Label / Clear Cover"))againButton=b;
        QVERIFY(againButton);
        bool retained=false;
        QTimer::singleShot(0,&again,[&]{
            auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if(!dialog)return;
            auto *parts=named<QComboBox>(*dialog,u"Clear heat-shrink part"_s);
            auto *lm=named<QComboBox>(*dialog,u"Label length mode"_s);
            auto *cm=named<QComboBox>(*dialog,u"Cover length mode"_s);
            auto *source=named<QComboBox>(*dialog,u"Printed length source"_s);
            auto *points=named<QDoubleSpinBox>(*dialog,u"Size (pt)"_s);
            auto *cover=named<QLabel>(*dialog,u"Finished cover length"_s);
            if(parts&&lm&&cm&&source&&points&&cover){
                retained=parts->currentData().toString()==coverRef&&lm->currentIndex()==0&&cm->currentIndex()==0&&source->currentIndex()==0&&points->value()==15;
                const auto old=cover->text();points->setValue(16);retained &= cover->text()!=old&&parts->currentData().toString()==coverRef;
            }
            dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Cancel)->click();
        });
        againButton->click();QVERIFY(retained);
        QCOMPARE(*reopened.model()->find<LayoutAccessory>(fresh.id),applied);

        // Synthetic test-only stock to exercise the known-width path; no
        // manufacturer capacity is invented in the shipped catalog.
        QJsonObject fixture{{u"schemaVersion"_s,1},{u"category"_s,u"labels-markers"_s},{u"type"_s,u"marker"_s},
            {u"manufacturer"_s,u"Test fixture"_s},{u"partNumber"_s,u"TEST-STOCK"_s},{u"verification"_s,u"reviewed"_s},
            {u"printableLengthMm"_s,100},{u"printableWidthMm"_s,1}};
        library.catalogParts.push_back(fixture);
        Document stockDoc;stockDoc.model()->setUserLibrary(library);
        auto stockHarness=h;stockHarness.accessories.front().partNumber=u"TEST-STOCK"_s;
        stockHarness.accessories.front().extra[u"catalogRef"]=catalogReference(fixture);
        stockDoc.model()->reset(stockHarness);
        AccessoryPanel stockPanel(&stockDoc);stockPanel.setAccessory(fresh.id);
        QPushButton *stockButton=nullptr;
        for(auto *b:stockPanel.findChildren<QPushButton *>())if(b->text().startsWith(u"Size Label / Clear Cover"))stockButton=b;
        QVERIFY(stockButton);
        bool distinct=false;
        QTimer::singleShot(0,&stockPanel,[&]{
            auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!dialog)return;
            auto *stock=named<QLabel>(*dialog,u"Label stock capacity"_s);
            auto *warning=named<QLabel>(*dialog,u"Label sizing validation"_s);
            distinct=stock&&warning&&stock->text().contains(u"TEST-STOCK"_s)
                &&warning->text().contains(u"TEXT EXCEEDS THE PRINTABLE HEIGHT OF THIS LABEL."_s);
            dialog->reject();
        });
        stockButton->click();QVERIFY(distinct);
    }

    void labelFontHardLines()
    {
        const auto width=[](const QString &text,double pt=12){return suggestLabelText(text,u"Arial"_s,pt);};
        const auto wide=width(u"WWW"_s),narrow=width(u"iii"_s);
        QVERIFY(wide.usable&&narrow.usable);QVERIFY(wide.sizeMm.width()>narrow.sizeMm.width());
        const auto stacked=width(u"WWW\niii"_s);
        QVERIFY(stacked.usable);QCOMPARE(stacked.sizeMm.width(),wide.sizeMm.width());
        QVERIFY(stacked.sizeMm.height()>wide.sizeMm.height());
        const auto blanks=width(u"WWW\n\niii\n"_s);
        QCOMPARE(blanks.sizeMm.width(),wide.sizeMm.width());
        QVERIFY(blanks.sizeMm.height()>stacked.sizeMm.height());
        // Actual proportional metrics are platform-font dependent. Doubling the
        // physical point size should double width/height (allow font rounding).
        const auto doubled=width(u"WWW\n\niii\n"_s,24);
        QVERIFY(std::abs(doubled.sizeMm.width()/blanks.sizeMm.width()-2)<0.03);
        QVERIFY(std::abs(doubled.sizeMm.height()/blanks.sizeMm.height()-2)<0.03);
        QVERIFY(width(u"WWW   "_s).sizeMm.width()>wide.sizeMm.width());
        QVERIFY(width(u"A\tB"_s).usable);
        const auto literal=width(u"<&> \\ \"quoted\""_s);QVERIFY(literal.usable&&!literal.preview.isNull());
        QVERIFY(!width(u"  \n\t"_s).usable);QVERIFY(!width(u"word"_s,0).usable);
        const auto missing=suggestLabelText(u"ABC"_s,u"Nonexistent test font 97db"_s,12);
        QVERIFY(missing.usable&&missing.resolvedFamily!=u"Nonexistent test font 97db");
        const auto unavailable=width(QString::fromUcs4(U"A\U0010ffff"));
        QVERIFY(unavailable.missingGlyphs&&!unavailable.usable);
        QCOMPARE(normalizeLabelText(u" A \r\n\rB\r\n"_s),u" A \n\nB\n"_s);
        const auto example=width(u"This is\nFor Wrap\nAround Text"_s);
        QVERIFY(example.usable);
        // One physical axis is the maximum of three independently shaped lines,
        // never the sum. The other includes every baseline row.
        const auto line1=width(u"This is"_s),line2=width(u"For Wrap"_s),line3=width(u"Around Text"_s);
        QCOMPARE(example.sizeMm.width(),std::max({line1.sizeMm.width(),line2.sizeMm.width(),line3.sizeMm.width()}));
        QVERIFY(std::abs(example.sizeMm.height()-(line1.sizeMm.height()+line2.sizeMm.height()+line3.sizeMm.height()))<1e-8);
        if(const auto path=qEnvironmentVariable("TBH_FONT_METRICS_FILE");!path.isEmpty()){
            QFile file(path);QVERIFY(file.open(QIODevice::WriteOnly));
            const QByteArray bytes=QStringLiteral("%1;%2;%3\n").arg(example.resolvedFamily).arg(example.sizeMm.width(),0,'g',17).arg(example.sizeMm.height(),0,'g',17).toUtf8();
            QCOMPARE(file.write(bytes),bytes.size());
        }
    }

    void multilineLabelEditorAndOutputs()
    {
        const auto lib=libraryStore::defaultLibrary();
        Document doc;doc.model()->setUserLibrary(lib);
        auto h=testing::sample();h.info.units=Units::Millimeters;
        LayoutAccessory label;
        label.id=u"multiline-label"_s;label.kind=AccessoryKind::Label;label.segmentId=u"seg1"_s;
        label.offsetMm=150;label.partNumber=u"LBL-LINES"_s;label.notes=u"keep notes"_s;
        for(const auto &p:lib.catalogParts)if(p.value(u"partNumber").toString()==u"NB17592001")label.coverSleevingId=catalogReference(p);
        QVERIFY(!label.coverSleevingId.isEmpty());
        // Actual drawing/PDF fixture: spread scene positions without changing
        // any physical segment lengths, so the tag is not stacked at the origin.
        for(size_t i=0;i<h.layoutNodes.size();++i)
            h.layoutNodes[i].position=QPointF(500+qreal(i%3)*1500,500+qreal(i/3)*1500);
        h.accessories={label};doc.model()->reset(h);
        AccessoryPanel panel(&doc);panel.setAccessory(label.id);panel.resize(360,550);panel.show();panel.activateWindow();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto *sidebar=named<LabelTextEdit>(panel,u"Label text"_s);
        auto *coverSelector=named<QComboBox>(panel,u"Label cover"_s);
        QVERIFY(sidebar&&coverSelector&&!named<QLineEdit>(panel,u"Cover length"_s));
        QPushButton *sizeButton=nullptr;
        for(auto *b:panel.findChildren<QPushButton *>())if(b->text().startsWith(u"Size Label / Clear Cover"))sizeButton=b;
        QVERIFY(sizeButton);
        sidebar->setFocus();
        QTest::keyClicks(sidebar,u"This is"_s);QTest::keyClick(sidebar,Qt::Key_Return);
        QTest::keyClicks(sidebar,u"For Wrap"_s);QTest::keyClick(sidebar,Qt::Key_Enter,Qt::KeypadModifier);
        QTest::keyClicks(sidebar,u"Around Text"_s);
        const QString three=u"This is\nFor Wrap\nAround Text"_s;
        QCOMPARE(sidebar->labelText(),three);QVERIFY(sidebar->hasFocus());
        QCOMPARE(doc.model()->find<LayoutAccessory>(label.id)->text,QString());
        sidebar->undo();QVERIFY(sidebar->labelText()!=three);
        sidebar->redo();QCOMPARE(sidebar->labelText(),three);
        QTest::keyClick(sidebar,Qt::Key_Tab);QVERIFY(!sidebar->hasFocus());
        QCOMPARE(doc.model()->find<LayoutAccessory>(label.id)->text,three);
        if(auto *focus=QApplication::focusWidget())QTest::keyClick(focus,Qt::Key_Backtab,Qt::ShiftModifier);
        QVERIFY(sidebar->hasFocus());
        const auto before=*doc.model()->find<LayoutAccessory>(label.id);
        const int undoBefore=doc.undoStack()->count();
        bool checked=false;
        // Open actual sizing dialog. Return/keypad Enter insert hard lines, do
        // not apply; escape cancels only the dialog draft.
        QTimer::singleShot(0,&panel,[&]{
            auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if(!dialog)return;
            auto *edit=named<LabelTextEdit>(*dialog,u"Label text"_s);
            auto *font=named<QComboBox>(*dialog,u"Font"_s);
            auto *size=named<QDoubleSpinBox>(*dialog,u"Size (pt)"_s);
            auto *width=named<QLabel>(*dialog,u"Suggested printed text length"_s);
            auto *height=named<QLabel>(*dialog,u"Suggested text block height"_s);
            auto *source=named<QComboBox>(*dialog,u"Printed length source"_s);
            if(edit&&font&&size&&width&&height&&source){
                const bool defaults=edit->labelText()==three&&font->currentData().toString()==u"Arial"&&size->value()==12&&source->currentIndex()==0;
                const auto initialWidth=width->text(),initialHeight=height->text();
                dialog->activateWindow();QTest::qWait(20);
                QTest::mouseClick(edit->viewport(),Qt::LeftButton);
                edit->setFocus();edit->moveCursor(QTextCursor::End);QCoreApplication::processEvents();
                QTest::keyClick(edit,Qt::Key_Return);QTest::keyClick(edit,Qt::Key_Enter,Qt::KeypadModifier);
                const bool enter=edit->hasFocus()&&edit->labelText()==three+u"\n\n"_s&&QApplication::activeModalWidget()==dialog;
                const bool dimensions=width->text()==initialWidth&&height->text()!=initialHeight;
                dialog->resize(700,600);QCoreApplication::processEvents();const bool resize=width->text()==initialWidth;
                QTest::keyClick(edit,Qt::Key_Tab);QCoreApplication::processEvents();const bool tab=!edit->hasFocus();
                if(auto *focus=QApplication::focusWidget())QTest::keyClick(focus,Qt::Key_Backtab,Qt::ShiftModifier);
                QCoreApplication::processEvents();const bool backtab=edit->hasFocus();
                QTest::keyClick(edit,Qt::Key_Escape);
                const bool escape=!dialog->isVisible();
                checked=defaults&&enter&&dimensions&&resize&&tab&&backtab&&escape;
                qInfo()<<"multiline dialog keyboard checks"<<defaults<<enter<<dimensions<<resize<<tab<<backtab<<escape;
                if(escape)return;
            }
            dialog->reject();
        });
        sizeButton->click();QVERIFY(checked);
        QCOMPARE(*doc.model()->find<LayoutAccessory>(label.id),before);
        QCOMPARE(doc.undoStack()->count(),undoBefore);

        const QString pasted=u" A<&>\\,\t \r\n\r\nB \"q\" \r\n"_s;
        const QString exact=normalizeLabelText(pasted);
        checked=false;
        QTimer driver;driver.setInterval(10);
        connect(&driver,&QTimer::timeout,&panel,[&]{
            if(auto *message=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){
                if(auto *yes=message->findChild<QPushButton *>(u"applyLabelSettings"_s))yes->click();else message->reject();
                return;
            }
            auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if(!dialog||checked)return;
            auto *edit=named<LabelTextEdit>(*dialog,u"Label text"_s);
            auto *font=named<QComboBox>(*dialog,u"Font"_s);
            auto *size=named<QDoubleSpinBox>(*dialog,u"Size (pt)"_s);
            auto *source=named<QComboBox>(*dialog,u"Printed length source"_s);
            auto *printed=named<QLineEdit>(*dialog,u"Printed text length"_s);
            auto *width=named<QLabel>(*dialog,u"Suggested printed text length"_s);
            auto *height=named<QLabel>(*dialog,u"Suggested text block height"_s);
            auto *finished=named<QLabel>(*dialog,u"Finished label length"_s);
            auto *cover=named<QLabel>(*dialog,u"Finished cover length"_s);
            auto *stock=named<QLabel>(*dialog,u"Label stock capacity"_s);
            auto *ok=dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
            if(!edit||!font||!size||!source||!printed||!width||!height||!finished||!cover||!stock){dialog->reject();return;}
            // Clipboard paste exercises CRLF normalization, tabs, literal
            // punctuation, leading/trailing spaces and trailing blank line.
            edit->selectAll();QApplication::clipboard()->setText(pasted);edit->paste();
            bool valid=edit->labelText()==exact;
            const auto initial=width->text();size->setValue(18);valid &= width->text()!=initial;
            const int initialFont=font->currentIndex();
            bool alternate=false;
            for(int i=0;i<font->count();++i){
                if(i==initialFont)continue;
                const auto candidate=suggestLabelText(exact,font->itemData(i).toString(),18);
                if(candidate.usable&&std::abs(candidate.sizeMm.width()-suggestLabelText(exact,font->currentData().toString(),18).sizeMm.width())>0.01){
                    const auto oldWidth=width->text();font->setCurrentIndex(i);
                    alternate=width->text()!=oldWidth;break;
                }
            }
            valid &= alternate;
            font->setCurrentIndex(initialFont);
            source->setCurrentIndex(1);printed->setText(u"32"_s);size->setValue(15);
            valid &= printed->text()==u"32"&&finished->text().startsWith(u"40 "_s)&&cover->text().startsWith(u"50 "_s);
            source->setCurrentIndex(0);const auto suggestion=suggestLabelText(exact,font->currentData().toString(),size->value());
            valid &= suggestion.usable&&std::abs(QLocale().toDouble(printed->text())-suggestion.sizeMm.width())<0.0001&&stock->text().contains(u"wrap"_s,Qt::CaseInsensitive);
            source->setCurrentIndex(1);valid &= printed->text()==u"32";
            source->setCurrentIndex(0);
            checked=valid&&ok->isEnabled();
            driver.stop();
            if(!checked){dialog->reject();return;}
            // A second timer is needed while OK enters the nested
            // confirmation event loop; the current timer cannot reenter.
            QTimer confirm;confirm.setInterval(10);
            connect(&confirm,&QTimer::timeout,&panel,[&]{
                if(auto *m=qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                    if(auto *yes=m->findChild<QPushButton *>(u"applyLabelSettings"_s))yes->click();
            });
            confirm.start();ok->click();confirm.stop();
            if(dialog->isVisible()){checked=false;dialog->reject();}
        });
        QTimer timeout;timeout.setSingleShot(true);
        connect(&timeout,&QTimer::timeout,&panel,[&]{if(auto *m=qobject_cast<QDialog *>(QApplication::activeModalWidget()))m->reject();});
        timeout.start(10000);driver.start();sizeButton->click();driver.stop();timeout.stop();
        QVERIFY(checked);
        const auto applied=*doc.model()->find<LayoutAccessory>(label.id);
        QCOMPARE(applied.text,exact);QCOMPARE(applied.notes,label.notes);
        const auto metadata=applied.extra.value(u"labelSizing").toObject();
        QCOMPARE(metadata.value(u"legendText").toString(),exact);QCOMPARE(metadata.value(u"fontPointSize").toDouble(),15.0);
        QCOMPARE(metadata.value(u"printedSource").toString(),u"font"_s);
        QCOMPARE(metadata.value(u"manualLegendMm").toDouble(),32.0);
        QVERIFY(metadata.value(u"suggestedHeightMm").toDouble()>0);
        const auto measured=metadata.value(u"legendMm").toDouble();
        QVERIFY(std::abs(applied.coverLengthMm-measured*1.25*1.25)<1e-9);
        doc.undoStack()->undo();QCOMPARE(*doc.model()->find<LayoutAccessory>(label.id),before);
        doc.undoStack()->redo();QCOMPARE(*doc.model()->find<LayoutAccessory>(label.id),applied);

        // Explicit None and reattach must not silently discard the exact length.
        const auto oldCover=applied.coverSleevingId;
        coverSelector->setCurrentIndex(0);emit coverSelector->activated(0);
        QCOMPARE(doc.model()->find<LayoutAccessory>(label.id)->coverLengthMm,0.0);
        const int index=coverSelector->findData(oldCover);QVERIFY(index>0);
        coverSelector->setCurrentIndex(index);emit coverSelector->activated(index);
        QCOMPARE(doc.model()->find<LayoutAccessory>(label.id)->coverLengthMm,applied.coverLengthMm);
        QCOMPARE(doc.model()->find<LayoutAccessory>(label.id)->text,exact);
        auto *part=named<QLineEdit>(panel,u"Accessory part number"_s);QVERIFY(part);
        part->setText(u"LBL-LINES-2"_s);emit part->editingFinished();
        const auto final=*doc.model()->find<LayoutAccessory>(label.id);
        QCOMPARE(final.coverLengthMm,applied.coverLengthMm);

        QTemporaryDir temp;QVERIFY(temp.isValid());QString error;
        const QString path=temp.filePath(u"multiline.tbh"_s);
        QVERIFY2(doc.saveAs(path,&error),qPrintable(error));
        Document reopened;reopened.model()->setUserLibrary({});
        QVERIFY2(reopened.open(path,&error),qPrintable(error));
        QCOMPARE(*reopened.model()->find<LayoutAccessory>(label.id),final);
        AccessoryPanel reopenedPanel(&reopened);reopenedPanel.setAccessory(label.id);
        QPushButton *reopenedSize=nullptr;
        for(auto *b:reopenedPanel.findChildren<QPushButton *>())if(b->text().startsWith(u"Size Label / Clear Cover"))reopenedSize=b;
        QVERIFY(reopenedSize);
        bool reopenVerified=false;
        QTimer::singleShot(0,&reopenedPanel,[&]{
            auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if(!dialog)return;
            auto *edit=named<LabelTextEdit>(*dialog,u"Label text"_s);
            auto *font=named<QComboBox>(*dialog,u"Font"_s);
            auto *size=named<QDoubleSpinBox>(*dialog,u"Size (pt)"_s);
            auto *source=named<QComboBox>(*dialog,u"Printed length source"_s);
            auto *printed=named<QLineEdit>(*dialog,u"Printed text length"_s);
            if(edit&&font&&size&&source&&printed){
                reopenVerified=edit->labelText()==exact&&font->currentData().toString()==u"Arial"&&size->value()==15&&source->currentIndex()==0;
                source->setCurrentIndex(1);reopenVerified &= printed->text()==u"32";
                source->setCurrentIndex(0);
                edit->setPlainText(u"   "_s);
                reopenVerified &= !dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->isEnabled();
                source->setCurrentIndex(1);reopenVerified &= printed->text()==u"32";
            }
            dialog->reject();
        });
        reopenedSize->click();QVERIFY(reopenVerified);
        QCOMPARE(*reopened.model()->find<LayoutAccessory>(label.id),final);
        const auto bom=bom::buildBom(reopened.model()->harness(),reopened.model()->library());
        const auto csv=bom::sectionToCsv(bom,bom::CsvSection::Parts,Units::Millimeters);
        const auto records=io::readCsvRecords(csv.toUtf8(),&error);
        QVERIFY(error.isEmpty());
        int matches=0;
        for(const auto &record:records)if(record.cells.size()==5&&record.cells[1]==final.partNumber){
            ++matches;QCOMPARE(record.cells[3],u"1"_s);QCOMPARE(record.cells[4],exact);
        }
        QCOMPARE(matches,1);

        Document missingFontDoc;missingFontDoc.model()->setUserLibrary(lib);
        auto missingHarness=reopened.model()->harness();
        auto &missingLabel=missingHarness.accessories.front();
        auto missingInfo=missingLabel.extra.value(u"labelSizing").toObject();
        missingInfo[u"fontFamily"]=u"Nonexistent test font 97db"_s;
        missingInfo[u"resolvedFontFamily"]=u"Prior saved font"_s;
        missingLabel.extra[u"labelSizing"]=missingInfo;
        missingFontDoc.model()->reset(missingHarness);
        AccessoryPanel missingPanel(&missingFontDoc);missingPanel.setAccessory(label.id);
        QPushButton *missingSize=nullptr;
        for(auto *b:missingPanel.findChildren<QPushButton *>())if(b->text().startsWith(u"Size Label / Clear Cover"))missingSize=b;
        QVERIFY(missingSize);
        bool disclosed=false;
        QTimer::singleShot(0,&missingPanel,[&]{
            auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if(!dialog)return;
            auto *status=named<QLabel>(*dialog,u"Resolved font and layout status"_s);
            auto *basis=named<QLabel>(*dialog,u"Saved measurement basis"_s);
            disclosed=status&&basis&&status->text().contains(u"actual resolved font"_s)&&basis->text().contains(u"earlier wording/font/layout"_s);
            dialog->reject();
        });
        missingSize->click();QVERIFY(disclosed);
        QCOMPARE(*missingFontDoc.model()->find<LayoutAccessory>(label.id),missingLabel);

        // A schematic tag has full hard-line bounds and no elision, with
        // appropriate selection geometry and branch-side clearance.
        LayoutAccessory tag=final;tag.text=three;
        LayoutAccessoryItem item(tag);item.setPlacement(QPointF(),QPointF(1,0),4);
        const QRectF multiline=item.tagRect();QVERIFY(multiline.height()>35&&multiline.top()>2);
        QVERIFY(item.boundingRect().contains(multiline)&&item.shape().contains(multiline.center()));
        tag.text=u"Around Text"_s;item.setAccessory(tag);QVERIFY(item.tagRect().height()<multiline.height());
        tag.text=three;item.setAccessory(tag);item.setPlacement(QPointF(),QPointF(0,1),4);QVERIFY(item.tagRect().left()>2);

        // Native evidence at the exact tested revision, including the PDF.
        const auto out=qEnvironmentVariable("TBH_CATALOG_SCREENSHOT_DIR");
        const QString pdf=out.isEmpty()?temp.filePath(u"multiline-label.pdf"_s):QDir(out).filePath(u"multiline-label-1.11.pdf"_s);
        QVERIFY2(exportBuildPackage(*reopened.model(),pdf,PdfExportOptions{},&error)>0,qPrintable(error));
        if(!out.isEmpty()){
            QTimer::singleShot(0,&panel,[&]{
                auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if(!dialog)return;
                auto *edit=named<LabelTextEdit>(*dialog,u"Label text"_s);
                if(edit){
                    edit->setPlainText(three);
                    if(auto *pt=named<QDoubleSpinBox>(*dialog,u"Size (pt)"_s))pt->setValue(12);
                    dialog->resize(850,720);QTest::qWait(30);
                    checked=dialog->grab().save(QDir(out).filePath(u"multiline-label-sizing-1.11.png"_s));
                    dialog->resize(650,600);QTest::qWait(30);
                    checked &= dialog->grab().save(QDir(out).filePath(u"multiline-label-resized-1.11.png"_s));
                }
                dialog->reject();
            });
            checked=false;sizeButton->click();QVERIFY(checked);
            QGraphicsScene scene;auto *drawn=new LayoutAccessoryItem(tag);
            scene.addItem(drawn);drawn->setPlacement(QPointF(),QPointF(1,0),4);
            QImage image(640,300,QImage::Format_ARGB32_Premultiplied);image.fill(Qt::white);
            QPainter painter(&image);scene.render(&painter,QRectF(0,0,640,300),drawn->boundingRect().adjusted(-10,-10,10,10));painter.end();
            QVERIFY(image.save(QDir(out).filePath(u"multiline-layout-tag-1.11.png"_s)));
        }
    }

    void labelCreationUnifiedDraftAndInitialVisibility()
    {
        auto library=libraryStore::defaultLibrary();
        QString stockRef,coverRef;
        for(const auto &p:library.catalogParts){
            if(p.value(u"partNumber").toString()==u"5273550001")stockRef=catalogReference(p);
            if(p.value(u"partNumber").toString()==u"NB17592001")coverRef=catalogReference(p);
        }
        QVERIFY(!stockRef.isEmpty()&&!coverRef.isEmpty());
        const QJsonObject narrow{{u"schemaVersion"_s,1},{u"category"_s,u"labels-markers"_s},{u"type"_s,u"marker"_s},
            {u"manufacturer"_s,u"Test fixture"_s},{u"partNumber"_s,u"TEST-NARROW"_s},{u"verification"_s,u"source-backed"_s},
            {u"printableLengthMm"_s,100},{u"printableWidthMm"_s,1}};
        library.catalogParts.push_back(narrow);
        Document doc;doc.model()->setUserLibrary(library);auto h=testing::sample();h.info.units=Units::Millimeters;
        h.wires.clear();h.accessories.clear();h.layoutSegments.front().label=u"Existing branch name"_s;
        const auto branch=h.layoutSegments.front();QVERIFY(branch.lengthMm>100);doc.model()->reset(h);
        SegmentPanel panel(&doc);panel.setSegment(branch.id);panel.resize(400,650);panel.show();
        auto *add=named<QPushButton>(panel,u"Add Label"_s);auto *name=named<QLineEdit>(panel,u"Branch name"_s);
        QVERIFY(add&&name&&name->text()==branch.label);
        const int undoBefore=doc.undoStack()->count();
        bool first=false;
        QTimer::singleShot(0,&panel,[&]{
            auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
            auto *distance=named<QLineEdit>(*d,u"Distance"_s);auto *text=named<LabelTextEdit>(*d,u"Label text"_s);
            first=distance&&text&&QLocale().toDouble(distance->text())==branch.lengthMm/2&&doc.model()->harness().accessories.empty();
            QTest::keyClick(d,Qt::Key_Escape);if(d->isVisible())d->reject();
        });
        add->click();QVERIFY(first);QCOMPARE(doc.undoStack()->count(),undoBefore);QVERIFY(doc.model()->harness().accessories.empty());
        bool checked=false;
        QTimer::singleShot(0,&panel,[&]{
            auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
            auto *tabs=d->findChild<QTabWidget *>();auto *scroll=tabs?qobject_cast<QScrollArea *>(tabs->widget(0)):nullptr;
            auto *text=named<LabelTextEdit>(*d,u"Label text"_s);auto *font=named<QComboBox>(*d,u"Font"_s);
            auto *size=named<QDoubleSpinBox>(*d,u"Size (pt)"_s);auto *warning=named<QLabel>(*d,u"Label sizing validation"_s);
            auto *distance=named<QLineEdit>(*d,u"Distance"_s);auto *source=named<QComboBox>(*d,u"Printed length source"_s);
            auto *printed=named<QLineEdit>(*d,u"Printed text length"_s);auto *lm=named<QComboBox>(*d,u"Label length mode"_s);
            auto *cm=named<QComboBox>(*d,u"Cover length mode"_s);auto *ml=named<QLineEdit>(*d,u"Manual finished label length"_s);
            auto *mc=named<QLineEdit>(*d,u"Manual finished cover length"_s);auto *stock=named<QComboBox>(*d,u"Label Type"_s);
            auto *parts=named<QComboBox>(*d,u"Clear heat-shrink part"_s);auto *stockInfo=named<QLabel>(*d,u"Label stock capacity"_s);
            auto *stockQuery=named<QLineEdit>(*d,u"Search Label Type"_s),*coverQuery=named<QLineEdit>(*d,u"Search Protection layer"_s);
            auto *finished=named<QLabel>(*d,u"Finished label length"_s);auto *cover=named<QLabel>(*d,u"Finished cover length"_s);
            auto *margin=named<QLabel>(*d,u"Label margin per end"_s);auto *overhang=named<QLabel>(*d,u"Cover overhang per end"_s);
            auto *lf=named<QDoubleSpinBox>(*d,u"Label multiplier"_s);auto *cf=named<QDoubleSpinBox>(*d,u"Clear-cover multiplier"_s);
            auto *buttons=d->findChild<QDialogButtonBox *>();
            if(!scroll||!text||!font||!size||!warning||!distance||!source||!printed||!lm||!cm||!ml||!mc||!stock||!parts||!stockQuery||!coverQuery||!stockInfo||!finished||!cover||!margin||!overhang||!lf||!cf||!buttons){d->reject();return;}
            bool valid=true;const auto check=[&](bool condition,const char *what){if(!condition)qWarning()<<"CR114 label:"<<what;valid &= condition;};
            auto *ok=buttons->button(QDialogButtonBox::Ok);
            QTest::qWait(30); // initial layout, no scroll/resize/ensureWidgetVisible
            const auto area=d->screen()->availableGeometry(),screen=d->screen()->geometry();
            const bool normal=area.width()>=1000&&area.height()>=650;
            qInfo()<<"CR114 native first-open screen"<<screen<<"work area"<<area<<"DPR"<<d->screen()->devicePixelRatio()
                   <<"dialog"<<d->size()<<"scroll"<<scroll->verticalScrollBar()->maximum()<<"normal"<<normal;
            if(qEnvironmentVariableIsSet("TBH_EXPECT_NORMAL_LABEL_VISIBILITY"))check(normal,"requested normal display available");
            check(buttons->isVisible()&&d->rect().contains(QRect(buttons->mapTo(d,QPoint()),buttons->size())),"accessible buttons");
            if(normal){
                check(scroll->verticalScrollBar()->maximum()==0&&scroll->horizontalScrollBar()->maximum()==0,"no outer scroll on first open");
                for(auto *widget:std::initializer_list<QWidget *>{text,font,size,warning,distance,source,printed,lm,cm,ml,mc,stockQuery,stock,coverQuery,parts,finished,cover,margin,overhang,lf,cf})
                    check(scroll->viewport()->rect().contains(QRect(widget->mapTo(scroll->viewport(),QPoint()),widget->size())),"essential first-tab control visible");
            }
            check(warning->mapToGlobal(QPoint()).y()>font->mapToGlobal(QPoint(0,font->height())).y()&&
                  warning->mapToGlobal(QPoint()).y()<source->mapToGlobal(QPoint()).y(),"warning directly below font row");
            check(lm->currentIndex()==0&&cm->currentIndex()==0&&!ml->isEnabled()&&!mc->isEnabled(),"fresh independent Automatic modes");
            check(font->currentData().toString()==u"Arial"&&size->value()==12&&parts->currentData().toString().isEmpty(),"Arial 12 and no automatic cover");
            const auto out=qEnvironmentVariable("TBH_CATALOG_SCREENSHOT_DIR");
            if(!out.isEmpty()){
                const auto suffix=qEnvironmentVariable("TBH_LABEL_DISPLAY_TAG",u"default"_s);
                check(d->grab().save(QDir(out).filePath(u"label-first-open-1.17-%1.png"_s.arg(suffix))),"first-open screenshot");
            }
            auto *from=named<QComboBox>(*d,u"From connector"_s);if(!from){d->reject();return;}from->setCurrentIndex(0);
            text->setPlainText(u"ABC\nDEF"_s);source->setCurrentIndex(1);printed->setText(u"32"_s);
            distance->setText(QLocale().toString(branch.lengthMm-24,'g',15)); // 40 label fits; 50 cover overhangs
            check(ok->isEnabled()&&warning->text().contains(u"Centered finished label fits"_s)&&cover->text().contains(u"suggested"_s),"None permits label-only near end");
            cm->setCurrentIndex(1);mc->setText(u"10"_s);
            check(ok->isEnabled(),"None does not impose a manual cover requirement");
            cm->setCurrentIndex(0);
            parts->setCurrentIndex(parts->findData(coverRef));emit parts->activated(parts->currentIndex());
            check(!ok->isEnabled()&&warning->text().contains(u"CLEAR COVER EXTENDS PAST THE END"_s),"actual selected cover overrun");
            parts->setCurrentIndex(parts->findData(QString()));emit parts->activated(parts->currentIndex());
            check(ok->isEnabled(),"cleared cover immediately restores valid label");
            distance->setText(QLocale().toString(branch.lengthMm-19,'g',15));
            check(!ok->isEnabled()&&warning->text().contains(u"LABEL EXTENDS PAST THE END"_s),"actual label overrun with None");
            distance->setText(QLocale().toString(branch.lengthMm/2,'g',15));
            const auto chooseStock=[&](const QString &id){
                bool chosen=false;QTimer::singleShot(0,d,[&]{
                    auto *pickerDialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!pickerDialog)return;
                    auto *picker=named<CatalogPicker>(*pickerDialog,u"Label stock choices"_s);
                    auto *box=pickerDialog->findChild<QDialogButtonBox *>();
                    if(picker)if(auto *query=named<QLineEdit>(*picker,u"Search catalog choices"_s))
                        query->setText(id==stockRef?u"5273550001"_s:u"TEST-NARROW"_s);
                    if(picker&&box&&selectChoice(*picker,id)){chosen=true;box->button(QDialogButtonBox::Ok)->click();}else pickerDialog->reject();
                });auto *browse=named<QPushButton>(*d,u"Browse label stock catalog"_s);if(browse)browse->click();return chosen;
            };
            check(chooseStock(catalogReference(narrow))&&warning->text().contains(u"TEXT EXCEEDS THE PRINTABLE HEIGHT OF THIS LABEL."_s),"draft stock changes capacity warning");
            check(chooseStock(stockRef)&&stock->currentText().contains(u"5273550001"_s)&&!stockInfo->text().contains(u"TEST-NARROW"_s),"exact replacement stock used for fit");
            auto *browseCover=named<QPushButton>(*d,u"Browse clear protection catalog"_s);
            bool coverChosen=false;
            if(browseCover){
                QTimer::singleShot(0,d,[&]{
                    auto *pd=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!pd)return;
                    auto *picker=named<CatalogPicker>(*pd,u"Clear protection choices"_s);auto *box=pd->findChild<QDialogButtonBox *>();
                    if(picker)if(auto *query=named<QLineEdit>(*picker,u"Search catalog choices"_s))query->setText(u"rt 375"_s);
                    if(picker&&box&&selectChoice(*picker,coverRef)){coverChosen=true;box->button(QDialogButtonBox::Ok)->click();}else pd->reject();
                });browseCover->click();
            }
            check(coverChosen&&parts->currentData().toString()==coverRef&&ok->isEnabled(),"searchable exact cover at midpoint");
            check(doc.model()->harness().accessories.empty()&&doc.undoStack()->count()==undoBefore,"no creation before Apply");
            bool backChecked=false;
            QTimer::singleShot(0,d,[&]{if(auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){
                auto *back=box->findChild<QPushButton *>(u"backToLabelEdit"_s);backChecked=back!=nullptr;if(back)back->click();else box->reject();}});
            if(ok->isEnabled())ok->click();
            check(backChecked&&d->isVisible()&&text->labelText()==u"ABC\nDEF"&&parts->currentData().toString()==coverRef&&doc.model()->harness().accessories.empty(),"Back retains uncommitted draft");
            checked=valid&&ok->isEnabled();
            if(!checked){d->reject();return;}
            QTimer::singleShot(0,d,[]{if(auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){
                if(auto *apply=box->findChild<QPushButton *>(u"applyLabelSettings"_s))apply->click();else box->reject();}});ok->click();
            if(d->isVisible())d->reject();
        });
        add->click();QVERIFY(checked);QCOMPARE(doc.model()->harness().accessories.size(),size_t(1));
        const auto a=doc.model()->harness().accessories.front();
        QCOMPARE(a.partNumber,u"5273550001"_s);QCOMPARE(a.extra.value(u"catalogRef").toString(),stockRef);QCOMPARE(a.coverSleevingId,coverRef);
        QCOMPARE(a.offsetMm,branch.lengthMm/2);QCOMPARE(a.coverLengthMm,50.0);QCOMPARE(a.text,u"ABC\nDEF"_s);
        QCOMPARE(doc.model()->find<LayoutSegment>(branch.id)->label,branch.label);QCOMPARE(doc.undoStack()->count(),undoBefore+1);
        doc.undoStack()->undo();QVERIFY(doc.model()->harness().accessories.empty());doc.undoStack()->redo();QCOMPARE(doc.model()->harness().accessories.front(),a);
        QTemporaryDir dir;QVERIFY(dir.isValid());QString error;const auto path=dir.filePath(u"new-label.tbh"_s);
        QVERIFY2(doc.saveAs(path,&error),qPrintable(error));Document copy;QVERIFY2(copy.open(path,&error),qPrintable(error));QCOMPARE(copy.model()->harness().accessories.front(),a);
        int labels=0;for(const auto &p:bom::buildBom(copy.model()->harness(),copy.model()->library()).parts)
            if(p.category==bom::PartCategory::Label&&p.partNumber==a.partNumber)labels+=p.quantity;
        QCOMPARE(labels,1);
        AccessoryPanel existing(&copy);existing.setAccessory(a.id);
        QPushButton *editButton=nullptr;for(auto *b:existing.findChildren<QPushButton *>())if(b->text().startsWith(u"Size Label / Clear Cover"_s))editButton=b;
        QVERIFY(editButton);bool retained=false;
        QTimer::singleShot(0,&existing,[&]{
            auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
            auto *stock=named<QComboBox>(*d,u"Label Type"_s);auto *parts=named<QComboBox>(*d,u"Clear heat-shrink part"_s);
            auto *distance=named<QLineEdit>(*d,u"Distance"_s);auto *warning=named<QLabel>(*d,u"Label sizing validation"_s);
            auto *tabs=d->findChild<QTabWidget *>();auto *scroll=tabs?qobject_cast<QScrollArea *>(tabs->widget(0)):nullptr;
            auto *buttons=d->findChild<QDialogButtonBox *>();
            if(!stock||!parts||!distance||!warning||!scroll||!buttons){d->reject();return;}
            QTest::qWait(30);const auto room=d->screen()->availableGeometry();
            retained=stock->currentText().contains(u"5273550001"_s)&&parts->currentData().toString()==coverRef;
            if(room.width()>=1000&&room.height()>=650)retained &= scroll->verticalScrollBar()->maximum()==0&&scroll->horizontalScrollBar()->maximum()==0;
            if(const auto out=qEnvironmentVariable("TBH_CATALOG_SCREENSHOT_DIR");!out.isEmpty()){
                const auto tag=qEnvironmentVariable("TBH_LABEL_DISPLAY_TAG",u"default"_s);
                retained &= d->grab().save(QDir(out).filePath(u"label-existing-first-open-1.17-%1.png"_s.arg(tag)));
            }
            parts->setCurrentIndex(parts->findData(QString()));emit parts->activated(parts->currentIndex());distance->setText(QLocale().toString(branch.lengthMm-24,'g',15));
            auto *ok=buttons->button(QDialogButtonBox::Ok);retained &= ok->isEnabled()&&warning->text().contains(u"Centered finished label fits"_s);
            if(!retained){d->reject();return;}
            QTimer::singleShot(0,d,[]{if(auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){
                if(auto *apply=box->findChild<QPushButton *>(u"applyLabelSettings"_s))apply->click();else box->reject();}});ok->click();
            if(d->isVisible())d->reject();
        });
        editButton->click();QVERIFY(retained);
        const auto noCover=copy.model()->harness().accessories.front();
        QCOMPARE(noCover.offsetMm,branch.lengthMm-24);QVERIFY(noCover.coverSleevingId.isEmpty());QCOMPARE(noCover.coverLengthMm,0.0);
        const auto labelOnlyBom=bom::buildBom(copy.model()->harness(),copy.model()->library());
        QVERIFY(std::none_of(labelOnlyBom.sleeving.begin(),labelOnlyBom.sleeving.end(),[&](const auto &line){return line.sleevingId==coverRef;}));
        copy.undoStack()->undo();QCOMPARE(copy.model()->harness().accessories.front(),a);
    }

    void labelMaterialsExistingProfile()
    {
        auto old=libraryStore::defaultLibrary();
        QJsonObject custom;
        for(const auto &r:old.catalogParts)if(r.value(u"partNumber").toString()==u"18057")custom=r;
        QVERIFY(!custom.isEmpty());
        std::erase_if(old.catalogParts,[](const auto &r){return r.value(u"packVersion").toString()==u"label-materials-2026-12.1";});
        old.catalogVersions.removeAll(u"label-materials-2026-12.1"_s);
        QCOMPARE(old.catalogParts.size(),size_t(currentStockCount - 14));
        // A preexisting exact imported marker with local reviewed notes must
        // never be substituted in the missing-only action.
        custom.remove(u"packVersion");custom[u"locked"]=true;custom[u"notes"]=u"My installed marker evidence"_s;
        old.catalogParts.push_back(custom);
        QString error;QVERIFY2(libraryStore::saveUserLibrary(old,&error),qPrintable(error));
        LibraryDialog dialog(libraryStore::loadUserLibrary(&error));
        auto *page=dialog.findChild<CatalogPage *>();QVERIFY(page);

        bool reviewed=false,applied=false;int phase=0;
        QTimer driver,deadline;
        connect(&deadline,&QTimer::timeout,&dialog,[]{if(auto *m=qobject_cast<QDialog *>(QApplication::activeModalWidget()))m->reject();});
        connect(&driver,&QTimer::timeout,&dialog,[&]{
            if(auto *m=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){
                applied=m->text().contains(u"13 record(s) added, 0 changed"_s);m->accept();return;
            }
            auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
            auto *rows=named<QTableWidget>(*d,u"Import decisions"_s);auto *buttons=d->findChild<QDialogButtonBox *>();
            if(!rows||!buttons||phase>1)return;
            reviewed=rows->rowCount()==13;
            for(int i=0;i<rows->rowCount();++i)
                reviewed &= rows->item(i,0)->checkState()==Qt::Checked&&!rows->item(i,3)->text().contains(u"18057"_s);
            ++phase;QTimer::singleShot(0,buttons->button(phase==1?QDialogButtonBox::Cancel:QDialogButtonBox::Apply),&QPushButton::click);
        });
        driver.start(10);deadline.start(5000);page->reviewMissingPacks({libraryStore::bundledLabelMaterialsPath()});
        QVERIFY(reviewed&&phase==1&&dialog.library()==old);
        page->reviewMissingPacks({libraryStore::bundledLabelMaterialsPath()});driver.stop();deadline.stop();
        QVERIFY(reviewed&&applied&&phase==2);
        QVERIFY(libraryStore::loadUserLibrary(&error)==old);
        dialog.accept();QVERIFY2(libraryStore::saveUserLibrary(dialog.library(),&error),qPrintable(error));
        auto saved=libraryStore::loadUserLibrary(&error);QCOMPARE(saved.catalogParts.size(),size_t(currentStockCount));
        QVERIFY(std::find(saved.catalogParts.begin(),saved.catalogParts.end(),custom)!=saved.catalogParts.end());
        for(const auto &r:old.catalogParts)QVERIFY(std::find(saved.catalogParts.begin(),saved.catalogParts.end(),r)!=saved.catalogParts.end());
        std::erase_if(saved.catalogParts,[](const auto &r){return r.value(u"partNumber").toString()==u"1805444";});
        QVERIFY2(libraryStore::saveUserLibrary(saved,&error),qPrintable(error));
        LibraryDialog reopened(libraryStore::loadUserLibrary(&error));page=reopened.findChild<CatalogPage *>();QVERIFY(page);
bool unchecked=false;
        QTimer::singleShot(0,&reopened,[&]{
            auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
            auto *rows=named<QTableWidget>(*d,u"Import decisions"_s);
            unchecked=rows&&rows->rowCount()==1&&rows->item(0,0)->checkState()==Qt::Unchecked&&rows->item(0,3)->text().contains(u"1805444"_s);
            d->reject();
        });page->reviewMissingPacks({libraryStore::bundledLabelMaterialsPath()});QVERIFY(unchecked&&reopened.library()==saved);
        QVERIFY(libraryStore::loadUserLibrary(&error)==saved);
        QVERIFY(QFile::remove(libraryStore::userLibraryPath()));
    }

    void sleevingFirstPlanningAndOptionalConstruction()
    {
        // Preserve the accepted 1.18 two-record catalog fixture; the 1.20
        // full size range is exercised independently below.
        auto library=libraryStore::defaultLibrary();
        std::erase_if(library.catalogParts, [](const auto &r) {
            return r.value(u"family").toString()==u"RAYCHEM DR-25"
                && r.value(u"partNumber").toString()!=u"5039274019"
                && r.value(u"partNumber").toString()!=u"5039264026";
        });
        addCatalogSelectorParts(library);
        const auto ref=[&](QStringView pn){for(const auto &r:library.catalogParts)if(r.value(u"partNumber").toString()==pn)return catalogReference(r);return QString();};
        const auto quarter=ref(u"5039274019"),larger=ref(u"5039264026"),nomex=ref(u"170-03159");
        Library prior;for(const auto &path:libraryStore::bundledCatalogPaths()){
            QFile file(path);QVERIFY(file.open(QIODevice::ReadOnly));auto preview=io::catalog::previewPack(file.readAll(),prior);QVERIFY(preview.error.isEmpty());prior=io::catalog::apply(prior,preview);
        }
        QFile update(libraryStore::bundledDr25Path());QVERIFY(update.open(QIODevice::ReadOnly));const auto preview=io::catalog::previewPack(update.readAll(),prior);
        QVERIFY(preview.error.isEmpty());QCOMPARE(preview.rows.size(),size_t(2));QList<int> replace;
        for(const auto &row:preview.rows)if(row.change==io::catalog::Change::Conflict)replace.append(row.line);
        QCOMPARE(replace.size(),1);const auto added=io::catalog::apply(prior,preview);const auto updated=io::catalog::apply(prior,preview,replace);
        QCOMPARE(added.catalogParts.size(),prior.catalogParts.size()+1);QCOMPARE(updated.catalogParts.size(),added.catalogParts.size());
        QCOMPARE(catalogPartByReference(added,quarter)->value(u"expandedMm").toDouble(),6.4);
        QCOMPARE(catalogPartByReference(updated,quarter)->value(u"expandedMm").toDouble(),6.35);

        QVERIFY(library.sleeving(quarter)&&library.sleeving(larger)&&library.sleeving(nomex));
        QCOMPARE(calc::checkSleeving(*library.sleeving(quarter),6.35,10),calc::SleevingFit::TooSmall);
        const auto dr=calc::recommendSleeving(library,library.sleeving(larger)->family,6.35,10);QVERIFY(dr.sleeving);QCOMPARE(dr.sleeving->id,larger);
        QVERIFY(calc::recommendSleeving(library,library.sleeving(nomex)->family,6.35,10).sleeving);
        Document doc;library.wireTypes.push_back(WireType{u"fixture-od"_s,u"Synthetic exact 0.250 inch"_s,{{Gauge{18,GaugeSystem::Awg},6.35}},false,{}});
        doc.model()->setUserLibrary(library);
        Harness h;h.info.units=Units::Inches;h.settings.packingFactor=1;h.settings.sleevingDiameterMarginPercent=10;
        auto a=testing::connector(u"A"_s,1),b=testing::connector(u"B"_s,1);
        h.connectors={a,b};h.layoutNodes={testing::node(u"na"_s,LayoutNodeType::Connector,a.id),testing::node(u"nb"_s,LayoutNodeType::Connector,b.id)};
        h.layoutSegments={testing::segment(u"seg"_s,u"na"_s,u"nb"_s,200)};
        auto wire=testing::wire(u"wire"_s,PinRef{a.id,a.pins.front().id},PinRef{b.id,b.pins.front().id});wire.wireTypeId=u"fixture-od"_s;wire.gauge={18,GaugeSystem::Awg};h.wires={wire};
        doc.model()->reset(h);
        auto branch=h.layoutSegments.front();
        auto stack=calc::evaluateProtection(branch,library,{6.35,1,{}},10,true);
        QCOMPARE(calc::sleeveRecommendationIssue(stack,40,60),u"NEED TO ADD SLEEVING FIRST"_s);
        SegmentPanel panel(&doc);panel.setSegment(branch.id);panel.show();
        auto *addLabel=named<QPushButton>(panel,u"Add Label"_s);QVERIFY(addLabel);
        const auto checkLabelRecommendation=[&](const QString &expectedReason,bool candidate){
            bool passed=false;
            QTimer::singleShot(0,&panel,[&]{
                auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
                auto *text=named<LabelTextEdit>(*d,u"Label text"_s);auto *rec=named<QLabel>(*d,u"Recommended label"_s);
                auto *browse=named<QPushButton>(*d,u"Browse label stock catalog"_s);auto *stock=named<QComboBox>(*d,u"Label Type"_s);
                if(!text||!rec||!browse||!stock){d->reject();return;}
                text->setPlainText(u"FAN"_s);
                QString id;for(int i=0;i<stock->count();++i)if(stock->itemText(i).contains(u"(Recommended)"_s))id=stock->itemData(i).toString();
                bool shown=candidate?!id.isEmpty()&&rec->text().contains(u"estimated"_s):id.isEmpty()&&rec->text().contains(expectedReason);
                bool chooser=false;
                QTimer::singleShot(0,d,[&]{
                    auto *pd=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!pd)return;
                    auto *picker=named<CatalogPicker>(*pd,u"Label stock choices"_s);
                    bool same=false,reason=false;if(picker){auto *list=results(*picker);int badges=0;
                        for(int i=0;list&&i<list->count();++i)if(list->item(i)->text().contains(u"(Recommended)"_s)){++badges;same=list->item(i)->data(Qt::UserRole).toString()==id;}
                        for(auto *label:pd->findChildren<QLabel *>())if(label->text().contains(expectedReason))reason=true;
                        chooser=candidate?badges==1&&same:badges==0&&reason;
                    }pd->reject();
                });browse->click();passed=shown&&chooser&&stock->currentData().toString()==u"@none";d->reject();
            });addLabel->click();return passed;
        };
        QVERIFY(checkLabelRecommendation(u"NEED TO ADD SLEEVING FIRST"_s,false));
        auto *family=named<QComboBox>(panel,u"Sleeving type"_s);
        QVERIFY(family);family->setCurrentIndex(family->findData(library.sleeving(larger)->family));emit family->activated(family->currentIndex());
        QPushButton *use=nullptr;for(auto *button:panel.findChildren<QPushButton *>())if(button->text()==u"Use Recommended Size")use=button;
        QVERIFY(use&&use->isEnabled());QVERIFY(doc.model()->find<LayoutSegment>(branch.id)->sleevingId.isEmpty());use->click();
        QCOMPARE(doc.model()->find<LayoutSegment>(branch.id)->sleevingId,larger);
        branch=*doc.model()->find<LayoutSegment>(branch.id);
        QVERIFY(checkLabelRecommendation({},true));
        const auto reminders=[&]{
            int n=0;for(const auto &p:calc::findProblems(doc.model()->harness(),doc.model()->library()))
                if(p.kind==calc::Problem::Kind::OptionalTapeReview||p.kind==calc::Problem::Kind::OptionalLacingReview)++n;
            return n;
        };
        QCOMPARE(reminders(),2);doc.undoStack()->undo();QCOMPARE(reminders(),0);doc.undoStack()->redo();QCOMPARE(reminders(),2);
        stack=calc::evaluateProtection(branch,library,{6.35,1,{}},10,true);
        auto od=calc::localProtectionDiameter(stack,40,60);QVERIFY(od.estimated&&od.maximumMm&&*od.maximumMm>6.35);
        QCOMPARE(stack.primaryMaximumUnderlayMm,std::optional(6.35));
        QPushButton *manage=nullptr;for(auto *btn:panel.findChildren<QPushButton *>())if(btn->text().startsWith(u"Manage Layers"_s))manage=btn;
        QVERIFY(manage);
        QTimer::singleShot(0,&panel,[&]{
            auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
            for(auto *check:d->findChildren<QCheckBox *>())if(check->text().contains(u"not required for this branch"_s))check->setChecked(true);
            d->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
        });manage->click();
        const auto reviewed=*doc.model()->find<LayoutSegment>(branch.id);QCOMPARE(reminders(),0);
        doc.undoStack()->undo();QCOMPARE(reminders(),2);doc.undoStack()->redo();QCOMPARE(reminders(),0);
        QTemporaryDir temp;QString err;auto path=temp.filePath(u"construction.tbh"_s);QVERIFY(doc.saveAs(path,&err));Document reopened;QVERIFY(reopened.open(path,&err));
        QCOMPARE(*reopened.model()->find<LayoutSegment>(branch.id),reviewed);
        family->setCurrentIndex(family->findData(library.sleeving(nomex)->family));emit family->activated(family->currentIndex());QVERIFY(use->isEnabled());use->click();
        QCOMPARE(reminders(),2);doc.undoStack()->undo();QCOMPARE(reminders(),0);
        // Actual installed-lacing dialog path, not a tie or a spool.
        QTimer::singleShot(0,&panel,[&]{
            auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
            QPushButton *add=nullptr;for(auto *btn:d->findChildren<QPushButton *>())if(btn->text()==u"Add Installed Lacing")add=btn;
            if(!add){d->reject();return;}
            QTimer::singleShot(0,d,[&]{
                auto *ld=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!ld)return;
                named<QLineEdit>(*ld,u"Installed lacing material"_s)->setText(u"Fixture installed lace"_s);
                named<QLineEdit>(*ld,u"Lacing peak diametrical build"_s)->setText(u"0.02"_s);
                named<QLineEdit>(*ld,u"Lacing build basis"_s)->setText(u"Synthetic test allowance"_s);
                ld->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
            });add->click();d->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
        });manage->click();
        const auto actualLace=*doc.model()->find<LayoutSegment>(branch.id);
        QCOMPARE(actualLace.protectionLayers.size(),size_t(1));QVERIFY(calc::isInstalledLacing(actualLace.protectionLayers.front()));
        int laceGuidanceRows=0;
        for(const auto &problem:calc::findProblems(doc.model()->harness(),doc.model()->library())){
            if(problem.layerId!=actualLace.protectionLayers.front().id)continue;
            ++laceGuidanceRows;
            QCOMPARE(problem.message.count(u"INSTALLED LACING PEAK BUILD ESTIMATE; REVIEW LOCAL KNOT AND COVERAGE."_s),1);
        }
        QCOMPARE(laceGuidanceRows,1);
        auto laceStack=calc::evaluateProtection(actualLace,library,{6.35,1,{}},10,true);
        QVERIFY(calc::localProtectionDiameter(laceStack,40,60).maximumMm>od.maximumMm);
        doc.undoStack()->undo();QVERIFY(doc.model()->find<LayoutSegment>(branch.id)->protectionLayers.empty());
        doc.undoStack()->redo();QVERIFY(calc::isInstalledLacing(doc.model()->find<LayoutSegment>(branch.id)->protectionLayers.front()));
        doc.undoStack()->undo();
        // Real bundled tesa tape with source thickness; synthetic local lace build.
        const auto tape=ref(u"51036-00060-02");
        ProtectionLayer layer;layer.id=u"tape"_s;layer.sleevingId=tape;layer.tapeOverlapPercent=0;
        auto withTape=branch;withTape.protectionLayers={layer};
        auto outer=calc::evaluateProtection(withTape,library,{6.35,1,{}},10,true);
        QCOMPARE(outer.primaryMaximumUnderlayMm,stack.primaryMaximumUnderlayMm);
        QVERIFY(calc::localProtectionDiameter(outer,40,60).maximumMm>od.maximumMm);
        withTape.protectionLayers.front().extra[u"belowPrimarySleeve"]=true;
        auto inner=calc::evaluateProtection(withTape,library,{6.35,1,{}},10,true);
        QVERIFY(inner.primaryMaximumUnderlayMm>stack.primaryMaximumUnderlayMm);
        ProtectionLayer lace;lace.id=u"lace"_s;lace.extra[u"installedLacingMaterial"]=u"Fixture lace"_s;lace.extra[u"installedLacingPeakBuildMm"]=0.4;lace.extra[u"installedLacingBuildBasis"]=u"Synthetic test"_s;
        withTape.protectionLayers.push_back(lace);
        auto laced=calc::evaluateProtection(withTape,library,{6.35,1,{}},10,true);
        QVERIFY(calc::localProtectionDiameter(laced,40,60).maximumMm>calc::localProtectionDiameter(inner,40,60).maximumMm);
        QCOMPARE(calc::localProtectionDiameter(laced,40,60).minimumMm,calc::localProtectionDiameter(inner,40,60).minimumMm);
        QJsonObject info{{u"constructionBasis"_s,stack.constructionBasis}};QVERIFY(calc::constructionMeasurementsCurrent(info,stack));QVERIFY(!calc::constructionMeasurementsCurrent(info,laced));
    }

    void fractionalTapeUnderlayRecommendation()
    {
        // The only synthetic input is the exact circular 4 mm routed
        // conductor OD. Tape and both DR-25 identities are actual bundled data.
        auto library=libraryStore::defaultLibrary();addCatalogSelectorParts(library);
        const auto ref=[&](QStringView pn){for(const auto &r:library.catalogParts)if(r.value(u"partNumber").toString()==pn)return catalogReference(r);return QString();};
        const QString tapeId=ref(u"51036-00060-02"),quarterId=ref(u"5039274019"),largerId=ref(u"5039264026");
        const auto *tape=calc::tapeRecord(library,tapeId);
        const auto *quarter=library.sleeving(quarterId),*larger=library.sleeving(largerId);
        QVERIFY(tape&&quarter&&larger);
        QCOMPARE(tape->value(u"tapeThicknessMm").toDouble(),0.26);
        QCOMPARE(quarter->innerDiameterMm,6.35);QCOMPARE(quarter->recoveredDiameterMm,std::optional(3.18));
        QCOMPARE(larger->innerDiameterMm,9.52);QCOMPARE(larger->recoveredDiameterMm,std::optional(4.75));
        QCOMPARE(quarter->family,larger->family);

        library.wireTypes.push_back(WireType{u"fractional-fixture-od"_s,u"Synthetic exact 4 mm"_s,
            {{Gauge{18,GaugeSystem::Awg},4.0}},false,{}});
        Document doc;doc.model()->setUserLibrary(library);
        Harness h;h.info.units=Units::Inches;h.settings.packingFactor=1;h.settings.sleevingDiameterMarginPercent=10;
        const auto a=testing::connector(u"A"_s,1),b=testing::connector(u"B"_s,1);
        h.connectors={a,b};h.layoutNodes={testing::node(u"na"_s,LayoutNodeType::Connector,a.id),testing::node(u"nb"_s,LayoutNodeType::Connector,b.id)};
        auto branch=testing::segment(u"seg"_s,u"na"_s,u"nb"_s,200);
        branch.sleevingId=largerId; // existing manual selection must not silently change
        ProtectionLayer wrap;wrap.id=u"wrap"_s;wrap.sleevingId=tapeId;wrap.tapeOverlapPercent=20;
        wrap.extra[u"belowPrimarySleeve"]=true;wrap.sizing=ProtectionSizing::Manual;
        branch.protectionLayers={wrap};h.layoutSegments={branch};
        auto wire=testing::wire(u"wire"_s,PinRef{a.id,a.pins.front().id},PinRef{b.id,b.pins.front().id});
        wire.wireTypeId=u"fractional-fixture-od"_s;wire.gauge={18,GaugeSystem::Awg};h.wires={wire};
        doc.model()->reset(h);
        const auto &effective=doc.model()->library();
        const auto usage=calc::wiresBySegment(doc.model()->harness(),calc::LayoutGraph(doc.model()->harness()));
        const auto bundle=calc::bundleDiameter(doc.model()->harness(),effective,usage.value(branch.id));
        QCOMPARE(bundle.diameterMm,4.0);QVERIFY(bundle.estimatedWireIds.empty());
        const auto near=[](std::optional<double> value,double expected){return value&&std::abs(*value-expected)<1e-9;};
        auto stack=calc::evaluateProtection(branch,effective,bundle,10,true);
        QVERIFY(near(stack.primaryMinimumUnderlayMm,4.52));
        QVERIFY(near(stack.primaryMaximumUnderlayMm,5.04));
        QCOMPARE(stack.primaryFit,calc::SleevingFit::ShrinkTooLoose);
        QCOMPARE(calc::sleeveRecommendationIssue(stack,40,60),u"ASSIGNED SLEEVE OUTSIDE USABLE RANGE"_s);
        const auto rec=calc::recommendSleeving(effective,quarter->family,*stack.primaryMaximumUnderlayMm,10,stack.primaryMinimumUnderlayMm);
        QVERIFY(rec.sleeving);QCOMPARE(rec.sleeving->id,quarterId);
        QVERIFY(std::abs(rec.requiredInnerDiameterMm-5.544)<1e-9);
        QCOMPARE(calc::checkSleeving(*larger,5.04,10),calc::SleevingFit::Fits);
        QCOMPARE(calc::checkSleeving(*larger,4.52,10),calc::SleevingFit::ShrinkTooLoose);
        // Both nominal endpoints, not a duplicated peak, are required in
        // the older quantity/global geometry path as well (zero anchors).
        const auto global=calc::evaluateProtection(branch,effective,bundle,10);
        QVERIFY(near(global.primaryMinimumUnderlayMm,4.52)&&near(global.primaryMaximumUnderlayMm,5.04));

        SegmentPanel panel(&doc);panel.setSegment(branch.id);panel.show();
        auto *caption=named<QLabel>(panel,u"Sleeving recommendation"_s);
        auto *fit=named<QLabel>(panel,u"Assigned sleeve fit"_s);
        auto *size=named<QComboBox>(panel,u"Sleeving size"_s);
        QPushButton *use=nullptr;for(auto *b:panel.findChildren<QPushButton *>())if(b->text()==u"Use Recommended Size")use=b;
        QVERIFY(caption&&fit&&size&&use);
        QVERIFY2(caption->text().contains(u"5039274019"_s)&&!caption->text().contains(u"5039264026"_s),qPrintable(caption->text()));
        QVERIFY(caption->text().contains(formatLength(4.52,Units::Inches))&&caption->text().contains(formatLength(5.04,Units::Inches)));
        QVERIFY(caption->text().contains(formatLength(5.544,Units::Inches)));
        QVERIFY(fit->text().contains(u"RECOVERED ID TOO LARGE"_s));
        QCOMPARE(size->currentData().toString(),largerId);
        QVERIFY(use->isEnabled());QCOMPARE(doc.model()->find<LayoutSegment>(branch.id)->sleevingId,largerId);
        use->click();
        QCOMPARE(doc.model()->find<LayoutSegment>(branch.id)->sleevingId,quarterId);
        QCOMPARE(doc.model()->find<LayoutSegment>(branch.id)->protectionLayers.front(),wrap);
        QCOMPARE(size->currentData().toString(),quarterId);
        QVERIFY(caption->text().contains(u"RECOMMENDED SIZE ALREADY ASSIGNED"_s));
        doc.undoStack()->undo();QCOMPARE(doc.model()->find<LayoutSegment>(branch.id)->sleevingId,largerId);
        doc.undoStack()->redo();QCOMPARE(doc.model()->find<LayoutSegment>(branch.id)->sleevingId,quarterId);

        // The accepted quarter-inch tube carries both corrected endpoints
        // into the existing annular planning model, and thus label perimeter
        // and clear-cover end contact use the low, not the pass-over high.
        const auto accepted=*doc.model()->find<LayoutSegment>(branch.id);
        stack=calc::evaluateProtection(accepted,effective,bundle,10,true);
        QCOMPARE(stack.primaryFit,calc::SleevingFit::Fits);
        const auto nominal=[](double d){return std::sqrt(d*d+4*0.89*(3.18+0.89));};
        const auto od=calc::localProtectionDiameter(stack,40,60);
        QVERIFY(od.estimated&&near(od.minimumMm,nominal(4.52))&&near(od.maximumMm,nominal(5.04)));
        LayoutAccessory label;label.offsetMm=50;
        QJsonObject info{{u"constructionBasis"_s,stack.constructionBasis},{u"radialBuildMm"_s,0.2},
            {u"installationPath"_s,u"local-only"_s}};
        label.extra[u"labelSizing"]=info;
        const auto geometry=calc::labelGeometry(label,stack,10,20);
        QVERIFY(geometry.perimeterEstimated&&near(geometry.usablePerimeterMm,std::numbers::pi*nominal(4.52)));
        QVERIFY(near(geometry.endAContactMm,nominal(4.52))&&near(geometry.endBContactMm,nominal(4.52)));
        QVERIFY(near(geometry.installationMaximumMm,nominal(5.04)+0.4));

        // Replacing a tape overlap changes the saved construction basis.
        // No completed measurement is silently reused.
        auto changed=accepted;changed.protectionLayers.front().tapeOverlapPercent=50;
        const auto changedStack=calc::evaluateProtection(changed,effective,bundle,10,true);
        QVERIFY(!calc::constructionMeasurementsCurrent(info,changedStack));
        // Lock retains the intentionally selected, now-unsupported larger
        // identity, while displaying the proposal and disabling acceptance.
        changed=branch;changed.protectionLocked=true;
        doc.undoStack()->push(new UpdateEntityCommand<LayoutSegment>(doc.model(),changed,u"Fixture lock"_s));
        QCOMPARE(doc.model()->find<LayoutSegment>(branch.id)->sleevingId,largerId);
        QVERIFY(!use->isEnabled());
        QVERIFY(caption->text().contains(u"5039274019"_s)&&caption->text().contains(u"ASSIGNMENT LOCKED"_s));
        doc.undoStack()->undo();QCOMPARE(doc.model()->find<LayoutSegment>(branch.id)->sleevingId,quarterId);
    }


    void dr25NominalCatalogRows()
    {
        // The 1.20 records already contain the designation; no new pack or
        // migration is required. Exercise a persisted, fully installed library.
        const auto original = libraryStore::defaultLibrary();
        QString error;
        QVERIFY2(libraryStore::saveUserLibrary(original, &error), qPrintable(error));
        const auto loaded = libraryStore::loadUserLibrary(&error);
        QCOMPARE(loaded, original);
        LibraryDialog dialog(loaded);
        auto *page = dialog.findChild<CatalogPage *>();
        QVERIFY(page);
        auto *search = named<QLineEdit>(*page, u"Search parts and sources"_s);
        auto *table = named<QTableWidget>(*page, u"Catalog results"_s);
        auto *details = named<QTextBrowser>(*page, u"Catalog part details"_s);
        auto *tabs = dialog.findChild<QTabWidget *>(u"partsCategoryTabs"_s);
        QVERIFY(search && table && details && tabs);
        const QMap<QString, QString> expected{
            {u"5039324007"_s,u"1/8"_s}, {u"5039294018"_s,u"3/16"_s},
            {u"5039274019"_s,u"1/4"_s}, {u"5039264026"_s,u"3/8"_s},
            {u"5039304024"_s,u"1/2"_s}, {u"5039254029"_s,u"3/4"_s},
            {u"5039244037"_s,u"1"_s}, {u"5039234011"_s,u"1-1/2"_s},
            {u"5039314011"_s,u"2"_s}, {u"5039364006"_s,u"3"_s},
            {u"4017984001"_s,u"4"_s}};
        int heatTab = -1;
        for (int i = 0; i < tabs->count(); ++i)
            if (tabs->tabText(i) == u"Heat Shrink") heatTab = i;
        QVERIFY(heatTab >= 0);
        for (int tab : {0, heatTab}) {
            tabs->setCurrentIndex(tab);
            search->setText(u"DR-25"_s);
            QCOMPARE(table->rowCount(), 11);
            auto remaining = expected;
            for (int row = 0; row < table->rowCount(); ++row) {
                const auto pn = table->item(row, 2)->text();
                QVERIFY(remaining.contains(pn));
                QCOMPARE(table->item(row, 3)->text(),
                         remaining.take(pn) + u" in - DR-25"_s);
            }
            QVERIFY(remaining.isEmpty());
            // Every exact part number still finds the same record.
            for (auto it = expected.cbegin(); it != expected.cend(); ++it) {
                search->setText(it.key());
                QCOMPARE(table->rowCount(), 1);
                QCOMPARE(table->item(0, 2)->text(), it.key());
                QCOMPARE(table->item(0, 3)->text(), it.value() + u" in - DR-25"_s);
                table->selectRow(0);
                QVERIFY(details->toPlainText().contains(it.key()));
            }
        }
        search->setText(u"5039294018"_s);
        table->selectRow(0);
        QVERIFY(details->toPlainText().contains(u"DR-25-3/16-0-SP"_s));
        QCOMPARE(dialog.library(), original);
        QCOMPARE(libraryStore::loadUserLibrary(&error), original);
        QVERIFY(QFile::remove(libraryStore::userLibraryPath()));
    }

    void dr25ExpandedReviewAndLegacy()
    {
        auto raw=libraryStore::defaultLibrary();
        QSet<QString> expected{u"5039324007"_s,u"5039294018"_s,u"5039274019"_s,u"5039264026"_s,
            u"5039304024"_s,u"5039254029"_s,u"5039244037"_s,u"5039234011"_s,u"5039314011"_s,u"5039364006"_s,u"4017984001"_s};
        for(const auto &r:raw.catalogParts)if(r.value(u"family").toString()==u"RAYCHEM DR-25"){
            QVERIFY(expected.remove(r.value(u"partNumber").toString()));
            QVERIFY(r.value(u"expandedMm").toDouble()>r.value(u"recoveredMm").toDouble());
            QVERIFY(r.value(u"wallMm").toDouble()>0);
            QCOMPARE(r.value(u"verification").toString(),u"source-backed"_s);
        }
        QVERIFY(expected.isEmpty());
        struct Datum { const char *pn; double expanded, recovered, wall; };
        for(const auto &d:std::initializer_list<Datum>{
            {"5039324007",3.18,1.57,.76},{"5039294018",4.75,2.39,.83},
            {"5039274019",6.35,3.18,.89},{"5039264026",9.52,4.75,1.02},
            {"5039304024",12.7,6.35,1.21},{"5039254029",19.05,9.52,1.45},
            {"5039244037",25.4,12.7,1.78},{"5039234011",38.1,19.05,2.41},
            {"5039314011",50.8,25.4,2.79},{"5039364006",76.2,38.1,3.18},{"4017984001",101.6,50.8,3.55}}){
            const auto it=std::find_if(raw.catalogParts.begin(),raw.catalogParts.end(),[&](const auto &r){return r.value(u"partNumber").toString()==QString::fromLatin1(d.pn);});
            QVERIFY(it!=raw.catalogParts.end());QCOMPARE(it->value(u"expandedMm").toDouble(),d.expanded);
            QCOMPARE(it->value(u"recoveredMm").toDouble(),d.recovered);QCOMPARE(it->value(u"wallMm").toDouble(),d.wall);
            if(d.expanded!=6.35&&d.expanded!=9.52){QCOMPARE(it->value(u"serviceMinC").toDouble(),-75.0);QCOMPARE(it->value(u"serviceMaxC").toDouble(),150.0);QCOMPARE(it->value(u"installationC").toDouble(),175.0);QCOMPARE(it->value(u"purchaseUnit").toString(),u"reel"_s);}
        }
        QFile pack(libraryStore::bundledDr25ExpandedPath());QVERIFY(pack.open(QIODevice::ReadOnly));
        const auto nine=io::catalog::previewPack(pack.readAll(),{});
        QVERIFY2(nine.error.isEmpty(),qPrintable(nine.error));QCOMPARE(nine.rows.size(),size_t(9));
        Library old=raw;
        for(const auto &row:nine.rows)std::erase_if(old.catalogParts,[&](const auto &p){return catalogReference(p)==catalogReference(row.incoming);});
        QCOMPARE(old.catalogParts.size(),size_t(currentStockCount - 9));
        old.catalogVersions.removeAll(u"dr25-expanded-2026-12.1"_s);
        for(auto &r:old.catalogParts)if(r.value(u"partNumber").toString()==u"5039274019"){r[u"locked"]=true;r[u"notes"]=u"Preserve existing custom sleeve"_s;}
        QString err;QVERIFY(libraryStore::saveUserLibrary(old,&err));
        LibraryDialog dialog(libraryStore::loadUserLibrary(&err));QCOMPARE(dialog.library(),old);

        bool correct=false,applied=false;int phase=0;
        QTimer driver,deadline;deadline.setSingleShot(true);
        connect(&deadline,&QTimer::timeout,&dialog,[]{if(auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget()))d->reject();});
        connect(&driver,&QTimer::timeout,&dialog,[&]{
            if(auto *m=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){applied=m->text().contains(u"9 record(s) added, 0 changed"_s);m->accept();return;}
            auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
            auto *rows=named<QTableWidget>(*d,u"Import decisions"_s);auto *buttons=d->findChild<QDialogButtonBox *>();if(!rows||!buttons||phase>1)return;
            correct=rows->rowCount()==9;
            for(int i=0;i<rows->rowCount();++i)correct &= rows->item(i,0)->checkState()==Qt::Checked;
            ++phase;QTimer::singleShot(0,buttons->button(phase==1?QDialogButtonBox::Cancel:QDialogButtonBox::Apply),&QPushButton::click);
        });
        driver.start(10);deadline.start(20000);dialog.findChild<CatalogPage *>()->reviewMissingPacks({libraryStore::bundledDr25ExpandedPath()});QVERIFY(correct&&phase==1&&dialog.library()==old);
        dialog.findChild<CatalogPage *>()->reviewMissingPacks({libraryStore::bundledDr25ExpandedPath()});driver.stop();deadline.stop();QVERIFY(correct&&applied&&phase==2);
        QVERIFY(libraryStore::loadUserLibrary(&err)==old);
        dialog.accept();QVERIFY(libraryStore::saveUserLibrary(dialog.library(),&err));
        const auto updated=libraryStore::loadUserLibrary(&err);QCOMPARE(updated.catalogParts.size(),size_t(currentStockCount));
        for(const auto &r:old.catalogParts)QVERIFY(std::find(updated.catalogParts.begin(),updated.catalogParts.end(),r)!=updated.catalogParts.end());
        QVERIFY(QFile::remove(libraryStore::userLibraryPath()));

        // Only the documented old identity may be recovered, and only in a
        // referring project. Arbitrary missing IDs are not guessed.
        Document doc;doc.model()->setUserLibrary(raw);
        QVERIFY(!doc.model()->library().sleeving(u"seed-hs2-1-2"_s));
        Harness h;h.info.units=Units::Inches;h.settings.packingFactor=1;
        h.layoutNodes={testing::node(u"a"_s,LayoutNodeType::Branch,{}),testing::node(u"b"_s,LayoutNodeType::Branch,{})};
        auto branch=testing::segment(u"legacy"_s,u"a"_s,u"b"_s,254);
        branch.sleevingId=u"seed-hs2-1-2"_s;branch.protectionLocked=true;
        h.layoutNodes.push_back(testing::node(u"c"_s,LayoutNodeType::Branch,{}));
        auto missing=testing::segment(u"missing"_s,u"b"_s,u"c"_s,127);
        missing.sleevingId=u"unknown-customer-sleeve"_s;
        h.layoutSegments={branch,missing};
        QTemporaryDir temp;QVERIFY(temp.isValid());const auto path=temp.filePath(u"legacy.tbh"_s);
        QVERIFY(io::writeTbhFile(path,h,&err));QVERIFY(doc.open(path,&err));
        const auto *seed=doc.model()->library().sleeving(branch.sleevingId);
        QVERIFY(seed&&seed->approximate&&seed->family==u"Heat shrink 2:1");
        QCOMPARE(seed->innerDiameterMm,12.7);QCOMPARE(seed->recoveredDiameterMm,std::optional(6.35));
        QVERIFY(!seed->extra.contains(u"catalogRef"));
        QCOMPARE(*doc.model()->find<LayoutSegment>(branch.id),branch);
        QVERIFY(!doc.model()->userLibrary().sleeving(branch.sleevingId));
        QVERIFY(!doc.model()->library().sleeving(missing.sleevingId));
        const auto bomRows=bom::buildBom(doc.model()->harness(),doc.model()->library()).sleeving;
        bool generic=false,unresolved=false;
        for(const auto &line:bomRows){
            if(line.sleevingId==branch.sleevingId){generic=true;QVERIFY(line.known);QCOMPARE(line.family,u"Heat shrink 2:1"_s);QCOMPARE(line.lengthMm,254.0);}
            if(line.sleevingId==missing.sleevingId){unresolved=true;QVERIFY(!line.known);QCOMPARE(line.lengthMm,127.0);}
        }
        QVERIFY(generic&&unresolved);
        SegmentPanel panel(&doc);panel.setSegment(branch.id);panel.show();
        auto *family=named<QComboBox>(panel,u"Sleeving type"_s),*size=named<QComboBox>(panel,u"Sleeving size"_s);
        auto *fit=named<QLabel>(panel,u"Assigned sleeve fit"_s);
        QVERIFY(family&&size&&fit&&!family->isEnabled()&&fit->text().contains(u"LEGACY GENERIC"_s));
        panel.setSegment(missing.id);QVERIFY(family->isEnabled());
        QCOMPARE(size->currentData().toString(),missing.sleevingId);QVERIFY(fit->text().contains(u"MISSING ASSIGNED"_s));
        QString drFamily;QString exact;
        for(const auto &part:doc.model()->library().sleevings)if(part.sizeLabel==u"5039304024"){drFamily=part.family;exact=part.id;}
        QVERIFY(!exact.isEmpty());family->setCurrentIndex(family->findData(drFamily));emit family->activated(family->currentIndex());
        QCOMPARE(doc.model()->find<LayoutSegment>(missing.id)->sleevingId,missing.sleevingId);
        size->setCurrentIndex(size->findData(exact));emit size->activated(size->currentIndex());
        QCOMPARE(doc.model()->find<LayoutSegment>(missing.id)->sleevingId,exact);
        doc.undoStack()->undo();QCOMPARE(doc.model()->find<LayoutSegment>(missing.id)->sleevingId,missing.sleevingId);
        doc.undoStack()->redo();QCOMPARE(doc.model()->find<LayoutSegment>(missing.id)->sleevingId,exact);
        QVERIFY(doc.saveAs(temp.filePath(u"saved.tbh"_s),&err));Document reopened;
        QVERIFY(reopened.open(temp.filePath(u"saved.tbh"_s),&err));QCOMPARE(*reopened.model()->find<LayoutSegment>(branch.id),branch);
        QVERIFY(reopened.model()->library().sleeving(branch.sleevingId));
        QCOMPARE(reopened.model()->find<LayoutSegment>(missing.id)->sleevingId,exact);
        auto custom=raw;auto customSeed=*seed;customSeed.family=u"Owner's retained native sleeve"_s;custom.sleevings.push_back(customSeed);
        HarnessModel precedence;precedence.setUserLibrary(custom);precedence.reset(h);
        QCOMPARE(precedence.library().sleeving(branch.sleevingId)->family,customSeed.family);
    }

    void propertiesDockFullDr25Range()
    {
        auto library=libraryStore::defaultLibrary();addCatalogSelectorParts(library);
        const auto ref=[&](QStringView pn){for(const auto &r:library.catalogParts)if(r.value(u"partNumber").toString()==pn)return catalogReference(r);return QString();};
        const auto half=ref(u"5039304024"),threeQuarter=ref(u"5039254029"),one=ref(u"5039244037"),tape=ref(u"51036-00060-02");
        QVERIFY(!half.isEmpty()&&!threeQuarter.isEmpty()&&!one.isEmpty()&&!tape.isEmpty());
        constexpr double bare=10.414;
        WireType wt{u"synthetic-041"_s,u"Synthetic exact 0.41-inch circular bundle"_s,{{Gauge{18,GaugeSystem::Awg},bare}},false,{}};
        library.wireTypes.push_back(wt);
        Harness h;h.info.units=Units::Inches;h.settings.packingFactor=1;h.settings.sleevingDiameterMarginPercent=10;
        auto a=testing::connector(u"A"_s,1),b=testing::connector(u"B"_s,1);
        h.connectors={a,b};h.layoutNodes={testing::node(u"na"_s,LayoutNodeType::Connector,a.id),testing::node(u"nb"_s,LayoutNodeType::Connector,b.id)};
        h.layoutNodes[0].position=QPointF(20,100);h.layoutNodes[1].position=QPointF(420,100);
        auto branch=testing::segment(u"seg"_s,u"na"_s,u"nb"_s,254);branch.label=u"0.41 inch synthetic - select this branch"_s;
        h.layoutSegments={branch};
        auto wire=testing::wire(u"wire"_s,PinRef{a.id,a.pins.front().id},PinRef{b.id,b.pins.front().id});wire.wireTypeId=wt.id;wire.gauge={18,GaugeSystem::Awg};h.wires={wire};
        // Include catalog candidates as project snapshots so the test is independent of profile.
        h.library.catalogParts=library.catalogParts;h.library.wireTypes={wt};
        auto out=qEnvironmentVariable("TBH_CATALOG_SCREENSHOT_DIR");auto tag=qEnvironmentVariable("TBH_LABEL_DISPLAY_TAG", "native");
        QString err;if(!out.isEmpty()&&tag==u"native"){QVERIFY(QDir().mkpath(out));QVERIFY(io::writeTbhFile(QDir(out).filePath(u"CatalogReview120_DR25_Test.tbh"_s),h,&err));}
        Theme theme;MainWindow window(&theme);
        auto *doc=window.findChild<Document *>();auto *selection=window.findChild<SelectionModel *>();
        auto *dock=window.findChild<QDockWidget *>(u"propertiesDock"_s);
        auto *scroll=dock?qobject_cast<QScrollArea *>(dock->widget()):nullptr;
        auto *props=scroll?qobject_cast<PropertiesPanel *>(scroll->widget()):nullptr;
        QVERIFY(doc&&selection&&dock&&scroll&&props);
        doc->model()->setUserLibrary(library);doc->model()->reset(h);
        window.resize(1100,750);window.show();QVERIFY(QTest::qWaitForWindowExposed(&window));
        Selection selected;selected.layoutSegments.insert(branch.id);selection->setSelection(selected);
        auto *panel=qobject_cast<SegmentPanel *>(props->currentWidget());QVERIFY(panel);
        auto *family=named<QComboBox>(*panel,u"Sleeving type"_s);auto *size=named<QComboBox>(*panel,u"Sleeving size"_s);
        auto *caption=named<QLabel>(*panel,u"Sleeving recommendation"_s);auto *summary=named<QLabel>(*panel,u"Branch layer summary"_s);
        QPushButton *use=nullptr;for(auto *b:panel->findChildren<QPushButton *>())if(b->text()==u"Use Recommended Size")use=b;
        QVERIFY(family&&size&&caption&&summary&&use);
        const auto &effective=doc->model()->library();const auto drFamily=effective.sleeving(threeQuarter)->family;
        family->setCurrentIndex(family->findData(drFamily));emit family->activated(family->currentIndex());
        QVERIFY(caption->text().contains(u"5039254029"_s)&&use->isEnabled());
        QVERIFY(doc->model()->find<LayoutSegment>(branch.id)->sleevingId.isEmpty());
        use->click();QCOMPARE(doc->model()->find<LayoutSegment>(branch.id)->sleevingId,threeQuarter);
        branch=*doc->model()->find<LayoutSegment>(branch.id);
        const auto bundle=calc::bundleDiameter(h,effective,calc::wiresBySegment(h,calc::LayoutGraph(h)).value(branch.id));
        QVERIFY(std::abs(bundle.diameterMm-bare)<1e-9);
        auto stack=calc::evaluateProtection(branch,effective,bundle,10,true);
        QVERIFY(stack.primaryFit==calc::SleevingFit::Fits);
        QCOMPARE(calc::recommendSleeving(effective,drFamily,bare,10).sleeving->id,threeQuarter);
        const auto initial=calc::localProtectionDiameter(stack,40,60);
        QVERIFY(initial.estimated&&initial.minimumMm&&initial.maximumMm);
        ProtectionLayer wrap;wrap.id=u"tape"_s;wrap.sleevingId=tape;wrap.tapeOverlapPercent=80;wrap.extra[u"belowPrimarySleeve"]=true;
        branch.protectionLayers={wrap};
        doc->undoStack()->push(new UpdateEntityCommand<LayoutSegment>(doc->model(),branch,u"Test construction change"_s));
        QCOMPARE(doc->model()->find<LayoutSegment>(branch.id)->sleevingId,threeQuarter);
        QVERIFY(caption->text().contains(u"5039244037"_s)&&use->isEnabled());
        QVERIFY(summary->text().contains(u"tesa"_s,Qt::CaseInsensitive)&&summary->text().contains(u"51036-00060-02"_s)&&!summary->text().contains(tape));
        use->click();QCOMPARE(doc->model()->find<LayoutSegment>(branch.id)->sleevingId,one);
        const auto accepted=*doc->model()->find<LayoutSegment>(branch.id);
        stack=calc::evaluateProtection(accepted,effective,bundle,10,true);
        QVERIFY(stack.primaryMinimumUnderlayMm&&stack.primaryMaximumUnderlayMm);
        QVERIFY(*stack.primaryMinimumUnderlayMm>bare&&*stack.primaryMaximumUnderlayMm>=*stack.primaryMinimumUnderlayMm);
        LayoutAccessory label;label.offsetMm=50;
        const auto geometry=calc::labelGeometry(label,stack,10,20);
        QVERIFY(geometry.substrate.estimated&&geometry.substrate.minimumMm&&geometry.substrate.maximumMm);
        QVERIFY(*geometry.substrate.minimumMm>*initial.minimumMm);
        QVERIFY(!geometry.installationMaximumMm); // no marker build/path measurement
        QVERIFY(!calc::recommendedClearCover(effective,geometry,{},20));
        const auto *marker=catalogPartByReference(effective,ref(u"18057"));QVERIFY(marker);
        QVERIFY(calc::markerDiameterCheck(*marker,geometry).state!=calc::LabelFitState::Fits);
        doc->undoStack()->undo();QCOMPARE(doc->model()->find<LayoutSegment>(branch.id)->sleevingId,threeQuarter);
        doc->undoStack()->redo();QCOMPARE(doc->model()->find<LayoutSegment>(branch.id)->sleevingId,one);
        // Real dock, actual current page and scrollbar: horizontal overflow must
        // not be hidden. Exercise resizing, including long manufacturer text.
        auto longLayer=accepted;ProtectionLayer lace;lace.id=u"lace"_s;
        lace.extra[u"installedLacingMaterial"]=u"Representative long manufacturer and extra long installed lacing description for the constrained Properties panel"_s;
        lace.extra[u"installedLacingPeakBuildMm"]=0.4;lace.extra[u"installedLacingBuildBasis"]=u"Synthetic allowance"_s;
        longLayer.protectionLayers.push_back(lace);
        doc->undoStack()->push(new UpdateEntityCommand<LayoutSegment>(doc->model(),longLayer,u"Test long layer"_s));
        for(int width:{540,360,420,360}){
            window.resizeDocks({dock},{width},Qt::Horizontal);QTest::qWait(70);
            qInfo()<<"Properties dock"<<tag<<"platform"<<QApplication::platformName()<<"screen"<<window.screen()->geometry().size()
                   <<"DPR"<<window.devicePixelRatioF()<<"requested"<<width<<"dock"<<dock->width()<<"viewport"<<scroll->viewport()->width()
                   <<"horizontal maximum"<<scroll->horizontalScrollBar()->maximum();
            QCOMPARE(scroll->horizontalScrollBar()->maximum(),0);
            for(auto *widget:panel->findChildren<QWidget *>()){
                if(!widget->isVisibleTo(panel)||!(qobject_cast<QLabel *>(widget)||qobject_cast<QPushButton *>(widget)||qobject_cast<QComboBox *>(widget)||qobject_cast<QLineEdit *>(widget)))continue;
                const auto left=widget->mapTo(scroll->viewport(),QPoint(0,0)).x();
                QVERIFY2(left>=0&&left+widget->width()<=scroll->viewport()->width()+1,qPrintable(widget->accessibleName()));
                if(auto *lab=qobject_cast<QLabel *>(widget);lab&&lab->wordWrap())
                    QVERIFY2(lab->height()>=lab->heightForWidth(lab->width()),qPrintable(lab->text()));
                if(auto *button=qobject_cast<QPushButton *>(widget))
                    QVERIFY2(button->width()>=button->minimumSizeHint().width(),qPrintable(button->text()));
            }
            if(!out.isEmpty()&&width==360)QVERIFY(dock->grab().save(QDir(out).filePath(u"properties-1.20-%1.png"_s.arg(tag))));
        }
        // No close prompt; tests use a disposable profile.
        doc->undoStack()->setClean();
    }

    void labelMaterialSearchAndConnectorGap()
    {
        auto library=libraryStore::defaultLibrary();
        const auto ref=[&](QStringView number){
            for(const auto &r:library.catalogParts)if(r.value(u"partNumber").toString()==number)return catalogReference(r);
            return QString();
        };
        const auto markerRef=ref(u"18057"),coverRef=ref(u"NB16104001");
        QVERIFY(!markerRef.isEmpty()&&!coverRef.isEmpty());
        // Check external-schema round trip and the ten exact color/width records.
        Library materials;
        for(const auto &r:library.catalogParts)if(r.value(u"packVersion").toString()==u"label-materials-2026-12.1")materials.catalogParts.push_back(r);
        QCOMPARE(materials.catalogParts.size(),size_t(14));
        auto imported=io::catalog::apply({},io::catalog::previewCsv(io::catalog::exportCsv(materials),{}));
        QCOMPARE(imported.catalogParts,materials.catalogParts);
        for(const auto &r:materials.catalogParts){
            if(r.value(u"manufacturer").toString()==u"DYMO"){
                QVERIFY(r.value(u"widthMm").isDouble()&&!r.contains(u"expandedMm")&&!r.contains(u"wallMm"));
                if(r.value(u"widthMm").toDouble()==24)QVERIFY(!r.contains(u"applicationMinMm")&&!r.contains(u"applicationMaxMm"));
            }
        }
        Document doc;doc.model()->setUserLibrary(library);Harness h;
        auto a=testing::connector(u"A"_s,1),b=testing::connector(u"B"_s,1);
        h.info.units=Units::Millimeters;h.connectors={a,b};
        h.layoutNodes={testing::node(u"na"_s,LayoutNodeType::Connector,a.id),testing::node(u"nb"_s,LayoutNodeType::Connector,b.id)};
        h.layoutSegments={testing::segment(u"seg"_s,u"na"_s,u"nb"_s,200)};
        h.layoutSegments.front().sleevingId=ref(u"5039264026");
        doc.model()->reset(h);
        SegmentPanel panel(&doc);panel.setSegment(u"seg"_s);panel.resize(500,650);panel.show();QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto *add=named<QPushButton>(panel,u"Add Label"_s);QVERIFY(add);
        bool checked=false;
        QTimer::singleShot(0,&panel,[&]{
            auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
            auto *stock=named<QComboBox>(*d,u"Label Type"_s),*cover=named<QComboBox>(*d,u"Clear heat-shrink part"_s);
            auto *from=named<QComboBox>(*d,u"From connector"_s),*source=named<QComboBox>(*d,u"Printed length source"_s);
            auto *text=named<LabelTextEdit>(*d,u"Label text"_s);auto *warning=named<QLabel>(*d,u"Label sizing validation"_s);
            auto *gap=named<QLineEdit>(*d,u"Distance"_s),*printed=named<QLineEdit>(*d,u"Printed text length"_s);
            auto *buttons=d->findChild<QDialogButtonBox *>();auto *ok=buttons?buttons->button(QDialogButtonBox::Ok):nullptr;
            auto *stockQuery=named<QLineEdit>(*d,u"Search Label Type"_s),*coverQuery=named<QLineEdit>(*d,u"Search Protection layer"_s);
            if(!stock||!cover||stock->isEditable()||cover->isEditable()||!stockQuery||!coverQuery||!from||!source||!text||!warning||!gap||!printed||!ok){d->reject();return;}
            QTest::qWait(30);
            bool valid=true;
            const auto check=[&](bool yes,const char *why){if(!yes){valid=false;qWarning()<<"CR115"<<why<<warning->text();}};
            auto *tabs=d->findChild<QTabWidget *>();
            const auto search=[&](QComboBox *combo,const QString &query,const QString &wanted,bool select){
                auto *line=combo==stock?stockQuery:coverQuery;auto *c=line->findChild<QCompleter *>();if(!c||!line->text().isEmpty())return false;
                QTest::mouseClick(line,Qt::LeftButton,Qt::NoModifier,line->rect().center());QTest::keyClicks(line,query);QCoreApplication::processEvents();
                if(line->text()!=query)return false;
                QModelIndex index;for(int i=0;i<c->completionModel()->rowCount();++i){
                    const auto at=c->completionModel()->index(i,0);if(at.data(Qt::UserRole).toString()==wanted)index=at;
                }
                if(!index.isValid()){c->popup()->hide();return false;}
                if(select){
                    auto *popup=c->popup();
                    if(!popup->isVisible())return false;
                    // The popup model is the actual completion model. Use
                    // its visual row, not a combo index or direct signal.
                    popup->scrollTo(index);QCoreApplication::processEvents();
                    const auto rect=popup->visualRect(index);
                    if(rect.isEmpty())return false;
                    QTest::mouseClick(popup->viewport(),Qt::LeftButton,Qt::NoModifier,rect.center());
                    QCoreApplication::processEvents();
                    if(combo->currentData().toString()!=wanted)qWarning()<<"Material selection result"<<combo->currentData()<<combo->currentText()<<wanted;
                    return combo->currentData().toString()==wanted;
                }
                QTest::keyClick(line,Qt::Key_Escape);QCoreApplication::processEvents();return line->text().isEmpty();
            };
            check(stockQuery->text().isEmpty()&&coverQuery->text().isEmpty()&&stock->currentText().contains(u"None"_s),"first-open queries genuinely blank; None separate");
            QTest::mouseClick(stockQuery,Qt::LeftButton);QTest::keyClicks(stockQuery,u"das"_s);
            check(stockQuery->text()==u"das"&&stock->currentData().toString()==u"@none","first-open customer mouse typing");
            QTest::keyClick(stockQuery,Qt::Key_Escape);QCoreApplication::processEvents();
            text->setPlainText(u"FAN"_s);
            auto *browseStock=named<QPushButton>(*d,u"Browse label stock catalog"_s);
            auto *browseCover=named<QPushButton>(*d,u"Browse clear protection catalog"_s);
            const auto browseBadge=[&](QPushButton *button,const QString &pickerName,const QString &expected,const QString &reason){
                bool correct=false;if(!button)return false;
                QTimer::singleShot(0,d,[&]{
                    auto *pd=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!pd)return;
                    auto *picker=named<CatalogPicker>(*pd,pickerName);
                    if(picker){
                        auto *list=results(*picker);QStringList tagged;
                        for(int i=0;list&&i<list->count();++i)if(list->item(i)->text().contains(u"(Recommended)"_s))tagged<<list->item(i)->data(Qt::UserRole).toString();
                        bool explains=reason.isEmpty();
                        for(auto *label:pd->findChildren<QLabel *>())if(label->text().contains(reason))explains=true;
                        correct=explains&&(expected.isEmpty()?tagged.isEmpty():tagged==QStringList{expected});
                    }
                    pd->reject();
                });button->click();return correct;
            };
            check(browseBadge(browseStock,u"Label stock choices"_s,{},u"MISSING COMPLETED SLEEVE OD DATA"_s),"missing geometry Browse explains and no arbitrary badge");
            check(browseBadge(browseCover,u"Clear protection choices"_s,{},u"SELECT/REVIEW LABEL SIZE"_s),"missing clear geometry Browse explains");
            // Tab from the enabled cover-length mode; disabled Manual is skipped.
            auto *coverMode=named<QComboBox>(*d,u"Cover length mode"_s);
            if(coverMode){
                d->activateWindow();coverMode->setFocus(Qt::TabFocusReason);QCoreApplication::processEvents();
                QTest::keyClick(coverMode,Qt::Key_Tab);QCoreApplication::processEvents();
                check(d->focusWidget()==stockQuery||stockQuery->hasFocus(),"Tab reaches label search");
                QTest::keyClicks(stockQuery,u"das"_s);
                check(stockQuery->text()==u"das"&&stock->currentData().toString()==u"@none","customer first typing does not append None");
                QTest::keyClick(stockQuery,Qt::Key_Escape);QCoreApplication::processEvents();
                check(stockQuery->text().isEmpty(),"Escape clears unmatched query");
            }else valid=false;
            for(const auto &q:{u"clear"_s,u"375"_s,u"RT375"_s,u"RT-375"_s,u"Raychem"_s,u"3/8"_s,u"RT375 3/8"_s,u"SH RT-375"_s})
                check(search(cover,q,coverRef,false),"eligible direct cover alias");
            check(search(cover,u"RNF"_s,ref(u"ES97544001"),false),"RNF family");
            check(search(cover,u"1/4"_s,ref(u"NB15964001"),false)&&search(cover,u"1/2"_s,ref(u"NB15944001"),false),"fraction sizes");
            for(const auto &q:{u"DYMO"_s,u"white"_s,u"18057"_s})check(search(stock,q,markerRef,false),"DYMO white search");
            check(search(stock,u"yellow"_s,ref(u"18058"),false),"DYMO yellow distinct");
            auto *points=named<QDoubleSpinBox>(*d,u"Size (pt)"_s);
            check(stock->palette().color(QPalette::ButtonText)==stock->palette().color(QPalette::Disabled,QPalette::ButtonText)
                &&cover->palette().color(QPalette::ButtonText)==cover->palette().color(QPalette::Disabled,QPalette::ButtonText)
                &&stock->isEnabled()&&cover->isEnabled()&&browseStock&&browseStock->isEnabled(),"muted but enabled None");
            if(browseStock&&points){
                // Browse and confirm the actual exact 18058 record, then use
                // desktop points, not a native printer size.
                bool chosen=false;
                QTimer::singleShot(0,d,[&]{
                    auto *pd=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!pd)return;
                    auto *picker=named<CatalogPicker>(*pd,u"Label stock choices"_s);
                    auto *box=pd->findChild<QDialogButtonBox *>();
                    if(picker)if(auto *query=named<QLineEdit>(*picker,u"Search catalog choices"_s))query->setText(u"18058"_s);
                    if(picker&&box&&selectChoice(*picker,ref(u"18058"))){chosen=true;box->button(QDialogButtonBox::Ok)->click();}else pd->reject();
                });
                browseStock->click();
                text->setPlainText(u"ENGINE SPEED\nSIGNAL\nRETURN"_s);points->setValue(43);
                check(chosen&&stock->currentData().toString()==ref(u"18058")
                    &&warning->text().contains(u"ESTIMATED: TEXT EXCEEDS THE PRINTABLE HEIGHT"_s),"selected 18058 43-point three-line estimated print warning");
                check(stock->palette().color(QPalette::ButtonText)==d->palette().color(QPalette::ButtonText),"assigned normal contrast");
                points->setValue(12);
                // Tab from the preceding Browse button into the cover editor.
                d->activateWindow();browseStock->setFocus(Qt::TabFocusReason);QCoreApplication::processEvents();
                QTest::keyClick(browseStock,Qt::Key_Tab);QCoreApplication::processEvents();
                // Offscreen platforms may not report global active focus;
                // the dialog's remembered focus widget is the tab target.
                check(d->focusWidget()==coverQuery||coverQuery->hasFocus(),"Tab reaches protection field");
                QTest::keyClicks(coverQuery,u"RT375"_s);
                check(coverQuery->text()==u"RT375"&&cover->currentData().toString().isEmpty(),"Tab first typing clean and unassigned");
                QTest::keyClick(coverQuery,Qt::Key_Escape);QCoreApplication::processEvents();
                check(cover->currentText().contains(u"None"_s)&&coverQuery->text().isEmpty(),"Escape restores blank query and no cover");
            }else valid=false;
            check(search(stock,u"18057"_s,markerRef,true),"exact material popup selection");
            check(stockQuery->text().isEmpty()&&stock->currentData().toString()==markerRef,"explicit autocomplete selection resets only query");
            QTest::mouseClick(stockQuery,Qt::LeftButton);
            QApplication::clipboard()->setText(u"yellow"_s);QTest::keyClick(stockQuery,Qt::Key_V,Qt::ControlModifier);QCoreApplication::processEvents();
            check(stockQuery->text()==u"yellow"&&stock->currentData().toString()==markerRef,"paste starts blank and retains assignment");
            QTest::keyClick(stockQuery,Qt::Key_Escape);QCoreApplication::processEvents();
            check(stockQuery->text().isEmpty()&&stock->currentData().toString()==markerRef,"live popup Escape retains assignment");
            QTest::mouseClick(stockQuery,Qt::LeftButton);QTest::keyClicks(stockQuery,u"18058"_s);
            for(int i=0;i<5;++i)QTest::keyClick(stockQuery,Qt::Key_Backspace);
            check(stockQuery->text().isEmpty()&&stock->currentData().toString()==markerRef,"clearing query does not clear assignment");
            QTest::keyClicks(stockQuery,u"DYMO"_s);
            QTest::mouseClick(gap,Qt::LeftButton);QCoreApplication::processEvents();
            check(stock->currentData().toString()==markerRef,"abandoning query retains assignment");
            // Return to the query if the platform kept the completion popup open.
            if(!stockQuery->text().isEmpty()){QTest::keyClick(stockQuery,Qt::Key_Escape);QCoreApplication::processEvents();}


            check(cover->currentData().toString().isEmpty(),"typing cover queries does not assign");
            check(search(cover,u"NB16104001"_s,coverRef,true),"exact cover popup selection");
            cover->setCurrentIndex(cover->findData(QString()));emit cover->activated(cover->currentIndex());
            text->setPlainText(u"ABC\nD"_s);source->setCurrentIndex(1);printed->setText(u"8"_s);
            from->setCurrentIndex(1);gap->setText(u"20"_s);
            const auto put=[&](QString caption,QString value){auto *edit=named<QLineEdit>(*d,caption);if(!edit){valid=false;return;}edit->setText(value);};
            put(u"Measured uniform round substrate OD beneath marker"_s,u"6.35"_s);
            put(u"Measured pre-recovery printed height"_s,u"145.873724"_s);
            put(u"Measured installed text height"_s,u"145.873724"_s);
            check(!ok->isEnabled()&&warning->text().contains(u"THE HARNESS DOES NOT HAVE ENOUGH CIRCUMFERENCE"_s)&&
                warning->text().contains(u"TEXT EXCEEDS THE PRINTABLE HEIGHT"_s),"independent confirmed print and installed failure with None");
            put(u"Measured installed text height"_s,QString());
            check(warning->text().contains(u"TEXT EXCEEDS THE PRINTABLE HEIGHT"_s)&&!warning->text().contains(u"THE HARNESS DOES NOT HAVE ENOUGH CIRCUMFERENCE"_s),"unknown transform doesn't hide print failure");
            put(u"Measured pre-recovery printed height"_s,u"3"_s);put(u"Measured installed text height"_s,u"3"_s);
            put(u"Maximum radial label build including overlap"_s,u"0.25"_s);
            put(u"Measured maximum OD over label"_s,u"6.85"_s);
            put(u"Measured minimum OD at cover end A"_s,u"6.35"_s);put(u"Measured minimum OD at cover end B"_s,u"6.35"_s);
            put(u"Maximum OD tube must pass"_s,u"7.2"_s);
            put(u"Documented diametrical slide allowance"_s,u"0.2"_s);put(u"Documented diametrical grip allowance"_s,u"0.2"_s);
            put(u"Expected service temperature"_s,u"25"_s);
            for(auto *c:d->findChildren<QCheckBox *>())if(c->text().startsWith(u"Installation process reviewed"_s))c->setChecked(true);
            printed->setText(u"12"_s);check(gap->text()==u"20"_s,"fixed nearest-edge gap after length change");
            auto *recommend=named<QLabel>(*d,u"Recommended clear protection"_s);
            auto *use=named<QPushButton>(*d,u"Use recommended clear protection"_s);
            check(recommend&&recommend->text().contains(u"NB16104001"_s)&&use&&use->isEnabled(),"3/8 chosen by guaranteed sizing window");
            const auto checkBadge=[&](QComboBox *combo,QLineEdit *query,const QString &id,const QString &pn){
                int badges=0;for(int i=0;i<combo->count();++i)if(combo->itemText(i).contains(u"(Recommended)"_s)){++badges;if(combo->itemData(i).toString()!=id)return false;}
                if(badges!=1||!query->text().isEmpty())return false;
                QTest::mouseClick(query,Qt::LeftButton);QTest::keyClicks(query,pn);QCoreApplication::processEvents();
                auto *completer=query->findChild<QCompleter *>();if(!completer)return false;
                auto *model=completer->completionModel();bool annotated=false;
                for(int i=0;i<model->rowCount();++i){const auto row=model->index(i,0);if(row.data(Qt::UserRole).toString()==id&&row.data().toString().contains(u"(Recommended)"_s))annotated=true;}
                QTest::keyClick(query,Qt::Key_Escape);QCoreApplication::processEvents();
                return annotated&&query->text().isEmpty();
            };
            if(tabs)tabs->setCurrentIndex(0);
            check(checkBadge(stock,stockQuery,markerRef,u"18057"_s)&&browseBadge(browseStock,u"Label stock choices"_s,markerRef,u"print/installed fit review"_s),"same qualified label ID in dropdown, autocomplete and Browse");
            check(checkBadge(cover,coverQuery,coverRef,u"NB16104001"_s)&&browseBadge(browseCover,u"Clear protection choices"_s,coverRef,u"NB16104001"_s),"same qualified cover ID in dropdown, autocomplete and Browse");
            check(stock->currentData().toString()==markerRef&&cover->currentData().toString().isEmpty(),"search and canceled Browse retain assignment");

            if(use&&use->isEnabled())use->click();
            check(cover->currentData().toString()==coverRef&&ok->isEnabled(),"explicit recommended cover");
            check(doc.model()->harness().accessories.empty(),"draft only");
            if(!valid||!ok->isEnabled()){d->reject();return;}
            if(tabs)tabs->setCurrentIndex(0);
            QTimer::singleShot(0,d,[]{if(auto *msg=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){
                if(auto *apply=msg->findChild<QPushButton *>(u"applyLabelSettings"_s))apply->click();else msg->reject();
            }});ok->click();checked=true;
            if(d->isVisible())d->reject();
        });
        add->click();QVERIFY(checked);QCOMPARE(doc.model()->harness().accessories.size(),size_t(1));
        auto label=doc.model()->harness().accessories.front();
        QCOMPARE(label.partNumber,u"18057"_s);QCOMPARE(label.coverSleevingId,coverRef);
        const auto anchor=calc::storedLabelAnchor(label);QVERIFY(anchor);QCOMPARE(anchor->gapMm,20.0);
        QCOMPARE(label.offsetMm,anchor->fromNodeB?172.5:27.5);
        QCOMPARE(doc.undoStack()->count(),1);doc.undoStack()->undo();QVERIFY(doc.model()->harness().accessories.empty());
        doc.undoStack()->redo();QCOMPARE(doc.model()->harness().accessories.front(),label);
        QTemporaryDir temp;QVERIFY(temp.isValid());QString error;auto path=temp.filePath(u"label-fit.tbh"_s);
        QVERIFY2(doc.saveAs(path,&error),qPrintable(error));Document reopened;QVERIFY2(reopened.open(path,&error),qPrintable(error));
        QCOMPARE(reopened.model()->harness().accessories.front(),label);
        QCOMPARE(calc::labelCoverCutLength(label,reopened.model()->library()),label.coverLengthMm/0.9);
    }

    void projectUnitsLacingClearFixture()
    {
        auto library=libraryStore::defaultLibrary();
        QFile pack(u":/catalog/updates/lacing-materials-2026-12.json"_s);
        QVERIFY(pack.open(QIODevice::ReadOnly));const auto preview=io::catalog::previewPack(pack.readAll(),library);
        QVERIFY2(preview.error.isEmpty(),qPrintable(preview.error));QCOMPARE(preview.rows.size(),size_t(1));
        library=io::catalog::apply(library,preview);addCatalogSelectorParts(library);
        const auto ref=[&](QStringView pn){for(const auto &r:library.catalogParts)
            if(r.value(u"partNumber").toString()==pn)return catalogReference(r);return QString();};
        const auto lace=ref(u"805060B"),tape=ref(u"51036-00060-02"),sleeve=ref(u"5039274019"),
            marker=ref(u"18057"),cover=ref(u"NB16104001");
        QVERIFY(!lace.isEmpty()&&!tape.isEmpty()&&!sleeve.isEmpty()&&!marker.isEmpty()&&!cover.isEmpty());
        const WireType wt{u"synthetic-lacing-clear-od"_s,u"Synthetic 4 mm circular bundle"_s,
            {{Gauge{18,GaugeSystem::Awg},4.0}},false,{}};
        library.wireTypes.push_back(wt);
        Harness h;h.info.units=Units::Millimeters;h.info.name=u"Lacing clear test"_s;
        h.info.description=u"Synthetic local geometry and installation inputs only."_s;
        h.settings.packingFactor=1;h.settings.sleevingDiameterMarginPercent=10;
        auto a=testing::connector(u"A"_s,1),b=testing::connector(u"B"_s,1);
        h.connectors={a,b};h.layoutNodes={testing::node(u"na"_s,LayoutNodeType::Connector,a.id),testing::node(u"nb"_s,LayoutNodeType::Connector,b.id)};
        h.layoutNodes[0].position={20,100};h.layoutNodes[1].position={620,100};
        auto branch=testing::segment(u"seg"_s,u"na"_s,u"nb"_s,200);branch.label=u"Lacing clear branch"_s;branch.sleevingId=sleeve;
        ProtectionLayer wrap;wrap.id=u"wrap"_s;wrap.sleevingId=tape;wrap.tapeOverlapPercent=0;branch.protectionLayers.push_back(wrap);
        ProtectionLayer manual;manual.id=u"lace"_s;manual.offsetMm=50;manual.lengthMm=60;
        manual.extra[u"installedLacingMaterial"]=u"Legacy manual 01561651"_s;branch.protectionLayers.push_back(manual);
        h.layoutSegments={branch};
        auto wire=testing::wire(u"wire"_s,PinRef{a.id,a.pins.front().id},PinRef{b.id,b.pins.front().id});
        wire.wireTypeId=wt.id;wire.gauge={18,GaugeSystem::Awg};h.wires={wire};
        LayoutAccessory label;label.id=u"label"_s;label.kind=AccessoryKind::Label;label.segmentId=branch.id;label.offsetMm=80;
        label.text=u"ABC\nD"_s;label.partNumber=u"18057"_s;label.extra[u"catalogRef"]=marker;
        calc::LabelSizingState ls;ls.printedMm=12;const auto lengths=calc::calculateLabelSizing(ls,{},nullptr,nullptr,false);QVERIFY(lengths);
        calc::storeLabelSizing(label,ls,*lengths);
        auto info=label.extra.value(u"labelSizing").toObject();
        info[u"legendText"]=label.text;info[u"fontFamily"]=u"Arial"_s;info[u"fontPointSize"]=12;
        info[u"printedSource"]=u"measured"_s;info[u"manualLegendMm"]=12;info[u"printWidthMm"]=12;
        label.extra[u"labelSizing"]=info;h.accessories={label};
        h.library.catalogParts=library.catalogParts;h.library.wireTypes={wt};
        QTemporaryDir temp;QVERIFY(temp.isValid());const auto out=qEnvironmentVariable("TBH_LACING_CLEAR_SCREENSHOT_DIR");
        const auto folder=out.isEmpty()?temp.path():out;QVERIFY(QDir().mkpath(folder));
        const auto missing=QDir(folder).filePath(u"Lacing_Clear_Missing.tbh"_s),ready=QDir(folder).filePath(u"Lacing_Clear_Ready.tbh"_s);
        QString error;QVERIFY2(io::writeTbhFile(missing,h,&error),qPrintable(error));
        Theme theme;MainWindow window(&theme);QVERIFY(window.openFile(missing));
        auto *doc=window.findChild<Document *>();auto *sel=window.findChild<SelectionModel *>();auto *layout=window.findChild<LayoutEditor *>();
        auto *props=window.findChild<PropertiesPanel *>();QVERIFY(doc&&sel&&layout&&props);
        for(auto *tabs:window.findChildren<QTabWidget *>())if(tabs->indexOf(layout)>=0)tabs->setCurrentWidget(layout);
        window.showMaximized();window.raise();window.activateWindow();QVERIFY(QTest::qWaitForWindowExposed(&window));
        const auto capture=[&](QWidget *w,const QString &file){if(out.isEmpty())return true;QTest::qWait(25);return w->grab().save(QDir(out).filePath(file));};
        const auto sceneCapture=[&](const QString &file){
            if(out.isEmpty())return true;
            QRectF bounds;for(auto *item:layout->view()->scene()->items())
                if(item->type()==LayoutSegmentItemType||item->type()==LayoutNodeItemType||item->type()==LayoutAccessoryItemType)bounds|=item->sceneBoundingRect();
            QImage image(1200,400,QImage::Format_ARGB32_Premultiplied);image.fill(window.palette().color(QPalette::Base));
            QPainter painter(&image);painter.setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing);
            layout->view()->scene()->render(&painter,QRectF(0,0,1200,400),bounds.adjusted(-35,-35,35,35),Qt::KeepAspectRatio);
            painter.end();return image.save(QDir(out).filePath(file));
        };
        const auto current=[&]{return *doc->model()->find<LayoutSegment>(branch.id);};
        const auto selectBranch=[&]{Selection s;s.layoutSegments.insert(branch.id);sel->setSelection(s);};
        const auto selectLabel=[&]{Selection s;s.accessories.insert(label.id);sel->setSelection(s);};
        const auto button=[&](QStringView prefix)->QPushButton *{
            for(auto *b:props->currentWidget()->findChildren<QPushButton *>())if(b->text().startsWith(prefix))return b;return nullptr;
        };
        selectBranch();QVERIFY(sceneCapture(u"lacing-clear-branch.png"_s));
        // Missing case: normal label edit, each independent input visible,
        // Browse carries the same list and Fit details button navigates.
        bool missingOk=false;selectLabel();auto *edit=button(u"Size Label / Clear Cover");QVERIFY(edit);
        QTimer::singleShot(0,&window,[&]{
            auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
            auto *rec=named<QLabel>(*d,u"Recommended clear protection"_s);
            auto *use=named<QPushButton>(*d,u"Use recommended clear protection"_s);
            auto *review=named<QPushButton>(*d,u"Review clear cover inputs"_s);
            auto *browse=named<QPushButton>(*d,u"Browse clear protection catalog"_s);
            auto *tabs=d->findChild<QTabWidget *>();
            if(!rec||!use||!review||!browse||!tabs){d->reject();return;}
            auto *scroll=qobject_cast<QScrollArea *>(tabs->widget(0));if(scroll)scroll->ensureWidgetVisible(rec);
            const auto lines=rec->text();qInfo()<<"Missing clear"<<lines;
            const bool list=lines.contains(u"MEASURED MAXIMUM OD OVER LABEL OR MAXIMUM RADIAL LABEL BUILD INCLUDING OVERLAP")
                &&lines.contains(u"DOCUMENTED DIAMETRICAL SLIDE ALLOWANCE")&&lines.contains(u"DOCUMENTED DIAMETRICAL GRIP ALLOWANCE")
                &&lines.count(QChar(0x2022))>=5;
            const bool visible=list&&!use->isEnabled()&&review->isVisible()&&capture(d,u"clear-missing.png"_s);
            if(scroll)scroll->ensureWidgetVisible(browse);
            bool browseList=false;
            QTimer::singleShot(0,d,[&]{
                auto *pd=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!pd)return;
                for(auto *label:pd->findChildren<QLabel *>())
                    if(label->text().contains(u"DOCUMENTED DIAMETRICAL SLIDE ALLOWANCE")
                       &&label->text().contains(u"DOCUMENTED DIAMETRICAL GRIP ALLOWANCE"))browseList=label->text().count(QChar(0x2022))>=5;
                browseList &= capture(pd,u"clear-missing-browse.png"_s);pd->reject();
            });
            browse->click();
            review->click();missingOk=visible&&browseList&&tabs->currentIndex()==1&&capture(d,u"clear-fit-details.png"_s);
            d->reject();
        });
        edit->click();QVERIFY(missingOk);
        // Exercise actual Add and Edit, maker & exact PN search, no assumed
        // peak, legacy identity remains editable, then save the selected
        // catalog identity on the existing local interval.
        selectBranch();
        const auto lacingDialog=[&](bool adding,bool supplyPeak){
            auto *manage=button(u"Manage Layers");if(!manage)return false;
            bool success=false;
            QTimer::singleShot(0,&window,[&]{
                auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
                auto *table=d->findChild<QTableWidget *>();QPushButton *action=nullptr;
                for(auto *b:d->findChildren<QPushButton *>())if(b->text()==(adding?u"Add Installed Lacing"_s:u"Edit"_s))action=b;
                if(!table||!action){d->reject();return;}
                if(!adding)table->selectRow(3);
                bool selected=false;
                QTimer::singleShot(0,d,[&]{
                    auto *ld=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!ld)return;
                    auto *mat=named<QLineEdit>(*ld,u"Installed lacing material"_s);auto *peak=named<QLineEdit>(*ld,u"Lacing peak diametrical build"_s);
                    auto *basis=named<QLineEdit>(*ld,u"Lacing build basis"_s);auto *browse=named<QPushButton>(*ld,u"Browse installed lacing catalog"_s);
                    if(!mat||!peak||!basis||!browse){ld->reject();return;}
                    const bool legacy=adding||mat->text()==u"Legacy manual 01561651";
                    bool picked=false;
                    QTimer::singleShot(0,ld,[&]{
                        auto *pd=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!pd)return;
                        auto *picker=named<CatalogPicker>(*pd,u"Installed lacing choices"_s);
                        auto *box=pd->findChild<QDialogButtonBox *>();if(!picker||!box){pd->reject();return;}
                        auto *search=named<QLineEdit>(*picker,u"Search catalog choices"_s);auto *rows=results(*picker);
                        if(!search||!rows){pd->reject();return;}
                        search->setText(u"Alpha Wire"_s);const bool maker=rows->count()==1;
                        search->setText(u"805060B"_s);
                        picked=maker&&rows->count()==1&&selectChoice(*picker,lace)&&capture(pd,u"lacing-picker.png"_s);
                        if(picked)box->button(QDialogButtonBox::Ok)->click();else pd->reject();
                    });
                    browse->click();
                    selected=legacy&&picked&&mat->text()==u"Alpha Wire 805060B"&&peak->text().isEmpty()
                        &&capture(ld,u"lacing-unknown-peak.png"_s);
                    if(supplyPeak){peak->setText(u"0.4"_s);basis->setText(u"Synthetic local peak only"_s);}
                    if(selected)ld->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();else ld->reject();
                    if(ld->isVisible())ld->reject();
                });
                action->click();success=selected;
                if(success)d->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();else d->reject();
            });
            manage->click();return success;
        };
        QVERIFY(lacingDialog(true,false));QCOMPARE(current().protectionLayers.size(),size_t(3));
        QCOMPARE(current().protectionLayers.back().extra.value(u"installedLacingCatalogRef").toString(),lace);
        QVERIFY(!current().protectionLayers.back().extra.contains(u"installedLacingPeakBuildMm"));
        doc->undoStack()->undo();QCOMPARE(current().protectionLayers.size(),size_t(2));
        QVERIFY(lacingDialog(false,true));QCOMPARE(current().protectionLayers.back().extra.value(u"installedLacingCatalogRef").toString(),lace);
        QCOMPARE(current().protectionLayers.back().extra.value(u"installedLacingPeakBuildMm").toDouble(),0.4);
        // Update label measurements for this exact construction, using the
        // real editor and the same synthetic input discipline as the 1.21 control.
        selectLabel();edit=button(u"Size Label / Clear Cover");QVERIFY(edit);bool staged=false;
        QTimer::singleShot(0,&window,[&]{
            auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
            bool valid=true;const auto put=[&](QString name,QString value){if(auto *e=named<QLineEdit>(*d,name))e->setText(value);else valid=false;};
            put(u"Measured uniform round substrate OD beneath marker"_s,u"6.2"_s);
            put(u"Measured pre-recovery printed height"_s,u"3"_s);put(u"Measured installed text height"_s,u"3"_s);
            put(u"Maximum radial label build including overlap"_s,u"0.25"_s);
            put(u"Measured maximum OD over label"_s,u"7.2"_s);
            put(u"Measured minimum OD at cover end A"_s,u"6.1"_s);put(u"Measured minimum OD at cover end B"_s,u"6.1"_s);
            put(u"Maximum OD tube must pass"_s,u"7.5"_s);put(u"Documented diametrical slide allowance"_s,u"0.2"_s);
            put(u"Documented diametrical grip allowance"_s,u"0.2"_s);put(u"Expected service temperature"_s,u"25"_s);
            put(u"Printer and media measurement reference"_s,u"Synthetic assembled tape and lacing example"_s);
            for(auto *c:d->findChildren<QCheckBox *>())if(c->text().startsWith(u"Installation process reviewed")||c->text().startsWith(u"Completed OD measurements"))c->setChecked(true);
            auto *rec=named<QLabel>(*d,u"Recommended clear protection"_s);auto *use=named<QPushButton>(*d,u"Use recommended clear protection"_s);
            auto *box=d->findChild<QDialogButtonBox *>();qInfo()<<"Ready clear"<<(rec?rec->text():QString());
            valid &= rec&&rec->text().contains(u"NB16104001")&&use&&use->isEnabled()&&box&&box->button(QDialogButtonBox::Ok)->isEnabled();
            if(!valid){d->reject();return;}
            QTimer::singleShot(0,d,[]{if(auto *m=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){
                if(auto *b=m->findChild<QPushButton *>(u"applyLabelSettings"_s))b->click();else m->reject();}});
            box->button(QDialogButtonBox::Ok)->click();staged=true;if(d->isVisible())d->reject();
        });
        edit->click();QVERIFY(staged);QVERIFY(doc->model()->harness().accessories.front().coverSleevingId.isEmpty());
        QVERIFY2(doc->saveAs(ready,&error),qPrintable(error));QVERIFY(window.openFile(ready));
        QCOMPARE(current().protectionLayers.back().extra.value(u"installedLacingCatalogRef").toString(),lace);
        QCOMPARE(current().protectionLayers.back().extra.value(u"installedLacingPeakBuildMm").toDouble(),0.4);
        QVERIFY(catalogPartByReference(doc->model()->library(),lace));
        // Reopen Ready, apply exact cover through actual lower button, save
        // separate copy and reopen. Unmodified customer file remains None.
        selectLabel();edit=button(u"Size Label / Clear Cover");QVERIFY(edit);bool applied=false;
        QTimer::singleShot(0,&window,[&]{
            auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
            auto *rec=named<QLabel>(*d,u"Recommended clear protection"_s);auto *use=named<QPushButton>(*d,u"Use recommended clear protection"_s);
            auto *parts=named<QComboBox>(*d,u"Clear heat-shrink part"_s);auto *box=d->findChild<QDialogButtonBox *>();
            if(!rec||!use||!parts||!box||!use->isEnabled()||!rec->text().contains(u"NB16104001")||!parts->currentData().toString().isEmpty()){d->reject();return;}
            if(auto *tabs=d->findChild<QTabWidget *>())if(auto *scroll=qobject_cast<QScrollArea *>(tabs->widget(0)))scroll->ensureWidgetVisible(use);
            bool valid=capture(d,u"clear-ready.png"_s);use->click();
            valid &= parts->currentData().toString()==cover&&!use->isEnabled()&&rec->text().contains(u"ALREADY APPLIED");
            valid &= capture(d,u"clear-applied.png"_s);
            QTimer::singleShot(0,d,[&]{if(auto *m=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){
                valid &= capture(m,u"clear-review.png"_s);if(auto *b=m->findChild<QPushButton *>(u"applyLabelSettings"_s))b->click();else m->reject();}});
            if(valid&&box->button(QDialogButtonBox::Ok)->isEnabled()){box->button(QDialogButtonBox::Ok)->click();applied=valid;}
            if(d->isVisible())d->reject();
        });
        edit->click();QVERIFY(applied);QCOMPARE(doc->model()->harness().accessories.front().coverSleevingId,cover);
        const auto appliedFile=temp.filePath(u"Applied.tbh"_s);QVERIFY(doc->saveAs(appliedFile,&error));QVERIFY(window.openFile(appliedFile));
        QCOMPARE(doc->model()->harness().accessories.front().coverSleevingId,cover);
        QCOMPARE(current().protectionLayers.back().extra.value(u"installedLacingCatalogRef").toString(),lace);
        selectLabel();edit=button(u"Size Label / Clear Cover");QVERIFY(edit);bool retained=false;
        QTimer::singleShot(0,&window,[&]{auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
            auto *parts=named<QComboBox>(*d,u"Clear heat-shrink part"_s);retained=parts&&parts->currentData().toString()==cover&&capture(d,u"clear-reopened.png"_s);d->reject();});
        edit->click();QVERIFY(retained);
        // Actual Edit menu and Preferences action clicks on the same project.
        QVERIFY(window.openFile(ready));selectBranch();const auto beforeDefault=preferences::defaultUnits();
        preferences::setDefaultUnits(Units::Inches);
        auto *menuBar=window.menuBar();menuBar->setNativeMenuBar(false);
        QMenu *editMenu=nullptr;QAction *prefs=nullptr;
        for(auto *a:menuBar->actions())if(a->text().remove(u'&')==u"Edit")editMenu=a->menu();
        QVERIFY(editMenu);for(auto *a:editMenu->actions())if(a->text().remove(u'&').startsWith(u"Preferences"))prefs=a;
        QVERIFY(prefs);
        const auto preferencesClick=[&](Units currentUnits,Units newDefault,bool accept,QString file){
            bool handled=false;const auto initial=doc->model()->harness().info.units;const auto defaultBefore=preferences::defaultUnits();
            QTest::mouseClick(menuBar,Qt::LeftButton,Qt::NoModifier,menuBar->actionGeometry(editMenu->menuAction()).center());
            if(!editMenu->isVisible())return false;
            QTimer::singleShot(0,&window,[&]{
                auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
                auto *c=named<QComboBox>(*d,u"Units for current harness"_s);auto *n=named<QComboBox>(*d,u"Default units for new harnesses"_s);
                auto *box=d->findChild<QDialogButtonBox *>();
                if(!c||!n||!box){d->reject();return;}
                handled=comboUnits(c)==initial&&comboUnits(n)==defaultBefore;
                setComboUnits(c,currentUnits);setComboUnits(n,newDefault);
                handled &= file.isEmpty()||capture(d,file);
                box->button(accept?QDialogButtonBox::Ok:QDialogButtonBox::Cancel)->click();
            });
            // Qt's offscreen plugin can close a popup on press before it
            // receives the matching release. Keep the real menu and dialog.
            if (QGuiApplication::platformName() == u"offscreen") {
                editMenu->setActiveAction(prefs);
                QTest::keyClick(editMenu, Qt::Key_Return);
            } else {
                QTest::mouseClick(editMenu,Qt::LeftButton,Qt::NoModifier,editMenu->actionGeometry(prefs).center());
            }
            return handled;
        };
        const auto lengthShown=[&](Units u){
            selectBranch();
            // LayoutScene schedules its refresh at the next event-loop turn.
            // Check the actual painted caption as well as the Properties field.
            QCoreApplication::processEvents();QTest::qWait(60);
            auto *line=named<QLineEdit>(*props,u"Segment length"_s);
            QString caption;
            for(auto *item:layout->view()->scene()->items())
                if(item->type()==LayoutSegmentItemType)caption=static_cast<LayoutSegmentItem *>(item)->lengthCaption();
            qInfo()<<"Canvas units caption"<<caption;
            return line&&line->text()==formatLength(200,u,false)&&current().lengthMm==200
                &&caption.startsWith(formatLength(200,u));
        };
        QVERIFY(preferencesClick(Units::Millimeters,Units::Centimeters,true,{}));
        QCOMPARE(doc->model()->harness().info.units,Units::Millimeters);QCOMPARE(doc->undoStack()->count(),0);
        QCOMPARE(preferences::defaultUnits(),Units::Centimeters);
        QVERIFY(preferencesClick(Units::Inches,Units::Centimeters,true,u"units-preferences-in.png"_s));
        QCOMPARE(doc->model()->harness().info.units,Units::Inches);QVERIFY(lengthShown(Units::Inches));
        QCOMPARE(preferences::defaultUnits(),Units::Centimeters);QVERIFY(sceneCapture(u"units-layout-in.png"_s));
        selectLabel();edit=button(u"Size Label / Clear Cover");QVERIFY(edit);bool labelIn=false;
        QTimer::singleShot(0,&window,[&]{auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
            auto *gap=named<QLineEdit>(*d,u"Distance"_s);labelIn=gap&&std::abs(parseLength(gap->text(),Units::Inches).value_or(0)-80)<1e-6;
            labelIn &= capture(d,u"units-label-in.png"_s);d->reject();});
        edit->click();QVERIFY(labelIn);
        QVERIFY(preferencesClick(Units::Millimeters,Units::Centimeters,true,u"units-preferences-mm.png"_s));
        QCOMPARE(doc->model()->harness().info.units,Units::Millimeters);QVERIFY(lengthShown(Units::Millimeters));
        QVERIFY(sceneCapture(u"units-layout-mm.png"_s));
        doc->undoStack()->undo();QVERIFY(lengthShown(Units::Inches));doc->undoStack()->redo();QVERIFY(lengthShown(Units::Millimeters));
        QVERIFY(preferencesClick(Units::Inches,Units::Inches,false,{}));
        QCOMPARE(doc->model()->harness().info.units,Units::Millimeters);QCOMPARE(preferences::defaultUnits(),Units::Centimeters);
        QVERIFY(preferencesClick(Units::Centimeters,Units::Centimeters,true,{}));QVERIFY(lengthShown(Units::Centimeters));
        sel->setSelection({});auto *units=named<QComboBox>(*props,u"Harness units"_s);QVERIFY(units);
        QCOMPARE(comboUnits(units),Units::Centimeters);setComboUnits(units,Units::Millimeters);emit units->activated(units->currentIndex());
        QVERIFY(lengthShown(Units::Millimeters));
        QVERIFY(preferencesClick(Units::Inches,Units::Centimeters,true,{}));QVERIFY(lengthShown(Units::Inches));
        const auto inchFile=temp.filePath(u"Inches.tbh"_s);QVERIFY(doc->saveAs(inchFile,&error));QVERIFY(window.openFile(inchFile));
        QCOMPARE(doc->model()->harness().info.units,Units::Inches);QVERIFY(lengthShown(Units::Inches));QVERIFY(sceneCapture(u"units-reopened-in.png"_s));
        Document newDoc;newDoc.newHarness();QCOMPARE(newDoc.model()->harness().info.units,Units::Centimeters);
        preferences::setDefaultUnits(beforeDefault);
        qInfo()<<"Units verified mm -> in -> mm, cm, Cancel, Undo/Redo, Properties, saved-inches reopen; physical branch 200 mm";
    }

    void optionalMaterialsCustomerFixture()
    {
        // Same source-backed sleeve-first construction and local peak
        // semantics as sleevingFirstPlanningAndOptionalConstruction.
        auto library=libraryStore::defaultLibrary();addCatalogSelectorParts(library);
        const auto ref=[&](QStringView pn){
            for(const auto &r:library.catalogParts)
                if(r.value(u"partNumber").toString()==pn)return catalogReference(r);
            return QString();
        };
        const auto sleeve=ref(u"5039264026"),different=ref(u"5039274019");
        QVERIFY(!sleeve.isEmpty()&&!different.isEmpty());
        const WireType wt{u"synthetic-optional-od"_s,u"Synthetic 5 mm circular bundle"_s,
            {{Gauge{18,GaugeSystem::Awg},5.0}},false,{}};
        library.wireTypes.push_back(wt);
        Harness h;h.info.units=Units::Millimeters;h.info.name=u"Optional materials test"_s;
        h.info.description=u"Synthetic test only - not an installed harness or material qualification."_s;
        h.settings.packingFactor=1;h.settings.sleevingDiameterMarginPercent=10;
        auto a=testing::connector(u"A"_s,1),b=testing::connector(u"B"_s,1);
        h.connectors={a,b};
        h.layoutNodes={testing::node(u"na"_s,LayoutNodeType::Connector,a.id),testing::node(u"nb"_s,LayoutNodeType::Connector,b.id)};
        h.layoutNodes[0].position={20,100};h.layoutNodes[1].position={620,100};
        auto branch=testing::segment(u"seg"_s,u"na"_s,u"nb"_s,200);
        branch.label=u"Optional materials branch"_s;branch.sleevingId=sleeve;
        h.layoutSegments={branch};
        auto wire=testing::wire(u"wire"_s,PinRef{a.id,a.pins.front().id},PinRef{b.id,b.pins.front().id});
        wire.wireTypeId=wt.id;wire.gauge={18,GaugeSystem::Awg};h.wires={wire};
        h.library.catalogParts=library.catalogParts;h.library.wireTypes={wt};
        QTemporaryDir temp;QVERIFY(temp.isValid());
        const auto out=qEnvironmentVariable("TBH_OPTIONAL_SCREENSHOT_DIR");
        const auto folder=out.isEmpty()?temp.path():out;
        QVERIFY(QDir().mkpath(folder));
        const auto initial=QDir(folder).filePath(u"CatalogReview121_Optional_Start.tbh"_s);
        const auto omitted=QDir(folder).filePath(u"CatalogReview121_Tape_Reviewed.tbh"_s);
        const auto laced=QDir(folder).filePath(u"CatalogReview121_Lacing_Saved.tbh"_s);
        QString error;QVERIFY2(io::writeTbhFile(initial,h,&error),qPrintable(error));
        Theme theme;MainWindow window(&theme);
        QVERIFY(window.openFile(initial));
        auto *doc=window.findChild<Document *>();auto *layout=window.findChild<LayoutEditor *>();
        auto *selection=window.findChild<SelectionModel *>();auto *problems=window.findChild<ProblemsPanel *>();
        auto *props=window.findChild<PropertiesPanel *>();
        auto *dock=window.findChild<QDockWidget *>(u"problemsDock"_s);
        QVERIFY(doc&&layout&&selection&&problems&&props&&dock);
        for(auto *tabs:window.findChildren<QTabWidget *>())if(tabs->indexOf(layout)>=0)tabs->setCurrentWidget(layout);
        window.showMaximized();window.raise();window.activateWindow();
        QVERIFY(QTest::qWaitForWindowExposed(&window));dock->show();
        window.resizeDocks({dock},{185},Qt::Vertical);
        const auto selectBranch=[&]{Selection s;s.layoutSegments.insert(branch.id);selection->setSelection(s);};
        selectBranch();QCoreApplication::processEvents();
        using Kind=calc::Problem::Kind;
        const auto rowFor=[&](Kind kind)->QListWidgetItem *{
            for(int i=0;i<problems->count();++i){auto *row=problems->item(i);
                if(row->data(Qt::UserRole).toInt()==int(kind)&&row->data(Qt::UserRole+1).toString()==branch.id)return row;
            }return nullptr;
        };
        const auto counts=[&](int tape,int lace){
            QCoreApplication::processEvents();
            int t=0,l=0;for(int i=0;i<problems->count();++i){auto *row=problems->item(i);
                if(row->data(Qt::UserRole+1).toString()!=branch.id)continue;
                t+=row->data(Qt::UserRole).toInt()==int(Kind::OptionalTapeReview);
                l+=row->data(Qt::UserRole).toInt()==int(Kind::OptionalLacingReview);
            }
            qInfo()<<"Optional reminders"<<t<<l;
            return t==tape&&l==lace;
        };
        const auto capture=[&](QWidget *w,const QString &name){
            if(out.isEmpty())return true;
            QTest::qWait(25);return w->grab().save(QDir(out).filePath(name));
        };
        const auto current=[&]{return *doc->model()->find<LayoutSegment>(branch.id);};
        const auto bomCsv=[&]{return bom::bomToCsv(bom::buildBom(doc->model()->harness(),doc->model()->library()),Units::Millimeters);};
        const auto originalBom=bomCsv();
        const auto noLayer=[&]{return current().protectionLayers.empty()&&bomCsv()==originalBom;};
        QVERIFY(counts(1,1));QVERIFY(noLayer());
        auto *tapeRow=rowFor(Kind::OptionalTapeReview);QVERIFY(tapeRow);
        problems->scrollToItem(tapeRow);problems->setCurrentItem(tapeRow);
        QCoreApplication::processEvents();
        QVERIFY(capture(dock,u"optional-problems-start.png"_s));
        if(!out.isEmpty()){
            auto *view=layout->view();QRectF bounds;
            for(auto *item:view->scene()->items())
                if(item->type()==LayoutSegmentItemType||item->type()==LayoutNodeItemType)bounds|=item->sceneBoundingRect();
            QVERIFY(!bounds.isEmpty());bounds=bounds.adjusted(-35,-35,35,35);
            QImage image(1200,340,QImage::Format_ARGB32_Premultiplied);
            image.fill(window.palette().color(QPalette::Base));QPainter painter(&image);
            painter.setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing);
            view->scene()->render(&painter,QRectF(0,0,image.width(),image.height()),bounds,Qt::KeepAspectRatio);painter.end();
            QVERIFY(image.save(QDir(out).filePath(u"optional-branch.png"_s)));
        }
        // Deliver the same mouse-origin context event Windows generates for
        // right-click. Exercise the real QListWidget -> QMenu -> QAction path,
        // not the model metadata or a direct invocation of the slot.
        const QPoint pos=problems->visualItemRect(tapeRow).center();
        QVERIFY(problems->viewport()->rect().contains(pos));
        bool chosen=false;
        QTimer::singleShot(0,problems,[&]{
            auto *menu=qobject_cast<QMenu *>(QApplication::activePopupWidget());
            if(!menu)menu=problems->findChild<QMenu *>();
            if(!menu)return;
            for(auto *act:menu->actions())if(act->text()==u"Not required for this branch"){
                menu->setActiveAction(act);chosen=capture(menu,u"optional-tape-context.png"_s);
                QTest::keyClick(menu,Qt::Key_Return);return;
            }
            menu->close();
        });
        QContextMenuEvent context(QContextMenuEvent::Mouse,pos,problems->viewport()->mapToGlobal(pos));
        QApplication::sendEvent(problems->viewport(),&context);
        QVERIFY(chosen);QVERIFY(counts(0,1));
        QVERIFY(current().extra.value(u"optionalTapeNotRequired").toBool());
        QVERIFY(!current().extra.value(u"optionalLaceNotRequired").toBool());
        QVERIFY(noLayer());QVERIFY(capture(dock,u"optional-tape-omitted.png"_s));
        QCOMPARE(doc->undoStack()->count(),1);
        doc->undoStack()->undo();QVERIFY(counts(1,1));QVERIFY(noLayer());
        doc->undoStack()->redo();QVERIFY(counts(0,1));QVERIFY(noLayer());
        QVERIFY2(doc->saveAs(omitted,&error),qPrintable(error));
        QVERIFY(window.openFile(omitted));selectBranch();QVERIFY(counts(0,1));QVERIFY(noLayer());
        const auto manage=[&]()->QPushButton *{
            auto *panel=qobject_cast<SegmentPanel *>(props->currentWidget());
            if(!panel)return nullptr;
            for(auto *b:panel->findChildren<QPushButton *>())if(b->text().startsWith(u"Manage Layers"))return b;
            return nullptr;
        };
        const auto reviewChecks=[](QDialog &d){
            bool tape=false,lace=false;
            for(auto *c:d.findChildren<QCheckBox *>()){
                if(c->text()==u"Tape not required for this branch")tape=c->isChecked();
                if(c->text()==u"Lacing not required for this branch")lace=c->isChecked();
            }return tape&&!lace;
        };
        auto *manageButton=manage();QVERIFY(manageButton);
        bool revisited=false;
        QTimer::singleShot(0,&window,[&]{
            auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
            revisited=reviewChecks(*d)&&capture(d,u"optional-tape-review.png"_s);d->reject();
        });
        manageButton->click();QVERIFY(revisited);
        auto *size=named<QComboBox>(*props,u"Sleeving size"_s);QVERIFY(size);
        QCOMPARE(size->currentData().toString(),sleeve);
        // Same actual size activation route used by existing sleeve regression.
        size->setCurrentIndex(size->findData(sleeve));emit size->activated(size->currentIndex());
        QVERIFY(counts(0,1));QCOMPARE(doc->undoStack()->count(),0);
        const int alternative=size->findData(different);QVERIFY(alternative>=0);
        size->setCurrentIndex(alternative);emit size->activated(alternative);
        QCOMPARE(current().sleevingId,different);QVERIFY(counts(1,1));
        QVERIFY(!current().extra.value(u"optionalTapeNotRequired").toBool());
        QVERIFY(!current().extra.value(u"optionalLaceNotRequired").toBool());
        doc->undoStack()->undo();QCOMPARE(current().sleevingId,sleeve);QVERIFY(counts(0,1));
        // Commit both omission flags temporarily, then replace sleeve. Each
        // applicable reminder must return exactly once, not just one of them.
        manageButton=manage();QVERIFY(manageButton);
        QTimer::singleShot(0,&window,[&]{
            auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
            for(auto *c:d->findChildren<QCheckBox *>())if(c->text()==u"Lacing not required for this branch")c->setChecked(true);
            d->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
        });
        manageButton->click();QVERIFY(counts(0,0));
        size->setCurrentIndex(size->findData(different));emit size->activated(size->currentIndex());
        QVERIFY(counts(1,1));QVERIFY(capture(dock,u"optional-replacement-reminders.png"_s));
        doc->undoStack()->undo();QVERIFY(counts(0,0));
        doc->undoStack()->undo();QVERIFY(counts(0,1));QVERIFY(noLayer());
        const auto stack=[&]{const auto &h=doc->model()->harness();const auto &lib=doc->model()->library();
            return calc::evaluateProtection(current(),lib,calc::bundleDiameter(h,lib,
                calc::wiresBySegment(h,calc::LayoutGraph(h)).value(branch.id)),10,true);};
        const auto base=stack();QVERIFY(base.primaryFit==calc::SleevingFit::Fits);
        const auto baseline=calc::localProtectionDiameter(base,65,95);
        QVERIFY(baseline.maximumMm&&baseline.minimumMm);
        // Installed lacing, 50-110 mm from A; synthetic diametrical peak of
        // 0.4 mm. Material identification is deliberately a fixture token.
        const QString material=u"TEST-LACE-01 polyester cord (synthetic)"_s;
        const QString basis=u"Synthetic local peak test input, not measured hardware"_s;
        bool added=false;
        manageButton=manage();QVERIFY(manageButton);
        QTimer::singleShot(0,&window,[&]{
            auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
            QPushButton *add=nullptr;for(auto *b:d->findChildren<QPushButton *>())if(b->text()==u"Add Installed Lacing")add=b;
            if(!add){d->reject();return;}
            bool input=false;
            QTimer::singleShot(0,d,[&]{
                auto *ld=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!ld)return;
                auto *form=qobject_cast<QFormLayout *>(ld->layout());
                auto *mat=named<QLineEdit>(*ld,u"Installed lacing material"_s);
                auto *peak=named<QLineEdit>(*ld,u"Lacing peak diametrical build"_s);
                auto *why=named<QLineEdit>(*ld,u"Lacing build basis"_s);
                QLineEdit *offset=nullptr,*length=nullptr;QCheckBox *whole=nullptr;
                if(form)for(int i=0;i<form->rowCount();++i){
                    auto *labelItem=form->itemAt(i,QFormLayout::LabelRole);auto *fieldItem=form->itemAt(i,QFormLayout::FieldRole);
                    auto *label=labelItem?qobject_cast<QLabel *>(labelItem->widget()):nullptr;
                    if(label&&fieldItem){if(label->text().startsWith(u"Offset ("))offset=qobject_cast<QLineEdit *>(fieldItem->widget());
                        if(label->text().startsWith(u"Coverage length ("))length=qobject_cast<QLineEdit *>(fieldItem->widget());}
                }
                for(auto *c:ld->findChildren<QCheckBox *>())if(c->text()==u"Whole branch")whole=c;
                if(!mat||!peak||!why||!offset||!length||!whole){ld->reject();return;}
                whole->setChecked(false);mat->setText(material);peak->setText(u"0.4"_s);why->setText(basis);
                offset->setText(u"50"_s);length->setText(u"60"_s);
                input=capture(ld,u"optional-lacing-input.png"_s);
                ld->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
                if(ld->isVisible())ld->reject();
            });
            add->click();
            auto *table=d->findChild<QTableWidget *>();
            added=input&&reviewChecks(*d)&&table&&table->rowCount()==3
                &&table->item(2,0)->text().contains(material)&&capture(d,u"optional-lacing-added.png"_s);
            if(added)d->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();else d->reject();
        });
        manageButton->click();QVERIFY(added);
        QVERIFY(counts(0,0));QCOMPARE(current().protectionLayers.size(),size_t(1));
        const auto installed=current();QVERIFY(installed.extra.value(u"optionalTapeNotRequired").toBool());
        const auto &layer=installed.protectionLayers.front();
        QVERIFY(calc::isInstalledLacing(layer));QCOMPARE(layer.extra.value(u"installedLacingMaterial").toString(),material);
        QCOMPARE(layer.offsetMm,50.0);QCOMPARE(layer.lengthMm,std::optional(60.0));QVERIFY(!layer.fromNodeB);
        QCOMPARE(layer.extra.value(u"installedLacingPeakBuildMm").toDouble(),0.4);
        QCOMPARE(layer.extra.value(u"installedLacingBuildBasis").toString(),basis);
        QCOMPARE(bomCsv(),originalBom); // no implied spool length, no omitted-material line
        QVERIFY2(doc->saveAs(laced,&error),qPrintable(error));
        // Independently reopen, not just the current model, and inspect manager.
        QVERIFY(window.openFile(laced));selectBranch();QVERIFY(counts(0,0));QCOMPARE(current(),installed);
        QCOMPARE(bomCsv(),originalBom);
        const auto after=stack();
        const auto inside=calc::localProtectionDiameter(after,65,95),before=calc::localProtectionDiameter(after,10,40),
                   beyond=calc::localProtectionDiameter(after,120,150);
        QVERIFY(inside.maximumMm&&inside.minimumMm&&before.maximumMm&&beyond.maximumMm);
        // Outside the interval: sqrt(5^2 + 4*1.02*(4.75+1.02)).
        // Inside: same minimum; maximum increases by exactly 0.4 mm.
        const double expected=std::sqrt(25+4*1.02*(4.75+1.02));
        QVERIFY(std::abs(*baseline.maximumMm-expected)<1e-9);
        QVERIFY(std::abs(*before.maximumMm-expected)<1e-9&&std::abs(*beyond.maximumMm-expected)<1e-9);
        QVERIFY(std::abs(*inside.maximumMm-expected-0.4)<1e-9&&std::abs(*inside.minimumMm-*baseline.minimumMm)<1e-9);
        QCOMPARE(after.layers.front().interval.startMm,50.0);QCOMPARE(after.layers.front().interval.endMm,110.0);
        qInfo()<<"Reopened local OD outside/inside/outside"<<*before.maximumMm<<*inside.maximumMm<<*beyond.maximumMm
            <<"minimum"<<*inside.minimumMm<<"no BOM material inferred";
        int warnings=0;for(const auto &problem:calc::findProblems(doc->model()->harness(),doc->model()->library()))
            if(problem.layerId==layer.id)warnings+=problem.message.count(u"INSTALLED LACING PEAK BUILD ESTIMATE; REVIEW LOCAL KNOT AND COVERAGE."_s);
        QCOMPARE(warnings,1);
        bool reopened=false;manageButton=manage();QVERIFY(manageButton);
        QTimer::singleShot(0,&window,[&]{
            auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
            auto *table=d->findChild<QTableWidget *>();QPushButton *edit=nullptr;
            for(auto *b:d->findChildren<QPushButton *>())if(b->text()==u"Edit")edit=b;
            if(!table||table->rowCount()!=3||!edit){d->reject();return;}
            table->selectRow(2);
            bool details=false;
            QTimer::singleShot(0,d,[&]{
                auto *ld=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!ld)return;
                auto *mat=named<QLineEdit>(*ld,u"Installed lacing material"_s);
                auto *peak=named<QLineEdit>(*ld,u"Lacing peak diametrical build"_s);
                auto *why=named<QLineEdit>(*ld,u"Lacing build basis"_s);
                details=mat&&peak&&why&&mat->text()==material&&parseLength(peak->text(),Units::Millimeters)==std::optional(0.4)
                    &&why->text()==basis&&capture(ld,u"optional-lacing-reopened.png"_s);
                ld->reject();
            });
            edit->click();reopened=details&&reviewChecks(*d)&&table->item(2,0)->text().contains(material)
                &&capture(d,u"optional-lacing-reopened-manager.png"_s);d->reject();
        });
        manageButton->click();QVERIFY(reopened);
        QVERIFY(capture(dock,u"optional-lacing-problems.png"_s));
        qInfo()<<"Optional materials customer fixtures saved: start, tape reviewed, lacing saved.";
    }

    void positiveLabelCoverCustomerFixture()
    {
        // Reuse the exact positive inputs from labelMaterialSearchAndConnectorGap
        // and a real routed, sleeve-first construction as in
        // sleevingFirstPlanningAndOptionalConstruction. Synthetic, not calibrated.
        auto library=libraryStore::defaultLibrary();
        addCatalogSelectorParts(library);
        const auto ref=[&](QStringView pn){
            for(const auto &r:library.catalogParts)
                if(r.value(u"partNumber").toString()==pn)return catalogReference(r);
            return QString();
        };
        const auto marker=ref(u"18057"),cover=ref(u"NB16104001"),sleeve=ref(u"5039264026");
        QVERIFY(!marker.isEmpty()&&!cover.isEmpty()&&!sleeve.isEmpty());
        const WireType wireType{u"synthetic-label-od"_s,u"Synthetic 5 mm circular bundle"_s,
            {{Gauge{18,GaugeSystem::Awg},5.0}},false,{}};
        library.wireTypes.push_back(wireType);
        Harness h;h.info.units=Units::Millimeters;h.info.name=u"Label recommendation test"_s;
        h.info.description=u"All measurements and process-review inputs are synthetic test assumptions, not actual installed fit."_s;
        h.settings.packingFactor=1;h.settings.sleevingDiameterMarginPercent=10;
        auto a=testing::connector(u"A"_s,1),b=testing::connector(u"B"_s,1);
        h.connectors={a,b};
        h.layoutNodes={testing::node(u"na"_s,LayoutNodeType::Connector,a.id),testing::node(u"nb"_s,LayoutNodeType::Connector,b.id)};
        h.layoutNodes[0].position={20,100};h.layoutNodes[1].position={620,100};
        auto branch=testing::segment(u"seg"_s,u"na"_s,u"nb"_s,200);
        branch.label=u"Label test branch"_s;branch.sleevingId=sleeve;
        h.layoutSegments={branch};
        auto wire=testing::wire(u"wire"_s,PinRef{a.id,a.pins.front().id},PinRef{b.id,b.pins.front().id});
        wire.wireTypeId=wireType.id;wire.gauge={18,GaugeSystem::Awg};h.wires={wire};
        h.library.catalogParts=library.catalogParts;h.library.wireTypes={wireType};
        Document doc;doc.model()->setUserLibrary(library);doc.model()->reset(h);
        const auto stack=calc::evaluateProtection(branch,doc.model()->library(),
            calc::bundleDiameter(h,doc.model()->library(),calc::wiresBySegment(h,calc::LayoutGraph(h)).value(branch.id)),10,true);
        QVERIFY(stack.primaryFit==calc::SleevingFit::Fits);
        SegmentPanel initial(&doc);initial.setSegment(branch.id);initial.resize(500,650);initial.show();
        auto *add=named<QPushButton>(initial,u"Add Label"_s);QVERIFY(add);
        bool created=false;
        QTimer::singleShot(0,&initial,[&]{
            auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
            auto *stock=named<QComboBox>(*d,u"Label Type"_s);
            auto *source=named<QComboBox>(*d,u"Printed length source"_s);
            auto *from=named<QComboBox>(*d,u"From connector"_s);
            auto *text=named<LabelTextEdit>(*d,u"Label text"_s);
            auto *printed=named<QLineEdit>(*d,u"Printed text length"_s);
            auto *gap=named<QLineEdit>(*d,u"Distance"_s);
            auto *box=d->findChild<QDialogButtonBox *>();
            if(!stock||!source||!from||!text||!printed||!gap||!box){d->reject();return;}
            // Ordinary Browse acceptance establishes the exact marker, not a
            // spoofed recommendation. The cover intentionally starts None.
            auto *browse=named<QPushButton>(*d,u"Browse label stock catalog"_s);
            if(!browse){d->reject();return;}
            bool selected=false;
            QTimer::singleShot(0,d,[&]{
                auto *pd=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!pd)return;
                auto *picker=named<CatalogPicker>(*pd,u"Label stock choices"_s);
                auto *buttons=pd->findChild<QDialogButtonBox *>();
                if(picker&&buttons&&selectChoice(*picker,marker)){
                    selected=true;buttons->button(QDialogButtonBox::Ok)->click();
                }else pd->reject();
            });
            browse->click();
            if(!selected||stock->currentData().toString()!=marker){d->reject();return;}
            text->setPlainText(u"ABC\nD"_s);source->setCurrentIndex(1);printed->setText(u"12"_s);
            from->setCurrentIndex(1);gap->setText(u"20"_s);
            bool valid=true;
            const auto put=[&](QString caption,QString value){
                if(auto *edit=named<QLineEdit>(*d,caption))edit->setText(value);else valid=false;
            };
            put(u"Measured uniform round substrate OD beneath marker"_s,u"6.35"_s);
            put(u"Measured pre-recovery printed height"_s,u"3"_s);
            put(u"Measured installed text height"_s,u"3"_s);
            put(u"Maximum radial label build including overlap"_s,u"0.25"_s);
            put(u"Measured maximum OD over label"_s,u"6.85"_s);
            put(u"Measured minimum OD at cover end A"_s,u"6.35"_s);
            put(u"Measured minimum OD at cover end B"_s,u"6.35"_s);
            put(u"Maximum OD tube must pass"_s,u"7.2"_s);
            put(u"Documented diametrical slide allowance"_s,u"0.2"_s);
            put(u"Documented diametrical grip allowance"_s,u"0.2"_s);
            put(u"Expected service temperature"_s,u"25"_s);
            put(u"Printer and media measurement reference"_s,u"Synthetic fixture inputs only; not installed measurements"_s);
            for(auto *c:d->findChildren<QCheckBox *>())
                if(c->text().startsWith(u"Installation process reviewed"_s))c->setChecked(true);
            auto *rec=named<QLabel>(*d,u"Recommended clear protection"_s);
            auto *markerRec=named<QLabel>(*d,u"Recommended label"_s);
            auto *use=named<QPushButton>(*d,u"Use recommended clear protection"_s);
            qInfo()<<"Fixture creation recommendations"<<(markerRec?markerRec->text():QString())<<(rec?rec->text():QString());
            valid &= rec&&rec->text().contains(u"NB16104001"_s)&&markerRec&&markerRec->text().contains(u"18057"_s)&&use&&use->isEnabled();
            if(!valid||!box->button(QDialogButtonBox::Ok)->isEnabled()){d->reject();return;}
            QTimer::singleShot(0,d,[]{
                if(auto *msg=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){
                    if(auto *apply=msg->findChild<QPushButton *>(u"applyLabelSettings"_s))apply->click();else msg->reject();
                }
            });
            box->button(QDialogButtonBox::Ok)->click();created=true;
            if(d->isVisible())d->reject();
        });
        add->click();QVERIFY(created);
        QCOMPARE(doc.model()->harness().accessories.size(),size_t(1));
        const auto starting=doc.model()->harness().accessories.front();
        QCOMPARE(starting.partNumber,u"18057"_s);QVERIFY(starting.coverSleevingId.isEmpty());
        QTemporaryDir temp;QVERIFY(temp.isValid());
        const auto out=qEnvironmentVariable("TBH_CATALOG_SCREENSHOT_DIR");
        const auto folder=out.isEmpty()?temp.path():out;
        QVERIFY(QDir().mkpath(folder));
        const auto fixture=QDir(folder).filePath(u"CatalogReview121_Label_Test.tbh"_s);
        QString error;QVERIFY2(doc.saveAs(fixture,&error),qPrintable(error));
        initial.hide();
        // Reopen from disk via the normal MainWindow path. Test the real
        // selected label Properties editor, both modal Browse views and explicit Use.
        Theme theme;MainWindow window(&theme);
        QVERIFY(window.openFile(fixture));
        auto *reopened=window.findChild<Document *>();auto *layout=window.findChild<LayoutEditor *>();
        auto *selection=window.findChild<SelectionModel *>();
        QVERIFY(reopened&&layout&&selection);
        QCOMPARE(reopened->model()->harness().accessories.front(),starting);
        auto *view=layout->view();QVERIFY(view);
        for(auto *tabs:window.findChildren<QTabWidget *>())
            if(tabs->indexOf(layout)>=0)tabs->setCurrentWidget(layout);
        window.resize(window.screen()->availableGeometry().size().boundedTo(QSize(1200,800)));
        window.show();QVERIFY(QTest::qWaitForWindowExposed(&window));
        view->zoomToFit();QTest::qWait(60);
        LayoutSegmentItem *line=nullptr;LayoutAccessoryItem *tag=nullptr;
        for(auto *item:view->scene()->items()){
            if(item->type()==LayoutSegmentItemType)line=static_cast<LayoutSegmentItem *>(item);
            if(item->type()==LayoutAccessoryItemType)tag=static_cast<LayoutAccessoryItem *>(item);
        }
        QVERIFY(line&&tag);
        const auto capture=[&](QWidget *widget,const QString &name){
            if(out.isEmpty())return true;
            QTest::qWait(30);return widget->grab().save(QDir(out).filePath(name));
        };
        Selection selected;selected.layoutSegments.insert(branch.id);selection->setSelection(selected);
        QVERIFY(selection->selection().layoutSegments.contains(branch.id));
        // The hosted desktop is sometimes only 1024 pixels wide. Capture
        // a close-up of the real scene as well as the full Properties screen.
        // The scene is rendered to a raster paint device to avoid relying on
        // the host's native window backing store for the tiny canvas.
        QVERIFY(capture(&window,u"positive-label-branch-properties.png"_s));
        if(!out.isEmpty()){
            QRectF bounds=line->sceneBoundingRect().united(tag->sceneBoundingRect());
            for(auto *item:view->scene()->items())
                if(item->type()==LayoutNodeItemType)bounds|=item->sceneBoundingRect();
            bounds=bounds.adjusted(-35,-35,35,35);
            QImage image(1200,400,QImage::Format_ARGB32_Premultiplied);
            image.fill(window.palette().color(QPalette::Base));
            QPainter painter(&image);
            painter.setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing);
            view->scene()->render(&painter,QRectF(0,0,image.width(),image.height()),bounds,Qt::KeepAspectRatio);
            painter.end();
            QVERIFY(image.save(QDir(out).filePath(u"positive-label-branch.png"_s)));
        }
        bool checked=false,applied=false;
        QTimer::singleShot(0,&window,[&]{
            auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
            auto *stock=named<QComboBox>(*d,u"Label Type"_s);
            auto *parts=named<QComboBox>(*d,u"Clear heat-shrink part"_s);
            auto *rec=named<QLabel>(*d,u"Recommended clear protection"_s);
            auto *markerRec=named<QLabel>(*d,u"Recommended label"_s);
            auto *use=named<QPushButton>(*d,u"Use recommended clear protection"_s);
            auto *box=d->findChild<QDialogButtonBox *>();
            if(!stock||!parts||!rec||!markerRec||!use||!box){d->reject();return;}
            qInfo()<<"Reopened editor label"<<markerRec->text()<<"clear"<<rec->text();
            bool valid=markerRec->text().contains(u"18057"_s)&&rec->text().contains(u"NB16104001"_s)
                &&stock->currentData().toString()==marker&&parts->currentData().toString().isEmpty()&&use->isEnabled();
            valid &= capture(d,u"positive-label-editor.png"_s);
            const auto badge=[&](QString buttonName,QString pickerName,QString expected,QString file){
                auto *button=named<QPushButton>(*d,buttonName);if(!button)return false;
                bool found=false;
                QTimer::singleShot(0,d,[&]{
                    auto *pd=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!pd)return;
                    if(auto *picker=named<CatalogPicker>(*pd,pickerName)){
                        auto *list=results(*picker);QStringList tagged;
                        for(int i=0;list&&i<list->count();++i){
                            auto *row=list->item(i);
                            if(row->text().contains(u"(Recommended)"_s)){
                                tagged<<row->data(Qt::UserRole).toString();list->scrollToItem(row);
                                qInfo()<<"Browse recommendation"<<row->text();
                            }
                        }
                        found=tagged==QStringList{expected}&&capture(pd,file);
                    }
                    pd->reject();
                });
                button->click();return found;
            };
            valid &= badge(u"Browse label stock catalog"_s,u"Label stock choices"_s,marker,u"positive-label-browse.png"_s);
            valid &= badge(u"Browse clear protection catalog"_s,u"Clear protection choices"_s,cover,u"positive-cover-browse.png"_s);
            valid &= parts->currentData().toString().isEmpty()&&use->isEnabled();
            if(!valid){d->reject();return;}
            checked=true;use->click();
            applied=parts->currentData().toString()==cover&&!use->isEnabled()&&box->button(QDialogButtonBox::Ok)->isEnabled()
                &&capture(d,u"positive-cover-assigned.png"_s);
            qInfo()<<"Assigned clear cover"<<parts->currentText();
            if(!applied){d->reject();return;}
            QTimer::singleShot(0,d,[&]{
                if(auto *msg=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){
                    applied &= capture(msg,u"positive-cover-installation-review.png"_s);
                    if(auto *apply=msg->findChild<QPushButton *>(u"applyLabelSettings"_s))apply->click();else msg->reject();
                }
            });
            box->button(QDialogButtonBox::Ok)->click();
            if(d->isVisible())d->reject();
        });
        Selection labelSelected;labelSelected.accessories.insert(starting.id);selection->setSelection(labelSelected);
        auto *props=window.findChild<PropertiesPanel *>();QVERIFY(props);
        auto *panel=qobject_cast<AccessoryPanel *>(props->currentWidget());QVERIFY(panel);
        QPushButton *edit=nullptr;for(auto *button:panel->findChildren<QPushButton *>())
            if(button->text().startsWith(u"Size Label / Clear Cover"))edit=button;
        QVERIFY(edit);edit->click();
        QVERIFY(checked&&applied);
        QCOMPARE(reopened->model()->harness().accessories.front().coverSleevingId,cover);
        QVERIFY2(reopened->saveAs(temp.filePath(u"applied.tbh"_s),&error),qPrintable(error));
        Document persisted;QVERIFY2(persisted.open(temp.filePath(u"applied.tbh"_s),&error),qPrintable(error));
        QCOMPARE(persisted.model()->harness().accessories.front().coverSleevingId,cover);
        QCOMPARE(persisted.model()->harness().accessories.front().partNumber,u"18057"_s);
        const auto untouched=io::readTbhFile(fixture,&error);QVERIFY(untouched);
        QCOMPARE(untouched->accessories.front(),starting);
        qInfo()<<"Saved customer fixture"<<fixture<<"retains unassigned clear cover; assigned copy reopened successfully";
    }

    void connectorPartNumberAliasSearch()
    {
        auto library=libraryStore::defaultLibrary();
        Document doc;doc.model()->setUserLibrary(library);
        Harness h;auto first=testing::connector(u"J1"_s,2),second=testing::connector(u"J2"_s,2);
        h.connectors={first,second};h.wires={testing::wire(u"w"_s,PinRef{first.id,first.pins.front().id},PinRef{second.id,second.pins.front().id})};
        doc.model()->reset(h);
        ConnectorPanel panel(&doc);panel.setConnector(first.id);panel.resize(850,650);panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto *pn=named<QLineEdit>(panel,u"Connector part number"_s);QVERIFY(pn&&pn->completer());
        const QStringList expected{u"4-1437290-1"_s,u"1473416-1"_s,u"4-1437290-0"_s};
        const auto type=[&](const QString &query){
            pn->setFocus();QTest::keyClick(pn,Qt::Key_A,Qt::ControlModifier);QTest::keyClicks(pn,query);QCoreApplication::processEvents();
            QStringList results;auto *m=pn->completer()->model();
            for(int row=0;row<m->rowCount();++row)results<<m->index(row,0).data(Qt::UserRole).toString();
            return results;
        };
        for(const auto &query:{u"pro8"_s,u"PRO 8"_s,u"ECUMaster, pro8"_s,u"pro8 te connectivity"_s}){
            const auto results=type(query);
            for(const auto &part:expected)QVERIFY2(results.contains(part),qPrintable(query));
            QCOMPARE(*doc.model()->find<Connector>(first.id),first);
            QTest::keyClick(pn,Qt::Key_Escape);QCoreApplication::processEvents();
            QCOMPARE(pn->text(),first.partNumber);QCOMPARE(doc.undoStack()->count(),0);
        }
        const auto keyed=type(u"DTM04-08PB"_s);QVERIFY(!keyed.isEmpty()&&keyed.front()==u"DTM04-08PB");
        QVERIFY(keyed.contains(u"DTM04-08PA"_s));
        QTest::keyClick(pn,Qt::Key_Escape);
        type(u"pro8"_s);
        auto *browse=named<QToolButton>(panel,u"Show library housings"_s);QVERIFY(browse);
        pn->completer()->popup()->hide();browse->setFocus();QCoreApplication::processEvents();
        QCOMPARE(*doc.model()->find<Connector>(first.id),first);QCOMPARE(doc.undoStack()->count(),0);
        // Refresh catalog data and exercise an actual popup row selection.
        type(u"pro8"_s);
        doc.model()->setUserLibrary(library);
        const auto results=type(u"pro8"_s);QVERIFY(results.contains(expected.at(1)));
        auto *popup=pn->completer()->popup();QVERIFY(popup->isVisible());
        QModelIndex selected;for(int i=0;i<popup->model()->rowCount();++i){auto idx=popup->model()->index(i,0);if(idx.data(Qt::UserRole).toString()==expected.at(1))selected=idx;}
        QVERIFY(selected.isValid());popup->scrollTo(selected);
        QTimer approve, timeout;
        connect(&approve, &QTimer::timeout, &panel, [&] {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!box) return;
            approve.stop();
            for (auto *button : box->buttons()) {
                if (button->text() == u"Use schematic positions") { button->click(); return; }
            }
            box->reject();
        });
        timeout.setSingleShot(true);
        connect(&timeout, &QTimer::timeout, &panel, [] {
            if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) box->reject();
        });
        approve.start(10);
        timeout.start(5000);
        QTest::mouseClick(popup->viewport(),Qt::LeftButton,Qt::NoModifier,popup->visualRect(selected).center());QCoreApplication::processEvents();
        approve.stop();
        timeout.stop();
        const auto *c=doc.model()->find<Connector>(first.id);QVERIFY(c);
        QCOMPARE(c->partNumber,expected.at(1));QCOMPARE(c->manufacturer,u"TE Connectivity"_s);QCOMPARE(c->pins.size(),size_t(26));
        const auto *record=documentedConnector(library,u"TE Connectivity"_s,expected.at(1));QVERIFY(record);
        QCOMPARE(c->extra.value(u"catalogRef").toString(),catalogReference(*record));
        QVERIFY(c->pins.front().circuitText.isEmpty());QCOMPARE(doc.model()->harness().wires,h.wires);
        const auto assigned=*c;const int undo=doc.undoStack()->count();
        type(u"pro8 unknown query"_s);QTest::keyClick(pn,Qt::Key_Escape);QCOMPARE(*doc.model()->find<Connector>(first.id),assigned);
        QCOMPARE(doc.undoStack()->count(),undo);doc.undoStack()->undo();QCOMPARE(*doc.model()->find<Connector>(first.id),first);
        doc.undoStack()->redo();QCOMPARE(*doc.model()->find<Connector>(first.id),assigned);
    }

    void orderingNumberPrefixesAcrossCatalogInterfaces()
    {
        const auto stock = libraryStore::defaultLibrary();
        QCOMPARE(stock.catalogParts.size(), size_t(currentStockCount));
        LibraryDialog dialog(stock);
        auto *page = dialog.findChild<CatalogPage *>();
        QVERIFY(page);
        auto *table = named<QTableWidget>(*page, u"Catalog results"_s);
        auto *query = named<QLineEdit>(*page, u"Search parts and sources"_s);
        auto *details = named<QTextBrowser>(*page, u"Catalog part details"_s);
        QVERIFY(table && query && details);
        const auto expect = [&](QString text, int count) {
            query->setText(text);
            QCOMPARE(table->rowCount(), count);
        };
        expect(u"dtm"_s,88);
        QTest::keyClick(query, Qt::Key_End);
        QTest::keyClick(query, Qt::Key_0);
        QCOMPARE(query->text(), u"dtm0"_s);
        QCOMPARE(table->rowCount(),32);
        QTest::keyClick(query, Qt::Key_4);
        QCOMPARE(table->rowCount(),13);
        QTest::keyClick(query, Qt::Key_Minus);
        QCOMPARE(table->rowCount(),13);
        QTest::keyClick(query, Qt::Key_4);
        QCOMPARE(table->rowCount(),1);
        QCOMPARE(table->item(0,2)->text(), u"DTM04-4P"_s);
        table->selectRow(0);
        expect(u"DTM04-4P"_s,1);
        QVERIFY(!table->selectedItems().isEmpty());
        expect(u"DTM04-4PX"_s,0);
        QVERIFY(table->selectedItems().isEmpty());
        QVERIFY(details->toPlainText().contains(u"No matching parts"));
        QVERIFY(!details->toPlainText().contains(u"DTM04-4P"));
        QTest::keyClick(query, Qt::Key_End);
        QTest::keyClick(query, Qt::Key_Backspace);
        QCOMPARE(table->rowCount(),1);
        QVERIFY(table->selectedItems().isEmpty());
        expect(u"DtM06"_s,19);
        expect(u"dtm06-"_s,19);
        expect(u"DTM06-4S-E007"_s,1);
        QCOMPARE(table->item(0,2)->text(), u"DTM06-4S-E007"_s);
        expect(u"dtm4"_s,4);
        expect(u"dtm 4"_s,4);
        expect(u"4, dtm"_s,4);
        expect(u"dtm4p"_s,1);
        expect(u"dmt0"_s,0);
        expect({},currentStockCount);
        expect(u"DTM04-08PA"_s,4);
        QCOMPARE(table->item(0,2)->text(), u"DTM04-08PA"_s);

        auto custom = stock;
        std::erase_if(custom.catalogParts, [](const auto &part) { return part.value(u"partNumber") == u"DTM04-4P"_s; });
        ConnectorPart native;
        native.partNumber = u"DTM04-4X"_s;
        native.manufacturer = u"Fixture maker"_s;
        native.family = u"DTM"_s;
        native.cavityLabels = {u"1"_s, u"2"_s, u"3"_s, u"4"_s};
        custom.connectorParts.push_back(native);
        CatalogPicker picker(u"Prefix fixture"_s);
        std::vector<CatalogChoice> choices;
        for (const auto &part : io::catalog::records(custom))
            if (part.value(u"category") == u"connectors"_s)
                choices.push_back({part.value(u"partNumber").toString(), catalogChoiceLabel(part), part});
        picker.setChoices(std::move(choices));
        auto *filter = named<QLineEdit>(picker, u"Search catalog choices"_s);
        QVERIFY(filter);
        filter->setText(u"dtm04-4"_s);
        QCOMPARE(results(picker)->count(),1);
        QVERIFY(selectChoice(picker,native.partNumber));
        filter->setText(u"dtm04"_s);
        QVERIFY(picker.canApply());
        filter->setText(u"dtm06"_s);
        QVERIFY(picker.chosenId().isEmpty());
        QVERIFY(!picker.canApply());

        Document doc;
        doc.model()->setUserLibrary(custom);
        auto harness = testing::sample();
        doc.model()->reset(harness);
        ConnectorPanel panel(&doc);
        panel.setConnector(harness.connectors.front().id);
        auto *number = named<QLineEdit>(panel, u"Connector part number"_s);
        QVERIFY(number && number->completer());
        number->setText(u"dtm04-4"_s);
        emit number->textEdited(number->text());
        QCOMPARE(number->completer()->model()->rowCount(),1);
        QCOMPARE(number->completer()->model()->index(0,0).data(Qt::UserRole).toString(),native.partNumber);
        number->setText(u"dtm04-missing"_s);
        emit number->textEdited(number->text());
        QCOMPARE(number->completer()->model()->rowCount(),0);
        QVERIFY(!number->completer()->popup()->isVisible());
        QCOMPARE(doc.model()->harness().connectors, harness.connectors);
    }

    void pro8AllMissingPlugSearchAndAssignment()
    {
        Library old;
        for(const auto &path:libraryStore::bundledCatalogPaths()){
            QFile file(path);QVERIFY(file.open(QIODevice::ReadOnly));
            const auto preview=io::catalog::previewPack(file.readAll(),old);
            QVERIFY2(preview.error.isEmpty(),qPrintable(preview.error));old=io::catalog::apply(old,preview);
        }
        QCOMPARE(old.catalogParts.size(),size_t(151));
        std::erase_if(old.catalogParts,[](const auto &p){return p.value(u"partNumber").toString()==u"4-1437290-0";});
        QJsonObject locked;
        for(auto &p:old.catalogParts)if(p.value(u"partNumber").toString()==u"1473416-1"){
            p[u"notes"]=u"Locked custom evidence"_s;p[u"locked"]=true;locked=p;
        }
        const QJsonObject custom{{u"schemaVersion"_s,1},{u"category"_s,u"contacts-seals-plugs"_s},
            {u"type"_s,u"contact"_s},{u"manufacturer"_s,u"Fixture"_s},{u"partNumber"_s,u"CUSTOM-KEEP"_s}};
        old.catalogParts.push_back(custom);
        QString error;QVERIFY2(libraryStore::saveUserLibrary(old,&error),qPrintable(error));
        LibraryDialog dialog(libraryStore::loadUserLibrary(&error));
        auto *page=dialog.findChild<CatalogPage *>();QVERIFY(page);
        auto *search=named<QLineEdit>(*page,u"Search parts and sources"_s);
        auto *table=named<QTableWidget>(*page,u"Catalog results"_s);QVERIFY(search&&table);
        search->setText(u"4-1437284-3"_s);QCOMPARE(table->rowCount(),0);
        QAction *review=nullptr;
        for(auto *button:page->findChildren<QPushButton *>())if(button->menu())for(auto *act:button->menu()->actions())
            if(act->text()==u"Review All Missing Library Updates"_s)review=act;
        QVERIFY(review);
        bool previewCorrect=false,applied=false,answered=false,applyReview=false;
        QTimer driver,deadline;
        deadline.setSingleShot(true);
        connect(&deadline,&QTimer::timeout,&dialog,[]{if(auto *modal=qobject_cast<QDialog *>(QApplication::activeModalWidget()))modal->reject();});
        connect(&driver,&QTimer::timeout,&dialog,[&]{
            auto *modal=QApplication::activeModalWidget();
            if(auto *m=qobject_cast<QMessageBox *>(modal)){applied=m->text().contains(u"%1 record(s) added, 0 changed"_s.arg(currentStockCount - 150));m->accept();return;}
            auto *d=qobject_cast<QDialog *>(modal);if(!d)return;
            auto *rows=named<QTableWidget>(*d,u"Import decisions"_s);auto *buttons=d->findChild<QDialogButtonBox *>();if(!rows||!buttons)return;
            if (answered) return;
            int countC=0,countPlug=0,missing=0;bool correct=true;
            for(int r=0;r<rows->rowCount();++r){
                const auto name=rows->item(r,3)->text();
                if (rows->item(r,2)->text() == u"Missing") ++missing;
                if(name.contains(u"4-1437290-0"_s)){
                    ++countC;correct &= rows->item(r,0)->checkState()==Qt::Unchecked;
                    correct &= rows->item(r,1)->text()==u"catalog-review-1-24-2026-12.1";
                    if (applyReview) rows->item(r,0)->setCheckState(Qt::Checked);
                }else if(name.contains(u"4-1437284-3"_s)){++countPlug;correct &= rows->item(r,0)->checkState()==Qt::Checked;}
            }
            previewCorrect=correct&&missing==currentStockCount-150&&countC==1&&countPlug==1;
            answered=true;
            QTimer::singleShot(0,buttons->button(applyReview?QDialogButtonBox::Apply:QDialogButtonBox::Cancel),&QPushButton::click);
        });
        deadline.start(45000);driver.start(10);review->trigger();
        QVERIFY(previewCorrect&&answered&&dialog.library()==old);
        answered=false;
        applyReview=true;
        deadline.start(45000);
        review->trigger();driver.stop();deadline.stop();
        QVERIFY(previewCorrect&&applied&&answered);
        // The outer save remains explicit; preview/Apply alone has not changed storage.
        QVERIFY(libraryStore::loadUserLibrary(&error)==old);
        dialog.accept();QVERIFY2(libraryStore::saveUserLibrary(dialog.library(),&error),qPrintable(error));
        const auto loaded=libraryStore::loadUserLibrary(&error);
        QCOMPARE(loaded.catalogParts.size(),size_t(currentStockCount + 1));
        QVERIFY(std::find(loaded.catalogParts.begin(),loaded.catalogParts.end(),locked)!=loaded.catalogParts.end());
        QVERIFY(std::find(loaded.catalogParts.begin(),loaded.catalogParts.end(),custom)!=loaded.catalogParts.end());
        const auto *c=documentedConnector(loaded,u"TE Connectivity"_s,u"4-1437290-0"_s);
        QVERIFY(c&&c->value(u"terminals").toArray().size()==3&&c->value(u"compatibleMates").toArray().size()==3);
        LibraryDialog reopened(loaded);
        auto *catalog=reopened.findChild<CatalogPage *>();QVERIFY(catalog);
        QAction *allAgain=nullptr;
        for(auto *button:catalog->findChildren<QPushButton *>())if(button->menu())for(auto *act:button->menu()->actions())
            if(act->text()==u"Review All Missing Library Updates"_s)allAgain=act;
        QVERIFY(allAgain);bool noop=false;
        QTimer::singleShot(0,&reopened,[&]{
            if (auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                if (const auto *rows = named<QTableWidget>(*d,u"Import decisions"_s)) {
                    noop = rows->rowCount() > 0;
                    for (int i = 0; i < rows->rowCount(); ++i) {
                        noop &= rows->item(i,2)->text() != u"Missing";
                        noop &= rows->item(i,0)->checkState() != Qt::Checked;
                    }
                }
                d->reject();
            }
        });
        allAgain->trigger();QVERIFY(noop&&reopened.library()==loaded);
        search=named<QLineEdit>(*catalog,u"Search parts and sources"_s);table=named<QTableWidget>(*catalog,u"Catalog results"_s);QVERIFY(search&&table);
        search->setText(u"4-1437284-3"_s);QVERIFY(table->rowCount()>0);QCOMPARE(table->item(0,2)->text(),u"4-1437284-3"_s);
        auto *tabs=reopened.findChild<QTabWidget *>();QVERIFY(tabs);
        int contactTab=-1;for(int i=0;i<tabs->count();++i)if(tabs->tabText(i).contains(u"Contacts"_s))contactTab=i;
        QVERIFY(contactTab>=0);tabs->setCurrentIndex(contactTab);
        search->setText(u"4-1437284-3"_s);QVERIFY(table->rowCount()>0);QCOMPARE(table->item(0,2)->text(),u"4-1437284-3"_s);
        // Actual pin table delegate: exact documented plug on a normal, unused cavity.
        Document doc;doc.model()->setUserLibrary(loaded);Harness h;
        auto connector=testing::connector(u"C"_s,34);connector.partNumber=u"4-1437290-0"_s;connector.manufacturer=u"TE Connectivity"_s;
        connector.extra[u"catalogRef"]=catalogReference(*c);h.connectors={connector};doc.model()->reset(h);
        ConnectorPanel panel(&doc);panel.setConnector(connector.id);panel.resize(800,850);panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto *pins=named<QTableView>(panel,u"Pins"_s);QVERIFY(pins);
        auto *pinModel=qobject_cast<PinTableModel *>(pins->model());QVERIFY(pinModel);
        const auto index=pinModel->index(0,PinTableModel::PlugPart);pins->setCurrentIndex(index);pins->scrollTo(index);pins->edit(index);QCoreApplication::processEvents();
        QLineEdit *editor=nullptr;for(auto *line:pins->findChildren<QLineEdit *>())if(line->isVisible()&&line->completer())editor=line;
        QVERIFY(editor);auto *completion=editor->completer();QModelIndex option;
        for(int row=0;row<completion->model()->rowCount();++row){auto candidate=completion->model()->index(row,0);
            if(candidate.data(Qt::UserRole).toString()==u"4-1437284-3")option=candidate;}
        QVERIFY(option.isValid()&&option.data().toString().contains(u"made for"_s));
        // Use the actual delegate editor and completion value, then commit the cell.
        editor->setText(option.data(Qt::UserRole).toString());completion->popup()->hide();QTest::keyClick(editor,Qt::Key_Return);QCoreApplication::processEvents();
        const auto &pin=doc.model()->harness().connectors.front().pins.front();
        QVERIFY(pin.isCavityPlug&&pin.plugPartNumber==u"4-1437284-3");
        doc.undoStack()->undo();QVERIFY(!doc.model()->harness().connectors.front().pins.front().isCavityPlug);
        doc.undoStack()->redo();QVERIFY(doc.model()->harness().connectors.front().pins.front().isCavityPlug);
        const auto verifyBom=[&](Document &document){
            int plugs=0,seals=0;for(const auto &p:bom::buildBom(document.model()->harness(),document.model()->library()).parts){
                if(p.category==bom::PartCategory::CavityPlug&&p.partNumber==u"4-1437284-3")plugs+=p.quantity;
                if(p.category==bom::PartCategory::Seal)seals+=p.quantity;
            }return plugs==1&&seals==0;
        };
        QVERIFY(verifyBom(doc));QTemporaryDir dir;QVERIFY(dir.isValid());const auto project=dir.filePath(u"plug-test.tbh"_s);
        QVERIFY2(doc.saveAs(project,&error),qPrintable(error));Document copy;QVERIFY2(copy.open(project,&error),qPrintable(error));QVERIFY(verifyBom(copy));
        QCOMPARE(copy.model()->harness().connectors.front().pins.front().plugPartNumber,u"4-1437284-3"_s);
        QVERIFY(QFile::remove(libraryStore::userLibraryPath()));
    }

    void catalogReview124LegacyProfileMatrix()
    {
        namespace cat = io::catalog;
        const auto legacy = catalogReview123();
        QCOMPARE(legacy.catalogParts.size(), size_t(184));
        QFile dtm(libraryStore::bundledDtmKeyDPath()), lacing(libraryStore::bundledLacingPath());
        QVERIFY(dtm.open(QIODevice::ReadOnly) && lacing.open(QIODevice::ReadOnly));
        const auto withDtm = cat::previewPack(dtm.readAll(), legacy);
        QList<int> replacements;
        for (const auto &row : withDtm.rows)
            if (row.change == cat::Change::Conflict) replacements.append(row.line);
        QCOMPARE(replacements.size(), 3);
        const auto lacingBytes = lacing.readAll();
        const auto laced = [&](const Library &before) { return cat::apply(before, cat::previewPack(lacingBytes, before)); };
        const auto reviewed = laced(cat::apply(legacy, withDtm, replacements));
        const std::array<Library,14> cases{
            legacy, laced(legacy), cat::apply(legacy, withDtm), reviewed, catalogReview124(),
            catalogReview126(), catalogReview127(), catalogReview129(), beforeCatalogReview130(), beforeCatalogReview133(),
            beforeCatalogReview134(), beforeCatalogReview135(), beforeCatalogReview136(), libraryStore::defaultLibrary()};
        const std::array sizes{184,185,188,189,203,434,436,497,622,845,1001,1852,1967,currentStockCount};
        QString error;
        const auto versionOf = [](const QJsonObject &p) { return p.value(u"packVersion").toString(); };
        for (size_t i = 0; i < cases.size(); ++i) {
            QCOMPARE(cases[i].catalogParts.size(), size_t(sizes[i]));
            QVERIFY2(libraryStore::saveUserLibrary(cases[i], &error), qPrintable(error));
            QFile disk(libraryStore::userLibraryPath());
            QVERIFY(disk.open(QIODevice::ReadOnly));
            const auto original = disk.readAll();
            disk.close();
            LibraryDialog dialog(libraryStore::loadUserLibrary(&error));
            auto *page = dialog.findChild<CatalogPage *>();
            QVERIFY(page);
            QAction *all = nullptr;
            for (auto *button : page->findChildren<QPushButton *>()) {
                if (!button->menu()) continue;
                for (auto *action : button->menu()->actions())
                    if (action->text() == u"Review All Missing Library Updates") all = action;
            }
            QVERIFY(all);
            bool observed = false;
            QTimer::singleShot(0, &dialog, [&] {
                auto *review = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                QVERIFY(review);
                const auto close = qScopeGuard([&] { review->reject(); });
                if (const auto *notice = qobject_cast<QMessageBox *>(review)) {
                    QCOMPARE(i, cases.size() - 1);
                    QVERIFY(notice->text().contains(u"No missing records or changed values."_s));
                } else {
                    auto *rows = named<QTableWidget>(*review,u"Import decisions"_s);
                    auto *compare = named<QTableWidget>(*review,u"Existing and incoming values"_s);
                    QVERIFY(rows && compare);
                    int missing = 0, updates = 0;
                    for (int j = 0; j < rows->rowCount(); ++j) {
                        const auto state = rows->item(j,2)->text();
                        if (state == u"Missing") ++missing;
                        if (state != u"Changed") continue;
                        ++updates;
                        QCOMPARE(rows->item(j,0)->checkState(), Qt::Unchecked);
                        QVERIFY(rows->item(j,4)->text().contains(u"[107]"_s));
                        rows->setCurrentCell(j, 3);
                        QVERIFY(compare->rowCount() > 0);
                    }
                    QCOMPARE(missing, currentStockCount - sizes[i]);
                    QCOMPARE(updates, pendingFactoryChanges(cases[i]));
                    QCOMPARE(compare->horizontalHeaderItem(1)->text(), u"Existing"_s);
                    QCOMPARE(compare->horizontalHeaderItem(2)->text(), u"Incoming"_s);
                    const auto out = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR");
                    if (i == 2 && !out.isEmpty())
                        QVERIFY(review->grab().save(QDir(out).filePath(u"11-library-update-review.png"_s)));
                }
                observed = true;
            });
            all->trigger();
            QVERIFY(observed);
            QVERIFY(dialog.library() == cases[i]);
            QVERIFY(disk.open(QIODevice::ReadOnly));
            QCOMPARE(disk.readAll(), original);
        }
        const auto fullyUpdated = cases.back();
        QCOMPARE(std::count_if(fullyUpdated.catalogParts.begin(), fullyUpdated.catalogParts.end(),
            [&](const auto &part) { return versionOf(part) == u"catalog-review-1-24-2026-12.1"; }), 17);
        QVERIFY(QFile::remove(libraryStore::userLibraryPath()));
    }

    void catalogSpliceAndAdhesiveRoundTrip()
    {
        Document doc;
        doc.model()->setUserLibrary(libraryStore::defaultLibrary());
        Harness harness;
        Splice splice;
        splice.id = u"splice-test"_s;
        splice.label = u"Bench splice"_s;
        harness.splices.push_back(splice);
        doc.model()->reset(harness);
        SplicePanel panel(&doc);
        panel.setSplice(splice.id);
        BomView bomPanel(&doc);
        const auto pick = [](QWidget &parent, const QString &button, const QString &number) {
            auto *control = [&]() -> QPushButton * {
                for (auto *candidate : parent.findChildren<QPushButton *>())
                    if (candidate->text() == button) return candidate;
                return nullptr;
            }();
            QVERIFY(control);
            bool selected = false;
            QTimer::singleShot(0, &parent, [&] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                const auto close = qScopeGuard([&] { if (!selected) dialog->reject(); });
                auto *picker = dialog->findChild<CatalogPicker *>();
                auto *buttons = dialog->findChild<QDialogButtonBox *>();
                QVERIFY(picker && buttons);
                auto *search = named<QLineEdit>(*picker,u"Search catalog choices"_s);
                QVERIFY(search);
                search->setText(number);
                auto *list = results(*picker);
                QCOMPARE(list->count(), 1);
                QVERIFY(selectChoice(*picker, list->item(0)->data(Qt::UserRole).toString()));
                QVERIFY(buttons->button(QDialogButtonBox::Ok)->isEnabled());
                selected = true;
                buttons->button(QDialogButtonBox::Ok)->click();
            });
            control->click();
            QVERIFY(selected);
        };
        pick(panel, u"Choose Splice from Catalog…"_s, u"CN1020-000"_s);
        pick(bomPanel, u"Add Catalog Adhesive…"_s, u"583393-000"_s);
        const auto &assigned = doc.model()->harness();
        QCOMPARE(assigned.splices.front().partNumber, u"CN1020-000"_s);
        QCOMPARE(assigned.bomExtras.size(), size_t(1));
        QCOMPARE(assigned.bomExtras.front().partNumber, u"583393-000"_s);
        const auto bom = bom::buildBom(assigned, doc.model()->library());
        QVERIFY(std::any_of(bom.parts.begin(), bom.parts.end(), [](const auto &row) {
            return row.partNumber == u"CN1020-000" && row.quantity == 1;
        }));
        QCOMPARE(bom.extras.front().quantity, 1.0);
        QTemporaryDir directory;
        QString error;
        const auto output = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR", directory.path());
        const auto filename = QDir(output).filePath(u"CatalogReview124_Terminations_Test.tbh"_s);
        QVERIFY2(doc.saveAs(filename, &error), qPrintable(error));
        Document reopened;
        reopened.model()->setUserLibrary({});
        QVERIFY2(reopened.open(filename, &error), qPrintable(error));
        const auto &saved = reopened.model()->harness();
        QCOMPARE(saved.splices, assigned.splices);
        QCOMPARE(saved.bomExtras, assigned.bomExtras);
        for (const auto &id : {saved.splices.front().extra.value(u"catalogRef").toString(),
                              saved.bomExtras.front().extra.value(u"catalogRef").toString()}) {
            QVERIFY(!id.isEmpty());
            QVERIFY(catalogPartByReference(reopened.model()->library(), id));
        }
    }

    void expandableCatalogProductPictures()
    {
        const auto library = libraryStore::defaultLibrary();
        int illustrated = 0;
        QSet<QString> clampAssets;
        QList<QImage> clamps;
        for (const auto &part : library.catalogParts) {
            const auto picture = catalogProductPicture(part);
            if (picture.image.isNull()) continue;
            ++illustrated;
            QVERIFY(io::catalog::isWebUrl(picture.referenceUrl));
            QVERIFY(!picture.referenceLocator.isEmpty());
            QCOMPARE(picture.image.size(), QSize(880,460));
            if (part.value(u"type") == u"clamp"_s) {
                clampAssets.insert(picture.assetKey);
                for (const auto &other : clamps) QVERIFY(other != picture.image);
                clamps.push_back(picture.image);
            }
        }
        QCOMPARE(illustrated, 137);
        QCOMPARE(clampAssets.size(), 3);
        Theme theme;
        const auto originalTheme = theme.mode();
        const auto resetTheme = qScopeGuard([&] { theme.setMode(originalTheme); });
        LibraryDialog dialog(library);
        dialog.resize(1130, 720);
        dialog.show();
        auto *page = dialog.findChild<CatalogPage *>();
        QVERIFY(page);
        auto *table = named<QTableWidget>(*page, u"Catalog results"_s);
        auto *search = named<QLineEdit>(*page, u"Search parts and sources"_s);
        auto *details = named<QTextBrowser>(*page, u"Catalog part details"_s);
        QVERIFY(table && search && details);
        const auto select = [&](const QString &pn) {
            search->setText(pn);
            for (int i=0; i<table->rowCount(); ++i) {
                if (table->item(i,2)->text() != pn) continue;
                table->selectRow(i);
                return true;
            }
            return false;
        };
        const auto checkDialog = [&](const QString &pn) {
            QVERIFY(select(pn));
            const auto technical = details->document()->find(u"View technical reference illustration"_s);
            QVERIFY(technical.isNull());
            QVERIFY(details->document()->find(u"Enlarge verified pinout"_s).isNull());
            const auto record = std::find_if(library.catalogParts.begin(), library.catalogParts.end(), [&](const auto &part) {
                return part.value(u"partNumber").toString() == pn;
            });
            QVERIFY(record != library.catalogParts.end());
            bool inspected = false;
            QTimer driver;
            connect(&driver, &QTimer::timeout, &dialog, [&] {
                auto *preview = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!preview || preview == &dialog) return;
                driver.stop();
                const auto close = qScopeGuard([&] { preview->reject(); });
                QVERIFY(preview->windowTitle().contains(pn));
                auto *image = named<QWidget>(*preview, u"Product picture"_s);
                QVERIFY(image);
                preview->resize(410, 350);
                QTest::qWait(30);
                const int narrow = image->width();
                preview->resize(740, 480);
                QTest::qWait(30);
                QVERIFY(image->width() > narrow);
                QCOMPARE(image->grab().toImage().pixelColor(image->width()/2, image->height()/2).isValid(), true);
                inspected = true;
            });
            driver.start(10);
            showCatalogProductPicture(*record, &dialog);
            driver.stop();
            QVERIFY(inspected);
            QCOMPARE(table->item(table->selectedItems().front()->row(),2)->text(), pn);
        };
        theme.setMode(Theme::Mode::Light);
        checkDialog(u"151-01493"_s);
        theme.setMode(Theme::Mode::Dark);
        checkDialog(u"151-01493"_s);
        checkDialog(u"JS-12-00"_s);
        QVERIFY(select(u"DTM04-4P"_s));
        QVERIFY(!details->document()->find(u"Enlarge verified pinout"_s).isNull());
        QVERIFY(!details->toPlainText().contains(u"Jiffy Splice"));
        search->setText(u"no-exact-record-matches"_s);
        QCOMPARE(table->rowCount(), 0);
        QVERIFY(details->document()->find(u"View technical reference illustration"_s).isNull());
        QCOMPARE(dialog.library(), library);
    }

    void localProductPhotosRemainDormant()
    {
        const auto library = libraryStore::defaultLibrary();
        const auto *housing = documentedConnector(library, u"TE Connectivity"_s, u"DTM04-4P"_s);
        QVERIFY(housing);
        const auto name = QCoreApplication::applicationName();
        QCoreApplication::setApplicationName(QUuid::createUuid().toString(QUuid::WithoutBraces));
        const QDir photoStore(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + u"/product-photos"_s);
        QVERIFY(QDir().mkpath(photoStore.path()));
        const auto path = photoStore.filePath(catalogPhotoKey(*housing) + u".png"_s);
        const auto restore = qScopeGuard([&] {
            QFile::remove(path);
            QCoreApplication::setApplicationName(name);
        });
        QImage original(200, 100, QImage::Format_RGB32);
        original.fill(Qt::red);
        QVERIFY(original.save(path));
        QFile stored(path);
        QVERIFY(stored.open(QIODevice::ReadOnly));
        const auto bytes = stored.readAll();
        stored.close();
        QCOMPARE(catalogPhoto(*housing).image.pixelColor(20, 20), QColor(Qt::red));

        LibraryDialog dialog(library);
        dialog.show();
        auto *page = dialog.findChild<CatalogPage *>();
        QVERIFY(page);
        auto *table = named<QTableWidget>(*page, u"Catalog results"_s);
        auto *search = named<QLineEdit>(*page, u"Search parts and sources"_s);
        auto *pinout = named<QPushButton>(*page, u"Enlarge verified pinout"_s);
        auto *status = named<QLabel>(*page, u"Pinout status"_s);
        QVERIFY(table && search && pinout && status);
        const auto select = [&](const QString &number) {
            search->setText(number);
            int row = 0;
            while (row < table->rowCount() && table->item(row, 2)->text() != number) ++row;
            QVERIFY(row < table->rowCount());
            table->selectRow(row);
            QVERIFY(!page->findChild<CatalogPhotoPane *>());
        };
        select(u"DTM04-4P"_s);
        QVERIFY(!pinout->isHidden());
        select(u"HDP26-24-91SN-P064"_s);
        QVERIFY(!pinout->isHidden());
        QCOMPARE(pinout->accessibleName(), u"Enlarge insert reference"_s);
        QVERIFY(status->text().contains(u"Insert only") && status->text().contains(u"unverified"));
        select(u"151-01493"_s);
        QVERIFY(status->parentWidget()->isHidden());
        search->setText(u"no-exact-record-matches"_s);
        QCOMPARE(table->rowCount(), 0);
        QVERIFY(status->text().isEmpty());
        QCOMPARE(dialog.library(), library);

        Harness harness;
        harness.info.name = u"CatalogReview1.30 connector references"_s;
        auto connector = testing::connector(u"dtm-reference-sample"_s, 4);
        connector.label = u"C101"_s;
        connector.manufacturer = housing->value(u"manufacturer").toString();
        connector.partNumber = housing->value(u"partNumber").toString();
        connector.extra[u"catalogRef"] = catalogReference(*housing);
        harness.connectors.push_back(connector);
        Document doc;
        doc.model()->setUserLibrary(library);
        doc.model()->reset(harness);
        QTemporaryDir inputs;
        QVERIFY(inputs.isValid());
        QString error;
        const auto output = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR", inputs.path());
        const auto project = QDir(output).filePath(u"CatalogReview130_Connector_References.tbh"_s);
        QVERIFY2(doc.saveAs(project, &error), qPrintable(error));
        Document reopened;
        reopened.model()->setUserLibrary({});
        QVERIFY2(reopened.open(project, &error), qPrintable(error));
        bool enlarged = false, returned = false;
        QTimer::singleShot(0, &dialog, [&] {
            auto *viewer = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(viewer);
            const auto close = qScopeGuard([&] { viewer->reject(); });
            QVERIFY(!viewer->findChild<CatalogPhotoPane *>());
            auto *face = viewer->findChild<QGraphicsView *>();
            auto *largerFace = named<QPushButton>(*viewer, u"Enlarge pinout…"_s);
            QVERIFY(face && largerFace);
            QTimer::singleShot(0, viewer, [&] {
                if (auto *full = qobject_cast<QDialog *>(QApplication::activeModalWidget()); full && full != viewer) {
                    enlarged = full->findChild<QGraphicsView *>() == face;
                    full->reject();
                }
            });
            largerFace->click();
            returned = viewer->findChild<QGraphicsView *>() == face;
        });
        showConnectorPreview(&reopened, connector.id, nullptr);
        QVERIFY(enlarged && returned);
        QCOMPARE(reopened.model()->harness().connectors, harness.connectors);
        QVERIFY(stored.open(QIODevice::ReadOnly));
        QCOMPARE(stored.readAll(), bytes);
    }

    void reviewedManufacturerCatalogRoundTrip()
    {
        namespace cat = io::catalog;
        const auto before = catalogReview124();
        QCOMPARE(before.catalogParts.size(), size_t(203));
        auto library = before;
        for (const auto &path : libraryStore::bundledCatalogReview125Paths()) {
            QFile pack(path);
            QVERIFY(pack.open(QIODevice::ReadOnly));
            const auto bytes = pack.readAll();
            const auto preview = cat::previewPack(bytes, library);
            QVERIFY2(preview.error.isEmpty(), qPrintable(preview.error));
            for (const auto &row : preview.rows) QCOMPARE(row.change, cat::Change::Add);
            library = cat::apply(library, preview);
            const auto repeat = cat::previewPack(bytes, library);
            QVERIFY2(repeat.error.isEmpty(), qPrintable(repeat.error));
            for (const auto &row : repeat.rows) QCOMPARE(row.change, cat::Change::Duplicate);
            QCOMPARE(cat::apply(library, repeat), library);
        }
        QCOMPARE(library, catalogReview126());
        QSet<QPair<QString,QString>> identities;
        for (const auto &part : library.catalogParts) {
            const auto key = qMakePair(part.value(u"manufacturer").toString().toCaseFolded(),
                part.value(u"partNumber").toString().toCaseFolded());
            QVERIFY(!identities.contains(key));
            identities.insert(key);
        }
        QCOMPARE(identities.size(), 434);
        QVERIFY(!identities.contains({u"te connectivity"_s,u"0462-004-1631"_s}));

        const auto plug = u"HDP26-24-91SN-P064"_s;
        const auto receptacle = u"HDP24-24-91PN-P064"_s;
        for (const auto &pair : {qMakePair(plug, receptacle), qMakePair(receptacle, plug)}) {
            const auto *record = documentedConnector(library, u"TE Connectivity"_s, pair.first);
            QVERIFY(record);
            QCOMPARE(record->value(u"cavityCount").toInt(), 9);
            QVERIFY(record->value(u"physicalFaces").toArray().isEmpty());
            const auto mates = record->value(u"compatibleMates").toArray();
            QCOMPARE(mates.size(), 1);
            QCOMPARE(mates.first().toObject().value(u"partNumber").toString(), pair.second);
            QVERIFY(compatibleConnectorAccessories(library, *record, u"backshell").empty());
        }

        Document doc;
        doc.model()->setUserLibrary(library);
        Harness harness;
        harness.info.name = u"CatalogReview1.25 manufacturer parts"_s;
        auto connector = testing::connector(u"hdp20"_s, 1);
        connector.label = u"HDP20 sample"_s;
        harness.connectors.push_back(connector);
        Splice splice;
        splice.id = u"jiffy"_s;
        splice.label = u"Jiffy housing sample"_s;
        harness.splices.push_back(splice);
        harness.schematic.placements[connector.id].position = {120, 80};
        harness.schematic.placements[splice.id].position = {440, 140};
        doc.model()->reset(harness);
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto output = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR", temp.path());
        QString error;
        QVERIFY2(doc.writeCopy(QDir(output).filePath(u"CatalogReview125_Assignment_Test.tbh"_s), &error),
                 qPrintable(error));

        ConnectorPanel connectorPanel(&doc);
        connectorPanel.setConnector(connector.id);
        auto *number = named<QLineEdit>(connectorPanel, u"Connector part number"_s);
        QVERIFY(number);
        bool sawNine = false;
        QTimer::singleShot(0, &connectorPanel, [&] {
            auto *notice = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            QVERIFY(notice);
            const auto close = qScopeGuard([&] { if (!sawNine) notice->reject(); });
            QVERIFY(notice->text().contains(u"9 positions documented"));
            for (auto *button : notice->buttons()) {
                if (button->text() != u"Use schematic positions") continue;
                sawNine = true;
                button->click();
                break;
            }
        });
        QVERIFY(chooseHousingField(number, plug));
        QVERIFY(sawNine);
        QCOMPARE(doc.model()->harness().connectors.front().pins.size(), size_t(9));
        QCOMPARE(doc.model()->harness().connectors.front().partNumber, plug);

        SplicePanel splicePanel(&doc);
        splicePanel.setSplice(splice.id);
        auto *choose = named<QPushButton>(splicePanel, u"Choose Splice from Catalog…"_s);
        if (!choose) {
            for (auto *button : splicePanel.findChildren<QPushButton *>())
                if (button->text() == u"Choose Splice from Catalog…") choose = button;
        }
        QVERIFY(choose);
        bool picked = false;
        QTimer::singleShot(0, &splicePanel, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([&] { if (!picked) dialog->reject(); });
            auto *picker = dialog->findChild<CatalogPicker *>();
            auto *buttons = dialog->findChild<QDialogButtonBox *>();
            QVERIFY(picker && buttons);
            auto *search = named<QLineEdit>(*picker, u"Search catalog choices"_s);
            QVERIFY(search);
            search->setText(u"JS-12-00"_s);
            QCOMPARE(results(*picker)->count(), 1);
            QVERIFY(selectChoice(*picker, results(*picker)->item(0)->data(Qt::UserRole).toString()));
            picked = true;
            buttons->button(QDialogButtonBox::Ok)->click();
        });
        choose->click();
        QVERIFY(picked);

        const auto file = QDir(output).filePath(u"CatalogReview125_Manufacturer_Parts.tbh"_s);
        QVERIFY2(doc.saveAs(file, &error), qPrintable(error));
        Document reopened;
        reopened.model()->setUserLibrary({});
        QVERIFY2(reopened.open(file, &error), qPrintable(error));
        const auto &saved = reopened.model()->harness();
        QCOMPARE(saved.connectors, doc.model()->harness().connectors);
        QCOMPARE(saved.splices, doc.model()->harness().splices);
        QVERIFY(saved.wires.empty());
        for (const auto &ref : {saved.connectors.front().extra.value(u"catalogRef").toString(),
                               saved.splices.front().extra.value(u"catalogRef").toString()})
            QVERIFY(catalogPartByReference(reopened.model()->library(), ref));
        const auto bom = bom::buildBom(saved, reopened.model()->library());
        QCOMPARE(bom.parts.size(), size_t(2));
        for (const auto &pn : {plug, u"JS-12-00"_s}) {
            QVERIFY(std::any_of(bom.parts.begin(), bom.parts.end(), [&](const auto &row) {
                return row.partNumber == pn && row.quantity == 1;
            }));
        }
    }

    void reviewedManufacturerUpdateExistingProfile()
    {
        namespace cat = io::catalog;
        auto prior = catalogReview124();
        QCOMPARE(prior.catalogParts.size(), size_t(203));
        const auto full = libraryStore::defaultLibrary();
        const auto part = [&](QStringView pn) {
            const auto it = std::find_if(full.catalogParts.begin(), full.catalogParts.end(), [&](const auto &p) {
                return p.value(u"partNumber").toString() == pn;
            });
            return it == full.catalogParts.end() ? QJsonObject{} : *it;
        };
        auto locked = part(u"HDP26-24-91SN-P064");
        const auto removed = part(u"114018");
        QVERIFY(!locked.isEmpty() && !removed.isEmpty());
        locked.remove(u"packVersion");
        locked[u"notes"] = u"Retain local housing notes"_s;
        locked[u"locked"] = true;
        prior.catalogParts.push_back(locked);
        const QJsonObject custom{{u"schemaVersion"_s,1},{u"category"_s,u"contacts-seals-plugs"_s},
            {u"type"_s,u"contact"_s},{u"manufacturer"_s,u"Fixture"_s},{u"partNumber"_s,u"CR125-LOCAL"_s}};
        prior.catalogParts.push_back(custom);
        prior.libraryExtra[u"deletedCatalogIdentities"] = QJsonArray{cat::identity(removed)};
        QString error;
        QVERIFY2(libraryStore::saveUserLibrary(prior, &error), qPrintable(error));
        QCOMPARE(libraryStore::loadUserLibrary(&error), prior);
        LibraryDialog library(prior);
        auto *page = library.findChild<CatalogPage *>();
        QVERIFY(page);
        auto *update = named<QPushButton>(*page, u"Update Library"_s);
        if (!update) {
            for (auto *button : page->findChildren<QPushButton *>())
                if (button->text() == u"Update Library") update = button;
        }
        QVERIFY(update && update->menu());

        const auto inspect = [&](bool apply) {
            bool inspected = false;
            bool summary = false;
            QTimer::singleShot(0, &library, [&] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                const auto close = qScopeGuard([&] { if (!inspected) dialog->reject(); });
                auto *rows = named<QTableWidget>(*dialog, u"Import decisions"_s);
                auto *buttons = dialog->findChild<QDialogButtonBox *>();
                QVERIFY(rows && buttons);
                QCOMPARE(rows->rowCount(), 231);
                int additions = 0;
                for (int i=0; i<rows->rowCount(); ++i) {
                    const auto label = rows->item(i,3)->text();
                    const bool checked = rows->item(i,0)->checkState() == Qt::Checked;
                    if (label.contains(u"HDP26-24-91SN-P064")) {
                        QVERIFY(rows->item(i,4)->text().contains(u"locked"));
                        QVERIFY(!checked);
                    } else if (label.contains(u"114018")) {
                        QVERIFY(rows->item(i,4)->text().contains(u"Previously deleted"));
                        QVERIFY(!checked);
                    } else {
                        QCOMPARE(rows->item(i,2)->text(), u"Missing"_s);
                        QVERIFY(checked);
                        ++additions;
                    }
                }
                QCOMPARE(additions, 229);
                inspected = true;
                if (!apply) { dialog->reject(); return; }
                QTimer::singleShot(0, &library, [&] {
                    if (auto *notice = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                        summary = notice->text().contains(u"229 record(s) added, 0 changed");
                        notice->accept();
                    }
                });
                buttons->button(QDialogButtonBox::Apply)->click();
            });
            page->reviewMissingPacks(libraryStore::bundledCatalogReview125Paths(), true);
            return inspected && (!apply || summary);
        };
        QVERIFY(inspect(false));
        QCOMPARE(library.library(), prior);
        QVERIFY(inspect(true));
        QCOMPARE(libraryStore::loadUserLibrary(&error), prior);
        library.accept();
        QVERIFY2(libraryStore::saveUserLibrary(library.library(), &error), qPrintable(error));
        const auto saved = libraryStore::loadUserLibrary(&error);
        QCOMPARE(saved.catalogParts.size(), size_t(434));
        for (const auto &record : prior.catalogParts)
            QVERIFY(std::find(saved.catalogParts.begin(), saved.catalogParts.end(), record) != saved.catalogParts.end());
        QVERIFY(std::none_of(saved.catalogParts.begin(), saved.catalogParts.end(), [&](const auto &p) {
            return cat::identity(p) == cat::identity(removed);
        }));
        LibraryDialog reopened(saved);
        auto *reopenedPage = reopened.findChild<CatalogPage *>();
        QVERIFY(reopenedPage);
        for (const auto &path : libraryStore::bundledCatalogReview125Paths()) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadOnly));
            const auto preview = cat::previewPack(file.readAll(), saved);
            QVERIFY2(preview.error.isEmpty(), qPrintable(preview.error));
            // The ordinary import preview detects the same remaining deleted
            // identity. The bundled reviewer restores it only by explicit choice.
            for (const auto &row : preview.rows)
                if (row.change == cat::Change::Add) QCOMPARE(cat::identity(row.incoming), cat::identity(removed));
        }

        bool noDefaults = false;
        QTimer::singleShot(0, &reopened, [&] {
            auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(modal);
            const auto close = qScopeGuard([&] { modal->reject(); });
            auto *rows = named<QTableWidget>(*modal, u"Import decisions"_s);
            QVERIFY(rows);
            QCOMPARE(rows->rowCount(), 2);
            noDefaults = rows->item(0,0)->checkState() != Qt::Checked && rows->item(1,0)->checkState() != Qt::Checked;
        });
        reopenedPage->reviewMissingPacks(libraryStore::bundledCatalogReview125Paths(), true);
        QVERIFY(noDefaults);
        QCOMPARE(reopened.library(), saved);
        QVERIFY(QFile::remove(libraryStore::userLibraryPath()));
    }

    void dtmKeyDOfflinePackCustomerWorkflow()
    {
        // Same delivered bytes, copied out of the test-only resource to exercise
        // the customer's ordinary offline JSON file picker (no application changes).
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto packPath = temp.filePath(u"te-dtm-12-key-d-2026-12.json"_s);
        QVERIFY(QFile::copy(u":/test-catalog/te-dtm-12-key-d-2026-12.json"_s, packPath));
        QFile pack(packPath); QVERIFY(pack.open(QIODevice::ReadOnly));
        const auto bytes = pack.readAll(); pack.close();
        const auto originalName = QCoreApplication::applicationName();
        const bool nativeDialogs = !QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        // Native Windows widgets are used by this suite; use the Qt file picker
        // for reproducible selection on all three platforms, not OS shell automation.
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, true);
        QCoreApplication::setApplicationName(QUuid::createUuid().toString(QUuid::WithoutBraces));
        const auto restore = qScopeGuard([&] {
            QFile::remove(libraryStore::userLibraryPath());
            QFile::remove(libraryStore::userLibraryBackupPath());
            QCoreApplication::setApplicationName(originalName);
            QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, !nativeDialogs);
        });
        QVERIFY(!QFile::exists(libraryStore::userLibraryPath()));
        QString error;
        const Library fresh = catalogReview123();
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(fresh.catalogParts.size(), size_t(184));
        QVERIFY2(libraryStore::saveUserLibrary(fresh, &error), qPrintable(error));
        const auto preview = io::catalog::previewPack(bytes, fresh);
        QVERIFY2(preview.error.isEmpty(), qPrintable(preview.error));
        QCOMPARE(preview.packVersion, u"te-dtm-12-key-d-2026-12.1"_s);
        QCOMPARE(preview.rows.size(), size_t(7));
        QList<int> conflicts;
        for (const auto &row : preview.rows) {
            QVERIFY(row.change == io::catalog::Change::Add || row.change == io::catalog::Change::Conflict);
            if (row.change == io::catalog::Change::Conflict) conflicts.append(row.line);
        }
        QCOMPARE(conflicts.size(), qsizetype(3));
        auto expectedFresh = io::catalog::apply(fresh, preview, conflicts);
        const auto beforeImport = io::catalog::records(fresh);
        QStringList imported;
        for (const auto &part : io::catalog::records(expectedFresh)) {
            if (std::find(beforeImport.begin(), beforeImport.end(), part) == beforeImport.end())
                imported.append(io::catalog::identity(part));
        }
        imported.sort();
        QCOMPARE(imported.size(), 7);
        expectedFresh.libraryExtra[u"importedCatalogIdentities"] = QJsonArray::fromStringList(imported);
        QCOMPARE(expectedFresh.catalogParts.size(), size_t(188));
        const auto find = [](const Library &lib, const QString &pn) -> const QJsonObject * {
            const auto at = std::find_if(lib.catalogParts.begin(), lib.catalogParts.end(), [&](const auto &p) {
                return p.value(u"partNumber").toString() == pn;
            });
            return at == lib.catalogParts.end() ? nullptr : &*at;
        };
        // Review actual file import, with unchanged conflicts unchecked. Select
        // only the documented updates deliberately; never change a locked row.
        const auto import = [&](LibraryDialog &library, int adds, int changes, int locked, bool cancel, bool repeat) {
            auto *page = library.findChild<CatalogPage *>();
            QAction *action = nullptr;
            for (auto *button : page->findChildren<QPushButton *>()) if (button->menu())
                for (auto *a : button->menu()->actions()) if (a->text().startsWith(u"Import an offline pack or CSV"_s)) action = a;
            if (!action) return false;
            int phase = 0;
            bool reviewOk = false, summaryOk = false;
            QTimer driver, timeout;
            connect(&timeout, &QTimer::timeout, &library, [] {
                if (auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                    qWarning().noquote() << "DTM import timed out in" << modal->windowTitle();
                    if (auto *message = qobject_cast<QMessageBox *>(modal)) qWarning().noquote() << message->text();
                    modal->reject();
                }
            });
            connect(&driver, &QTimer::timeout, &library, [&] {
                auto *modal = QApplication::activeModalWidget();
                if (auto *files = qobject_cast<QFileDialog *>(modal); files && phase == 0) {
                    // QFileDialog remembers its previous directory. On repeated
                    // imports selectFile() can race the asynchronous file model.
                    // Enter the full path in the real filename editor after the
                    // dialog has opened, then activate its Open button.
                    auto *filename = files->findChild<QLineEdit *>(u"fileNameEdit"_s);
                    auto *box = files->findChild<QDialogButtonBox *>();
                    auto *open = box ? box->button(QDialogButtonBox::Open) : nullptr;
                    if (!filename || !open) return;
                    files->setDirectory(temp.path());
                    phase = 1;
                    QTimer::singleShot(150, files, [filename,open,packPath] {
                        filename->setText(packPath);
                        QTimer::singleShot(0, open, &QPushButton::click);
                    });
                } else if (auto *message = qobject_cast<QMessageBox *>(modal); message && phase == 2) {
                    summaryOk = repeat ? message->text().contains(u"0 records added, 0 changed"_s)
                        : message->text().contains(u"%1 record(s) added, %2 changed"_s.arg(adds).arg(changes));
                    if (!summaryOk) qWarning().noquote() << "DTM import unexpected summary:" << message->text();
                    phase = 3; message->accept();
                } else if (auto *review = qobject_cast<QDialog *>(modal)) {
                    auto *table = named<QTableWidget>(*review, u"Import decisions"_s);
                    auto *buttons = review->findChild<QDialogButtonBox *>();
                    if (!table || !buttons) return;
                    if (phase == 3 && repeat) { phase = 4; QTimer::singleShot(0, buttons->button(QDialogButtonBox::Cancel), &QPushButton::click); return; }
                    if (phase != 1) return;
                    int a = 0, c = 0, l = 0, d = 0;
                    reviewOk = table->rowCount() == 7;
                    for (int i = 0; i < table->rowCount(); ++i) {
                        auto *choice = table->item(i, 0);
                        const auto status = table->item(i, 2)->text();
                        if (status == u"Add") { ++a; reviewOk &= choice->checkState() == Qt::Checked; }
                        else if (status == u"Conflict") { ++c; reviewOk &= choice->checkState() == Qt::Unchecked; if (!cancel && !repeat) choice->setCheckState(Qt::Checked); }
                        else if (status == u"Locked") { ++l; reviewOk &= !choice->data(Qt::CheckStateRole).isValid(); }
                        else if (status == u"Duplicate") ++d;
                        else reviewOk = false;
                    }
                    reviewOk &= a == adds && c == changes && l == locked && d == (repeat ? 7-locked : 0);
                    phase = 2;
                    // Apply opens a nested summary message; queue the click so the
                    // repeating driver is not blocked inside its own timeout.
                    QTimer::singleShot(0, buttons->button(cancel ? QDialogButtonBox::Cancel : QDialogButtonBox::Apply), &QPushButton::click);
                }
            });
            driver.start(20); timeout.start(8000);
            action->trigger();
            driver.stop(); timeout.stop();
            const bool ok = reviewOk && (cancel ? phase == 2 : summaryOk);
            if (!ok) qWarning() << "DTM import driver:" << phase << reviewOk << summaryOk << adds << changes << locked << cancel << repeat;
            return ok;
        };
        LibraryDialog first(fresh);
        QVERIFY(import(first, 4, 3, 0, true, false));
        QVERIFY(first.library() == fresh);
        QVERIFY(import(first, 4, 3, 0, false, false));
        QVERIFY(first.library() == expectedFresh);
        QVERIFY(libraryStore::loadUserLibrary(&error) == fresh); // outer OK not yet saved
        first.accept();
        QVERIFY2(libraryStore::saveUserLibrary(first.library(), &error), qPrintable(error));
        QVERIFY(libraryStore::loadUserLibrary(&error) == expectedFresh);
        LibraryDialog repeatFresh(expectedFresh);
        QVERIFY(import(repeatFresh, 0, 0, 0, false, true));
        QVERIFY(repeatFresh.library() == expectedFresh);

        // Old saved project holds the old connector evidence, pin ID and exact reference.
        const auto *oldRec = find(fresh, u"DTM04-12PD"_s); QVERIFY(oldRec);
        Document prior; prior.model()->setUserLibrary(fresh);
        Harness before; auto saved = testing::connector(u"OLD"_s,12);
        saved.manufacturer = u"TE Connectivity"_s; saved.partNumber = u"DTM04-12PD"_s;
        saved.extra[u"catalogRef"] = catalogReference(*oldRec);
        before.connectors = {saved}; prior.model()->reset(before);
        const auto priorPath = temp.filePath(u"pre-update.tbh"_s);
        QVERIFY2(prior.saveAs(priorPath, &error), qPrintable(error));

        // Representative existing profile, including a locked plug and a user-created record.
        Library existing = fresh;
        QJsonObject lockedPlug;
        for (auto &part : existing.catalogParts) if (part.value(u"partNumber").toString() == u"0413-204-2005") {
            part[u"locked"] = true; part[u"notes"] = u"Local locked plug evidence"_s; lockedPlug = part;
        }
        QVERIFY(!lockedPlug.isEmpty());
        const QJsonObject custom{{u"schemaVersion"_s,1},{u"category"_s,u"contacts-seals-plugs"_s},
            {u"type"_s,u"contact"_s},{u"manufacturer"_s,u"Test only"_s},{u"partNumber"_s,u"MY-CUSTOM-CONTACT"_s}};
        existing.catalogParts.push_back(custom);
        QVERIFY2(libraryStore::saveUserLibrary(existing, &error), qPrintable(error));
        LibraryDialog update(libraryStore::loadUserLibrary(&error));
        QVERIFY(import(update, 4, 2, 1, false, false));
        const auto revised = update.library();
        QCOMPARE(revised.catalogParts.size(), size_t(189));
        QVERIFY(*find(revised,u"0413-204-2005"_s) == lockedPlug);
        QVERIFY(*find(revised,u"MY-CUSTOM-CONTACT"_s) == custom);
        QVERIFY(libraryStore::loadUserLibrary(&error) == existing);
        update.accept();
        QVERIFY2(libraryStore::saveUserLibrary(revised,&error),qPrintable(error));
        const auto loaded = libraryStore::loadUserLibrary(&error);
        QVERIFY(loaded == revised);
        LibraryDialog again(loaded);
        QVERIFY(import(again, 0, 0, 1, false, true));
        QVERIFY(again.library() == loaded);
        Document oldCopy; oldCopy.model()->setUserLibrary(loaded);
        QVERIFY2(oldCopy.open(priorPath,&error),qPrintable(error));
        QCOMPARE(oldCopy.model()->harness().connectors,before.connectors);
        QVERIFY(*catalogConnectorRecord(oldCopy.model()->library(),saved) == *oldRec);

        // Search all new/revised rows in the actual category-specific catalog table.
        auto *catalog = again.findChild<CatalogPage *>(); QVERIFY(catalog);
        auto *search = named<QLineEdit>(*catalog,u"Search parts and sources"_s);
        auto *table = named<QTableWidget>(*catalog,u"Catalog results"_s);
        auto *details = named<QTextBrowser>(*catalog,u"Catalog part details"_s);
        QVERIFY(search && table && details);
        const auto checkCategory = [&](const QString &category,const QString &pn,bool catalogOnly) {
            catalog->restrictToCategory(category); search->setText(pn);
            for (int i=0;i<table->rowCount();++i) if (table->item(i,2)->text()==pn) {
                table->selectRow(i); return details->toPlainText().contains(u"Catalog only"_s)==catalogOnly;
            }
            return false;
        };
        for (const auto &pn : {u"DTM04-12PD"_s,u"DTM06-12SD"_s}) QVERIFY(checkCategory(u"connectors"_s,pn,false));
        for (const auto &pn : {u"0460-202-20141"_s,u"0462-201-20141"_s,u"0413-204-2005"_s}) QVERIFY(checkCategory(u"contacts-seals-plugs"_s,pn,false));
        for (const auto &pn : {u"DTM12P-BT"_s,u"DTM12S-BT"_s}) QVERIFY(checkCategory(u"boots-backshells"_s,pn,true));
        const auto *pinHousing=find(loaded,u"DTM04-12PD"_s), *socketHousing=find(loaded,u"DTM06-12SD"_s);
        QVERIFY(pinHousing && socketHousing);
        QVERIFY(!pinHousing->contains(u"physicalFaces") && !pinHousing->contains(u"cavities"));
        QCOMPARE(socketHousing->value(u"cavities").toArray().size(),qsizetype(12));
        QVERIFY(connectorCatalogError(*socketHousing).isEmpty());
        const auto face=socketHousing->value(u"physicalFaces").toArray().first().toObject();
        QCOMPARE(face.value(u"view").toString(),u"mating"_s);
        const auto cavities=face.value(u"cavities").toArray();
        QCOMPARE(cavities.first().toObject().value(u"label").toString(),u"6"_s);
        QCOMPARE(cavities.last().toObject().value(u"label").toString(),u"12"_s);
        QVERIFY(!catalogConnectorFaceIllustration(*socketHousing).isNull());
        // Real connector selector and pin-cell delegate, in a newly designed project.
        Document doc; doc.model()->setUserLibrary(loaded); Harness project;
        auto p=testing::connector(u"P"_s,1), s=testing::connector(u"S"_s,1);
        project.connectors={p,s}; doc.model()->reset(project);
        ConnectorPanel panel(&doc); panel.resize(800,850); panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        panel.setConnector(p.id);
        auto *pn=named<QLineEdit>(panel,u"Connector part number"_s); QVERIFY(pn);
        bool warned=false;
        QTimer::singleShot(0,&panel,[&]{if(auto *message=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            for(auto *button:message->buttons()) if(button->text()==u"Use schematic positions") { warned=true;button->click();return; }
            message->reject();
        }});
        QVERIFY(chooseHousingField(pn,u"DTM04-12PD"_s)); QVERIFY(warned);
        QCOMPARE(doc.model()->find<Connector>(p.id)->pins.size(),size_t(12));
        auto *mates=named<QComboBox>(panel,u"Documented mating options"_s); QVERIFY(mates && mates->findData(u"DTM06-12SD"_s)>=0);
        const auto assign = [&](int row, int column, const QString &part) {
            auto *pins=named<QTableView>(panel,u"Pins"_s); if(!pins)return false;
            const auto index=pins->model()->index(row,column); pins->setCurrentIndex(index); pins->scrollTo(index); pins->edit(index); QCoreApplication::processEvents();
            QLineEdit *editor=nullptr; for(auto *line:pins->findChildren<QLineEdit *>()) if(line->isVisible()&&line->completer())editor=line;
            if(!editor)return false;
            auto *completion=editor->completer(); QModelIndex option;
            for(int i=0;i<completion->model()->rowCount();++i) { auto candidate=completion->model()->index(i,0); if(candidate.data(Qt::UserRole).toString()==part)option=candidate; }
            if(!option.isValid()||!option.data().toString().contains(u"made for"_s))return false;
            editor->setText(part); completion->popup()->hide(); QTest::keyClick(editor,Qt::Key_Return); QCoreApplication::processEvents();
            return true;
        };
        QVERIFY(assign(0,PinTableModel::Terminal,u"0460-202-20141"_s));
        QVERIFY(assign(1,PinTableModel::PlugPart,u"0413-204-2005"_s));
        panel.setConnector(s.id);
        QVERIFY(chooseHousingField(pn,u"DTM06-12SD"_s));
        QCOMPARE(doc.model()->find<Connector>(s.id)->pins.size(),size_t(12));
        QVERIFY(mates->findData(u"DTM04-12PD"_s)>=0);
        QVERIFY(assign(0,PinTableModel::Terminal,u"0462-201-20141"_s));
        const auto &actualP=*doc.model()->find<Connector>(p.id), &actualS=*doc.model()->find<Connector>(s.id);
        QCOMPARE(actualP.pins[0].terminalPartNumber,u"0460-202-20141"_s);
        QVERIFY(actualP.pins[1].isCavityPlug && actualP.pins[1].plugPartNumber==u"0413-204-2005");
        QCOMPARE(actualS.pins[0].terminalPartNumber,u"0462-201-20141"_s);
        QCOMPARE(actualP.extra.value(u"catalogRef").toString(),catalogReference(*pinHousing));
        QCOMPARE(actualS.extra.value(u"catalogRef").toString(),catalogReference(*socketHousing));
        const auto expected=doc.model()->harness().connectors;
        const auto projectPath=temp.filePath(u"dtm-key-d.tbh"_s);
        QVERIFY2(doc.saveAs(projectPath,&error),qPrintable(error));
        Document reopen; reopen.model()->setUserLibrary({});
        QVERIFY2(reopen.open(projectPath,&error),qPrintable(error));
        QCOMPARE(reopen.model()->harness().connectors,expected);
        QVERIFY(*catalogConnectorRecord(reopen.model()->library(),expected[1])==*socketHousing);
        QVERIFY(find(reopen.model()->library(),u"0460-202-20141"_s));
        QVERIFY(find(reopen.model()->library(),u"0462-201-20141"_s));
        QVERIFY(find(reopen.model()->library(),u"0413-204-2005"_s));
        QSet<QString> identities;
        for(const auto &part:loaded.catalogParts) identities.insert(io::catalog::identity(part));
        QCOMPARE(identities.size(),qsizetype(189));
    }

    void pro8BundledUpdateExplicitReview()
    {
        // Build an exact old default in memory from the six unchanged starter
        // resources; customize two records and retain a locally created part.
        Library old;
        for (const auto &path : libraryStore::bundledCatalogPaths()) {
            QFile pack(path); QVERIFY(pack.open(QIODevice::ReadOnly));
            const auto preview = io::catalog::previewPack(pack.readAll(), old);
            QVERIFY2(preview.error.isEmpty(), qPrintable(preview.error));
            old = io::catalog::apply(old, preview);
        }
        QCOMPARE(old.catalogParts.size(), size_t(151));
        QJsonObject locked;
        for (auto &record : old.catalogParts) {
            if (record.value(u"partNumber").toString() == u"1473416-1") {
                record[u"notes"] = u"Keep my locked housing"_s;
                record[u"locked"] = true;
                locked = record;
            }
        }
        QVERIFY(!locked.isEmpty());
        const QJsonObject custom{{u"schemaVersion"_s, 1}, {u"category"_s, u"contacts-seals-plugs"_s},
            {u"type"_s, u"contact"_s}, {u"manufacturer"_s, u"Test only"_s},
            {u"partNumber"_s, u"MY-RETAINED-CONTACT"_s}};
        old.catalogParts.push_back(custom);
        QString error;
        QVERIFY2(libraryStore::saveUserLibrary(old, &error), qPrintable(error));
        const auto activePath = libraryStore::userLibraryPath();
        QFile active(activePath); QVERIFY(active.open(QIODevice::ReadOnly));
        const auto before = active.readAll(); active.close();
        const auto existing = libraryStore::loadUserLibrary(&error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(existing == old);
        QVERIFY(active.open(QIODevice::ReadOnly)); QCOMPARE(active.readAll(), before); active.close();
        LibraryDialog dialog(existing);
        auto *page = dialog.findChild<CatalogPage *>(); QVERIFY(page);

        bool correctPreview = false, accepted = false;
        int phase = 0;
        QTimer driver, deadline;
        connect(&deadline, &QTimer::timeout, &dialog, [] {
            if (auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget())) modal->reject();
        });
        connect(&driver, &QTimer::timeout, &dialog, [&] {
            auto *modal = QApplication::activeModalWidget();
            if (auto *message = qobject_cast<QMessageBox *>(modal)) {
                accepted = message->text().contains(u"9 record(s) added, 1 changed"_s);
                message->accept(); return;
            }
            auto *window = qobject_cast<QDialog *>(modal);
            if (!window) return;
            auto *decisions = named<QTableWidget>(*window, u"Import decisions"_s);
            auto *buttons = window->findChild<QDialogButtonBox *>();
            if (!decisions || !buttons) return;
            if (phase == 0) {
                correctPreview = decisions->rowCount() == 12;
                phase = 1;
                QTimer::singleShot(0, buttons->button(QDialogButtonBox::Cancel), &QPushButton::click);
            } else if (phase == 1) {
                bool aFound = false, bLocked = false, cUnchecked = false;
                for (int r = 0; r < decisions->rowCount(); ++r) {
                    const auto name = decisions->item(r, 3)->text();
                    if (name.contains(u"4-1437290-1"_s)) {
                        aFound = decisions->item(r, 0)->checkState() == Qt::Unchecked;
                        decisions->item(r, 0)->setCheckState(Qt::Checked);
                    } else if (name.contains(u"1473416-1"_s)) {
                        bLocked = decisions->item(r, 2)->text().contains(u"Locked"_s, Qt::CaseInsensitive);
                    } else if (name.contains(u"4-1437290-0"_s)) {
                        cUnchecked = decisions->item(r, 0)->checkState() == Qt::Unchecked;
                    }
                }
                correctPreview &= aFound && bLocked && cUnchecked;
                phase = 2;
                QTimer::singleShot(0, buttons->button(QDialogButtonBox::Apply), &QPushButton::click);
            }
        });
        deadline.start(5000); driver.start(10);
        page->reviewMissingPacks({libraryStore::bundledPro8UpdatePath()}, true);
        QVERIFY(correctPreview && phase == 1);
        QVERIFY(dialog.library() == old);
        page->reviewMissingPacks({libraryStore::bundledPro8UpdatePath()}, true);
        deadline.stop(); driver.stop();
        QVERIFY(correctPreview && accepted && phase == 2);
        dialog.accept();
        const auto reviewed = dialog.library();
        QCOMPARE(reviewed.catalogParts.size(), size_t(161));
        QVERIFY(std::find(reviewed.catalogParts.begin(), reviewed.catalogParts.end(), locked) != reviewed.catalogParts.end());
        QVERIFY(std::find(reviewed.catalogParts.begin(), reviewed.catalogParts.end(), custom) != reviewed.catalogParts.end());
        const auto *a = documentedConnector(reviewed, u"TE Connectivity"_s, u"4-1437290-1"_s);
        const auto *c = documentedConnector(reviewed, u"TE Connectivity"_s, u"4-1437290-0"_s);
        QVERIFY(a && c);
        QCOMPARE(a->value(u"terminals").toArray().size(), qsizetype(3));
        QVERIFY(!c->contains(u"terminals"));
        QVERIFY(active.open(QIODevice::ReadOnly)); QCOMPARE(active.readAll(), before); active.close();
        QVERIFY2(libraryStore::saveUserLibrary(reviewed, &error), qPrintable(error));
        QVERIFY(libraryStore::loadUserLibrary(&error) == reviewed);
        QFile backup(libraryStore::userLibraryBackupPath()); QVERIFY(backup.open(QIODevice::ReadOnly));
        QCOMPARE(backup.readAll(), before); backup.close();
        QVERIFY(QFile::remove(activePath));
    }

    void existingProfileUpdateActualUiTapeAndNativeConnector()
    {
        // Synthetic isolated 1.3-era profile: retain native housing, imported RT-375 and
        // a locked user note; the two reviewed new packs have never been installed.
        Library existing = catalogReview123();
        std::erase_if(existing.catalogParts, [](const auto &p) {
            return p.value(u"packVersion").toString() == u"tesa-tape-2026-12.1" ||
                   p.value(u"packVersion").toString() == u"te-connectors-2026-12.2" ||
                   p.value(u"packVersion").toString() == u"te-pro8-abc-termination-2026-12.1";
        });
        existing.catalogVersions.removeAll(u"tesa-tape-2026-12.1"_s);
        existing.catalogVersions.removeAll(u"te-connectors-2026-12.2"_s);
        existing.catalogVersions.removeAll(u"te-pro8-abc-termination-2026-12.1"_s);
        auto custom = std::find_if(existing.catalogParts.begin(), existing.catalogParts.end(), [](const auto &p) {
            return p.value(u"partNumber").toString() == u"NB17592001";
        });
        QVERIFY(custom != existing.catalogParts.end());
        (*custom)[u"notes"] = u"Keep the existing user record"_s;
        (*custom)[u"locked"] = true;
        const auto retained = *custom;
        QString error;
        QVERIFY2(libraryStore::saveUserLibrary(existing, &error), qPrintable(error));
        LibraryDialog dialog(libraryStore::loadUserLibrary(&error));
        auto *page = dialog.findChild<CatalogPage *>();
        QVERIFY(page);
        auto *table = named<QTableWidget>(*page, u"Catalog results"_s);
        page->restrictToCategory(u"tape-wrap"_s);
        QCOMPARE(table->rowCount(), 3);
        QAction *review = nullptr;
        for (auto *button : page->findChildren<QPushButton *>())
            if (button->menu()) for (auto *action : button->menu()->actions())
                if (action->text() == u"Review All Missing Library Updates"_s) review = action;
        QVERIFY(review);
        bool reviewed = false, emptyReported = false, applied = false;
        int phase = 0;
        QTimer driver;
        QTimer reviewDeadline;
        reviewDeadline.setSingleShot(false);
        connect(&reviewDeadline, &QTimer::timeout, &dialog, [] {
            if (auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget())) modal->reject();
        });
        connect(&driver, &QTimer::timeout, &dialog, [&] {
            auto *modal = QApplication::activeModalWidget();
            if (auto *message = qobject_cast<QMessageBox *>(modal)) {
                if (message->text().contains(u"0 records added"_s)) emptyReported = true;
                if (message->text().contains(u"%1 record(s) added"_s.arg(currentStockCount - 84))) applied = true;
                message->accept();
            } else if (auto *window = qobject_cast<QDialog *>(modal)) {
                auto *decisions = named<QTableWidget>(*window, u"Import decisions"_s);
                if (!decisions) return;
                auto *buttons = window->findChild<QDialogButtonBox *>();
                if (!buttons) return;
                if (phase == 0) {
                    int missing = 0;
                    for (int r=0; r<decisions->rowCount(); ++r) {
                        if (decisions->item(r,2)->text() != u"Missing") continue;
                        ++missing;
                        decisions->item(r,0)->setCheckState(Qt::Unchecked);
                    }
                    reviewed = missing == currentStockCount - 84;
                    phase = 1;
                    QTimer::singleShot(0, buttons->button(QDialogButtonBox::Apply), &QPushButton::click);
                } else if (phase == 1 && emptyReported) {
                    for (int r=0; r<decisions->rowCount(); ++r)
                        if (decisions->item(r,2)->text() == u"Missing") decisions->item(r,0)->setCheckState(Qt::Checked);
                    phase = 2;
                    QTimer::singleShot(0, buttons->button(QDialogButtonBox::Apply), &QPushButton::click);
                }
            }
        });
        driver.start(10);
        reviewDeadline.start(20000);
        review->trigger();
        reviewDeadline.stop();
        driver.stop();
        QVERIFY(reviewed && emptyReported && applied);
        QCOMPARE(table->rowCount(), 6);
        dialog.accept();
        QVERIFY2(libraryStore::saveUserLibrary(dialog.library(), &error), qPrintable(error));
        const auto reopened = libraryStore::loadUserLibrary(&error);
        QVERIFY(std::find(reopened.catalogParts.begin(), reopened.catalogParts.end(), retained) != reopened.catalogParts.end());
        QVERIFY(reopened.catalogVersions.contains(u"tesa-tape-2026-12.1"_s));
        QVERIFY(reopened.catalogVersions.contains(u"te-connectors-2026-12.2"_s));

        Document doc;
        doc.model()->setUserLibrary(reopened);
        Harness h;
        h.info.units = Units::Millimeters;
        Connector c; c.id = u"j1"_s; c.label = u"J1"_s; c.pins.push_back(Pin{u"p1"_s, u"1"_s});
        h.connectors.push_back(c);
        h.layoutNodes = {{u"a"_s, LayoutNodeType::Branch, {}, QPointF(0,0)}, {u"b"_s, LayoutNodeType::Branch, {}, QPointF(300,0)}};
        h.layoutSegments = {{u"branch"_s, u"a"_s, u"b"_s, 300}};
        doc.model()->reset(h);
        ConnectorPanel properties(&doc);
        properties.setConnector(c.id);
        auto *pn = named<QLineEdit>(properties, u"Connector part number"_s);
        QVERIFY(pn);
        QVERIFY(chooseHousingField(pn,u"DTM04-4P"_s));
        const auto *selected = doc.model()->find<Connector>(c.id);
        QCOMPARE(selected->manufacturer, u"TE Connectivity"_s);
        QCOMPARE(selected->pins.size(), size_t(4));
        QVERIFY(documentedConnector(doc.model()->library(), selected->manufacturer, selected->partNumber));
        QVERIFY(connectorPreviewTooltip(&doc,c.id).contains(u"data:image/png;base64"_s));
        auto *mates = named<QComboBox>(properties, u"Documented mating options"_s);
        QVERIFY(mates && mates->findData(u"DTM06-4S"_s) >= 0);
        QPushButton *physical = nullptr;
        for (auto *button : properties.findChildren<QPushButton *>())
            if (button->text().startsWith(u"Physical Face / Compatible Parts"_s)) physical = button;
        QVERIFY(physical);
        bool matchingDialog = false;
        QTimer::singleShot(50, &properties, [&] {
            if (auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                auto *details = modal->findChild<QTextBrowser *>();
                matchingDialog = modal->findChild<QGraphicsView *>() && details && details->toPlainText().contains(u"DTM06-4S"_s)
                    && details->toPlainText().contains(u"0460-202-2031"_s);
                modal->accept();
            }
        });
        physical->click();
        QVERIFY(matchingDialog);
        QTemporaryDir project;
        QVERIFY2(doc.saveAs(project.filePath(u"exact-preview.tbh"_s), &error), qPrintable(error));
        Document isolated;
        isolated.model()->setUserLibrary({});
        QVERIFY2(isolated.open(project.filePath(u"exact-preview.tbh"_s), &error), qPrintable(error));
        QVERIFY(connectorPreviewTooltip(&isolated,c.id).contains(u"data:image/png;base64"_s));
        for (const auto &query : {u"dtm4"_s, u"dtm 4"_s, u"dtm4p"_s}) {
            const auto *record = documentedConnector(doc.model()->library(), u"TE Deutsch"_s, u"DTM04-4P"_s);
            QVERIFY(io::catalog::searchRelevance(*record, query));
        }
        bool tapeChoices = false, savedLayer = false;
        bool tapeFailed = false;
        QTimer tapeDriver;
        QTimer tapeDeadline;
        connect(&tapeDeadline, &QTimer::timeout, &dialog, [&] {
            tapeFailed = true;
            if (auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget())) modal->reject();
        });
        connect(&tapeDriver, &QTimer::timeout, &dialog, [&] {
            auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!modal) return;
            if (qobject_cast<QMessageBox *>(modal)) { tapeFailed = true; modal->reject(); return; }
            if (tapeFailed) { modal->reject(); return; }
            if (auto *parts = named<CatalogPicker>(*modal, u"Protection library part"_s)) {
                QString first,second;
                for(int i=0;i<results(*parts)->count();++i){
                    const auto *item=results(*parts)->item(i);
                    if(item->text().contains(u"51036-00060-02"_s))first=item->data(Qt::UserRole).toString();
                    if(item->text().contains(u"51036-01266-02"_s))second=item->data(Qt::UserRole).toString();
                }
                auto *search=named<QLineEdit>(*parts,u"Search catalog choices"_s);
                if(search)search->setText(u"51036, tesa"_s);
                tapeChoices=!first.isEmpty()&&!second.isEmpty()&&search&&results(*parts)->count()==2;
                if(!tapeChoices||!selectChoice(*parts,first)){modal->reject();return;}
                if (auto *measure = named<QLineEdit>(*modal, u"Measured maximum underlying OD"_s)) {
                    measure->setText(u"12"_s); measure->setModified(true);
                }
                auto *buttons = modal->findChild<QDialogButtonBox *>();
                QTimer::singleShot(0, buttons->button(QDialogButtonBox::Ok), &QPushButton::click);
            } else if (modal->windowTitle().contains(u"Branch Layer Manager"_s)) {
                auto *buttons = modal->findChild<QDialogButtonBox *>();
                savedLayer = true;
                QTimer::singleShot(0, buttons->button(QDialogButtonBox::Save), &QPushButton::click);
            }
        });
        tapeDriver.start(10);
        tapeDeadline.start(5000);
        manageProtectionLayers(&doc, u"branch"_s, &properties, true, {}, true);
        tapeDeadline.stop();
        tapeDriver.stop();
        QVERIFY(tapeChoices && savedLayer && !tapeFailed);
        const auto bom = bom::buildBom(doc.model()->harness(), doc.model()->library());
        QCOMPARE(bom.sleeving.size(), size_t(1));
        const double expected = 300.0 / 9.5 * std::hypot(std::numbers::pi * 12, 9.5);
        QVERIFY(std::abs(bom.sleeving.front().lengthMm - expected) < 1e-8);
        const auto path = project.filePath(u"real-tape.tbh"_s);
        QVERIFY2(doc.saveAs(path, &error), qPrintable(error));
        QVERIFY2(isolated.open(path, &error), qPrintable(error));
        const auto restoredBom = tbh::bom::buildBom(isolated.model()->harness(), isolated.model()->library());
        QCOMPARE(restoredBom.sleeving.size(), size_t(1));
        QCOMPARE(restoredBom.sleeving.front().sleevingId, bom.sleeving.front().sleevingId);
        QCOMPARE(restoredBom.sleeving.front().lengthMm, bom.sleeving.front().lengthMm);
        QCOMPARE(isolated.model()->harness().layoutSegments.front().lengthMm, 300.0);
        QVERIFY(QFile::remove(libraryStore::userLibraryPath()));
    }

    void realWireAndHousingProjectRoundTrip()
    {
        const Library baseline = libraryStore::defaultLibrary();
        Document doc;
        doc.model()->setUserLibrary(baseline);
        Harness h;
        auto male = testing::connector(u"a"_s, 4);
        male.partNumber = u"DTM04-4P"_s;
        male.manufacturer = u"TE Connectivity"_s;
        male.pins.front().terminalPartNumber = u"0460-202-2031"_s;
        auto female = testing::connector(u"b"_s, 1);
        h.connectors = {male, female};
        doc.model()->reset(h);
        ConnectorPanel panel(&doc);
        panel.setConnector(female.id);
        auto *part = named<QLineEdit>(panel, u"Connector part number"_s);
        QVERIFY(part);
        QVERIFY(chooseHousingField(part,u"DTM06-4S"_s));
        h = doc.model()->harness();
        QCOMPARE(h.connectors[1].partNumber, u"DTM06-4S"_s);
        QCOMPARE(h.connectors[1].pins.size(), size_t(4));
        QVERIFY(!h.connectors[1].extra.value(u"cavityLabelsUnverified").toBool());
        h.connectors[1].pins.front().terminalPartNumber = u"0462-201-2031"_s;
        Wire wire = testing::wire(u"w"_s, PinRef{male.id, male.pins.front().id},
            PinRef{female.id, h.connectors[1].pins.front().id});
        wire.gauge = Gauge{20, GaugeSystem::Awg};
        const auto it = std::find_if(baseline.catalogParts.begin(), baseline.catalogParts.end(), [](const auto &record) {
            return record.value(u"partNumber").toString() == u"2160053004";
        });
        QVERIFY(it != baseline.catalogParts.end());
        wire.wireTypeId = catalogReference(*it);
        h.wires = {wire};
        h.layoutNodes = {testing::node(u"n1"_s, LayoutNodeType::Connector, male.id),
                         testing::node(u"n2"_s, LayoutNodeType::Connector, female.id)};
        h.layoutSegments = {testing::segment(u"s"_s, u"n1"_s, u"n2"_s, 300)};
        doc.model()->reset(h);
        const auto before = bom::buildBom(doc.model()->harness(), doc.model()->library());
        QCOMPARE(before.wires.size(), size_t(1));
        QCOMPARE(before.wires.front().pieces, 1);
        QVERIFY(before.wires.front().wireTypeName.contains(u"2160053004"_s));
        QTemporaryDir dir;
        QString error;
        QVERIFY2(doc.saveAs(dir.filePath(u"real-wire.tbh"_s), &error), qPrintable(error));
        Document reopened;
        reopened.model()->setUserLibrary({});
        QVERIFY2(reopened.open(dir.filePath(u"real-wire.tbh"_s), &error), qPrintable(error));
        const auto &restored = reopened.model()->harness();
        QCOMPARE(restored.wires.front().wireTypeId, wire.wireTypeId);
        QVERIFY(restored.wires.front().endA == wire.endA && restored.wires.front().endB == wire.endB);
        QCOMPARE(restored.connectors[0].partNumber, male.partNumber);
        QCOMPARE(restored.connectors[1].partNumber, u"DTM06-4S"_s);
        QCOMPARE(restored.connectors[0].pins.front().terminalPartNumber, u"0460-202-2031"_s);
        QVERIFY(!restored.connectors[1].extra.value(u"cavityLabelsUnverified").toBool());
        QCOMPARE(restored.layoutSegments.front().lengthMm, 300.0);
        const auto after = bom::buildBom(restored, reopened.model()->library());
        QCOMPARE(after.wires.size(), before.wires.size());
        QCOMPARE(after.wires.front().wireTypeId, before.wires.front().wireTypeId);
        QCOMPARE(after.wires.front().wireTypeName, before.wires.front().wireTypeName);
        QCOMPARE(after.wires.front().lengthMm, before.wires.front().lengthMm);
        QCOMPARE(after.parts.size(), before.parts.size());
        for (size_t n = 0; n < before.parts.size(); ++n) {
            QCOMPARE(after.parts[n].partNumber, before.parts[n].partNumber);
            QCOMPARE(after.parts[n].quantity, before.parts[n].quantity);
        }
    }

    void stageTwoWritesSeparateCatalog()
    {
        const QString legacy = QFileInfo(libraryStore::userLibraryPath()).dir().filePath(u"library.json"_s);
        QVERIFY(QDir().mkpath(QFileInfo(legacy).absolutePath()));
        const QByteArray original = R"({"wireTypes":[{"id":"legacy","name":"Old wire"}]})";
        QFile file(legacy);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(original), original.size());
        file.close();
        QString error;
        Library catalog = libraryStore::loadUserLibrary(&error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(catalog.wireTypes.empty());
        QVERIFY(catalog.connectorParts.empty());
        QCOMPARE(catalog.catalogParts.size(), size_t(currentStockCount));
        QVERIFY(!QFile::exists(libraryStore::userLibraryPath()));
        catalog.bootParts = {testBoot()};
        QVERIFY2(libraryStore::saveUserLibrary(catalog, &error), qPrintable(error));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), original);
        file.close();
        QVERIFY(libraryStore::loadUserLibrary(&error) == catalog);
        QVERIFY(QFile::remove(legacy));
        QVERIFY(QFile::remove(libraryStore::userLibraryPath()));
    }

    void unchangedLegacyMeasurementsKeepFullPrecision()
    {
        Library input;
        input.wireTypes = {{u"wire"_s, u"Wire"_s, {{Gauge{0.123456789, GaugeSystem::Mm2}, 1.123456789}}, false, {}}};
        input.sleevings = {{u"sleeve"_s, u"Sleeve"_s, SleevingKind::HeatShrink, u"fine"_s,
            6.123456789, 3.123456789, false, {}}};
        PinPart terminal;
        terminal.partNumber = u"0007"_s;
        terminal.wireMin = Gauge{0.123456789, GaugeSystem::Mm2};
        terminal.insulationMinMm = 2.123456789;
        input.pinParts = {terminal};
        LibraryDialog dialog(input);
        dialog.accept();
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
        QVERIFY(dialog.library() == input);
    }

    void importFilterRemoveAndUndo()
    {
        BootPart straight = testBoot();
        BootPart tee = straight;
        tee.kind = BootKind::TBreakout;
        tee.partNumber = u"TEST-2"_s;
        tee.family = u"Series B"_s;
        tee.datasheets = {u"Test drawing"_s};
        tee.verified = true;
        tee.openings.push_back({u"C"_s, {}, {}, {}});

        Library initial;
        initial.bootParts = {straight};
        LibraryDialog dialog(initial);
        auto *page = dialog.findChild<BootPartsPage *>();
        auto *tabs = dialog.findChild<QTabWidget *>();
        QVERIFY(page);
        QVERIFY(tabs);
        auto *group = qobject_cast<QTabWidget *>(page->parentWidget()->parentWidget());
        QVERIFY(group);
        QCOMPARE(tabs->tabText(tabs->indexOf(group)), u"Boots & Backshells"_s);
        tabs->setCurrentWidget(group);
        group->setCurrentWidget(page);
        QString summary;
        const QByteArray malformed = io::writeBootPartsCsv({tee}) + "boot,BROKEN,\"unclosed\r\n";
        QVERIFY(!dialog.importPartsCsv(malformed, &summary));
        QVERIFY(summary.contains(u"unclosed quoted field"_s));
        QVERIFY(page->parts() == initial.bootParts);
        QVERIFY2(dialog.importPartsCsv(io::writeBootPartsCsv({tee}), &summary), qPrintable(summary));

        auto *table = named<QTableWidget>(*page, u"Boot catalog"_s);
        auto *search = named<QLineEdit>(*page, u"Search boots"_s);
        auto *kind = named<QComboBox>(*page, u"Filter boots by kind"_s);
        auto *status = named<QComboBox>(*page, u"Filter boots by verification"_s);
        auto *undo = named<QPushButton>(*page, u"Undo boot catalog edit"_s);
        QVERIFY(table && search && kind && status && undo);
        QCOMPARE(table->rowCount(), 2);
        search->setText(u"series b"_s);
        QCOMPARE(table->rowCount(), 1);
        kind->setCurrentIndex(kind->findData(int(BootKind::Straight)));
        QCOMPARE(table->rowCount(), 0);
        kind->setCurrentIndex(kind->findData(-1));
        search->clear();
        status->setCurrentIndex(status->findData(1));
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(table->item(0, 1)->text(), tee.partNumber);
        table->selectRow(0);
        QPushButton *remove = nullptr;
        for (QPushButton *button : page->findChildren<QPushButton *>()) {
            if (button->text() == u"Remove Boot"_s)
                remove = button;
        }
        QVERIFY(remove && remove->isEnabled());
        remove->click();
        QCOMPARE(table->rowCount(), 0);
        undo->click();
        QCOMPARE(table->rowCount(), 1);

        dialog.accept();
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
        QVERIFY(dialog.library().bootParts == (std::vector<BootPart>{straight, tee}));
        QCOMPARE(initial.bootParts.size(), size_t(1));
    }

    void editBootClearsVerification()
    {
        BootPart part = testBoot();
        part.datasheets = {u"Test drawing"_s};
        part.verified = true;
        BootPartsPage page({part});
        auto *table = named<QTableWidget>(page, u"Boot catalog"_s);
        QVERIFY(table);
        table->selectRow(0);
        QPushButton *edit = nullptr;
        for (auto *button : page.findChildren<QPushButton *>()) {
            if (button->text() == u"Edit Boot"_s)
                edit = button;
        }
        QVERIFY(edit && edit->isEnabled());
        QTimer::singleShot(0, &page, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            for (auto *field : dialog->findChildren<QLineEdit *>()) {
                if (field->text() == part.family) {
                    field->selectAll();
                    QTest::keyClicks(field, "Edited family");
                    if (auto *buttons = dialog->findChild<QDialogButtonBox *>())
                        buttons->button(QDialogButtonBox::Ok)->click();
                    break;
                }
            }
            if (dialog->isVisible())
                dialog->reject();
        });
        edit->click();
        QCOMPARE(page.parts().size(), size_t(1));
        QCOMPARE(page.parts().front().family, u"Edited family"_s);
        QVERIFY(!page.parts().front().verified);
    }
};

QTEST_MAIN(TestBootLibrary)
#include "tst_bootlibrary.moc"
