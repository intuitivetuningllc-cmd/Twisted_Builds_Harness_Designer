// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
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
#include "io/PrivateResources.h"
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
constexpr auto review138Version = u"catalog-review-1-38-2026-12.1";
constexpr int currentStockCount = 2048;
constexpr int additionsSince134 = 196;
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

Library beforeCatalogReview148()
{
    const auto before151 = beforeFactoryPack(libraryStore::defaultLibrary(), u"catalog-review-1-51-2026-12.1");
    const auto before150 = beforeFactoryPack(before151, u"catalog-review-1-50-2026-12.1");
    return beforeFactoryPack(before150, u"catalog-review-1-48-2026-12.1");
}

Library beforeCatalogReview142()
{
    return beforeFactoryPack(beforeFactoryPack(beforeFactoryPack(beforeFactoryPack(beforeFactoryPack(beforeCatalogReview148(), u"catalog-review-1-45-2026-12.1"), u"ecumaster-modules-1-43.1"),
        u"keypad15-te-1-42.1"), u"keypad15-amphenol-1-42.1"), u"keypad15-1-42.1");
}

Library beforeCatalogReview136()
{
    const auto before140 = beforeFactoryPack(beforeFactoryPack(beforeCatalogReview142(), u"catalog-review-1-41-2026-12.1"), u"catalog-review-1-40-2026-12.1");
    return beforeFactoryPack(beforeFactoryPack(before140, review138Version), review136Version);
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
        const auto file = io::readResource(path);
        if (!file)
            qFatal("Missing 1.27 catalog fixture resource");
        const auto original = io::catalog::previewPack(*file, {});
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
        const auto file = io::readResource(path);
        if (!file)
            qFatal("Missing 1.23 catalog fixture resource");
        const auto pack = io::catalog::previewPack(*file, {});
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

