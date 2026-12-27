// SPDX-License-Identifier: GPL-3.0-or-later
#include "BootLibraryTest.h"
#include "BootLibraryTestHelpers.h"
#include "io/Review151.h"

namespace {
// Preserve the original physical inventory check and verify the independent
// reference scopes by identity. A reference must never duplicate a part.
void checkFullCatalog(QTableWidget *table, const Library &library, int parts)
{
    QSet<QString> expected;
    for (const auto &id:io::review::sensorSearch(library,{})) expected.insert(u"sensor:"_s+id);
    for (const auto &d:io::deviceDefinitions()) if (!d.legacyOnly)
        expected.insert(u"device:"_s+io::deviceConfigurationKey(d));
    int physical=0;
    for (int row=0;row<table->rowCount();++row) {
        const auto id=table->item(row,0)->data(Qt::UserRole+1).toString();
        if (id.startsWith(u"sensor:") || id.startsWith(u"device:")) QVERIFY(expected.remove(id));
        else ++physical;
    }
    QCOMPARE(physical,parts);
    QVERIFY(expected.isEmpty());
}
}

void TestBootLibrary::catalogFiltersAndSourceDetails()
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
    checkFullCatalog(table,input,2);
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
    QCOMPARE(tabs->count(), 16);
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
    for (int i = 0; i < tabs->count(); ++i)
        if (tabs->widget(i)->property("categoryId").toString() == u"catalog") tabs->setCurrentIndex(i);
    checkFullCatalog(table,input,2);
}


void TestBootLibrary::catalogCustomNameEditingAndProjectSnapshot()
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


void TestBootLibrary::documentedConnectorsAndAliases()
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


void TestBootLibrary::existingCatalogSelectionCoverage()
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


void TestBootLibrary::catalogPickerExactIdentityAndBackshell()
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


void TestBootLibrary::connectorPartNumberAliasSearch()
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


void TestBootLibrary::orderingNumberPrefixesAcrossCatalogInterfaces()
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
    expect(u"dtm"_s,93);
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
    query->clear();
    checkFullCatalog(table,stock,currentStockCount);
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


void TestBootLibrary::pro8AllMissingPlugSearchAndAssignment()
{
    Library old;
    for(const auto &path:libraryStore::bundledCatalogPaths()){
        const auto file = io::readResource(path); QVERIFY(file.has_value());
        const auto preview=io::catalog::previewPack(*file,old);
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
                correct &= rows->item(r,1)->text()==u"catalog-review-1-50-2026-12.1";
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

