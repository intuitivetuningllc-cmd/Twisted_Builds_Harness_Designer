// SPDX-License-Identifier: GPL-3.0-or-later
#include "Document.h"
#include "DevelopmentProfile.h"
#include "LibraryStore.h"
#include "SelectionModel.h"
#include "bom/Bom.h"
#include "bom/BomCsv.h"
#include "commands/CatalogPlacement.h"
#include "io/TbhFile.h"
#include "model/ConnectorCatalog.h"
#include "schematic/SchematicView.h"
#include "layout/LayoutView.h"
#include "ui/DeviceBrowser.h"
#include "ui/LibraryDialog.h"
#include "ui/MainWindow.h"
#include <QAbstractItemView>
#include <QAction>
#include <QMessageBox>
#include <QPushButton>
#include <QTimer>
#include <QComboBox>
#include <QCompleter>
#include <QDir>
#include <QFile>
#include <QTextStream>
#include <QSet>
#include <QLineEdit>
#include <QScreen>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>

using namespace tbh;
using namespace tbh::app;
using namespace Qt::StringLiterals;

namespace {
template<class T> T *named(QWidget &widget,const QString &name)
{
    for(auto *w:widget.findChildren<T *>())if(w->accessibleName()==name)return w;
    return nullptr;
}
void capture(QWidget &widget,const QString &name)
{
    const auto path=qEnvironmentVariable("TBH_144_EVIDENCE_DIR");
    if(!path.isEmpty())widget.grab().save(QDir(path).filePath(name+u".png"_s));
}
}
class Review144 : public QObject {
    Q_OBJECT
    QTemporaryDir profile;
private slots:
    void initTestCase(){QVERIFY(configureIsolatedProfile(profile.path()));configureProductionProfile();}
    void applicationsAndBrowser(){
        const auto library=libraryStore::defaultLibrary();
        QCOMPARE(library.catalogParts.size(),size_t(2040));
        DeviceBrowser browser;browser.setLibrary(library);browser.resize(1200,760);browser.show();
        auto *search=named<QLineEdit>(browser,u"Device search"_s);
        auto *table=named<QTableWidget>(browser,u"Device configurations"_s);
        auto *variant=named<QComboBox>(browser,u"Connector version"_s);
        auto *placement=named<QComboBox>(browser,u"Device placement options"_s);
        QVERIFY(search&&table&&variant&&placement);
        search->setText(u"15 rotary"_s);QCOMPARE(table->rowCount(),3);QCOMPARE(variant->count(),1);
        for(int v=0;v<table->rowCount();++v){table->selectRow(v);QCOMPARE(placement->count(),2);
            for(int p=0;p<placement->count();++p){placement->setCurrentIndex(p);const auto selected=browser.selection();QVERIFY(selected.device);QCOMPARE(selected.device->connectors.size(),size_t(2));QCOMPARE(selected.mate,p==1);}}
        table->selectRow(0);placement->setCurrentIndex(1);const auto remembered=catalogPlacementKey(browser.selection());
        toggleCatalogFavorite(remembered);recordCatalogUse(remembered);recordCatalogUse(remembered);QCOMPARE(catalogRecents().count(remembered),1);
        auto *navigation=named<QComboBox>(browser,u"Device navigation filter"_s);QVERIFY(navigation);navigation->setCurrentIndex(1);
        QCOMPARE(table->rowCount(),1);QCOMPARE(catalogPlacementKey(browser.selection()),remembered);
        capture(browser,u"144-device-browser"_s);navigation->setCurrentIndex(0);
        for(const auto &query:{u"ecu"_s,u"ecu master"_s,u"ECUMaster"_s,u"8 pro"_s,u"pro 8, A"_s,u"motec"_s,u"dtm4"_s,u"4-1437290-1"_s}){
            search->setText(query);QVERIFY2(table->rowCount()>0,qPrintable(query));}
        const auto *part=documentedConnector(library,u"TE Connectivity"_s,u"4-1437290-1"_s);QVERIFY(part);
        const auto applications=io::connectorApplications(*part,library);
        auto *best=io::bestApplication(applications,u"pro 8, A"_s);QVERIFY(best);QCOMPARE(best->device->id,u"ecumaster.emu-pro-8"_s);QCOMPARE(best->port->role,u"A"_s);
        LibraryDialog dialog(library);dialog.resize(1430,860);dialog.show();
        auto *query=named<QLineEdit>(dialog,u"Search parts and sources"_s);auto *results=named<QTableWidget>(dialog,u"Catalog results"_s);QVERIFY(query&&results);
        query->setText(u"pro 8, A"_s);QVERIFY(results->rowCount()>0);QCOMPARE(results->item(0,2)->text(),u"4-1437290-1"_s);
        for(int row=0;row<results->rowCount();++row)QVERIFY(results->item(row,11)->text().startsWith(u"A /"));
        results->selectRow(0);QCOMPARE(results->columnCount(),12);capture(dialog,u"144-catalog-applications"_s);
    }
    void directPlacementRoundTrip(){
        Document document;auto *model=document.model();model->setUserLibrary(libraryStore::defaultLibrary());
        const auto sheet=model->harness().schematic.sheets.front().id;QString error;
        for(const auto &definition:io::deviceDefinitions())if(io::isRotaryKeypad(definition)){
            for(bool mate:{false,true}){
                auto d=definition;
                CatalogPlacementRequest req;req.device=d;req.layout=true;req.mate=mate;
                const auto before=model->harness();auto plan=prepareCatalogPlacement(before,model->library(),req,sheet,{},&error);QVERIFY2(plan,qPrintable(error));
                QCOMPARE(model->harness(),before);QCOMPARE(plan->ghosts().size(),d.connectors.size());
                QVERIFY(commitCatalogPlacement(&document,*plan,{100,100},nullptr));const auto placed=model->harness();
                QCOMPARE(placed.connectors.size(),d.connectors.size());QCOMPARE(placed.layoutNodes.size(),d.connectors.size());
                const auto instance=placed.connectors.front().deviceMember->instanceId;
                for(const auto &c:placed.connectors){QVERIFY(placed.schematic.explicitlyUnplaced(c.id));QCOMPARE(c.deviceMember->instanceId,instance);}
                QVERIFY(placed.schematic.placements.empty());
                const auto purchasing=bom::bomToCsv(bom::buildBom(placed,model->library()),Units::Millimeters);
                req.layout=false;auto reused=prepareCatalogPlacement(placed,model->library(),req,sheet,instance,&error);QVERIFY2(reused,qPrintable(error));
                QVERIFY(commitCatalogPlacement(&document,*reused,{0,0},nullptr));const auto both=model->harness();
                QCOMPARE(both.connectors,placed.connectors);QCOMPARE(both.layoutNodes,placed.layoutNodes);QCOMPARE(both.schematic.placements.size(),d.connectors.size());
                QCOMPARE(bom::bomToCsv(bom::buildBom(both,model->library()),Units::Millimeters),purchasing);
                QTemporaryDir save;QVERIFY(save.isValid());const auto file=save.filePath(u"placement.tbh"_s);QVERIFY(document.writeCopy(file,&error));
                const auto restored=io::readTbhFile(file,&error);QVERIFY2(restored,qPrintable(error));QCOMPARE(restored->connectors,both.connectors);QCOMPARE(restored->schematic,both.schematic);
                document.undoStack()->undo();QCOMPARE(model->harness(),placed);document.undoStack()->redo();QCOMPARE(model->harness(),both);
                document.undoStack()->undo();document.undoStack()->undo();QCOMPARE(model->harness(),before);

                // Place the same complete configuration in the opposite order, preserving the actual members.
                req.layout=false;
                auto schematicFirst=prepareCatalogPlacement(before,model->library(),req,sheet,{},&error);QVERIFY(schematicFirst);
                QVERIFY(commitCatalogPlacement(&document,*schematicFirst,{0,0},nullptr));
                const auto schematicOnly=model->harness();
                const auto reverseId=schematicOnly.connectors.front().deviceMember->instanceId;
                req.layout=true;
                auto layoutReuse=prepareCatalogPlacement(schematicOnly,model->library(),req,sheet,reverseId,&error);QVERIFY(layoutReuse);
                QVERIFY(commitCatalogPlacement(&document,*layoutReuse,{100,100},nullptr));
                QCOMPARE(model->harness().connectors,schematicOnly.connectors);
                QCOMPARE(model->harness().layoutNodes.size(),size_t(2));
                req.layout=false;
                auto secondSet=prepareCatalogPlacement(model->harness(),model->library(),req,sheet,{},&error);QVERIFY(secondSet);
                QVERIFY(commitCatalogPlacement(&document,*secondSet,{600,0},nullptr));
                QCOMPARE(model->harness().connectors.size(),size_t(4));
                QVERIFY(model->harness().connectors.back().deviceMember->instanceId!=reverseId);
                document.undoStack()->undo();document.undoStack()->undo();document.undoStack()->undo();QCOMPARE(model->harness(),before);
            }
        }
        const auto &definitions=io::deviceDefinitions();auto it=std::find_if(definitions.begin(),definitions.end(),[](const auto &d){return d.id==u"ecumaster.keypad15-amphenol";});QVERIFY(it!=definitions.end());
        CatalogPlacementRequest req;req.device=*it;std::erase_if(req.device->connectors,[](const auto &p){return p.role!=u"C";});
        QVERIFY(!prepareCatalogPlacement(model->harness(),model->library(),req,sheet,{},&error));
        // A partial port saved in an earlier project is still reusable with its original IDs.
        auto old=model->harness();
        auto existing=makeDeviceConnector(*it,it->connectors.front(),model->library(),newId(),u"Legacy keypad Conn C"_s);
        old.connectors.push_back(existing);old.schematic.placements[existing.id]=SchematicPlacement{QPointF(0,0),false,0,sheet};
        model->reset(old);
        const auto first=model->harness().connectors.front();req.device=*it;
        auto missing=prepareCatalogPlacement(model->harness(),model->library(),req,sheet,first.deviceMember->instanceId,&error);QVERIFY(missing);QCOMPARE(missing->ghosts().size(),size_t(1));QVERIFY(commitCatalogPlacement(&document,*missing,{0,400},nullptr));
        QCOMPARE(model->harness().connectors.front(),first);QCOMPARE(model->harness().connectors.size(),size_t(2));
        auto second=prepareCatalogPlacement(model->harness(),model->library(),req,sheet,{},&error);QVERIFY(second);QVERIFY(commitCatalogPlacement(&document,*second,{400,0},nullptr));
        QCOMPARE(catalogPlacementMatches(model->harness(),req).size(),size_t(2));QCOMPARE(model->harness().connectors.size(),size_t(4));
        req.layout=true;auto reverse=prepareCatalogPlacement(model->harness(),model->library(),req,sheet,first.deviceMember->instanceId,&error);QVERIFY(reverse);QVERIFY(commitCatalogPlacement(&document,*reverse,{0,0},nullptr));QCOMPARE(model->harness().connectors.size(),size_t(4));QCOMPARE(model->harness().layoutNodes.size(),size_t(2));
    }
    void moduleReferencesAndHolds(){
        Document document;auto *model=document.model();model->setUserLibrary(libraryStore::defaultLibrary());
        const auto sheet=model->harness().schematic.sheets.front().id;QString error;
        int positions=0,interfaces=0;QSet<QString> references;
        for(const auto &d:io::deviceDefinitions())if(!d.legacyOnly&&(d.id==u"ecumaster.dual-h-bridge"||d.id==u"ecumaster.egt8"||d.id==u"ecumaster.usb-to-can")){
            for(const auto &member:d.connectors){
                ++interfaces;positions+=int(member.pins.size());
                for(bool mate:{false,true}){
                    const auto pn=mate?member.matePartNumber:member.housingPartNumber;
                    const auto maker=mate?member.mateManufacturer:member.housingManufacturer;
                    const auto *record=documentedConnector(model->library(),maker,pn);QVERIFY2(record,qPrintable(pn));
                    const auto applications=io::connectorApplications(*record,model->library());
                    QVERIFY(std::any_of(applications.begin(),applications.end(),[&](const auto &app){return app.device->id==d.id&&app.port->role==member.role&&app.mate==mate;}));
                    if(pn.startsWith(u"TB-REF-"))references.insert(pn);
                }
            }
            for(bool mate:{false,true}){CatalogPlacementRequest request;request.device=d;request.mate=mate;
                auto plan=prepareCatalogPlacement(model->harness(),model->library(),request,sheet,{},&error);QVERIFY2(plan,qPrintable(error));
                QVERIFY(commitCatalogPlacement(&document,*plan,{0,0},nullptr));}
        }
        QCOMPARE(positions,57);QCOMPARE(interfaces,6);QCOMPARE(references.size(),10);
        const auto purchased=bom::buildBom(model->harness(),model->library());
        for(const auto &part:purchased.parts)QVERIFY(!part.partNumber.startsWith(u"TB-REF-"));
        for(const auto &number:{u"211PC249S8053"_s,u"WHPS4CONN"_s})QVERIFY(std::any_of(purchased.parts.begin(),purchased.parts.end(),[&](const auto &p){return p.partNumber==number&&p.quantity==1;}));
    }
    void libraryPlacementWorkflow(){
        Theme theme;MainWindow window(&theme);window.resize(1300,850);window.show();
        auto *doc=window.findChild<Document *>();auto *layout=window.findChild<LayoutView *>();QVERIFY(doc&&layout);
        QAction *open=nullptr;for(auto *action:window.findChildren<QAction *>())if(action->text()==u"Parts &Library...")open=action;
        QVERIFY(open);const auto before=doc->model()->harness();
        int step=0;bool retained=false,cancelled=false;QTimer driver,deadline;
        driver.setInterval(40);deadline.setSingleShot(true);
        connect(&deadline,&QTimer::timeout,&window,[&]{driver.stop();if(auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget()))dialog->reject();else layout->cancelPlacement();});
        connect(&driver,&QTimer::timeout,&window,[&]{
            auto *dialog=qobject_cast<LibraryDialog *>(QApplication::activeModalWidget());
            if(step==0&&dialog){
                auto *query=named<QLineEdit>(*dialog,u"Search parts and sources"_s);auto *results=named<QTableWidget>(*dialog,u"Catalog results"_s);
                if(!query||!results)return;query->setText(u"DTM04-08PA"_s);if(!results->rowCount())return;results->selectRow(0);
                for(auto *b:dialog->findChildren<QPushButton *>())if(b->isVisible()&&b->text()==u"Add to Layout"&&b->isEnabled()){step=1;b->click();return;}
            }else if((step==1||step==4)){
                if(auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))if(box->windowTitle()==u"Review library placement"){
                    ++step;box->button(QMessageBox::Yes)->click();return;
                }
            }else if(step==2&&!QApplication::activeModalWidget()&&layout->isVisible()){
                step=3;QTest::keyClick(layout,Qt::Key_Escape);
            }else if(step==3&&dialog){
                cancelled=doc->model()->harness()==before;auto *query=named<QLineEdit>(*dialog,u"Search parts and sources"_s);
                retained=query&&query->text()==u"DTM04-08PA";
                for(auto *b:dialog->findChildren<QPushButton *>())if(b->isVisible()&&b->text()==u"Add to Layout"&&b->isEnabled()){step=4;b->click();return;}
            }else if(step==5&&!QApplication::activeModalWidget()&&layout->isVisible()){
                step=6;QTest::mouseClick(layout->viewport(),Qt::LeftButton,Qt::NoModifier,layout->viewport()->rect().center());
            }else if(step==6&&dialog){
                auto *query=named<QLineEdit>(*dialog,u"Search parts and sources"_s);retained=retained&&query&&query->text()==u"DTM04-08PA";
                step=7;dialog->reject();
            }
        });
        driver.start();deadline.start(20000);open->trigger();driver.stop();deadline.stop();
        QCOMPARE(step,7);QVERIFY(cancelled&&retained);const auto &h=doc->model()->harness();QCOMPARE(h.connectors.size(),size_t(1));QCOMPARE(h.layoutNodes.size(),size_t(1));
        QCOMPARE(h.connectors.front().partNumber,u"DTM04-08PA"_s);QVERIFY(h.schematic.explicitlyUnplaced(h.connectors.front().id));
        doc->undoStack()->undo();QCOMPARE(doc->model()->harness(),before);doc->undoStack()->setClean();window.close();
    }
    void cursorAndPopup(){
        QGraphicsScene scene;CanvasView canvas;canvas.setScene(&scene);canvas.resize(600,400);canvas.show();
        bool finished=false;std::optional<QPointF> point;
        auto begin=[&]{finished=false;point.reset();canvas.beginPlacement({{QRectF(0,0,120,40),u"Connector A"_s}},[&](auto at){finished=true;point=at;});};
        begin();QTest::mouseMove(canvas.viewport(),{220,180});capture(canvas,u"144-cursor-preview"_s);QTest::keyClick(&canvas,Qt::Key_Escape);QVERIFY(finished&&!point);
        begin();QTest::mouseClick(canvas.viewport(),Qt::LeftButton,Qt::NoModifier,{220,180});QVERIFY(finished&&point);canvas.hide();
        Theme theme;MainWindow window(&theme);window.showMaximized();QTest::qWait(100);
        auto *view=window.findChild<SchematicView *>();auto *doc=window.findChild<Document *>();QVERIFY(view&&doc);view->addConnector();
        auto *line=named<QLineEdit>(window,u"Connector part number"_s);auto *browse=named<QToolButton>(window,u"Show library housings"_s);QVERIFY(line&&browse&&line->completer());
        const auto before=doc->model()->harness();browse->click();auto *popup=line->completer()->popup();QTRY_VERIFY(popup->isVisible());
        const int width=popup->width();QVERIFY(width>=qMin(600,line->screen()->availableGeometry().width()));
        const auto evidence=qEnvironmentVariable("TBH_144_EVIDENCE_DIR");
        if(!evidence.isEmpty()){
            QFile report(QDir(evidence).filePath(u"144-popup-geometry.txt"_s));QVERIFY(report.open(QIODevice::WriteOnly|QIODevice::Text));QTextStream out(&report);
            out<<"Screens: "<<QGuiApplication::screens().size()<<"; device pixel ratio: "<<line->screen()->devicePixelRatio()<<"; available logical width: "<<line->screen()->availableGeometry().width()<<"; popup logical width: "<<width<<"\n";
        }
        QTest::keyClicks(line,"ecu");QTRY_VERIFY(popup->isVisible());QCOMPARE(popup->width(),width);
        QVERIFY(line->screen()->availableGeometry().contains(popup->geometry().topLeft()));QVERIFY(popup->geometry().right()<=line->screen()->availableGeometry().right());
        capture(*popup,u"144-popup-filtered"_s);QTest::keyClick(line,Qt::Key_Backspace);QCOMPARE(popup->width(),width);QTest::keyClick(line,Qt::Key_Escape);QTRY_VERIFY(!popup->isVisible());
        QCOMPARE(doc->model()->harness(),before);
        for(const auto &query:{QStringLiteral("15 pos"),QStringLiteral("rotary"),QStringLiteral("keypad"),QStringLiteral("ECUMaster")}) {
            line->selectAll();QTest::keyClicks(line,query);QTRY_VERIFY(popup->isVisible());
            QSet<QString> packages;
            auto *model=line->completer()->model();
            for(int row=0;row<model->rowCount();++row){
                const auto index=model->index(row,0);const auto id=index.data(Qt::UserRole+2).toString();
                if(id.startsWith(u"ecumaster.keypad15")){QVERIFY(row<3);QVERIFY(index.data(Qt::UserRole+3).toString().isEmpty());packages.insert(id);}
            }
            QCOMPARE(packages,(QSet<QString>{u"ecumaster.keypad15-amphenol"_s,u"ecumaster.keypad15-a"_s,u"ecumaster.keypad15-b"_s}));
            if(query==u"15 pos")capture(*popup,u"146-keypad-properties-three-packages"_s);
            QTest::keyClick(line,Qt::Key_Escape);QTRY_VERIFY(!popup->isVisible());
        }
        QCOMPARE(doc->model()->harness(),before);
        line->selectAll();QTest::keyClicks(line,"DTM04-4P");QTRY_VERIFY(popup->isVisible());
        QTest::keyClick(line,Qt::Key_Down);
        QTRY_COMPARE(popup->currentIndex().data(Qt::UserRole).toString(),u"DTM04-4P"_s);
        QTest::keyClick(line,Qt::Key_Return);QTRY_COMPARE(doc->model()->harness().connectors.front().partNumber,u"DTM04-4P"_s);
        doc->undoStack()->setClean();window.close();
    }
};
QTEST_MAIN(Review144)
#include "tst_review144.moc"

