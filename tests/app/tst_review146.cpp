// SPDX-License-Identifier: GPL-3.0-or-later
#include "BuildInfo.h"
#include "DevelopmentProfile.h"
#include "Document.h"
#include "LibraryStore.h"
#include "SelectionModel.h"
#include "calc/Bundle.h"
#include "calc/Construction.h"
#include "calc/WireLength.h"
#include "commands/CatalogPlacement.h"
#include "commands/HarnessCommands.h"
#include "commands/EntityCommands.h"
#include "model/DiagnosticCode.h"
#include "model/Queries.h"
#include "ui/ProblemsPanel.h"
#include "io/CatalogCsv.h"
#include "io/DeviceApplications.h"
#include "io/HarnessJson.h"
#include "io/TbhFile.h"
#include "model/ConnectorCatalog.h"
#include "model/Library.h"
#include "print/PdfExport.h"
#include "schematic/SchematicScene.h"
#include "schematic/SchematicView.h"
#include "ui/DeviceBrowser.h"
#include "ui/ConnectorPreview.h"
#include "calc/LayoutGeometry.h"
#include "commands/EditOps.h"
#include "ui/LibraryDialog.h"
#include "ui/MainWindow.h"
#include "ui/properties/HarnessPanel.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QSettings>
#include <QSignalSpy>
#include <QScreen>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBrowser>
#include <QTimer>
#include <algorithm>

using namespace tbh;
using namespace tbh::app;
using namespace Qt::StringLiterals;

namespace {
template<class T> T *named(QWidget &parent,QStringView name)
{
    for(auto *widget:parent.findChildren<T *>())if(widget->accessibleName()==name)return widget;
    return nullptr;
}
QString evidence(const QString &name)
{
    const auto folder=qEnvironmentVariable("TBH_146_EVIDENCE_DIR");
    return folder.isEmpty()?QString():QDir(folder).filePath(name);
}
QByteArray contents(const QString &path)
{
    QFile file(path);return file.open(QIODevice::ReadOnly)?file.readAll():QByteArray{};
}
void capture(QWidget &widget,const QString &name)
{
    if(const auto path=evidence(name);!path.isEmpty())QVERIFY(widget.grab().save(path));
}
QMenu *recentMenu(MainWindow &window)
{
    for(auto *menu:window.findChildren<QMenu *>())if(menu->title()==u"Open &Recent")return menu;
    return nullptr;
}
QPointF longRun(const QPainterPath &path)
{
    qreal length=0;QPointF middle;
    for(int i=1;i<path.elementCount();++i){
        const auto a=path.elementAt(i-1),b=path.elementAt(i);
        if(b.isLineTo()&&qAbs(a.x-b.x)<.01&&qAbs(a.y-b.y)>length){length=qAbs(a.y-b.y);middle={a.x,(a.y+b.y)/2};}
    }
    return middle;
}
}

class Review146 : public QObject {
    Q_OBJECT
    QTemporaryDir profile;
private slots:
    void initTestCase()
    {
        QVERIFY(profile.isValid());QVERIFY(configureIsolatedProfile(profile.path()));
        configureAcceptanceProfile(QString::fromLatin1(buildInfo::catalogRevision));
        QCOMPARE(QString::fromLatin1(buildInfo::catalogRevision),u"1.48"_s);
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    }
    void completePackagesAndCatalogReferences()
    {
        const auto library=libraryStore::defaultLibrary();
        LibraryDialog catalog(library);catalog.resize(1420,900);catalog.show();
        auto *search=named<QLineEdit>(catalog,u"Search parts and sources");
        auto *links=named<QLabel>(catalog,u"Matching devices and sets");
        QVERIFY(search&&links);
        for(const auto &query:{u"HP8440"_s,u"HP 8440"_s,u"HP Electronik"_s,u"Moristech P32"_s,u"P32"_s,u"D024"_s}) {
            search->setText(query);
            const auto id=query.startsWith(u"HP")?u"hp-electronik.powerbox-hp8440.review"_s:u"moristech.p32-black-box-pdm.review"_s;
            QVERIFY2(links->text().contains(id),qPrintable(query+u": "_s+links->text()));
        }
        capture(catalog,u"audit-ID-catalog-search.png"_s);
        for(const auto &query:{u"15 pos"_s,u"rotary"_s,u"keypad"_s,u"ECUMaster"_s}) {
            search->setText(query);
            for(const auto &id:{u"ecumaster.keypad15-amphenol",u"ecumaster.keypad15-a",u"ecumaster.keypad15-b"})
                QVERIFY2(links->text().contains(id),qPrintable(query));
        }
        search->setText(u"15 pos"_s);capture(catalog,u"three-keypad-catalog-links.png"_s);
        DeviceBrowser browser;browser.setLibrary(library);browser.resize(1400,850);browser.show();
        auto *query=named<QLineEdit>(browser,u"Device search");auto *table=named<QTableWidget>(browser,u"Device configurations");
        auto *preview=named<QTextBrowser>(browser,u"Device pinout preview");auto *placement=named<QComboBox>(browser,u"Device placement options");
        QVERIFY(query&&table&&preview&&placement);
        query->setText(u"15 pos"_s);QCOMPARE(table->rowCount(),3);
        for(int row=0;row<3;++row){table->selectRow(row);QVERIFY(browser.selection().device);QCOMPARE(browser.selection().device->connectors.size(),size_t(2));QCOMPARE(placement->count(),2);}
        capture(browser,u"three-keypad-packages.png"_s);
        for(const auto &needle:{u"HP8440"_s,u"HP 8440"_s,u"HP Electronik"_s,u"Moristech P32"_s,u"P32"_s,u"D024"_s,u"D109"_s,u"D132"_s}) {
            query->setText(needle);QVERIFY2(browser.selection().device,qPrintable(needle));
            QVERIFY(browser.selection().device->reviewOnly);
            QVERIFY(preview->toPlainText().contains(u"Review only"));
        }
        capture(browser,u"rife-quad-held.png"_s);
        Document document;auto *model=document.model();model->setUserLibrary(library);
        const auto *part=documentedConnector(model->library(),u"TE Connectivity"_s,u"DT06-6S"_s);QVERIFY(part);
        CatalogPlacementRequest generic;generic.part=*part;QString error;
        const auto plan=prepareCatalogPlacement(model->harness(),model->library(),generic,model->harness().schematic.sheets.front().id,{},&error);
        QVERIFY2(plan,qPrintable(error));QVERIFY(commitCatalogPlacement(&document,*plan,{0,0},nullptr));
        const auto &placed=model->harness().connectors.front();QCOMPARE(placed.pins.size(),size_t(6));QVERIFY(!placed.deviceMember);
        for(const auto &pin:placed.pins)QVERIFY(pin.baseFunction.isEmpty());
        const auto tip=connectorPreviewTooltip(&document,placed.id);
        QVERIFY(tip.contains(u"Generic housing"));QVERIFY(tip.contains(u"RIFE",Qt::CaseInsensitive));QVERIFY(tip.contains(u"held"));
    }
    void recentHistory()
    {
        QSettings().remove(u"recentFiles"_s);
        QTemporaryDir projects;QVERIFY(projects.isValid());
        const auto first=projects.filePath(u"project with spaces.tbh"_s),second=projects.filePath(u"saved as copy.tbh"_s);
        Theme theme;
        {
            MainWindow window(&theme);window.show();
            auto *recent=recentMenu(window);QVERIFY(recent&&recent->isEnabled());
            const auto actions=recent->actions();QVERIFY(std::any_of(actions.begin(),actions.end(),[](auto *a){return a->text().contains(u"Browse");}));
            auto *document=window.findChild<Document *>();QVERIFY(document);
            QString error;QVERIFY2(document->writeCopy(first,&error),qPrintable(error));QVERIFY(window.openFile(first));
            auto *saveAs=static_cast<QAction *>(nullptr);
            for(auto *action:window.findChildren<QAction *>())if(action->text()==u"Save &As...")saveAs=action;
            QVERIFY(saveAs);
            QTimer::singleShot(0,&window,[&]{if(auto *dialog=qobject_cast<QFileDialog *>(QApplication::activeModalWidget())){dialog->selectFile(second);QMetaObject::invokeMethod(dialog,"accept");}});
            saveAs->trigger();QVERIFY(QFile::exists(second));QCOMPARE(document->filePath(),second);
            QCOMPARE(QSettings().value(u"recentFiles"_s).toStringList().front(),second);
            capture(window,u"native-save-as.png"_s);
        }
        {
            MainWindow window(&theme);window.show();auto *recent=recentMenu(window);QVERIFY(recent);
            const auto history=QSettings().value(u"recentFiles"_s).toStringList();QCOMPARE(history.size(),2);
            recent->actions().front()->trigger();auto *document=window.findChild<Document *>();QCOMPARE(document->filePath(),second);
            auto info=document->model()->harness().info;info.name=u"Unsaved owner edit"_s;document->undoStack()->push(new SetHarnessInfoCommand(document->model(),info));
            QTimer::singleShot(0,&window,[&]{if(auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))box->done(QMessageBox::Cancel);});
            recent->actions().at(1)->trigger();QCOMPARE(document->filePath(),second);QVERIFY(document->isModified());
            QCOMPARE(QSettings().value(u"recentFiles"_s).toStringList(),history);
            QVERIFY(QFile::rename(first,projects.filePath(u"moved.tbh"_s)));
            QVERIFY(QMetaObject::invokeMethod(recent,"aboutToShow"));QVERIFY(recent->actions().at(1)->text().contains(u"missing"));
            QTimer::singleShot(0,&window,[&]{if(auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))box->done(QMessageBox::Cancel);});
            recent->actions().at(1)->trigger();QVERIFY(document->isModified());QCOMPARE(QSettings().value(u"recentFiles"_s).toStringList(),history);
            document->undoStack()->undo();
        }
    }
    void actualS54RoutesAndSchema()
    {
        const auto path=qEnvironmentVariable("TBH_146_OWNER_PROJECT");if(path.isEmpty())QSKIP("Owner project copy absent");
        Document document;QString error;QVERIFY2(document.open(path,&error),qPrintable(error));
        const auto before=document.model()->harness();QCOMPARE(before.connectors.size(),size_t(14));QCOMPARE(before.wires.size(),size_t(101));
        SelectionModel selection(document.model());SchematicView view(&document,&selection);view.resize(1450,900);view.show();QTest::qWait(100);
        auto *scene=view.schematicScene();
        qInfo()<<"Native view device pixel ratio"<<view.devicePixelRatioF();
        QHash<QString,QString> circuits;for(const auto &wire:before.wires)if(wire.circuitId==u"C052"||wire.circuitId==u"C053"||wire.circuitId==u"C054")circuits.insert(wire.circuitId,wire.id);
        const QHash<QString,QPair<QString,QString>> endpoints{{u"C052"_s,{u"X60003 : 2"_s,u"ECU Pro 8 Conn A : A22"_s}},
            {u"C053"_s,{u"X60003 : 5"_s,u"ECU Pro 8 Conn A : A13"_s}},{u"C054"_s,{u"X60003 : 8"_s,u"ECU Pro 8 Conn A : A21"_s}}};
        for(const auto &wire:before.wires) if(endpoints.contains(wire.circuitId)) {
            QCOMPARE(describeWireEnd(before,wire.endA),endpoints.value(wire.circuitId).first);
            QCOMPARE(describeWireEnd(before,wire.endB),endpoints.value(wire.circuitId).second);
        }
        QCOMPARE(circuits.size(),3);QVERIFY(!document.isModified());
        QHash<QString,QPainterPath> displayed;
        QRectF bounds;
        for(const auto &id:circuits){auto *item=scene->wireItem(id);QVERIFY(item&&item->isVisible());displayed.insert(id,item->routePath());bounds=bounds.united(item->routePath().boundingRect());
            qInfo()<<id<<item->wire().circuitId<<longRun(item->originalRoutePath())<<longRun(item->routePath())<<item->laneBends();}
        const auto render=[&](const QString &name){if(const auto p=evidence(name);!p.isEmpty()){QImage image(1800,1200,QImage::Format_ARGB32_Premultiplied);image.fill(Qt::white);QPainter painter(&image);scene->render(&painter,QRectF(0,0,1800,1200),bounds.adjusted(-320,-45,320,45),Qt::KeepAspectRatio);painter.end();QVERIFY(image.save(p));}};
        render(u"S54-separated-routes.png"_s);
        const auto connector=std::find_if(before.connectors.begin(),before.connectors.end(),[](const auto &c){return c.label==u"X60003";});QVERIFY(connector!=before.connectors.end());
        const auto closeup=scene->connectorItem(connector->id)->pinAnchor(5).point+QPointF(160,160);
        view.resetTransform();view.centerOn(closeup);capture(view,u"S54-X60003-separated.png"_s);
        for(const auto &wire:before.wires)if(auto *item=scene->wireItem(wire.id);item&&item->isVisible()&&!item->isOffSheet())item->setDisplayRoute(item->originalRoutePath(),{});
        render(u"S54-legacy-routing-before.png"_s);view.centerOn(closeup);capture(view,u"S54-X60003-before.png"_s);
        document.model()->reset(before);QCOMPARE(document.model()->harness(),before);
        for(const auto &id:circuits)QCOMPARE(scene->wireItem(id)->routePath(),displayed.value(id));
        QSet<qreal> x;for(const auto &id:circuits)x.insert(longRun(scene->wireItem(id)->routePath()).x());QCOMPARE(x.size(),3);
        for(const auto &circuit:{u"C052"_s,u"C053"_s,u"C054"_s}) {
            auto *item=scene->wireItem(circuits.value(circuit));
            const auto point=longRun(item->routePath());view.resetTransform();view.centerOn(point);
            const auto at=view.mapFromScene(point);QVERIFY(view.viewport()->rect().contains(at));
            // The chosen point should lie on its visible centerline; an exact crossing offers the circuit chooser.
            QTimer::singleShot(0,&view,[circuit]{if(auto *menu=qobject_cast<QMenu *>(QApplication::activePopupWidget()))for(auto *action:menu->actions())if(action->text().startsWith(circuit)){QTest::mouseClick(menu,Qt::LeftButton,{},menu->actionGeometry(action).center());break;}});
            QTest::mouseClick(view.viewport(),Qt::LeftButton,{},at);
            QCOMPARE(selection.selection().wires,QSet<QString>{item->id()});
        }
        auto *chosen=scene->wireItem(circuits.value(u"C053"_s));const auto point=longRun(chosen->routePath());view.resetTransform();view.centerOn(point);
        const auto from=view.mapFromScene(point),to=view.mapFromScene(point+QPointF(40,0));
        QTest::mousePress(view.viewport(),Qt::LeftButton,{},from);QTest::mouseMove(view.viewport(),from+QPoint(12,0));QTest::mouseMove(view.viewport(),to);QTest::mouseRelease(view.viewport(),Qt::LeftButton,{},to);
        QVERIFY(document.undoStack()->canUndo());QCOMPARE(document.model()->harness().wires,before.wires);QCOMPARE(document.model()->harness().layoutSegments,before.layoutSegments);
        const auto edited=document.model()->harness();document.undoStack()->undo();QCOMPARE(document.model()->harness(),before);document.undoStack()->redo();QCOMPARE(document.model()->harness(),edited);
        QTemporaryDir temp;QVERIFY(temp.isValid());const auto saved=evidence(u"S54-1.48-roundtrip.tbh"_s).isEmpty()?temp.filePath(u"saved.tbh"_s):evidence(u"S54-1.48-roundtrip.tbh"_s);
        QVERIFY2(document.writeCopy(saved,&error),qPrintable(error));auto loaded=io::readTbhFile(saved,&error);QVERIFY2(loaded,qPrintable(error));QCOMPARE(loaded->wires,edited.wires);QCOMPARE(loaded->schematic,edited.schematic);QCOMPARE(loaded->layoutSegments,edited.layoutSegments);
        const auto pdf=temp.filePath(u"S54.pdf"_s);QVERIFY2(exportBuildPackage(*document.model(),pdf,{},&error)>0,qPrintable(error));QVERIFY(contents(pdf).startsWith("%PDF"));
    }
    void legacyCutAndPacking()
    {
        const auto path=qEnvironmentVariable("TBH_146_OWNER_PROJECT");if(path.isEmpty())QSKIP("Owner project copy absent");
        Document document;QString error;QVERIFY2(document.open(path,&error),qPrintable(error));const auto before=document.model()->harness();
        QVERIFY(!before.settings.cutLengthAdderPercent);QCOMPARE(before.settings.twistTakeUpPercent,5.0);
        HarnessPanel panel(&document);panel.resize(580,900);panel.show();
        auto *spin=named<QDoubleSpinBox>(panel,u"Cut length adder");auto *rule=named<QLabel>(panel,u"Effective cut length rule and impact");QVERIFY(spin&&rule);QVERIFY(!spin->isEnabled());QCOMPARE(spin->value(),20.0);QVERIFY(rule->text().contains(u"Legacy mode"));
        capture(panel,u"legacy-cut-preview.png"_s);
        QCheckBox *adopt=nullptr;for(auto *box:panel.findChildren<QCheckBox *>())if(box->text()==u"Use independent cut length adder")adopt=box;
        QVERIFY(adopt);adopt->click();QVERIFY(spin->isEnabled());QCOMPARE(document.model()->harness().settings.cutLengthAdderPercent,std::optional(20.0));
        document.undoStack()->undo();QCOMPARE(document.model()->harness(),before);QVERIFY(!spin->isEnabled());
        const auto usage=calc::wiresBySegment(before,calc::LayoutGraph(before));const auto segment=u"98e3c225-6d9f-46c0-9907-bf80dd75efd9"_s;
        QCOMPARE(usage.value(segment).size(),size_t(32));const auto packed=calc::bundleDiameter(before,document.model()->library(),usage.value(segment));
        qInfo()<<"S54 packed diameter"<<packed.diameterMm<<"required ID"<<packed.diameterMm*(1+before.settings.sleevingDiameterMarginPercent/100);
        QVERIFY(qAbs(packed.diameterMm-10.5)<.15);
        const auto *branch=document.model()->find<LayoutSegment>(segment);QVERIFY(branch);
        const auto *a=document.model()->find<LayoutNode>(branch->nodeA),*b=document.model()->find<LayoutNode>(branch->nodeB);QVERIFY(a&&b);
        QVERIFY(qAbs(branch->lengthMm-254)<.01);QVERIFY(qAbs(calc::layoutLength(a->position,b->position,branch->bend)-158.11)<.02);
        calc::ConstructionOptions options;options.mode=calc::ConstructionMode::Smoothest;
        const auto select=[&](const calc::ConstructionPlan &plan){return std::find_if(plan.runs.begin(),plan.runs.end(),[&](const auto &run){return run.segmentIds.contains(segment);});};
        const auto noStock=calc::planConstruction(before,document.model()->library(),options);const auto none=select(noStock);QVERIFY(none!=noStock.runs.end());
        QCOMPARE(none->fillerCount,0);QVERIFY(qAbs(none->roundness*100-90.5)<.15);QVERIFY(qAbs(none->maximumGapMm/25.4-.1352)<.0003);
        for(const auto &stock:calc::catalogFillerStock(libraryStore::defaultLibrary())) {
            const auto &article=stock.article;
            if(article.value(u"family").toString()==u"M22759/18" && (article.value(u"primaryColor").toString()==u"black"||article.value(u"primaryColor").toString()==u"white")&&article.value(u"stripeColor").toString().isEmpty())options.fillerStock.push_back(stock);
        }
        QCOMPARE(options.fillerStock.size(),size_t(18));
        const auto approved=calc::planConstruction(before,document.model()->library(),options);const auto smooth=select(approved);QVERIFY(smooth!=approved.runs.end());
        QCOMPARE(smooth->fillerCount,10);QVERIFY(qAbs(smooth->fillerLengthMm/25.4-103.50)<.02);QVERIFY(qAbs(smooth->roundness*100-97.3)<.1);QVERIFY(qAbs(smooth->maximumGapMm/25.4-.0052)<.0003);QVERIFY(qAbs(smooth->bareOdMm/25.4-.4850)<.0003);
        options.mode=calc::ConstructionMode::Smallest;
        const auto smallest=calc::planConstruction(before,document.model()->library(),options);const auto small=select(smallest);QVERIFY(small!=smallest.runs.end());QCOMPARE(small->fillerCount,0);
        const auto materials=calc::fillerMaterials(*smooth);int materialCount=0;
        for(const auto &line:materials){QCOMPARE(line.element.partNumber,u"M22759/18-16-0"_s);materialCount+=line.quantity;}
        QCOMPARE(materialCount,10);
        QVERIFY(!smooth->eligible());QCOMPARE(document.model()->harness(),before);
        qInfo()<<"No approved stock"<<none->fillerCount<<none->roundness<<none->maximumGapMm/25.4<<"Approved"<<smooth->fillerCount<<smooth->fillerLengthMm/25.4<<smooth->roundness<<smooth->maximumGapMm/25.4<<"Smallest"<<small->fillerCount;
        if(const auto report=evidence(u"S54-stock-modes.txt"_s);!report.isEmpty()){
            QFile file(report);QVERIFY(file.open(QIODevice::WriteOnly));auto n=noStock,s=approved,m=smallest;n.runs={*none};s.runs={*smooth};m.runs={*small};file.write((calc::constructionReport(n,Units::Inches)+u'\n'+calc::constructionReport(s,Units::Inches)+u'\n'+calc::constructionReport(m,Units::Inches)).toUtf8());
        }
        // Explicit geometry repair preserves entered lengths and all electrical identities.
        auto repair=editLayoutSegmentGeometry(document.model(),*branch,u"Review and Repair Length"_s,error,true);QVERIFY2(repair,qPrintable(error));
        document.undoStack()->push(repair.release());QCOMPARE(document.model()->harness().wires,before.wires);QCOMPARE(document.model()->harness().layoutSegments,before.layoutSegments);
        document.undoStack()->undo();QCOMPARE(document.model()->harness(),before);
    }
    void s54ProtectionAndCableReview()
    {
        const auto path=qEnvironmentVariable("TBH_146_OWNER_PROJECT");if(path.isEmpty())QSKIP("Owner project copy absent");
        Document document;document.model()->setUserLibrary(libraryStore::defaultLibrary());
        QString error;QVERIFY2(document.open(path,&error),qPrintable(error));
        const auto before=document.model()->harness();const auto &library=document.model()->library();
        const auto problems=calc::findProblems(before,library);
        const auto branchId=u"98e3c225-6d9f-46c0-9907-bf80dd75efd9"_s;
        const auto tp2=std::find_if(before.cables.begin(),before.cables.end(),[](const auto &c){return c.label==u"TP2";});QVERIFY(tp2!=before.cables.end());
        const auto connB=std::find_if(problems.begin(),problems.end(),[&](const auto &p){
            const auto *segment=document.model()->find<LayoutSegment>(p.itemId);
            return p.code==DiagnosticCode::SleeveRecordMissing && p.message.contains(u"seed-hs2-3-8") && segment && layoutBranchLabel(before,*segment).contains(u"ECU Pro 8 Conn B");
        });
        QVERIFY(connB!=problems.end());QVERIFY(std::any_of(problems.begin(),problems.end(),[&](const auto &p){return p.code==DiagnosticCode::CableRoutesDiffer&&p.itemId==tp2->id;}));
        QVERIFY(std::any_of(problems.begin(),problems.end(),[&](const auto &p){return p.itemId==branchId&&p.code==DiagnosticCode::LegacySleeveReview;}));
        QCOMPARE(int(DiagnosticCode::SleeveRecordMissing),19);QCOMPARE(int(DiagnosticCode::CableRoutesDiffer),7);
        const auto sleeve=std::find_if(library.sleevings.begin(),library.sleevings.end(),[&](const auto &s){
            const auto *part=catalogPartByReference(library,s.id);return part&&part->value(u"partNumber").toString()==u"5039304024";
        });
        QVERIFY(sleeve!=library.sleevings.end());auto edited=*document.model()->find<LayoutSegment>(branchId);
        edited.sleevingId=sleeve->id;document.undoStack()->push(new UpdateEntityCommand<LayoutSegment>(document.model(),edited,u"Assign exact DR-25"_s));
        const auto after=document.model()->harness();QCOMPARE(after.wires,before.wires);QCOMPARE(after.cables,before.cables);QVERIFY(!edited.extra.value(u"primaryPassOverMm").toDouble());
        const auto remaining=calc::findProblems(after,library);
        QVERIFY(std::none_of(remaining.begin(),remaining.end(),[&](const auto &p){return p.itemId==branchId&&(p.code==DiagnosticCode::SleeveRecordMissing||p.code==DiagnosticCode::LegacySleeveReview);}));
        QVERIFY(std::any_of(remaining.begin(),remaining.end(),[&](const auto &p){return p.itemId==connB->itemId&&p.code==DiagnosticCode::SleeveRecordMissing;}));
        QVERIFY(std::any_of(remaining.begin(),remaining.end(),[&](const auto &p){return p.itemId==tp2->id&&p.code==DiagnosticCode::CableRoutesDiffer;}));
        QTemporaryDir saved;QVERIFY(saved.isValid());const auto output=saved.filePath(u"s54-dr25-review.tbh"_s);QVERIFY2(document.writeCopy(output,&error),qPrintable(error));
        const auto loaded=io::readTbhFile(output,&error);QVERIFY(loaded);QCOMPARE(loaded->layoutSegments,after.layoutSegments);QCOMPARE(loaded->wires,before.wires);
        // Inspect the actual split-review command. It explicitly exposes the conductor paths without changing the project.
        ProblemsPanel panel(&document);panel.resize(1000,620);panel.show();QTest::qWait(50);
        QListWidgetItem *warning=nullptr;for(int i=0;i<panel.count();++i)if(panel.item(i)->data(Qt::UserRole+1).toString()==tp2->id&&panel.item(i)->text().contains(u"[007]")){warning=panel.item(i);break;}
        QVERIFY(warning);panel.scrollToItem(warning);bool reviewed=false;
        QSignalSpy located(&panel,&ProblemsPanel::problemActivated);
        QTimer::singleShot(0,&panel,[&]{if(auto *menu=qobject_cast<QMenu *>(QApplication::activePopupWidget()))for(auto *action:menu->actions())if(action->text()==u"Review conductor routes"){
            QTimer::singleShot(0,&panel,[&]{if(auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){reviewed=box->windowTitle().contains(u"TP2")&&!box->detailedText().isEmpty();for(auto *button:box->buttons())if(button->text().contains(u"Show Details")){button->click();break;}capture(*box,u"TP2-route-review.png"_s);box->accept();}});
            QTest::mouseClick(menu,Qt::LeftButton,{},menu->actionGeometry(action).center());break;
        }});
        QVERIFY(QMetaObject::invokeMethod(&panel,"customContextMenuRequested",Q_ARG(QPoint,panel.visualItemRect(warning).center())));
        QVERIFY(reviewed);QCOMPARE(located.count(),1);QCOMPARE(document.model()->harness(),after);
        document.undoStack()->undo();QCOMPARE(document.model()->harness(),before);
    }
    void isolatedUpgradeAndRestore()
    {
        namespace cat=io::catalog;
        const auto source=qEnvironmentVariable("TBH_146_OLDER_PROFILE");
        const auto original=contents(source);if(original.isEmpty())QSKIP("Older library profile copy absent");
        QTemporaryDir isolated;QVERIFY(isolated.isValid());QVERIFY(configureIsolatedProfile(isolated.path()));
        const auto factory=libraryStore::defaultLibrary();QString error;
        const auto initial=libraryStore::loadUserLibrary(&error);QVERIFY(error.isEmpty());QCOMPARE(initial.catalogParts.size(),size_t(2040));
        QVERIFY2(libraryStore::saveUserLibrary(initial,&error),qPrintable(error));
        const auto clean=cat::previewCsv(cat::exportCsv(factory),initial,false);QVERIFY(clean.error.isEmpty());QCOMPARE(cat::apply(initial,clean),initial);
        QVERIFY2(libraryStore::saveUserLibrary(initial,&error,&initial),qPrintable(error));
        QTemporaryDir older;QVERIFY(older.isValid());QVERIFY(configureIsolatedProfile(older.path()));const auto destination=libraryStore::userLibraryPath();
        const auto relative=QDir(older.path()).relativeFilePath(QFileInfo(destination).absoluteFilePath());
        QVERIFY(!QDir::isAbsolutePath(relative) && !relative.startsWith(u"../"));
        QVERIFY(!QFileInfo::exists(destination));
        QVERIFY(QDir().mkpath(QFileInfo(destination).absolutePath()));QVERIFY(QFile::copy(source,destination));
        const auto installed=libraryStore::loadUserLibrary(&error);QVERIFY(error.isEmpty());
        auto edited=installed;edited.catalogParts.front()[u"userLabel"_s]=u"Owner acceptance alias"_s;edited.catalogParts.front()[u"locked"_s]=true;
        ConnectorPart custom;custom.partNumber=u"Acceptance-owned-custom"_s;custom.manufacturer=u"Owner test"_s;custom.cavityLabels={u"A"_s,u"b"_s};edited.connectorParts.push_back(custom);
        const auto locked=edited.catalogParts.front();QVERIFY2(libraryStore::saveUserLibrary(edited,&error,&installed),qPrintable(error));const auto editedBytes=contents(destination);
        auto first=cat::previewCsv(cat::exportCsv(factory),edited,false);QVERIFY(first.error.isEmpty());auto upgraded=cat::apply(edited,first);QCOMPARE(upgraded.catalogParts.size(),size_t(2040));QVERIFY(std::find(upgraded.catalogParts.begin(),upgraded.catalogParts.end(),locked)!=upgraded.catalogParts.end());QCOMPARE(upgraded.connectorParts,edited.connectorParts);
        QVERIFY2(libraryStore::saveUserLibrary(upgraded,&error,&edited),qPrintable(error));const auto backup=contents(libraryStore::userLibraryBackupPath());QCOMPARE(backup,editedBytes);
        const auto second=cat::previewCsv(cat::exportCsv(factory),upgraded,false);QCOMPARE(cat::apply(upgraded,second),upgraded);QVERIFY2(libraryStore::saveUserLibrary(upgraded,&error,&upgraded),qPrintable(error));
        const auto backupLibrary=io::deserializeLibrary(backup,&error);QVERIFY(backupLibrary);QCOMPARE(*backupLibrary,edited);QVERIFY2(libraryStore::saveUserLibrary(*backupLibrary,&error,&upgraded),qPrintable(error));QCOMPARE(libraryStore::loadUserLibrary(&error),edited);QCOMPARE(contents(source),original);
        qInfo()<<"Clean profile"<<initial.catalogParts.size()<<"Older profile"<<installed.catalogParts.size()<<"upgraded"<<upgraded.catalogParts.size()<<"restored"<<edited.catalogParts.size();
        QVERIFY(configureIsolatedProfile(profile.path()));
    }
};
QTEST_MAIN(Review146)
#include "tst_review146.moc"
