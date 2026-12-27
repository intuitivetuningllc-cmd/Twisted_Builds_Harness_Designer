// SPDX-License-Identifier: GPL-3.0-or-later
#include "../core/SampleHarness.h"
#include "Document.h"
#include "DevelopmentProfile.h"
#include "LibraryStore.h"
#include "SelectionModel.h"
#include "bom/Bom.h"
#include "bom/BomCsv.h"
#include "calc/Construction.h"
#include "calc/LayoutGeometry.h"
#include "calc/WireLength.h"
#include "commands/HarnessCommands.h"
#include "io/DeviceDefinition.h"
#include "io/TbhFile.h"
#include "layout/LayoutScene.h"
#include "layout/LayoutItems.h"
#include "model/ConnectorCatalog.h"
#include "ui/BundlePreview.h"
#include "ui/FillerStockDialog.h"
#include <QDialogButtonBox>
#include <QCheckBox>
#include <QScopeGuard>
#include "model/Library.h"
#include <QDialog>
#include <QSettings>
#include <QElapsedTimer>
#include <QFile>
#include "ui/BundleMapView.h"
#include "ui/ConnectorPreview.h"
#include "ui/LibraryDialog.h"
#include "ui/MainWindow.h"
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QGraphicsScene>
#include <QGraphicsItem>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMenu>
#include <QPushButton>
#include <QTableWidget>
#include <QTabWidget>
#include <QTextBrowser>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QTreeWidget>
#include <QWheelEvent>

using namespace tbh;
using namespace tbh::app;
using namespace tbh::calc;
using namespace tbh::testing;
using namespace Qt::StringLiterals;

namespace {
template<class T> T *named(QWidget &parent, const QString &name)
{
    for (auto *widget : parent.findChildren<T *>()) if(widget->accessibleName()==name) return widget;
    return nullptr;
}
QPushButton *button(QWidget &parent,const QString &text)
{
    for(auto *b:parent.findChildren<QPushButton *>())if(b->text()==text)return b;
    return nullptr;
}
void capture(QWidget &widget,const QString &name)
{
    const auto dir=qEnvironmentVariable("TBH_142_EVIDENCE_DIR");
    if(!dir.isEmpty()) {QApplication::processEvents();widget.grab().save(QDir(dir).filePath(name+u".png"_s));}
}
Harness fixture()
{
    Harness h;
    h.info.name=u"Bundle map regression"_s;
    h.info.units=Units::Millimeters;
    h.connectors={connector(u"ECU"_s,18),connector(u"CAN"_s,18)};
    h.layoutNodes={node(u"ecu"_s,LayoutNodeType::Connector,u"ECU"_s),node(u"junction"_s,LayoutNodeType::Branch,{}),node(u"can"_s,LayoutNodeType::Connector,u"CAN"_s)};
    h.layoutNodes[0].position={-500,0};h.layoutNodes[1].position={0,0};h.layoutNodes[2].position={500,0};
    h.layoutSegments={segment(u"left"_s,u"ecu"_s,u"junction"_s,500),segment(u"right"_s,u"junction"_s,u"can"_s,500)};
    for(int i=0;i<18;++i){
        auto w=wire(u"wire%1"_s.arg(i),PinRef{h.connectors[0].id,h.connectors[0].pins[size_t(i)].id},
                    PinRef{h.connectors[1].id,h.connectors[1].pins[size_t(i)].id});
        w.circuitId=u"C%1"_s.arg(i+1);w.gauge={20,GaugeSystem::Awg};
        w.baseColor=i%2?u"RED"_s:u"BLU"_s;w.stripeColor=i%3==0?u"WHT"_s:QString();
        w.extra={{u"measuredOdMm"_s,1.4},{u"odMeasurementSource"_s,u"Measured fixture"_s}};
        h.wires.push_back(w);
    }
    return h;
}
}

class Review142 : public QObject {
    Q_OBJECT
    QTemporaryDir profile;
private slots:
    void initTestCase() {
        QVERIFY(configureIsolatedProfile(profile.path()));
        configureProductionProfile();
    }
    void keypadNativePlacement() {
        const auto stock=libraryStore::defaultLibrary();
        const QStringList partNumbers{u"AT04-4P"_s,u"AT06-4S"_s,u"ATM04-6P"_s,u"ATM06-6S"_s,
            u"DT04-4P"_s,u"DT06-4S"_s,u"DTM04-6P"_s,u"DTM06-6S"_s,u"39-01-3069"_s,u"39-01-2065"_s};
        for(const auto &pn:partNumbers) {
            int count=0;
            for(const auto &part:stock.catalogParts) if(part.value(u"partNumber").toString()==pn) {
                ++count;QVERIFY2(connectorCatalogError(part).isEmpty(),qPrintable(connectorCatalogError(part)));
                QVERIFY(part.value(u"applicationAliases").toArray().contains(u"PKP3500"_s));
                QVERIFY(!part.value(u"physicalFaces").toArray().isEmpty());
                QVERIFY(!part.value(u"details").toObject().contains(u"applicationPinout"));
            }
            QCOMPARE(count,1);
        }
        {
            LibraryDialog library(stock);library.resize(1200,760);library.show();
            auto *query=named<QLineEdit>(library,u"Search parts and sources"_s);
            auto *table=named<QTableWidget>(library,u"Catalog results"_s);QVERIFY(query&&table);
            const auto exactRows=[&](const QString &pn){
                int count=0;
                for(int row=0;row<table->rowCount();++row)if(table->item(row,2)->text()==pn)++count;
                return count;
            };
            for(const auto &alias:{u"PKP3500"_s,u"keypad"_s,u"keyboard"_s,u"ECUMaster rotary"_s,u"15 position"_s,u"CAN keypad"_s}) {
                query->setText(alias);
                for(const auto &pn:partNumbers)QCOMPARE(exactRows(pn),1);
            }
            query->setText(u"PKP3500"_s);
            capture(library,u"keypad-catalog-search"_s);
            for(const auto &pn:partNumbers){query->setText(pn);QCOMPARE(exactRows(pn),1);}
        }
        const QStringList cFunctions{u"CAN Low"_s,u"CAN High"_s,u"Battery negative"_s,u"Battery positive 12–24 V"_s};
        const QStringList iFunctions{u"+5 V"_s,u"IN0"_s,u"IN1"_s,u"IN2"_s,u"IN3"_s,u"Ground"_s};
        const QStringList cColors{u"BLU"_s,u"WHT"_s,u"BLK"_s,u"RED"_s};
        const QStringList iColors{u"RED"_s,u"YEL"_s,u"BLU"_s,u"GRY"_s,u"GRN"_s,u"BLK"_s};
        Theme theme;MainWindow window(&theme);window.resize(1450,900);window.show();
        auto *doc=window.findChild<Document *>();QVERIFY(doc);
        for(const auto &variant:{u"amphenol"_s,u"b"_s,u"a"_s}) {
            const auto id=u"ecumaster.keypad15-"_s+variant;
            QVERIFY(!window.findChild<QAction *>(id+u".C"_s));
            QVERIFY(!window.findChild<QAction *>(id+u".I"_s));
            for(const auto &role:{u"complete"_s}) {
                auto *action=window.findChild<QAction *>(id+u'.'+role);QVERIFY(action);
                const auto before=doc->model()->harness();
                bool reviewed=false;
                QTimer::singleShot(0,&window,[&]{
                    if(auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){
                        reviewed=box->informativeText().contains(u"Never apply battery voltage"_s)
                            && box->informativeText().contains(u"buttons 3 and 8"_s);
                        for(auto *b:box->buttons())if(b->text()==u"Add package to Schematic")b->click();
                    }
                });
                action->trigger();QVERIFY(reviewed);
                const auto &h=doc->model()->harness();
                QCOMPARE(h.connectors.size(),before.connectors.size()+(role==u"complete"?2:1));
                for(size_t i=before.connectors.size();i<h.connectors.size();++i){
                    const auto &c=h.connectors[i];QVERIFY(c.deviceMember);QCOMPARE(c.deviceMember->definitionId,id);
                    const bool power=c.deviceMember->role==u"C";
                    const auto &functions=power?cFunctions:iFunctions;
                    const auto &colors=power?cColors:iColors;
                    QCOMPARE(c.pins.size(),size_t(functions.size()));
                    for(size_t p=0;p<c.pins.size();++p){
                        QCOMPARE(c.pins[p].label,QString::number(p+1));
                        QCOMPARE(c.pins[p].baseFunction,functions[qsizetype(p)]);
                        QCOMPARE(c.pins[p].extra.value(u"deviceWireColor").toString(),colors[qsizetype(p)]);
                    }
                    QVERIFY(!c.extra.value(u"deviceMatePartNumber").toString().isEmpty());
                    QVERIFY(c.extra.value(u"deviceProvidedHousing").toBool());
                }
                QCOMPARE(bom::bomToCsv(bom::buildBom(h,doc->model()->library()),Units::Millimeters),
                         bom::bomToCsv(bom::buildBom(before,doc->model()->library()),Units::Millimeters));
                if(role==u"complete"){
                    capture(window,variant+u"-keypad"_s);
                    QTemporaryDir saved;QVERIFY(saved.isValid());
                    const auto project=saved.filePath(u"keypad.tbh"_s);
                    QVERIFY(doc->writeCopy(project,nullptr));
                    const auto reopened=io::readTbhFile(project,nullptr);QVERIFY(reopened);
                    QCOMPARE(reopened->connectors,h.connectors);
                    const auto connectorId=h.connectors.back().id;
                    bool inspected=false;
                    QTimer::singleShot(0,&window,[&]{
                        if(auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget())){
                            auto *warnings=named<QTextBrowser>(*dialog,u"Device wiring warning and documentation"_s);
                            auto *pins=named<QComboBox>(*dialog,u"Device pin and base function"_s);
                            auto *face=named<QGraphicsView>(*dialog,u"Documented bare-housing pinout"_s);
                            inspected=warnings&&pins&&face&&pins->count()==6&&warnings->toPlainText().contains(u"Never apply battery voltage"_s)
                                && warnings->toHtml().contains(u"https://"_s)&&face->scene()->items().size()>6;
                            capture(*dialog,variant+u"-analog-face"_s);
                            dialog->reject();
                        }
                    });
                    showConnectorPreview(doc,connectorId,&window);
                    QVERIFY(inspected);
                }
                doc->undoStack()->undo();QCOMPARE(doc->model()->harness(),before);
            }
        }
    }
    void branchInteractions() {
        Document doc;doc.model()->reset(fixture());SelectionModel selection(doc.model());
        BundlePreview preview(&doc,nullptr,&selection);preview.resize(1200,740);preview.show();QTest::qWait(150);
        auto *map=preview.findChild<BundleMapView *>();
        auto *branches=named<QComboBox>(preview,u"Physical branch selector"_s);
        auto *table=named<QTableWidget>(preview,u"Construction layer and element table"_s);
        auto *filter=named<QComboBox>(preview,u"Filter construction layer"_s);
        auto *all=button(preview,u"Calculate All"_s),*recalc=button(preview,u"Recalculate Selected"_s),*cancel=button(preview,u"Cancel"_s);
        QVERIFY(map&&branches&&table&&filter&&all&&recalc&&cancel);QCOMPARE(branches->count(),2);
        for(const auto &id:{u"left"_s,u"right"_s}){
            const auto *item=map->layoutScene()->segmentItem(id);QVERIFY(item);
            const auto point=map->mapFromScene(item->pointAt(.5));
            QVERIFY(map->viewport()->rect().contains(point));
            QMouseEvent hover(QEvent::MouseMove,point,map->viewport()->mapToGlobal(point),Qt::NoButton,Qt::NoButton,Qt::NoModifier);
            QApplication::sendEvent(map->viewport(),&hover);QCOMPARE(map->hoveredBranch(),id);
            QTest::mouseClick(map->viewport(),Qt::LeftButton,Qt::NoModifier,point);
            QCOMPARE(map->selectedBranch(),id);QCOMPARE(selection.selection().layoutSegments,QSet<QString>{id});
        }
        const auto *junction=map->layoutScene()->nodeItem(u"junction"_s);QVERIFY(junction);
        QTimer::singleShot(0,&preview,[]{
            if(auto *menu=qobject_cast<QMenu *>(QApplication::activePopupWidget())) {menu->actions().front()->trigger();menu->close();}
        });
        QTest::mouseClick(map->viewport(),Qt::LeftButton,Qt::NoModifier,map->mapFromScene(junction->pos()));
        QCOMPARE(map->selectedBranch(),u"left"_s);
        const auto scale=map->transform().m11();
        const auto point=map->viewport()->rect().center();
        QWheelEvent wheel(point,map->viewport()->mapToGlobal(point),QPoint(),QPoint(0,120),
                          Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
        QApplication::sendEvent(map->viewport(),&wheel);QVERIFY(map->transform().m11()>scale);
        const auto center=map->mapToScene(point);
        QTest::mousePress(map->viewport(),Qt::MiddleButton,Qt::NoModifier,point);
        QTest::mouseMove(map->viewport(),point+QPoint(60,35));
        QTest::mouseRelease(map->viewport(),Qt::MiddleButton,Qt::NoModifier,point+QPoint(60,35));
        QVERIFY(map->mapToScene(point)!=center);
        QTest::mouseDClick(map->viewport(),Qt::MiddleButton,Qt::NoModifier,point);
        QVERIFY(qAbs(map->transform().m11()-scale)<.02);
        Selection external;external.layoutSegments.insert(u"right"_s);selection.setSelection(external);
        QCOMPARE(map->selectedBranch(),u"right"_s);
        all->click();QTRY_VERIFY_WITH_TIMEOUT(all->isEnabled(),20000);QCOMPARE(map->selectedBranch(),u"right"_s);
        QCOMPARE(table->rowCount(),18);QVERIFY(filter->count()>2);
        table->selectRow(0);QCOMPARE(map->tracedSegments(),(QSet<QString>{u"left"_s,u"right"_s}));
        filter->setCurrentIndex(2);QCOMPARE(table->rowCount(),6);
        auto *cross=named<QGraphicsView>(preview,u"Interactive circular bundle cross section"_s);QVERIFY(cross);
        QVERIFY(!cross->scene()->selectedItems().isEmpty());
        for(auto *item:cross->scene()->items())if(item->opacity()==1.0&&!item->isSelected()){
            QTest::mouseClick(cross->viewport(),Qt::LeftButton,Qt::NoModifier,cross->mapFromScene(item->sceneBoundingRect().center()));
            QCOMPARE(table->item(table->currentRow(),0)->data(Qt::UserRole),item->data(0));break;
        }
        capture(preview,u"bundle-cross-section"_s);
        auto *accept=button(preview,u"Accept selected plan"_s);QVERIFY(accept&&accept->isEnabled());
        QTimer::singleShot(0,&preview,[]{
            if(auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))box->button(QMessageBox::Yes)->click();
        });
        accept->click();
        QVERIFY(!currentAcceptedConstruction(doc.model()->harness(),doc.model()->library()).isEmpty());
        auto *summary=named<QLabel>(preview,u"Construction comparison and measurements"_s);QVERIFY(summary);
        QVERIFY(summary->text().contains(u"Accepted planning estimate"_s));
        doc.undoStack()->undo();QVERIFY(currentAcceptedConstruction(doc.model()->harness(),doc.model()->library()).isEmpty());
        doc.undoStack()->redo();QVERIFY(!currentAcceptedConstruction(doc.model()->harness(),doc.model()->library()).isEmpty());
        QVERIFY(summary->text().contains(u"Accepted planning estimate"_s));
        doc.undoStack()->undo();
        const auto before=doc.model()->harness();recalc->click();cancel->click();QTRY_VERIFY_WITH_TIMEOUT(all->isEnabled(),20000);
        QCOMPARE(doc.model()->harness(),before);QCOMPARE(map->selectedBranch(),u"right"_s);
        auto info=before.info;info.units=Units::Inches;doc.undoStack()->push(new SetHarnessInfoCommand(doc.model(),info));
        QVERIFY(summary->text().contains(u"19.69 in"_s));
        doc.undoStack()->undo();QCOMPARE(doc.model()->harness(),before);
    }
    void groupedConductorsAndSpans() {
        auto h=fixture();
        Cable pair;pair.id=u"pair"_s;pair.label=u"TP1"_s;pair.wireIds={h.wires[0].id,h.wires[1].id};
        h.cables.push_back(pair);
        Sleeving sleeve;sleeve.id=u"partial"_s;sleeve.family=u"Fixture sleeve"_s;sleeve.sizeLabel=u"16 mm"_s;
        sleeve.innerDiameterMm=16;sleeve.extra[u"wallMm"]=.5;
        h.library.sleevings.push_back(sleeve);
        ProtectionLayer layer;layer.id=u"partial-layer"_s;layer.sleevingId=sleeve.id;layer.offsetMm=100;layer.lengthMm=150;
        h.layoutSegments.front().protectionLayers={layer};
        Document doc;doc.model()->reset(h);SelectionModel selection(doc.model());
        BundlePreview preview(&doc,nullptr,&selection);preview.resize(1200,740);preview.show();
        auto *all=button(preview,u"Calculate All"_s);QVERIFY(all);
        all->click();QTRY_VERIFY_WITH_TIMEOUT(all->isEnabled(),20000);
        auto *spans=named<QComboBox>(preview,u"Construction run and branch"_s);QVERIFY(spans);
        QCOMPARE(spans->count(),3);
        QCOMPARE(spans->itemText(1),u"100.00 mm to 250.00 mm"_s);
        spans->setCurrentIndex(1);
        auto *summary=named<QLabel>(preview,u"Construction comparison and measurements"_s);QVERIFY(summary);
        const auto covered=summary->text();spans->setCurrentIndex(0);QVERIFY(summary->text()!=covered);
        auto *table=named<QTableWidget>(preview,u"Construction layer and element table"_s);QVERIFY(table);
        int conductorRow=-1;
        for(int row=0;row<table->rowCount();++row)
            if(table->item(row,0)->data(Qt::UserRole+1).toString()==h.wires[0].id)conductorRow=row;
        QVERIFY(conductorRow>=0);
        table->selectRow(conductorRow);
        auto *cross=named<QGraphicsView>(preview,u"Interactive circular bundle cross section"_s);QVERIFY(cross);
        QCOMPARE(cross->scene()->selectedItems().size(),1);
        QCOMPARE(cross->scene()->selectedItems().front()->data(1).toString(),h.wires[0].id);
        auto *map=preview.findChild<BundleMapView *>();QVERIFY(map);
        QCOMPARE(map->tracedSegments(),(QSet<QString>{u"left"_s,u"right"_s}));
        capture(preview,u"grouped-wire-and-spans"_s);
    }
    void selectedComponentScope() {
        auto h=fixture();
        h.connectors.push_back(connector(u"isolated-a"_s,1));h.connectors.push_back(connector(u"isolated-b"_s,1));
        auto a=node(u"isolated-left"_s,LayoutNodeType::Connector,u"isolated-a"_s);
        auto b=node(u"isolated-right"_s,LayoutNodeType::Connector,u"isolated-b"_s);
        a.position={0,500};b.position={100,500};h.layoutNodes.push_back(a);h.layoutNodes.push_back(b);
        h.layoutSegments.push_back(segment(u"isolated-segment"_s,a.id,b.id,100));
        auto w=wire(u"isolated-wire"_s,PinRef{h.connectors[2].id,h.connectors[2].pins[0].id},
                    PinRef{h.connectors[3].id,h.connectors[3].pins[0].id});
        w.gauge={20,GaugeSystem::Awg};w.extra={{u"measuredOdMm"_s,1.4},{u"odMeasurementSource"_s,u"Fixture"_s}};
        h.wires.push_back(w);
        const auto full=planConstruction(h,h.library,{});
        QVERIFY(full.completeLayout);QCOMPARE(full.runs.size(),size_t(2));
        ConstructionOptions selected;selected.selectedSegmentId=u"left"_s;
        const auto partial=planConstruction(h,h.library,selected);
        QVERIFY(!partial.completeLayout);QCOMPARE(partial.runs.size(),size_t(1));
        QCOMPARE(partial.runs.front().segmentIds,(QStringList{u"left"_s,u"right"_s}));
        QCOMPARE(partial.fingerprint,full.fingerprint);
        QVERIFY(constructionReport(partial,Units::Inches).contains(u"Axial 39.37 in"_s));
        QCOMPARE(constructionTextInUnits(u"2.2e-16 mm; 12.7/25.4 mm; gauge 2 mm2"_s,Units::Inches),
                 u"0.00 in; 0.50/1.00 in; gauge 2 mm2"_s);
    }
    void approvedFillerCatalogAndBom()
    {
        auto library=libraryStore::defaultLibrary();
        addCatalogSelectorParts(library);
        const auto catalog=catalogFillerStock(library);
        const auto article=[&](const QString &designation) {
            auto it=std::find_if(catalog.begin(),catalog.end(),[&](const auto &stock){
                return stock.article.value(u"orderingDesignation").toString()==designation;
            });
            return it==catalog.end()?FillerStock{}:*it;
        };
        auto white=article(u"M22759/18-20-9"_s),black=article(u"M22759/18-20-0"_s);
        QCOMPARE(white.partNumber,u"EP8418-000"_s);
        QCOMPARE(black.article.value(u"primaryColor").toString(),u"black"_s);
        QCOMPARE(article(u"M22759/18-20-8"_s).article.value(u"primaryColor").toString(),u"gray"_s);
        for(const auto &[gauge,od]:std::initializer_list<std::pair<int,double>>{{26,.032},{24,.036},{22,.043},{20,.051},{18,.061},{16,.070},{14,.085}}) {
            const auto stock=article(u"M22759/18-%1-0"_s.arg(gauge));
            QVERIFY(stock.odMm>0);QVERIFY(qAbs(stock.odMm-od*25.4)<.00001);
        }
        QSet<QString> keys,families;
        for(const auto &stock:catalog){QVERIFY(!keys.contains(fillerStockKey(stock)));keys.insert(fillerStockKey(stock));families.insert(stock.article.value(u"family").toString());}
        qInfo()<<"Catalog filler families"<<families<<"exact articles"<<keys.size();
        QVERIFY(families.contains(u"M22759/32"_s));QVERIFY(families.contains(u"TXL"_s));QVERIFY(families.contains(u"GXL"_s));
        ConstructionOptions options;
        // Real picker, exact manufacturer number search, then approve and save.
        bool dialogChecked=false;
        QTimer::singleShot(0,this,[&]{
            auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());QVERIFY(dialog);
            auto close=qScopeGuard([&]{if(!dialogChecked)dialog->reject();});
            auto *search=named<QLineEdit>(*dialog,u"Filler part number search"_s);
            auto *matches=named<QTableWidget>(*dialog,u"Catalog filler matches"_s);QVERIFY(search&&matches);
            search->setText(u"M22759/18-20-8"_s);QCOMPARE(matches->rowCount(),1);
            search->setText(u"EP8418-000"_s);QCOMPARE(matches->rowCount(),1);
            QCOMPARE(matches->item(0,0)->text(),u"M22759/18-20-9"_s);
            matches->selectRow(0);button(*dialog,u"Approve selected wire(s)"_s)->click();
            search->setText(u"M22759/18-20-0"_s);QCOMPARE(matches->rowCount(),1);
            matches->selectRow(0);button(*dialog,u"Approve selected wire(s)"_s)->click();
            for(auto *check:dialog->findChildren<QCheckBox *>())if(check->text().contains(u"Save these preferred"))check->setChecked(true);
            capture(*dialog,u"filler-library-search"_s);
            dialogChecked=true;dialog->accept();
        });
        QVERIFY(editFillerStock(nullptr,library,Units::Inches,options));QVERIFY(dialogChecked);
        QCOMPARE(options.fillerStock.size(),size_t(2));
        ConstructionOptions restored;loadPreferredFillerStock(restored);QCOMPARE(restored.fillerStock.size(),size_t(2));
        QCOMPARE(fillerStockJson(restored.fillerStock[0]),fillerStockJson(options.fillerStock[0]));
        QSettings().remove(u"construction/preferredFillerStock"_s);

        // 18 x 1.4 mm wires occupy 1+6+11 positions. One 1.4 mm
        // measured filler closes ring 2. Helical length is
        // 1000*sqrt(1+(2*pi*2.8/70)^2)=1031.10 mm, plus 2x2 mm trim.
        auto h=fixture();h.library=library;
        white.odMm=1.4;white.trimMm=2;white.availableMm=2000;white.costPerMetre=3;
        white.article[u"measuredSource"_s]=u"Measured fixture stock"_s;
        QCOMPARE(white.article.value(u"insulatedOdMm").toDouble(),1.2954);
        QCOMPARE(readFillerStock(fillerStockJson(white)).odMm,1.4);
        options.fillerStock={white,black};options.mode=ConstructionMode::Smoothest;
        options.lockedFillerKey=fillerStockKey(white);
        h.wires.front().wireTypeId=white.article.value(u"catalogRef").toString();
        h.wires.front().baseColor=u"WHT"_s;h.wires.front().stripeColor.clear();
        const auto plan=planConstruction(h,library,options);
        const auto &r=plan.runs.front();QVERIFY2(r.eligible(),qPrintable(r.issues.join(u"; "_s)));
        QCOMPARE(r.fillerCount,1);QVERIFY(qAbs(r.fillerLengthMm-1035.10)<.02);QVERIFY(collisionFree(r));
        QCOMPARE(fillerMaterials(r).front().element.partNumber,white.partNumber);
        QCOMPARE(fillerMaterials(r).front().element.color,u"white"_s);
        QVERIFY(fillerMaterials(r).front().locations.front().startsWith(u"F1 (slot "));
        QVERIFY(constructionReport(plan).contains(u"F1 |"_s));
        QCOMPARE(r.layers.size(),size_t(3));
        QVERIFY(bom::buildBom(h,library).fillers.empty());
        const auto wireCount=h.wires.size();
        Document doc;doc.model()->setUserLibrary(library);doc.model()->reset(h);
        auto settings=doc.model()->harness().settings;
        // Recompute from the actual effective library to retain the fingerprint.
        const auto effective=planConstruction(doc.model()->harness(),doc.model()->library(),options);
        settings.extra[u"acceptedConstructionPlan"_s]=acceptedConstructionJson(effective,{effective.runs.front().id});
        doc.undoStack()->push(new SetHarnessSettingsCommand(doc.model(),settings));
        auto bom=bom::buildBom(doc.model()->harness(),doc.model()->library());
        QCOMPARE(bom.fillers.size(),size_t(1));QCOMPARE(bom.fillerPurchases.size(),size_t(1));
        QVERIFY(qAbs(bom.fillerPurchases[0].fillerMm-1035.10)<.02);
        const auto electrical=std::find_if(bom.wires.begin(),bom.wires.end(),[&](const auto &line){return line.wireTypeId==h.wires.front().wireTypeId;});
        QVERIFY(electrical!=bom.wires.end());QCOMPARE(bom.fillerPurchases[0].electricalMm,electrical->lengthWithWasteMm);
        QCOMPARE(doc.model()->harness().wires.size(),wireCount);
        QVERIFY(bom::sectionToCsv(bom,bom::CsvSection::BundleFillers,Units::Inches).contains(u"0.0551"_s));
        QVERIFY(bom::sectionToCsv(bom,bom::CsvSection::BundleFillers,Units::Inches).contains(u"F1 (slot "_s));
        doc.undoStack()->undo();QVERIFY(bom::buildBom(doc.model()->harness(),doc.model()->library()).fillers.empty());
        doc.undoStack()->redo();
        QTemporaryDir tmp;const auto path=tmp.filePath(u"filler.tbh"_s);QVERIFY(doc.writeCopy(path,nullptr));
        Document reopened;reopened.model()->setUserLibrary(library);QVERIFY(reopened.open(path,nullptr));
        QCOMPARE(bom::buildBom(reopened.model()->harness(),reopened.model()->library()).fillers.size(),size_t(1));
        BundlePreview preview(&reopened);preview.resize(1200,760);preview.show();QTest::qWait(100);
        capture(preview,u"approved-filler-cross-section"_s);
        auto *summary=named<QTableWidget>(preview,u"Grouped filler materials"_s);QVERIFY(summary);QCOMPARE(summary->rowCount(),1);
        QCOMPARE(summary->item(0,0)->text(),white.partNumber);
        for(auto *tabs:preview.findChildren<QTabWidget *>())for(int i=0;i<tabs->count();++i)
            if(tabs->tabText(i)==u"Bundle fillers")tabs->setCurrentIndex(i);
        capture(preview,u"approved-filler-summary"_s);
        auto insufficient=options;insufficient.fillerStock[0].availableMm=1;
        const auto shortage=planConstruction(h,library,insufficient).runs.front();
        QVERIFY(!shortage.eligible());QVERIFY(shortage.shortageMm>1000);
        options.mode=ConstructionMode::Smallest;
        QCOMPARE(planConstruction(h,library,options).runs.front().fillerCount,0);
        // Force stock-aware mixed-gauge planning: two separately measured
        // gauges with near-equal OD, neither has enough length on its own.
        std::vector<ConstructionElement> elements;
        for(int i=0;i<32;++i) {
            ConstructionElement e;e.id=QString::number(i);e.odMm=1.4;elements.push_back(e);
        }
        auto other=article(u"M22759/18-18-0"_s);other.odMm=1.3999;
        other.article[u"measuredSource"_s]=u"Measured mixed stock fixture"_s;
        white.availableMm.reset();white.trimMm=0;
        options.mode=ConstructionMode::Smoothest;options.lockedFillerKey.clear();
        options.fillerStock={white};
        const auto single=packConstruction(u"test"_s,u"Mixed fixture"_s,elements,254,options);
        QVERIFY(single.eligible());QVERIFY(single.fillerCount>2);
        const double limit=std::ceil(single.fillerCount/2.0)*(single.fillerLengthMm/single.fillerCount)+1;
        white.availableMm=limit;other.availableMm=limit;
        options.fillerStock={white,other};options.allowMixedFiller=true;
        const auto mixed=packConstruction(u"test"_s,u"Mixed fixture"_s,elements,254,options);
        QVERIFY2(mixed.eligible(),qPrintable(mixed.issues.join(u"; "_s)));
        QCOMPARE(fillerMaterials(mixed).size(),size_t(2));QVERIFY(collisionFree(mixed));
        options.allowMixedFiller=false;
        QVERIFY(!packConstruction(u"test"_s,u"Mixed fixture"_s,elements,254,options).eligible());
    }
    void ownerS54FillerComparison()
    {
        const auto path=qEnvironmentVariable("TBH_142_OWNER_PROJECT");
        if(path.isEmpty())QSKIP("Local owner project is supplied by TBH_142_OWNER_PROJECT");
        Document doc;QString error;QVERIFY2(doc.open(path,&error),qPrintable(error));
        const auto h=doc.model()->harness();
        const auto library=doc.model()->library();
        const QString ecu=u"98e3c225-6d9f-46c0-9907-bf80dd75efd9"_s;
        ConstructionOptions options;options.mode=ConstructionMode::Smoothest;
        options.fillerStock={{u"Manual test filler"_s,u"Manual"_s,0.0551*25.4,0,std::nullopt}};
        const auto manual=planConstruction(h,library,options);
        const auto find=[&](const ConstructionPlan &plan)->const ConstructionRun*{
            for(const auto &run:plan.runs)if(run.segmentIds.contains(ecu))return &run;
            return nullptr;
        };
        const auto *before=find(manual);QVERIFY(before);
        qInfo()<<"S54 manual"<<before->fillerCount<<before->fillerLengthMm/25.4<<before->roundness<<before->maximumGapMm/25.4<<before->bareOdMm/25.4<<before->issues;
        QCOMPARE(before->fillerCount,13);QVERIFY(qAbs(before->fillerLengthMm/25.4-134.55)<.02);
        QVERIFY(collisionFree(*before));QVERIFY(!before->eligible()); // Existing specified/drawn mismatch.
        options.fillerStock.clear();
        // All approved white and black articles in the existing M22759/18 family.
        for(const auto &stock:catalogFillerStock(libraryStore::defaultLibrary())) {
            const auto &a=stock.article;
            if(a.value(u"family").toString()==u"M22759/18" &&
                (a.value(u"primaryColor").toString()==u"black"||a.value(u"primaryColor").toString()==u"white") &&
                a.value(u"stripeColor").toString().isEmpty())options.fillerStock.push_back(stock);
        }
        QVERIFY(options.fillerStock.size()>7);
        QElapsedTimer elapsed;elapsed.start();
        const auto compared=planConstruction(h,library,options);
        const auto *selected=find(compared);QVERIFY(selected);
        qInfo()<<"S54 catalog"<<selected->fillerCount<<selected->fillerLengthMm/25.4<<selected->roundness
            <<selected->maximumGapMm/25.4<<selected->bareOdMm/25.4<<selected->issues<<"ms"<<elapsed.elapsed();
        QVERIFY(collisionFree(*selected));QVERIFY(!selected->eligible());
        QVERIFY(selected->fillerCount<before->fillerCount);QVERIFY(selected->bareOdMm<=before->bareOdMm+1e-6);
        QVERIFY(selected->roundness>=options.minimumRoundness);
        QCOMPARE(before->wireIds,selected->wireIds);
        const auto reportDir=qEnvironmentVariable("TBH_143_EVIDENCE_DIR");
        if(!reportDir.isEmpty()) {
            QFile report(QDir(reportDir).filePath(u"S54-filler-comparison.txt"_s));QVERIFY(report.open(QIODevice::WriteOnly));
            ConstructionPlan a=manual,b=compared;a.runs={*before};b.runs={*selected};
            report.write((constructionReport(a,Units::Inches)+u'\n'+constructionReport(b,Units::Inches)).toUtf8());
        }
        QCOMPARE(doc.model()->harness(),h);
    }
    void ownerS54Copy() {
        const auto path=qEnvironmentVariable("TBH_142_OWNER_PROJECT");
        if(path.isEmpty())QSKIP("Local owner project is supplied by TBH_142_OWNER_PROJECT");
        QString error;Document doc;QVERIFY2(doc.open(path,&error),qPrintable(error));
        const auto before=doc.model()->harness();
        QCOMPARE(before.connectors.size(),size_t(14));QCOMPARE(before.wires.size(),size_t(101));
        QCOMPARE(before.splices.size(),size_t(9));QCOMPARE(before.freeEnds.size(),size_t(1));
        QCOMPARE(before.layoutNodes.size(),size_t(28));QCOMPARE(before.layoutSegments.size(),size_t(27));
        const QString ecu=u"98e3c225-6d9f-46c0-9907-bf80dd75efd9"_s,power=u"a3cab5eb-cecf-4adc-a4c1-29cf9b51533b"_s;
        const auto usage=wiresBySegment(before,LayoutGraph(before));
        QCOMPARE(usage.value(ecu).size(),size_t(32));QCOMPARE(usage.value(power).size(),size_t(66));
        QSet<size_t> counts;bool identicalCount=false;
        QSet<QString> legs66;
        for(const auto &segment:before.layoutSegments) {
            const auto count=usage.value(segment.id).size();
            if(count==66)legs66.insert(segment.id);
            identicalCount|=counts.contains(count);counts.insert(count);
        }
        QVERIFY(identicalCount);
        QCOMPARE(legs66.size(),2);
        for(const auto &[id,specified,drawn]:std::initializer_list<std::tuple<QString,double,double>>{{ecu,254,158.11},{power,70.96,109.60}}) {
            const auto *s=doc.model()->find<LayoutSegment>(id);QVERIFY(s);
            const auto *a=doc.model()->find<LayoutNode>(s->nodeA),*b=doc.model()->find<LayoutNode>(s->nodeB);QVERIFY(a&&b);
            QVERIFY(qAbs(s->lengthMm-specified)<.02);QVERIFY(qAbs(layoutLength(a->position,b->position,s->bend)-drawn)<.02);
        }
        auto info=before.info;info.units=Units::Millimeters;doc.undoStack()->push(new SetHarnessInfoCommand(doc.model(),info));
        const auto snapshot=doc.model()->harness();
        SelectionModel selection(doc.model());BundlePreview preview(&doc,nullptr,&selection);preview.resize(1500,900);preview.show();QTest::qWait(150);
        auto *map=preview.findChild<BundleMapView *>();auto *branches=named<QComboBox>(preview,u"Physical branch selector"_s);
        QVERIFY(map&&branches);QCOMPARE(branches->count(),27);QSet<QString> ids;
        for(int row=0;row<branches->count();++row) {
            const auto id=branches->itemData(row).toString();ids.insert(id);
            QVERIFY(QMetaObject::invokeMethod(branches,"activated",Q_ARG(int,row)));
            QCOMPARE(map->selectedBranch(),id);QCOMPARE(selection.selection().layoutSegments,QSet<QString>{id});
            QVERIFY(!branches->itemText(row).startsWith(u"Run "_s));
            if(legs66.contains(id)) {
                auto *summary=named<QLabel>(preview,u"Construction comparison and measurements"_s);
                QVERIFY(summary);
                QVERIFY(summary->text().contains(u"66 wires"_s));
            }
        }
        // Exercise the physical map itself at sufficient zoom for each short
        // trunk branch to have a distinct hit position.
        for(const auto &id:ids) {
            const auto *item=map->layoutScene()->segmentItem(id);QVERIFY(item);
            const auto center=item->pointAt(.5);
            map->resetTransform();map->scale(4,4);map->centerOn(center);
            const auto point=map->mapFromScene(center);
            QVERIFY(map->viewport()->rect().contains(point));
            QMouseEvent click(QEvent::MouseButtonPress,point,map->viewport()->mapToGlobal(point),Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
            QApplication::sendEvent(map->viewport(),&click);
            QCOMPARE(map->selectedBranch(),id);
        }
        map->zoomToFit();
        QCOMPARE(ids.size(),27);
        QVERIFY(branches->itemText(branches->findData(ecu)).contains(u"ECU Junction"_s));
        QVERIFY(branches->itemText(branches->findData(power)).contains(u"Power Junction"_s));
        auto *all=button(preview,u"Calculate All"_s);QVERIFY(all);
        all->click();QTRY_VERIFY_WITH_TIMEOUT(all->isEnabled(),60000);
        auto *accept=button(preview,u"Accept selected plan"_s);QVERIFY(accept);QVERIFY(!accept->isEnabled());
        auto *issues=named<QTreeWidget>(preview,u"Grouped engineering warnings"_s);QVERIFY(issues);
        bool c101=false,tp2=false;QTreeWidgetItem *c101Item=nullptr;
        for(int i=0;i<issues->topLevelItemCount();++i){
            auto *category=issues->topLevelItem(i);
            for(int j=0;j<category->childCount();++j){
                const auto text=category->child(j)->text(0);
                const bool missing=text.contains(u"C101"_s)&&category->text(0).contains(u"diameter"_s);
                c101|=missing;if(missing)c101Item=category->child(j);
                tp2|=text.contains(u"TP2"_s)&&category->text(0).contains(u"split"_s);
            }
        }
        QVERIFY(c101);QVERIFY(tp2);
        auto *review=button(preview,u"Review affected item"_s);QVERIFY(review&&c101Item);
        issues->setCurrentItem(c101Item);review->click();
        QVERIFY(selection.selection().wires.contains(c101Item->data(0,Qt::UserRole+1).toString()));
        for(auto *tabs:preview.findChildren<QTabWidget *>())for(int i=0;i<tabs->count();++i)
            if(tabs->tabText(i)==u"Engineering review")tabs->setCurrentIndex(i);
        c101Item->parent()->setExpanded(true);capture(preview,u"s54-engineering-review"_s);
        for(auto *tabs:preview.findChildren<QTabWidget *>())for(int i=0;i<tabs->count();++i)
            if(tabs->tabText(i)==u"Element details")tabs->setCurrentIndex(i);
        for(const auto &id:{ecu,power}){
            QVERIFY(QMetaObject::invokeMethod(branches,"activated",Q_ARG(int,branches->findData(id))));
            auto *summary=named<QLabel>(preview,u"Construction comparison and measurements"_s);QVERIFY(summary);
            QVERIFY(summary->text().contains(id==ecu?u"32 wires"_s:u"66 wires"_s));
            QVERIFY(summary->text().contains(id==ecu?u"254.00 mm"_s:u"70.96 mm"_s));
            QVERIFY(summary->text().contains(id==ecu?u"158.11 mm"_s:u"109.60 mm"_s));
            capture(preview,id==ecu?u"s54-ecu-branch"_s:u"s54-power-branch"_s);
        }
        QCOMPARE(doc.model()->harness(),snapshot);
        doc.undoStack()->undo();QCOMPARE(doc.model()->harness(),before);
    }
};
QTEST_MAIN(Review142)
#include "tst_review142.moc"
