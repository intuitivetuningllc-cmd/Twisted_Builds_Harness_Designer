// SPDX-License-Identifier: GPL-3.0-or-later
#include "BootLibraryTestHelpers.h"
#include "BuildInfo.h"
#include "ui/ConnectorEdits.h"
#include "ui/PreferencesDialog.h"
#include "schematic/SchematicView.h"
#include "schematic/SchematicScene.h"
#include <QSpinBox>
#include <QTextStream>
#include <QToolBar>
#include <QScreen>

namespace {
QString screenshotDirectory() { return qEnvironmentVariable("TBH_140_EVIDENCE_DIR"); }

bool capture(QWidget &widget, const QString &name)
{
    const auto path = screenshotDirectory();
    if (path.isEmpty()) return true;
    QCoreApplication::processEvents();
    return widget.grab().save(QDir(path).filePath(name + u".png"_s));
}

QStringList labels(const Connector &connector)
{
    QStringList result;
    for (const auto &pin : connector.pins) result << pin.label;
    return result;
}

QStringList normalLabels() { return {u"1"_s,u"2"_s,u"3"_s,u"4"_s}; }

Library legacyFixture()
{
    Library lib;
    for (const auto &part : {u"DTM04-4P"_s,u"DTP04-4P"_s,u"DTM06-4S"_s}) {
        ConnectorPart native;
        native.manufacturer = u"TE Deutsch"_s;
        native.partNumber = part;
        native.cavityLabels = {u"4"_s};
        lib.connectorParts.push_back(native);
    }
    ConnectorPart custom;
    custom.partNumber = u"CUSTOM-4"_s;
    custom.manufacturer = u"Owner"_s;
    custom.cavityLabels = {u"4"_s};
    lib.connectorParts.push_back(custom);
    return lib;
}

void acknowledgeLogicalPosition(QObject &context)
{
    QTimer::singleShot(0, &context, [] {
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            for (auto *button : box->buttons()) {
                if (button->text().startsWith(u"Use schematic position"_s)) { button->click(); return; }
            }
        }
    });
}

Harness nineWireHarness(const Library &stock)
{
    Harness h;
    h.info.name = u"Housing replacement - nine wires"_s;
    auto a = testing::connector(u"a"_s, 4);
    a.label = u"J1"_s; a.manufacturer = u"TE Connectivity"_s; a.partNumber = u"DTM04-4P"_s;
    a.extra[u"catalogRef"] = catalogReference(*documentedConnector(stock, a.manufacturer, a.partNumber));
    a.pins[0].circuitText = u"Sensor signal"_s; a.pins[1].notes = u"Preserve this circuit"_s;
    a.notes = u"Owner housing note"_s;
    auto b = testing::connector(u"b"_s, 4); b.label = u"J2"_s; b.schematicPinsLeft = true;
    h.connectors = {a,b};
    h.splices = {Splice{u"s1"_s,u"S1"_s}, Splice{u"s2"_s,u"S2"_s}};
    for (int i=1;i<=6;++i) h.freeEnds.push_back(FreeEnd{u"f%1"_s.arg(i),FreeEndKind::FlyingLead,u"F%1"_s.arg(i)});
    h.wires = {
        testing::wire(u"w1"_s,PinRef{a.id,a.pins[0].id},SpliceRef{u"s1"_s}),
        testing::wire(u"w2"_s,PinRef{a.id,a.pins[1].id},SpliceRef{u"s2"_s}),
        testing::wire(u"w3"_s,PinRef{a.id,a.pins[2].id},PinRef{b.id,b.pins[2].id}),
        testing::wire(u"w4"_s,PinRef{a.id,a.pins[3].id},PinRef{b.id,b.pins[3].id}),
        testing::wire(u"w5"_s,SpliceRef{u"s1"_s},FreeEndRef{u"f1"_s}),
        testing::wire(u"w6"_s,SpliceRef{u"s2"_s},FreeEndRef{u"f2"_s}),
        testing::wire(u"w7"_s,PinRef{b.id,b.pins[0].id},FreeEndRef{u"f3"_s}),
        testing::wire(u"w8"_s,PinRef{b.id,b.pins[1].id},FreeEndRef{u"f4"_s}),
        testing::wire(u"w9"_s,FreeEndRef{u"f5"_s},FreeEndRef{u"f6"_s})};
    for (size_t i = 0; i < h.wires.size(); ++i) {
        h.wires[i].name = u"Circuit %1"_s.arg(i+1); h.wires[i].baseColor = i % 2 ? u"BLU"_s : u"RED"_s;
        h.wires[i].stripeColor = i % 2 ? u"WHT"_s : QString(); h.wires[i].gauge = {20,GaugeSystem::Awg};
        h.wires[i].lengthOverrideMm = 300 + double(i) * 20;
    }
    Cable cable = testing::cable(u"tp"_s,u"TP1"_s,{u"w1"_s,u"w2"_s}); cable.twisted=true; cable.shieldWireId=u"w9"_s;
    h.cables={cable};
    h.schematic.placements[a.id].position={0,0}; h.schematic.placements[b.id].position={1000,300};
    h.schematic.placements[u"s1"_s].position={850,40}; h.schematic.placements[u"s2"_s].position={950,180};
    for(int i=1;i<=6;++i) h.schematic.placements[u"f%1"_s.arg(i)].position={1100.0+(i%2)*140,80.0+i*70};
    h.schematic.placements[u"f3"_s].position={770,370};
    h.schematic.placements[u"f4"_s].position={770,485};
    h.schematic.placements[u"f5"_s].position={480,220};
    h.schematic.placements[u"f6"_s].position={770,250};
    h.layoutNodes = {testing::node(u"n1"_s,LayoutNodeType::Connector,a.id),testing::node(u"n2"_s,LayoutNodeType::Connector,b.id)};
    h.layoutSegments={testing::segment(u"seg1"_s,u"n1"_s,u"n2"_s,420)};
    return h;
}

} // namespace

class TestConnectorIntegrity : public QObject {
    Q_OBJECT
    QTemporaryDir root;
private slots:
    void init()
    {
        QVERIFY(root.isValid());
        QStandardPaths::setTestModeEnabled(true);
        QVERIFY(configureIsolatedProfile(root.filePath(QString::fromLatin1(QTest::currentTestFunction()))));
        configureProductionProfile();
        QApplication::setApplicationDisplayName(buildInfo::displayName(false));
        QApplication::setApplicationVersion(QString::fromLatin1(buildInfo::applicationVersion));
        preferences::setDefaultUnits(Units::Millimeters);
    }

    void cavityDefinitionAndLegacyRecovery()
    {
        QString error;
        const auto stock = libraryStore::defaultLibrary(&error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(stock.catalogParts.size(), size_t(2048));
        auto native = legacyFixture();
        const auto original = io::serializeLibrary(native);
        const auto path = libraryStore::userLibraryPath();
        QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
        QFile f(path); QVERIFY(f.open(QIODevice::WriteOnly)); QCOMPARE(f.write(original), original.size()); f.close();
        auto migrated = libraryStore::loadUserLibrary(&error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        for (int i=0;i<3;++i) QCOMPARE(migrated.connectorParts[size_t(i)].cavityLabels,normalLabels());
        QCOMPARE(migrated.connectorParts.back().cavityLabels,QStringList{u"4"_s});
        const auto once=migrated;
        repairLegacyConnectorCavities(migrated,stock); QCOMPARE(migrated,once);
        QVERIFY(f.open(QIODevice::ReadOnly)); QCOMPARE(f.readAll(),original); f.close();
        QVERIFY(libraryStore::saveUserLibrary(migrated,&error,&once));
        QFile backup(libraryStore::userLibraryBackupPath()); QVERIFY(backup.open(QIODevice::ReadOnly)); QCOMPARE(backup.readAll(), original);
        auto mixed=migrated; mixed.catalogParts=stock.catalogParts; addCatalogSelectorParts(mixed);
        for(const auto &number:{u"DTM04-4P"_s,u"DTM06-4S"_s,u"DTP04-4P"_s}) {
            const auto *part=mixed.connectorPart(number); QVERIFY(part); QCOMPARE(part->cavityLabels,normalLabels());
            QVERIFY(!part->extra.value(u"catalogRef").toString().isEmpty());
            QCOMPARE(std::count_if(mixed.connectorParts.begin(),mixed.connectorParts.end(),[&](const auto &p){return p.partNumber==number;}),1);
        }
        const QJsonObject countOnly{{u"cavityCount"_s,4}};
        QCOMPARE(connectorCavities(countOnly).labels,normalLabels()); QVERIFY(connectorCavities(countOnly).logicalOnly);
        const QJsonObject literal{{u"cavities"_s,QJsonArray{u"4"_s}},{u"cavityCount"_s,1}};
        QCOMPARE(connectorCavities(literal).labels,QStringList{u"4"_s});
        auto mismatch=literal; mismatch[u"cavityCount"]=4; QVERIFY(!connectorCavities(mismatch).valid());
        const QJsonObject alpha{{u"cavities"_s,QJsonArray{u"01"_s,u"A1"_s,u"a1"_s,u"Z9"_s}},{u"cavityCount"_s,4}};
        QCOMPARE(connectorCavities(alpha).labels,(QStringList{u"01"_s,u"A1"_s,u"a1"_s,u"Z9"_s}));
        const auto csv=io::readPartsCsv("Type,Part number,Manufacturer,Cavities,Cavity count\nconnector,ONE,Owner,4,1\nconnector,COUNT,Owner,,4\nconnector,BAD,Owner,4,4\n");
        QCOMPARE(csv.connectorParts.size(),size_t(2)); QCOMPARE(csv.problems.size(),qsizetype(1));
        QCOMPARE(csv.connectorParts[0].cavityLabels,QStringList{u"4"_s}); QCOMPARE(csv.connectorParts[1].cavityLabels,normalLabels());
    }

    void normalPlacementAndBootFiltering()
    {
        Theme theme; MainWindow window(&theme); window.resize(1500,950); window.show();
        auto *doc=window.findChild<Document *>(); auto *view=window.findChild<SchematicView *>(); auto *selection=window.findChild<SelectionModel *>();
        QVERIFY(doc && view && selection);
        const auto stock=libraryStore::defaultLibrary();
        auto mixed=legacyFixture(); repairLegacyConnectorCavities(mixed,stock); mixed.catalogParts=stock.catalogParts;
        doc->model()->setUserLibrary(mixed);
        for (const auto &pn : {u"DTM04-4P"_s,u"DTP04-4P"_s,u"DTM06-4S"_s}) {
            if (pn==u"DTM04-4P") {
                bool invoked=false;
                const QPoint point=view->viewport()->rect().center();
                QTimer::singleShot(0,&window,[&]{
                    auto *menu=qobject_cast<QMenu *>(QApplication::activePopupWidget()); if(!menu)return;
                    for(auto *action:menu->actions()) if(action->text()==u"Add Connector"_s){
                        invoked=true; QTest::mouseClick(menu,Qt::LeftButton,{},menu->actionGeometry(action).center());return;
                    }
                    menu->close();
                });
                QContextMenuEvent event(QContextMenuEvent::Mouse,point,view->viewport()->mapToGlobal(point));
                QApplication::sendEvent(view->viewport(),&event);
                QVERIFY(invoked);
            } else {
                QAction *action=nullptr;
                for(auto *candidate:view->findChildren<QAction *>()) if(candidate->text()==u"Add Connector"_s) action=candidate;
                if(!action) for(auto *candidate:window.findChildren<QAction *>()) if(candidate->text()==u"Add Connector"_s) action=candidate;
                QVERIFY(action);
                if (pn==u"DTP04-4P") {
                    QToolButton *button=nullptr;
                    for(auto *toolbar:window.findChildren<QToolBar *>())
                        if (auto *widget=qobject_cast<QToolButton *>(toolbar->widgetForAction(action))) button=widget;
                    QVERIFY(button); QTest::mouseClick(button,Qt::LeftButton);
                } else {
                    QCOMPARE(action->shortcut(),QKeySequence(Qt::Key_C));
                    window.activateWindow(); view->setFocus();QCoreApplication::processEvents();
                    QTest::keyClick(view,Qt::Key_C);
                    if(doc->model()->harness().connectors.empty() && QGuiApplication::platformName()==u"offscreen"_s) action->trigger();
                }
            }
            QCoreApplication::processEvents();
            QCOMPARE(doc->model()->harness().connectors.size(),size_t(1));
            const QString id=*selection->selection().connectors.begin();
            auto *properties=window.findChild<PropertiesPanel *>(); QVERIFY(properties && properties->currentWidget());
            auto *panel=properties->currentWidget();
            auto *number=named<QLineEdit>(*panel,u"Connector part number"_s); QVERIFY(number);
            if (pn==u"DTP04-4P") acknowledgeLogicalPosition(window);
            QVERIFY(chooseHousingField(number,pn));
            const auto *c=doc->model()->find<Connector>(id); QVERIFY(c); QCOMPARE(c->partNumber,pn); QCOMPARE(labels(*c),normalLabels());
            QCOMPARE(connectorBootAssignment(*c).mode,BootSelectionMode::Automatic);
            QVERIFY(!connectorBootAssignment(*c).assigned());
            auto *count=named<QSpinBox>(*panel,u"Pin count"_s); QVERIFY(count); QCOMPARE(count->value(),4); QVERIFY(!count->isEnabled());
            QVERIFY(!changePinCount(&window,doc,id,5));
            auto *item=view->schematicScene()->connectorItem(id); QVERIFY(item && item->fixedCavities());
            view->zoomToFit(); QTest::qWait(20);
            QVERIFY(capture(window,u"pins-"_s+pn));
            auto *boot=named<QComboBox>(*panel,u"Connector boot"_s); auto *mode=named<QComboBox>(*panel,u"Boot selection mode"_s);
            QVERIFY(boot && mode); QCOMPARE(mode->currentData().toString(),u"automatic"_s); QCOMPARE(boot->currentText(),u"None"_s);
            if (pn!=u"DTP04-4P") {
                const QString base=pn==u"DTM04-4P"?u"DTM4P-BT"_s:u"DTM4S-BT"_s;
                QVERIFY(boot->findText(base,Qt::MatchStartsWith)>0); QVERIFY(boot->findText(base+u"-BK"_s,Qt::MatchStartsWith)>0);
                QVERIFY(boot->findText(pn==u"DTM04-4P"?u"DTM4S-BT"_s:u"DTM4P-BT"_s,Qt::MatchStartsWith)<0);
                QVERIFY(boot->findText(u"RBT-DTM4"_s,Qt::MatchStartsWith)<0);
                boot->showPopup(); QTest::qWait(100); QVERIFY(capture(*boot->view()->window(),u"boots-"_s+pn)); boot->hidePopup();
                QVERIFY(capture(window,u"automatic-"_s+pn));
                auto *angle=named<QComboBox>(*panel,u"Boot exit angle"_s); QVERIFY(angle);
                angle->setCurrentIndex(angle->findData(u"45-degree"_s)); QVERIFY(boot->findText(base,Qt::MatchStartsWith)<0);
                angle->setCurrentIndex(0);
                QCheckBox *incompatible=nullptr,*additional=nullptr;
                for(auto *box:panel->findChildren<QCheckBox *>()) {
                    if(box->text()==u"Show Incompatible Parts"_s) incompatible=box;
                    if(box->text().startsWith(u"Include other incomplete"_s)) additional=box;
                }
                QVERIFY(incompatible && additional && !incompatible->isChecked() && !additional->isChecked());
                const int usual=boot->count(); incompatible->setChecked(true); QVERIFY(boot->count()>usual);
                const auto wrong=boot->findText(pn==u"DTM04-4P"?u"DTM4S-BT"_s:u"DTM4P-BT"_s,Qt::MatchStartsWith);
                QVERIFY(wrong>0); QCOMPARE(boot->itemData(wrong,Qt::UserRole+1).toInt(),int(calc::ConnectorBootCandidateState::Incompatible));
                incompatible->setChecked(false); additional->setChecked(true); QVERIFY(boot->count()>=usual); additional->setChecked(false);
                QVERIFY(!connectorBootAssignment(*doc->model()->find<Connector>(id)).assigned());
            } else {
                QVERIFY(boot->findText(u"DTM4P-BT"_s,Qt::MatchStartsWith)<0);
                QVERIFY(boot->findText(u"DTP4P-BT"_s,Qt::MatchStartsWith)<0);
            }
            doc->newHarness(); doc->model()->setUserLibrary(mixed);
        }
        view->addConnector({QPointF(0,0)}); QCoreApplication::processEvents();
        const QString id=*selection->selection().connectors.begin();
        auto *properties=window.findChild<PropertiesPanel *>(); auto *panel=properties->currentWidget(); auto *number=named<QLineEdit>(*panel,u"Connector part number"_s);
        QVERIFY(chooseHousingField(number,u"DTM06-4S-E007"_s));
        auto *boot=named<QComboBox>(*panel,u"Connector boot"_s); QVERIFY(boot);
        for(const auto &designation:{u"RBT-DTM4"_s,u"202A111-25-0 (806786-000)"_s,u"202K111-25-0 (396040-000)"_s})
            QVERIFY2(boot->findText(designation,Qt::MatchStartsWith)>0,qPrintable(designation));
        QVERIFY(boot->findText(u"DTM4S-BT"_s,Qt::MatchStartsWith)<0);
        boot->showPopup(); QTest::qWait(80); QVERIFY(capture(*boot->view()->window(),u"boots-E007"_s)); boot->hidePopup();
        auto *search=named<QLineEdit>(*panel,u"Search connector boots"_s); QVERIFY(search);
        search->setText(u"806786-000"_s); QCOMPARE(boot->count(),2);
        search->setText(u"202K111-25-0"_s); QCOMPARE(boot->count(),2); QVERIFY(boot->itemText(1).contains(u"396040-000"_s)); search->clear();
        QVERIFY(!connectorBootAssignment(*doc->model()->find<Connector>(id)).assigned());
        doc->newHarness(); view->addConnector(); QCoreApplication::processEvents();
        const auto generic=*selection->selection().connectors.begin(); QVERIFY(changePinCount(&window,doc,generic,5));
        QCOMPARE(doc->model()->find<Connector>(generic)->pins.size(),size_t(5));
        doc->undoStack()->setClean(); window.close();
    }

    void wiredReplacementAndExplicitRepair()
    {
        Theme theme; MainWindow window(&theme); window.resize(1500,950); window.show();
        auto *doc=window.findChild<Document *>(); auto *view=window.findChild<SchematicView *>(); auto *selection=window.findChild<SelectionModel *>();
        QVERIFY(doc && view && selection);
        auto stock=libraryStore::defaultLibrary(); doc->model()->setUserLibrary(stock);
        const auto before=nineWireHarness(stock); doc->model()->reset(before);
        Selection selected; selected.connectors.insert(u"a"_s); selection->setSelection(selected); view->zoomToFit(); QCoreApplication::processEvents();
        auto *properties=window.findChild<PropertiesPanel *>(); auto *number=named<QLineEdit>(*properties,u"Connector part number"_s); QVERIFY(number);
        QVERIFY(capture(window,u"replacement-before"_s));
        QVERIFY(chooseHousingField(number,u"DTM06-4S"_s));
        const auto after=doc->model()->harness(); QCOMPARE(after.connectors.front().partNumber,u"DTM06-4S"_s);
        QCOMPARE(after.connectors.front().pins,before.connectors.front().pins); QCOMPARE(after.wires,before.wires); QCOMPARE(after.cables,before.cables); QCOMPARE(after.layoutSegments,before.layoutSegments);
        QVERIFY(capture(window,u"replacement-after"_s));
        doc->undoStack()->undo(); QCOMPARE(doc->model()->harness(),before);
        doc->undoStack()->redo(); QCOMPARE(doc->model()->harness(),after);
        QString error; const auto path=root.filePath(u"replacement.tbh"_s);
        QVERIFY2(doc->saveAs(path,&error),qPrintable(error));
        Document reopened; QVERIFY2(reopened.open(path,&error),qPrintable(error));
        QCOMPARE(reopened.model()->harness().wires,before.wires); QCOMPARE(reopened.model()->harness().connectors.front().pins,before.connectors.front().pins);
        if(!screenshotDirectory().isEmpty()) QVERIFY(doc->writeCopy(QDir(screenshotDirectory()).filePath(u"140-wired-housing.tbh"_s),&error));
        auto fromDtp=before;
        fromDtp.connectors.front().partNumber=u"DTP04-4P"_s;
        fromDtp.connectors.front().extra[u"catalogRef"]=catalogReference(*documentedConnector(stock,u"TE Connectivity"_s,u"DTP04-4P"_s));
        fromDtp.connectors.front().pins.front().terminalPartNumber=u"0460-204-12141"_s;
        doc->model()->reset(fromDtp); selection->setSelection(selected); QCoreApplication::processEvents();
        bool contactReview=false;
        QTimer::singleShot(0,&window,[&]{if(auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){
            contactReview=box->windowTitle()==u"Review retained cavity parts"_s && box->text().contains(u"0460-204-12141"_s);
            if(contactReview)box->button(QMessageBox::Yes)->click();else box->reject();}});
        QVERIFY(chooseHousingField(number,u"DTM06-4S"_s)); QVERIFY(contactReview);
        QCOMPARE(doc->model()->harness().wires,fromDtp.wires);
        QCOMPARE(doc->model()->harness().connectors.front().pins,fromDtp.connectors.front().pins);
        auto malformed=before;
        for(int i=0;i<4;++i) malformed.connectors.front().pins[size_t(i)].label=QString::number(i+4);
        doc->model()->reset(malformed); selection->setSelection(selected); QCoreApplication::processEvents();
        QPushButton *repair=nullptr;
        for(auto *button:properties->findChildren<QPushButton *>()) if(button->text().startsWith(u"Review cavity mapping"_s)) repair=button;
        QVERIFY(repair && repair->isVisible());
        bool reviewed=false;
        QTimer::singleShot(0,&window,[&]{if(auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget())){reviewed=dialog->windowTitle()==u"Review cavity mapping"_s; dialog->reject();}});
        repair->click(); QVERIFY(reviewed); QCOMPARE(doc->model()->harness(),malformed);
        QTimer::singleShot(0,&window,[&]{
            auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget()); if(!dialog) return;
            auto *table=dialog->findChild<QTableWidget *>(); if(!table) {dialog->reject();return;}
            reviewed=table->rowCount()==4;
            for(int i=0;i<4;++i) {
                auto *combo=qobject_cast<QComboBox *>(table->cellWidget(i,2)); if(!combo){dialog->reject();return;}
                if(i==0) reviewed &= combo->currentText()==u"4"_s;
                combo->setCurrentIndex(combo->findData(i));
            }
            capture(*dialog,u"malformed-cavity-review"_s);
            dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
        });
        repair->click(); QVERIFY(reviewed);
        QCOMPARE(labels(doc->model()->harness().connectors.front()),normalLabels()); QCOMPARE(doc->model()->harness().wires,malformed.wires);
        for(int i=0;i<4;++i) QCOMPARE(doc->model()->harness().connectors.front().pins[size_t(i)].id,malformed.connectors.front().pins[size_t(i)].id);
        const auto checked=doc->model()->harness();
        QTimer driver; connect(&driver,&QTimer::timeout,&window,[&]{
            if(auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                for(auto *btn:box->buttons()) if(btn->text().startsWith(u"Use schematic position"_s)){btn->click();return;}
                box->reject();
            } else if(auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget())) {driver.stop();dialog->reject();}
        }); driver.start(10);
        QVERIFY(chooseHousingField(number,u"DTM04-2P"_s)); driver.stop();
        QCOMPARE(doc->model()->harness(),checked);
        doc->undoStack()->setClean(); window.close();
    }

    void partialTwistAndMeasuredBoot()
    {
        Document doc; SelectionModel selection(doc.model()); SchematicView view(&doc,&selection); view.resize(1400,800); view.show();
        const auto stock=libraryStore::defaultLibrary(); doc.model()->setUserLibrary(stock);
        auto h=nineWireHarness(stock); doc.model()->reset(h); view.zoomToFit(); QCoreApplication::processEvents();
        const auto *cable=view.schematicScene()->cableItem(u"tp"_s); QVERIFY(cable); QVERIFY(cable->bundle());
        QCOMPARE(cable->bundle()->strands.size(),size_t(2));
        for(const auto &lane:cable->bundle()->lanes){ QVERIFY(lane.visibleLeadA>0); QVERIFY(lane.visibleLeadB>0); }
        QVERIFY(capture(view,u"twist-splices"_s));
        // The same cable geometry must also support independent flying leads
        // and nearby distinct splices without merging the electrical endpoints.
        auto flying=h; flying.wires.resize(2); flying.cables.front().shieldWireId.clear();
        flying.wires[0].endB=FreeEndRef{u"f1"_s}; flying.wires[1].endB=FreeEndRef{u"f2"_s};
        flying.schematic.placements[u"f1"_s].position={850,40}; flying.schematic.placements[u"f2"_s].position={950,180};
        doc.model()->reset(flying); QVERIFY(view.schematicScene()->cableItem(u"tp"_s)->bundle());
        Harness splices; splices.splices={Splice{u"p1"_s,u"P1"_s},Splice{u"p2"_s,u"P2"_s},Splice{u"q1"_s,u"Q1"_s},Splice{u"q2"_s,u"Q2"_s}};
        splices.wires={testing::wire(u"a"_s,SpliceRef{u"p1"_s},SpliceRef{u"q1"_s}),testing::wire(u"b"_s,SpliceRef{u"p2"_s},SpliceRef{u"q2"_s})};
        auto pair=testing::cable(u"pair"_s,u"TP"_s,{u"a"_s,u"b"_s}); pair.twisted=true; splices.cables={pair};
        splices.schematic.placements[u"p1"_s].position={0,0}; splices.schematic.placements[u"p2"_s].position={20,50};
        splices.schematic.placements[u"q1"_s].position={850,40}; splices.schematic.placements[u"q2"_s].position={950,180};
        doc.model()->reset(splices); QVERIFY(view.schematicScene()->cableItem(u"pair"_s)->bundle());
        QCOMPARE(doc.model()->harness().wires,splices.wires);
        const auto *housing=documentedConnector(stock,u"TE Connectivity"_s,u"DTM04-4P"_s); QVERIFY(housing);
        const auto outlets=calc::connectorBootOutlets(h,stock,h.connectors.front()); QVERIFY(!outlets.empty());
        QVERIFY(!outlets.front().diameter.minimumMm); QVERIFY(!outlets.front().incompleteReason.isEmpty());
        auto c=h.connectors.front(); c.extra[u"bootRearMeasurement"]=QJsonObject{{u"housingPartNumber"_s,c.partNumber},{u"housingManufacturer"_s,c.manufacturer},{u"measurementSource"_s,u"Fixture micrometer"_s},{u"finishedOdMm"_s,8.0},{u"backshellPartNumber"_s,QString()}};
        const auto measured=calc::connectorBootOutlets(h,stock,c); QVERIFY(!measured.empty()); QCOMPARE(measured.front().diameter.minimumMm,std::optional<double>(8)); QVERIFY(!measured.front().diameter.estimated);
        const auto contour=calc::roundedBootContour(10,6,1); QVERIFY(contour);
        QJsonObject geometry{{u"seatPerimeterMinMm"_s,contour->perimeterMm},{u"passOverDiameterMaxMm"_s,contour->rigidClearanceDiameterMm},{u"measurementSource"_s,u"Test measurement"_s}};
        QJsonObject measuredHousing{{u"type"_s,u"connector"_s},{u"details"_s,QJsonObject{{u"rearBootGeometry"_s,geometry}}}};
        QJsonObject sleeve{{u"type"_s,u"connector-boot"_s},{u"verification"_s,u"source-backed"_s},{u"manufacturer"_s,u"Maker A"_s},
            {u"openings"_s,QJsonArray{QJsonObject{{u"label"_s,u"H"_s},{u"axis"_s,u"diameter"_s},{u"expandedIdMm"_s,13},{u"recoveredIdMm"_s,8}},
                QJsonObject{{u"label"_s,u"J"_s},{u"axis"_s,u"diameter"_s},{u"expandedIdMm"_s,12},{u"recoveredIdMm"_s,6}}}}};
        using State=calc::ConnectorBootCandidateState;
        QCOMPARE(calc::classifyConnectorBoot(measuredHousing,nullptr,sleeve,{},10,false).state,State::AdditionalInformation);
        const std::vector<calc::BootOutlet> normal{{u"branch"_s,u"J"_s,{8.0,8.0,false},{}}};
        const std::vector<calc::BootOutlet> warning{{u"branch"_s,u"J"_s,{7.5,7.5,false},{}}};
        const std::vector<calc::BootOutlet> outside{{u"branch"_s,u"J"_s,{6.9,6.9,false},{}}};
        QCOMPARE(calc::classifyConnectorBoot(measuredHousing,nullptr,sleeve,normal,10,false).state,State::DimensionalCandidate);
        const auto marginal=calc::classifyConnectorBoot(measuredHousing,nullptr,sleeve,warning,10,false);
        QCOMPARE(marginal.state,State::DimensionalCandidate);
        QVERIFY(marginal.fit.condition.contains(u"harness-end recovery margin is below 2 mm"));
        QCOMPARE(calc::classifyConnectorBoot(measuredHousing,nullptr,sleeve,outside,10,false).state,State::Incompatible);
        sleeve[u"manufacturer"]=u"Other maker"_s; sleeve[u"family"]=u"Different series"_s;
        QCOMPARE(calc::classifyConnectorBoot(measuredHousing,nullptr,sleeve,normal,10,false).state,State::DimensionalCandidate);
        QCOMPARE(calc::classifyConnectorBoot(measuredHousing,nullptr,sleeve,{},50,false).state,State::Incompatible);
        sleeve[u"verification"]=u"conflict"_s;
        QCOMPARE(calc::classifyConnectorBoot(measuredHousing,nullptr,sleeve,{},10,false).state,State::Held);
    }

    void buildIdentityPreferencesAndDevice()
    {
        QCOMPARE(QString::fromLatin1(buildInfo::catalogRevision),u"1.51"_s);
        Theme theme; MainWindow window(&theme); window.resize(1500,950); window.show();
        QVERIFY(window.windowTitle().contains(u"Twisted Builds Harness Designer v1.51"_s));
        QAction *about=nullptr; for(auto *action:window.findChildren<QAction *>()) if(action->text()==u"&About"_s) about=action;
        QVERIFY(about); QTimer::singleShot(0,&window,[&]{if(auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {capture(*box,u"about-1.48"_s);box->accept();}}); about->trigger();
        QVERIFY(capture(window,u"title-1.48"_s));
        if(!screenshotDirectory().isEmpty() && QGuiApplication::platformName()==u"windows"_s) {
            const auto frame=window.frameGeometry().intersected(window.screen()->geometry()).adjusted(12,8,-12,0);
            const auto nativeTitle=window.screen()->grabWindow(0,frame.x()-window.screen()->geometry().x(),
                frame.y()-window.screen()->geometry().y(),frame.width(),std::min(96,frame.height()));
            QVERIFY(nativeTitle.save(QDir(screenshotDirectory()).filePath(u"native-title-1.48.png"_s)));
        }
        auto *doc=window.findChild<Document *>(); auto *view=window.findChild<SchematicView *>(); auto *selection=window.findChild<SelectionModel *>(); QVERIFY(doc&&view&&selection);
        QCOMPARE(doc->model()->harness().info.units,Units::Millimeters);
        preferences::setDefaultUnits(Units::Inches);
        QSettings preview(QSettings::defaultFormat(),QSettings::UserScope,u"Twisted Builds Development"_s,u"Harness Designer Boot Library"_s);
        preview.setValue(u"preferences/defaultUnits"_s,u"mm"_s); preview.sync();
        PreferencesDialog settings(doc); QPushButton *recover=nullptr;
        for(auto *button:settings.findChildren<QPushButton *>()) if(button->text().startsWith(u"Use previous preview default"_s)) recover=button;
        QVERIFY(recover); recover->click(); settings.accept();
        QCOMPARE(preferences::defaultUnits(),Units::Millimeters);
        QCOMPARE(doc->model()->harness().info.units,Units::Millimeters);
        QSettings().sync();
        auto imperial=testing::sample(); imperial.info.units=Units::Inches;
        const auto path=root.filePath(u"imperial.tbh"_s); QString error; QVERIFY(io::writeTbhFile(path,imperial,&error));
        QVERIFY(doc->open(path,&error)); QCOMPARE(doc->model()->harness().info.units,Units::Inches); QCOMPARE(doc->model()->harness().layoutSegments,imperial.layoutSegments);
        doc->newHarness(); QCOMPARE(doc->model()->harness().info.units,Units::Millimeters);
        const auto definitions=io::deviceDefinitions(); const auto it=std::find_if(definitions.begin(),definitions.end(),[](const auto &d){return d.name.contains(u"PMU-24 DL"_s);}); QVERIFY(it!=definitions.end());
        view->addConnector(); const auto id=*selection->selection().connectors.begin();
        QTimer::singleShot(0,&window,[&]{if(auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) for(auto *button:box->buttons()) if(box->buttonRole(button)==QMessageBox::AcceptRole){button->click();return;}});
        view->placeDeviceGroup(id,*it);
        QCOMPARE(doc->model()->harness().connectors.size(),size_t(2));
        const auto &placed=doc->model()->harness().connectors;
        const auto *first=view->schematicScene()->connectorItem(placed[0].id);
        const auto *second=view->schematicScene()->connectorItem(placed[1].id);
        QVERIFY(first && second);
        QVERIFY(std::abs(first->sceneBoundingRect().center().y()-second->sceneBoundingRect().center().y())>40);
        QVERIFY(!first->sceneBoundingRect().intersects(second->sceneBoundingRect()));
        QCOMPARE(doc->model()->harness().info.units,Units::Millimeters);
        for(const auto &c:doc->model()->harness().connectors){QVERIFY(c.deviceMember); const auto port=std::find_if(it->connectors.begin(),it->connectors.end(),[&](const auto &p){return p.role==c.deviceMember->role;}); QVERIFY(port!=it->connectors.end()); QCOMPARE(c.pins.size(),port->pins.size());for(size_t i=0;i<c.pins.size();++i){QCOMPARE(c.pins[i].label,port->pins[i].label);QCOMPARE(c.pins[i].baseFunction,port->pins[i].baseFunction);}}
        selection->setSelection({}); QCoreApplication::processEvents();
        for (const auto &name : {u"propertiesDock"_s,u"problemsDock"_s}) if (auto *dock=window.findChild<QDockWidget *>(name)) dock->hide();
        view->zoomToFit(); QCoreApplication::processEvents(); QVERIFY(capture(window,u"pmu24-package"_s));
        doc->undoStack()->setClean();window.close();
        Document fresh; QCOMPARE(fresh.model()->harness().info.units,Units::Millimeters);
    }

    void installedProfileCopy()
    {
        const auto file=qEnvironmentVariable("TBH_140_PROFILE_COPY");
        if(file.isEmpty()) QSKIP("Private owner profile copy supplied for local acceptance audit only");
        QFile raw(file); QVERIFY(raw.open(QIODevice::ReadOnly)); const auto bytes=raw.readAll(); raw.close();
        auto old=io::deserializeLibrary(bytes,nullptr); QVERIFY(old);
        const auto dest=libraryStore::userLibraryPath();
        const auto relative=QDir(root.path()).relativeFilePath(QFileInfo(dest).absoluteFilePath());
        QVERIFY(!QDir::isAbsolutePath(relative) && !relative.startsWith(u"../"));
        QVERIFY(!QFileInfo::exists(dest));
        QVERIFY(QDir().mkpath(QFileInfo(dest).absolutePath())); QVERIFY(QFile::copy(file,dest));
        QString error; auto repaired=libraryStore::loadUserLibrary(&error); QVERIFY2(error.isEmpty(),qPrintable(error));
        QCOMPARE(old->connectorParts.size(),size_t(152));
        QCOMPARE(std::count_if(repaired.connectorParts.begin(),repaired.connectorParts.end(),[](const auto &p){return p.extra.contains(u"cavityCountMigration");}),35);
        {
            LibraryDialog before(repaired); before.resize(1360,900); before.show(); QTest::qWait(30);
            QVERIFY(capture(before,repaired.catalogParts.empty()?u"installed-library-before-update"_s:u"installed-library-current-profile"_s));
            if (!repaired.catalogParts.empty()) {
            auto *search = named<QLineEdit>(before,u"Search parts and sources"_s);
            auto *table = named<QTableWidget>(before,u"Catalog results"_s);
            QVERIFY(search && table);
            search->setText(u"dtm4"_s);
            QCoreApplication::processEvents();
            for (const auto &pn : {u"DTM04-4P"_s,u"DTM06-4S"_s,u"DTM06-4S-E007"_s}) {
                int rows = 0;
                for (int i=0;i<table->rowCount();++i) if (table->item(i,2)->text()==pn) ++rows;
                QCOMPARE(rows,1);
            }
            search->setText(u"2298287-1"_s);
            QCoreApplication::processEvents();
            QVERIFY(table->rowCount()>0);
            QCOMPARE(table->item(0,2)->text(),u"2298287-1"_s);
            search->setText(u"dtm4"_s);
            QVERIFY(capture(before,u"dtm4-reconciled-search"_s));
            }
            before.reject();
        }
        const auto stock=libraryStore::defaultLibrary();
        auto preview=io::catalog::previewCsv(io::catalog::exportCsv(stock),repaired);
        QList<int> approved;
        for(const auto &row:preview.rows) if(row.change==io::catalog::Change::Conflict &&
            (row.incoming.value(u"packVersion").toString()==u"catalog-review-1-40-2026-12.1"_s || row.incoming.value(u"packVersion").toString()==u"catalog-review-1-41-2026-12.1"_s || row.incoming.value(u"packVersion").toString().startsWith(u"keypad15-") || row.incoming.value(u"packVersion").toString()==u"ecumaster-modules-1-43.1"_s)) approved << row.line;
        auto upgraded=io::catalog::apply(repaired,preview,approved);
        QCOMPARE(upgraded.catalogParts.size(),size_t(2048));
        auto again=io::catalog::previewCsv(io::catalog::exportCsv(stock),upgraded);
        QCOMPARE(std::count_if(again.rows.begin(),again.rows.end(),[](const auto &r){return r.change==io::catalog::Change::Add;}),0);
        QVERIFY(libraryStore::saveUserLibrary(upgraded,&error,&repaired));
        QCOMPARE(libraryStore::loadUserLibrary(&error).catalogParts.size(),size_t(2048));
        QFile backup(libraryStore::userLibraryBackupPath()); QVERIFY(backup.open(QIODevice::ReadOnly)); QCOMPARE(backup.readAll(),bytes);
        LibraryDialog dialog(upgraded); dialog.resize(1360,900); dialog.show(); QTest::qWait(40);
        auto *summary=named<QLabel>(dialog,u"Library inventory and updates"_s); QVERIFY(summary); QVERIFY(summary->text().contains(u"2048"_s));
        QVERIFY(capture(dialog,u"installed-library-counts"_s)); dialog.reject();
        if(!screenshotDirectory().isEmpty()) {
            QFile report(QDir(screenshotDirectory()).filePath(u"profile-migration-summary.txt"_s));
            QVERIFY(report.open(QIODevice::WriteOnly|QIODevice::Text));QTextStream out(&report);
            const auto count=[&](const auto &p,io::catalog::Change type){return std::count_if(p.rows.begin(),p.rows.end(),[&](const auto &r){return r.change==type;});};
            out<<"Copied installed articles: "<<repaired.catalogParts.size()<<"\nBundled: "<<stock.catalogParts.size()<<"\n";
            for(const auto &entry:{std::pair{io::catalog::Change::Add,"Missing"},std::pair{io::catalog::Change::Conflict,"Changed / review"},std::pair{io::catalog::Change::Locked,"Locked"}})
                out<<entry.second<<": "<<count(preview,entry.first)<<"; after scoped review: "<<count(again,entry.first)<<'\n';
            out<<"After copied-profile scoped review: "<<summary->text()<<'\n';
            for(const auto &r:again.rows)if(r.change==io::catalog::Change::Conflict||r.change==io::catalog::Change::Locked)
                out<<r.incoming.value(u"manufacturer").toString()<<'\t'<<r.incoming.value(u"partNumber").toString()<<'\t'<<r.message<<'\n';
        }
        if(!screenshotDirectory().isEmpty()) {
            auto effective=upgraded;addCatalogSelectorParts(effective);
            QFile audit(QDir(screenshotDirectory()).filePath(u"native-housing-integrity.tsv"_s)); QVERIFY(audit.open(QIODevice::WriteOnly|QIODevice::Text));
            QTextStream stream(&audit); stream<<"Native manufacturer\tMPN\tOriginal labels\tRepaired labels\tDeclared catalog count\tCatalog labels\tCatalog ref\tPhysical faces\tEffective labels\tMigration evidence\n";
            for(const auto &raw:old->connectorParts) {
                const auto *part=repaired.connectorPart(raw.partNumber); const auto *resolved=effective.connectorPart(raw.partNumber); QVERIFY(part && resolved);
                const auto *catalog=documentedConnector(effective,raw.manufacturer,raw.partNumber);
                QStringList exact; if(catalog) for(const auto &label:catalog->value(u"cavities").toArray()) exact<<label.toString();
                stream<<raw.manufacturer<<'\t'<<raw.partNumber<<'\t'<<raw.cavityLabels.join(u',')<<'\t'<<part->cavityLabels.join(u',')<<'\t'
                    <<(catalog?QString::number(catalog->value(u"cavityCount").toInt()):QString())<<'\t'<<exact.join(u',')<<'\t'
                    <<(catalog?catalogReference(*catalog):QString())<<'\t'<<(catalog?catalog->value(u"physicalFaces").toArray().size():0)<<'\t'
                    <<resolved->cavityLabels.join(u',')<<'\t'<<part->extra.value(u"cavityCountMigration").toObject().value(u"source").toString()<<'\n';
            }
        }
    }

    void bootCoverageAudit()
    {
        const auto output=screenshotDirectory();
        if(output.isEmpty()) QSKIP("Private developer coverage export enabled with TBH_140_EVIDENCE_DIR");
        const auto stock=libraryStore::defaultLibrary(); ConnectorBootIndex index(stock);
        QFile report(QDir(output).filePath(u"boot-coverage.tsv"_s)); QVERIFY(report.open(QIODevice::WriteOnly | QIODevice::Text));
        QTextStream stream(&report);
        stream << "Manufacturer\tHousing\tBoot manufacturer\tExact MPN\tDisplay designation\tAngle\tState\tReason\n";
        const QStringList states{u"Recommended"_s,u"Documented housing application"_s,u"Dimensional candidate"_s,u"Additional information required"_s,u"Incompatible"_s,u"Selection held"_s};
        int housings=0,pairs=0; std::array<int,6> totals{};
        for(const auto &housing:stock.catalogParts) {
            const auto boots=index.candidates(housing); if(boots.empty()) continue;
            ++housings; const auto direct=index.exact(housing); const auto applications=index.applications(housing);
            for(const auto *boot:boots) {
                bool linked=std::find(direct.begin(),direct.end(),boot)!=direct.end();
                for(const auto &app:applications) if(app.boot==boot && (app.evidence.value(u"basis").toString()==u"manufacturer" || app.evidence.value(u"basis").toString()==u"supplier")) linked=true;
                const auto fit=calc::classifyConnectorBoot(housing,nullptr,*boot,{},10,linked);
                ++pairs; ++totals[size_t(fit.state)];
                QString reason=fit.fit.condition; reason.replace(u'\t',u' ');reason.replace(u'\n',u' ');
                stream<<housing.value(u"manufacturer").toString()<<'\t'<<housing.value(u"partNumber").toString()<<'\t'
                    <<boot->value(u"manufacturer").toString()<<'\t'<<boot->value(u"partNumber").toString()<<'\t'
                    <<catalogOrderingDisplay(*boot)<<'\t'<<boot->value(u"bootKind").toString()<<'\t'<<states.at(int(fit.state))<<'\t'<<reason<<'\n';
            }
        }
        qInfo()<<"Coverage housings"<<housings<<"pairs"<<pairs;
        for(int i=0;i<states.size();++i)qInfo()<<states[i]<<totals[size_t(i)];
        QVERIFY(housings>300); QCOMPARE(pairs,housings*165); QCOMPARE(totals[0],0);
    }
};

QTEST_MAIN(TestConnectorIntegrity)
#include "tst_connector_integrity.moc"
