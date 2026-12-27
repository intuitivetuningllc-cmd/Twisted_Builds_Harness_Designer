// SPDX-License-Identifier: GPL-3.0-or-later
#include "BuildInfo.h"
#include "Document.h"
#include "RecentHarnesses.h"
#include "LibraryStore.h"
#include "../core/SampleHarness.h"
#include "bom/Bom.h"
#include "bom/BomCsv.h"
#include "calc/LayoutGeometry.h"
#include "calc/WireLength.h"
#include "calc/Protection.h"
#include "commands/CatalogPlacement.h"
#include "commands/EntityCommands.h"
#include "commands/HarnessCommands.h"
#include "layout/LayoutView.h"
#include "layout/LayoutScene.h"
#include "layout/LayoutItems.h"
#include "print/PdfExport.h"
#include "ui/ProblemsPanel.h"
#include "SelectionModel.h"
#include <QContextMenuEvent>
#include <QDialogButtonBox>
#include <QListWidget>
#include "io/DeviceApplications.h"
#include "model/Library.h"
#include "model/ConnectorCatalog.h"
#include "io/TbhFile.h"
#include "ui/BundlePreview.h"
#include "ui/MainWindow.h"
#include "ui/properties/LayoutPanels.h"

#include <QApplication>
#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTimer>
#include <QTest>
#include <algorithm>

using namespace tbh;
using namespace tbh::app;
using namespace tbh::testing;
using namespace Qt::StringLiterals;

namespace {
template<class T> T *named(QWidget &parent, QStringView name)
{
    for (auto *widget : parent.findChildren<T *>()) if (widget->accessibleName() == name) return widget;
    return nullptr;
}
QPushButton *button(QWidget &parent, QStringView text)
{
    for (auto *widget : parent.findChildren<QPushButton *>()) if (widget->text() == text) return widget;
    return nullptr;
}
QString evidence(QStringView name)
{
    const auto dir = qEnvironmentVariable("TBH_146_FOLLOWUP_EVIDENCE");
    return dir.isEmpty() ? QString() : QDir(dir).filePath(name.toString());
}
void capture(QWidget &widget, QStringView name)
{
    if (const auto path = evidence(name); !path.isEmpty()) {
        QCoreApplication::processEvents();
        QVERIFY(widget.grab().save(path));
    }
}
QByteArray contents(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}
const Sleeving *halfInch(const Library &library)
{
    for (const auto &sleeve : library.sleevings) if (sleeve.sizeLabel == u"5039304024") return &sleeve;
    return nullptr;
}
}
class Followup : public QObject
{
    Q_OBJECT
    QTemporaryDir profile;
private slots:
    void initTestCase()
    {
        QVERIFY(profile.isValid());
        QVERIFY(configureIsolatedProfile(profile.path()));
        configureAcceptanceProfile(u"1.48");
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    }
    void priorRecentHistory()
    {
        QTemporaryDir profiles; QVERIFY(profiles.isValid());
        const auto prior = profiles.filePath(u"prior.ini"_s);
        const auto first = profiles.filePath(u"first project.tbh"_s), missing = profiles.filePath(u"missing.tbh"_s),
                   current = profiles.filePath(u"current.tbh"_s);
        {
            QSettings seed(prior,QSettings::IniFormat);
            seed.setValue(recentHarnesses::key,QStringList{first,missing,first});
            seed.setValue(u"unrelatedSetting"_s,u"preserve"_s);
            seed.sync();
        }
        const auto original=contents(prior); QVERIFY(!original.isEmpty());
        { Document seeded; QVERIFY(seeded.writeCopy(first,nullptr)); }
        const auto destination=profiles.filePath(u"ordinary.ini"_s);
        {
            QSettings old(prior,QSettings::IniFormat), upgraded(destination,QSettings::IniFormat);
            upgraded.setValue(recentHarnesses::key,QStringList{current,first});
            auto paths = old.value(recentHarnesses::key).toStringList();
#ifdef Q_OS_WIN
            paths.append(first.toUpper());
#endif
            recentHarnesses::migrateOnce(upgraded,paths);
            QCOMPARE(upgraded.value(recentHarnesses::key).toStringList(),(QStringList{current,first,missing}));
        }
        {
            QSettings restarted(destination,QSettings::IniFormat);
            recentHarnesses::migrateOnce(restarted,{profiles.filePath(u"later.tbh"_s)});
            QCOMPARE(restarted.value(recentHarnesses::key).toStringList(),(QStringList{current,first,missing}));
            recentHarnesses::clear(restarted);
        }
        {
            QSettings repeated(destination,QSettings::IniFormat);
            recentHarnesses::migrateOnce(repeated,{first,missing});
            QVERIFY(repeated.value(recentHarnesses::key).toStringList().isEmpty());
        }
        QCOMPARE(contents(prior),original);
        // Exercise the same version-selection and one-time import path against
        // real version-specific settings stored in the temporary INI backend.
        const auto testOrg=u"Followup migration fixture"_s;
        QSettings old145(QSettings::IniFormat,QSettings::UserScope,testOrg,u"Harness Designer CatalogReview1.45"_s);
        QSettings old146(QSettings::IniFormat,QSettings::UserScope,testOrg,u"Harness Designer CatalogReview1.46"_s);
        old145.setValue(recentHarnesses::key,QStringList{first,missing}); old145.sync();
        recentHarnesses::migratePriorProfiles(old146,QSettings::IniFormat);
        QCOMPARE(old146.value(recentHarnesses::key).toStringList(),(QStringList{first,missing}));
        const auto prior145Bytes=contents(old145.fileName());
        const auto prior146Bytes=contents(old146.fileName());
        QSettings upgraded(QSettings::IniFormat,QSettings::UserScope,testOrg,u"Harness Designer CatalogReview1.46 Followup"_s);
        recentHarnesses::migratePriorProfiles(upgraded,QSettings::IniFormat);
        QCOMPARE(upgraded.value(recentHarnesses::key).toStringList(),(QStringList{first,missing}));
        recentHarnesses::clear(upgraded);
        recentHarnesses::migratePriorProfiles(upgraded,QSettings::IniFormat);
        QVERIFY(upgraded.value(recentHarnesses::key).toStringList().isEmpty());
        QCOMPARE(contents(old145.fileName()),prior145Bytes);
        QCOMPARE(contents(old146.fileName()),prior146Bytes);
        recentHarnesses::clear(old146); // A different prior fixture was deliberately cleared.
        QSettings next(QSettings::IniFormat,QSettings::UserScope,testOrg,u"Harness Designer CatalogReview1.46 Another followup"_s);
        recentHarnesses::migratePriorProfiles(next,QSettings::IniFormat);
        QVERIFY(next.value(recentHarnesses::key).toStringList().isEmpty());
        QCOMPARE(contents(old145.fileName()),prior145Bytes);
        QSettings old147(QSettings::IniFormat,QSettings::UserScope,testOrg,u"Harness Designer CatalogReview1.47"_s);
        old147.setValue(recentHarnesses::key,QStringList{current,first}); old147.sync();
        const auto prior147Bytes=contents(old147.fileName());
        QSettings next148(QSettings::IniFormat,QSettings::UserScope,testOrg,u"Harness Designer CatalogReview1.48"_s);
        recentHarnesses::migratePriorProfiles(next148,QSettings::IniFormat);
        QCOMPARE(next148.value(recentHarnesses::key).toStringList(),(QStringList{current,first}));
        QCOMPARE(contents(old147.fileName()),prior147Bytes);
        recentHarnesses::clear(next148);
        recentHarnesses::migratePriorProfiles(next148,QSettings::IniFormat);
        QVERIFY(next148.value(recentHarnesses::key).toStringList().isEmpty());
        QSettings settings; recentHarnesses::clear(settings);
        Theme theme; MainWindow window(&theme); window.show();
        QMenu *menu=nullptr;
        for(auto *candidate:window.findChildren<QMenu *>()) if(candidate->title()==u"Open &Recent") menu=candidate;
        QVERIFY(menu);
        QAction *import=nullptr;
        for(auto *action:menu->actions()) if(action->text().contains(u"Import recent harnesses")) import=action;
        QVERIFY(import);
        QVERIFY(settings.value(recentHarnesses::key).toStringList().isEmpty());
        const auto importWithSelection = [&](int decision) {
            QAction *command=nullptr;
            for(auto *action:menu->actions()) if(action->text().contains(u"Import recent harnesses")) command=action;
            QVERIFY(command);
            QTimer driver; driver.setInterval(100); int steps=0; QString lastModal;
            connect(&driver,&QTimer::timeout,&window,[&]{
                auto *modal=QApplication::activeModalWidget();
                if(modal && modal->windowTitle()!=lastModal) {lastModal=modal->windowTitle(); qInfo()<<"Import dialog"<<steps<<lastModal<<modal->metaObject()->className();}
                if(steps==0) {
                    if(auto *dialog=qobject_cast<QInputDialog *>(modal)) {++steps; dialog->accept();}
                } else if(steps==1) {
                    if(auto *picker=qobject_cast<QFileDialog *>(modal)) {
                        if(picker->directory().absolutePath()!=QFileInfo(prior).absolutePath()) {
                            picker->setDirectory(QFileInfo(prior).absolutePath());
                            return;
                        }
                        auto *edit=picker->findChild<QLineEdit *>(u"fileNameEdit"_s);
                        auto *buttons=picker->findChild<QDialogButtonBox *>();
                        if(edit && buttons) {
                            edit->setText(QFileInfo(prior).fileName());
                            auto *open=buttons->button(QDialogButtonBox::Open);
                            if(open && open->isEnabled()) {++steps; open->click();}
                        }
                    }
                } else if(steps==2 && modal) {
                    if(auto *list=named<QListWidget>(*modal,u"Recent harnesses to import")) {
                        ++steps; QCOMPARE(list->count(),2); capture(*modal,u"recent-import-preview.png");
                        if(decision==0) static_cast<QDialog *>(modal)->reject();
                        else {
                            if(decision==1) list->item(1)->setCheckState(Qt::Unchecked);
                            static_cast<QDialog *>(modal)->accept();
                        }
                    }
                }
            });
            QTimer deadline; deadline.setSingleShot(true);
            connect(&deadline,&QTimer::timeout,&window,[&]{driver.stop(); if(auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget()))dialog->reject();});
            deadline.start(15000); driver.start(); command->trigger(); driver.stop(); deadline.stop();
            QCOMPARE(steps,3);
        };
        importWithSelection(0); QVERIFY(QSettings().value(recentHarnesses::key).toStringList().isEmpty());
        importWithSelection(1); QCOMPARE(QSettings().value(recentHarnesses::key).toStringList(),QStringList{first});
        importWithSelection(2); QCOMPARE(QSettings().value(recentHarnesses::key).toStringList(),(QStringList{first,missing}));
        QVERIFY(menu->actions().at(1)->text().contains(u"missing"));
        QCOMPARE(contents(prior),original);
        capture(window,u"imported-recent-history.png");
        window.close();
        MainWindow restartedWindow(&theme); restartedWindow.show();
        QCOMPARE(QSettings().value(recentHarnesses::key).toStringList(),(QStringList{first,missing}));
        QMenu *restartedMenu=nullptr;
        for(auto *candidate:restartedWindow.findChildren<QMenu *>()) if(candidate->title()==u"Open &Recent") restartedMenu=candidate;
        QVERIFY(restartedMenu); QVERIFY(restartedMenu->actions().front()->text().contains(u"first project.tbh"));
        // Missing reference removal and explicit Locate to a real copied harness.
        QTimer::singleShot(0,&restartedWindow,[&]{
            if(auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                for(auto *b:box->buttons()) if(b->text()==u"Remove from list") b->click();
        });
        restartedMenu->actions().at(1)->trigger();
        QCOMPARE(QSettings().value(recentHarnesses::key).toStringList(),QStringList{first});
        recentHarnesses::importPaths(settings,{missing}); QMetaObject::invokeMethod(restartedMenu,"aboutToShow");
        QTimer::singleShot(0,&restartedWindow,[&]{
            if(auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                for(auto *b:box->buttons()) if(b->text().startsWith(u"Locate")) {
                    QTimer::singleShot(150,&restartedWindow,[&]{if(auto *picker=qobject_cast<QFileDialog *>(QApplication::activeModalWidget())){
                        auto *edit=picker->findChild<QLineEdit *>(u"fileNameEdit"_s);
                        auto *buttons=picker->findChild<QDialogButtonBox *>();
                        if(edit && buttons) {edit->setText(QFileInfo(first).fileName()); buttons->button(QDialogButtonBox::Open)->click();}
                    }});
                    b->click();break;
                }
        });
        restartedMenu->actions().at(1)->trigger();
        QCOMPARE(restartedWindow.findChild<Document *>()->filePath(),first);
        QCOMPARE(QSettings().value(recentHarnesses::key).toStringList(),QStringList{first});
        recentHarnesses::clear(settings);
    }
    void molexAExactPackage()
    {
        Document doc; auto *model=doc.model(); model->setUserLibrary(libraryStore::defaultLibrary());
        const auto &definitions=io::deviceDefinitions();
        const auto def=std::find_if(definitions.begin(),definitions.end(),[](const auto &d){return d.id==u"ecumaster.keypad15-a";});
        QVERIFY(def!=definitions.end());
        const auto sheet=model->harness().schematic.sheets.front().id;
        const QStringList cFunctions{u"CAN Low"_s,u"CAN High"_s,u"Battery negative"_s,u"Battery positive 12\u201324 V"_s};
        const QStringList iFunctions{u"+5 V"_s,u"IN0"_s,u"IN1"_s,u"IN2"_s,u"IN3"_s,u"Ground"_s};
        const QStringList cColors{u"BLU"_s,u"WHT"_s,u"BLK"_s,u"RED"_s};
        const QStringList iColors{u"RED"_s,u"YEL"_s,u"BLU"_s,u"GRY"_s,u"GRN"_s,u"BLK"_s};
        QString error;
        for(bool mate:{false,true}) {
            const auto before=model->harness();
            CatalogPlacementRequest request; request.device=*def; request.mate=mate;
            auto placement=prepareCatalogPlacement(before,model->library(),request,sheet,{},&error);
            QVERIFY2(placement,qPrintable(error)); QCOMPARE(placement->ghosts().size(),size_t(2));
            QVERIFY(commitCatalogPlacement(&doc,*placement,{100,100},nullptr));
            const auto placed=model->harness(); QCOMPARE(placed.connectors.size(),size_t(2));
            for(const auto &c:placed.connectors) {
                QVERIFY(c.deviceMember);
                const bool power=c.deviceMember->role==u"C";
                QCOMPARE(c.partNumber,power?(mate?u"DT06-4S"_s:u"DT04-4P"_s):(mate?u"39-01-2065"_s:u"39-01-3069"_s));
                QCOMPARE(c.extra.value(u"deviceMatePartNumber").toString(),power?(mate?u"DT04-4P"_s:u"DT06-4S"_s):(mate?u"39-01-3069"_s:u"39-01-2065"_s));
                const auto &functions=power?cFunctions:iFunctions;
                QCOMPARE(c.pins.size(),size_t(functions.size()));
                for(size_t i=0;i<c.pins.size();++i) {
                    QCOMPARE(c.pins[i].label,QString::number(i+1));
                    QCOMPARE(c.pins[i].baseFunction,functions[qsizetype(i)]);
                    QCOMPARE(c.pins[i].extra.value(u"deviceWireColor").toString(),(power?cColors:iColors)[qsizetype(i)]);
                }
            }
            doc.undoStack()->undo(); QCOMPARE(model->harness(),before);
            doc.undoStack()->redo(); QCOMPARE(model->harness(),placed);
            request.layout=true;
            const auto instance=placed.connectors.front().deviceMember->instanceId;
            auto reuse=prepareCatalogPlacement(placed,model->library(),request,sheet,instance,&error);
            QVERIFY2(reuse,qPrintable(error)); QVERIFY(commitCatalogPlacement(&doc,*reuse,{0,0},nullptr));
            QCOMPARE(model->harness().connectors,placed.connectors);
            QCOMPARE(model->harness().layoutNodes.size(),size_t(2));
            QTemporaryDir temp; QVERIFY(temp.isValid());
            const auto path=temp.filePath(u"Molex A.tbh"_s); QVERIFY(doc.writeCopy(path,&error));
            const auto restored=io::readTbhFile(path,&error); QVERIFY2(restored,qPrintable(error));
            QCOMPARE(restored->connectors,model->harness().connectors);
            QCOMPARE(restored->layoutNodes,model->harness().layoutNodes);
            doc.undoStack()->undo(); QCOMPARE(model->harness(),placed);
            doc.undoStack()->undo(); QCOMPARE(model->harness(),before);
        }
    }
    void factoryInventoryAndHeldReferences()
    {
        const auto library=libraryStore::defaultLibrary();
        QCOMPARE(library.catalogParts.size(),size_t(2048));
        QCOMPARE(library.connectorParts.size()+library.pinParts.size()+library.bootParts.size()+
            library.wireTypes.size()+library.sleevings.size(),size_t(0));
        QCOMPARE(libraryStore::bundledSupplierReferences().size(),qsizetype(1410));
        auto effective=library; addCatalogSelectorParts(effective);
        QCOMPARE(std::count_if(effective.connectorParts.begin(),effective.connectorParts.end(),[](const auto &part){
            return validCavityLabels(part.cavityLabels)&&!part.extra.value(u"cavityDefinitionConflict").toBool();
        }),qsizetype(493));
        QStringList conflicts;for(const auto &part:library.catalogParts)if(part.value(u"verification").toString()==u"conflict")
            conflicts<<part.value(u"manufacturer").toString()+u" "_s+part.value(u"partNumber").toString();
        conflicts.sort();
        QCOMPARE(conflicts,(QStringList{u"ProWire USA RBT-DT8"_s,u"TE Connectivity DTP4P-BT-EN"_s}));
        Document doc;doc.model()->setUserLibrary(library); QString error;
        for(const auto &d:io::deviceDefinitions()) if(d.reviewOnly) {
            CatalogPlacementRequest req;req.device=d;
            const auto sheet=doc.model()->harness().schematic.sheets.front().id;
            QVERIFY2(!prepareCatalogPlacement(doc.model()->harness(),doc.model()->library(),req,sheet,{},&error),qPrintable(d.id));
        }
        QVERIFY(doc.model()->harness().connectors.empty());
        qInfo()<<"Factory articles"<<library.catalogParts.size()<<"supplier references"<<libraryStore::bundledSupplierReferences().size()<<"conflicts"<<conflicts;
    }

    void heldOwnerSleeve()
    {
        const auto path=qEnvironmentVariable("TBH_147_OWNER_PROJECT",qEnvironmentVariable("TBH_146_OWNER_PROJECT")); if(path.isEmpty()) QSKIP("Owner project copy absent");
        Document doc; doc.model()->setUserLibrary(libraryStore::defaultLibrary());
        QString error; QVERIFY2(doc.open(path,&error),qPrintable(error));
        const auto source=doc.model()->harness(); const auto branchId=u"98e3c225-6d9f-46c0-9907-bf80dd75efd9"_s;
        auto branch=*doc.model()->find<LayoutSegment>(branchId);
        const auto &library=doc.model()->library();
        const auto *sleeve=halfInch(library); QVERIFY(sleeve); QCOMPARE(sleeve->innerDiameterMm,12.7);
        branch.sleevingId=sleeve->id;
        doc.undoStack()->push(new UpdateEntityCommand<LayoutSegment>(doc.model(),branch,u"Assign exact sleeve on test copy"_s));
        const auto assigned=doc.model()->harness();
        ProblemsPanel problems(&doc); problems.resize(1000,600); problems.show();
        const auto usage=calc::wiresBySegment(assigned,calc::LayoutGraph(assigned));
        QCOMPARE(usage.value(branchId).size(),size_t(32)); QCOMPARE(branch.lengthMm,254.0);
        const auto *a=doc.model()->find<LayoutNode>(branch.nodeA),*b=doc.model()->find<LayoutNode>(branch.nodeB);
        QVERIFY(a&&b); QVERIFY(qAbs(calc::layoutLength(a->position,b->position,branch.bend)-158.11)<.02);
        const auto packed=calc::bundleDiameter(assigned,library,usage.value(branchId));
        QVERIFY(qAbs(packed.diameterMm-10.4737)<.002);
        QCOMPARE(calc::evaluateProtection(branch,library,packed,10,true).primaryFit,calc::SleevingFit::Fits);
        const auto beforeBom=bom::bomToCsv(bom::buildBom(assigned,library),assigned.info.units);
        QJsonArray approvals;
        for(const auto &stock:calc::catalogFillerStock(libraryStore::defaultLibrary())) {
            const auto &article=stock.article;
            if(article.value(u"family").toString()==u"M22759/18" &&
                (article.value(u"primaryColor").toString()==u"black"||article.value(u"primaryColor").toString()==u"white") &&
                article.value(u"stripeColor").toString().isEmpty()) approvals.append(calc::fillerStockJson(stock));
        }
        QCOMPARE(approvals.size(),18);
        QSettings settings;
        settings.setValue(u"construction/preferredFillerStock"_s,QJsonDocument(QJsonObject{{u"stock"_s,approvals},{u"mixed"_s,true}}).toJson(QJsonDocument::Compact));
        BundlePreview preview(&doc); preview.resize(1500,900); preview.show();
        settings.remove(u"construction/preferredFillerStock"_s);
        SegmentPanel panel(&doc); panel.resize(650,950); panel.setSegment(branchId); panel.show();
        auto *comparison=named<QLabel>(panel,u"Branch sizing comparison");
        auto *summary=named<QLabel>(preview,u"Construction comparison and measurements");
        auto *branchSelect=named<QComboBox>(preview,u"Physical branch selector");
        auto *mode=named<QComboBox>(preview,u"Construction optimization mode");
        QVERIFY(comparison&&summary&&branchSelect&&mode);
        QVERIFY(comparison->text().contains(u"Dimensional fit"));
        capture(*comparison,u"F3-packed-before.png");
        const int index=branchSelect->findData(branchId); QVERIFY(index>=0);
        branchSelect->setCurrentIndex(index); mode->setCurrentIndex(1);
        auto *recalc=button(preview,u"Recalculate Selected"),*accept=button(preview,u"Accept selected plan"),
            *exportReport=button(preview,u"Export construction report");
        QVERIFY(recalc&&accept&&exportReport);
        recalc->click(); QTRY_VERIFY_WITH_TIMEOUT(recalc->isEnabled(),120000);
        const auto *plan=doc.constructionPreview(); QVERIFY(plan);
        const auto run=std::find_if(plan->runs.begin(),plan->runs.end(),[&](const auto &r){return r.segmentIds.contains(branchId);});
        QVERIFY(run!=plan->runs.end()); QCOMPARE(run->fillerCount,10);
        qInfo()<<"Held owner branch"<<run->bareOdMm<<run->finishedOdMm.value_or(0)<<run->fillerLengthMm/25.4<<run->roundness;
        QVERIFY(qAbs(run->bareOdMm-12.32)<.003); QVERIFY(qAbs(run->fillerLengthMm/25.4-103.503)<.02);
        QVERIFY(run->finishedOdMm); QVERIFY(qAbs(*run->finishedOdMm-13.7249)<.002);
        QVERIFY(qAbs(run->roundness-.972617)<.0001);
        int fillers=0;
        for(const auto &line:calc::fillerMaterials(*run)) {
            QCOMPARE(line.element.partNumber,u"M22759/18-16-0"_s);
            fillers += line.quantity;
        }
        QCOMPARE(fillers,10);
        QVERIFY(!run->eligible()); QVERIFY(!accept->isEnabled());
        for(auto *label:{summary,comparison}) {
            QVERIFY2(label->text().contains(u"0.852 mm short"),qPrintable(label->text()));
            QVERIFY(label->text().contains(u"5039304024")); QVERIFY(label->text().contains(u"5039254029"));
            QVERIFY(label->text().contains(u"Pass-over unmeasured")); QVERIFY(label->text().contains(u"held estimate"));
        }
        QVERIFY(!plan->reviewRevision.isEmpty()); QVERIFY(summary->text().contains(plan->reviewRevision.left(12)));
        QVERIFY(comparison->text().contains(plan->reviewRevision.left(12)));
        auto *fit=named<QLabel>(panel,u"Assigned sleeve fit"); QVERIFY(fit);
        QVERIFY(fit->text().contains(u"0.852 mm short")); QVERIFY(fit->text().contains(u"Physical fit unverified"));
        auto *proposal=named<QLabel>(panel,u"Sleeving recommendation"); QVERIFY(proposal);
        QVERIFY2(proposal->text().contains(u"5039254029"),qPrintable(proposal->text()));
        const auto hasProblem=[&](QStringView text){for(int i=0;i<problems.count();++i)if(problems.item(i)->text().contains(text))return true;return false;};
        QTRY_VERIFY(hasProblem(u"0.852 mm short")); QTRY_VERIFY(hasProblem(u"[019]")); QTRY_VERIFY(hasProblem(u"[007]"));
        capture(*summary,u"F3-held-preview.png"); capture(*comparison,u"F3-held-layout.png");
        capture(problems,u"F3-independent-problems.png");
        QCOMPARE(bom::bomToCsv(bom::buildBom(doc.model()->harness(),library),assigned.info.units),beforeBom);
        QCOMPARE(doc.model()->harness(),assigned);
        auto info=assigned.info; info.units=assigned.info.units==Units::Millimeters?Units::Inches:Units::Millimeters;
        doc.undoStack()->push(new SetHarnessInfoCommand(doc.model(),info));
        QVERIFY(doc.constructionPreview()); QCOMPARE(doc.constructionPreview()->reviewRevision,plan->reviewRevision);
        QVERIFY(summary->text().contains(u"0.852 mm short")); QVERIFY(comparison->text().contains(u"0.852 mm short"));
        doc.undoStack()->undo(); QCOMPARE(doc.model()->harness(),assigned);
        QTemporaryDir output; QVERIFY(output.isValid());
        const auto file=evidence(u"F3-held-export.txt").isEmpty()?output.filePath(u"report.txt"_s):evidence(u"F3-held-export.txt");
        QTimer::singleShot(0,&preview,[&]{if(auto *dialog=qobject_cast<QFileDialog *>(QApplication::activeModalWidget())){dialog->selectFile(file);QMetaObject::invokeMethod(dialog,"accept");}});
        exportReport->click();
        const auto report=contents(file);
        QVERIFY(report.contains("0.852 mm short")); QVERIFY(report.contains("5039254029"));
        QVERIFY(report.contains("13.7249 mm")); QVERIFY(report.contains("11.5211 mm"));
        branchSelect->setCurrentIndex((index+1)%branchSelect->count()); branchSelect->setCurrentIndex(index);
        QVERIFY(summary->text().contains(u"0.852 mm short"));
        const auto heldCopy=evidence(u"F3-held-copy.tbh").isEmpty()?output.filePath(u"held copy.tbh"_s):evidence(u"F3-held-copy.tbh");
        QVERIFY(doc.writeCopy(heldCopy,&error));
        Document reopened; reopened.model()->setUserLibrary(libraryStore::defaultLibrary()); QVERIFY(reopened.open(heldCopy,&error));
        QVERIFY(calc::currentAcceptedConstruction(reopened.model()->harness(),reopened.model()->library()).isEmpty());
        QCOMPARE(reopened.model()->find<LayoutSegment>(branchId)->sleevingId,branch.sleevingId);
        QCOMPARE(bom::bomToCsv(bom::buildBom(reopened.model()->harness(),reopened.model()->library()),assigned.info.units),beforeBom);
        // An unplaced J1 is independent of the measured sleeve discrepancy. The
        // archived owner copy predates the extra J1 shown in the supplied image.
        if (std::none_of(assigned.connectors.begin(),assigned.connectors.end(),[](const auto &c){return c.label==u"J1";})) {
            auto separate=assigned; auto j=connector(u"j1-fixture"_s,4);j.label=u"J1"_s;
            separate.connectors.push_back(j); separate.schematic.placements[j.id].position={0,0};
            auto independent=calc::findProblems(separate,library);
            QVERIFY(std::any_of(independent.begin(),independent.end(),[](const auto &p){return p.code==DiagnosticCode::NoLayoutConnector&&p.itemId==u"j1-fixture";}));
        } else QTRY_VERIFY(hasProblem(u"[004]"));
        PdfExportOptions pdf;pdf.pageSize=QPageSize(QPageSize::Letter);pdf.includeLengthAndSleeveReviews=true;pdf.constructionPreview=doc.constructionPreview();
        const auto pdfFile=evidence(u"F3-Letter-detail.pdf").isEmpty()?output.filePath(u"F3-Letter.pdf"_s):evidence(u"F3-Letter-detail.pdf");
        QVERIFY2(exportBuildPackage(*doc.model(),pdfFile,pdf,&error)>0,qPrintable(error)); QVERIFY(contents(pdfFile).startsWith("%PDF"));
        pdf.pageSize=QPageSize(QPageSize::Tabloid);
        const auto tabloid=evidence(u"F3-Tabloid-detail.pdf").isEmpty()?output.filePath(u"F3-Tabloid.pdf"_s):evidence(u"F3-Tabloid-detail.pdf");
        QVERIFY2(exportBuildPackage(*doc.model(),tabloid,pdf,&error)>0,qPrintable(error));
        auto *applyProposal=button(panel,u"Assign Proposed Size..."); QVERIFY(applyProposal&&applyProposal->isEnabled());
        QTimer::singleShot(0,&panel,[&]{if(auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))box->button(QMessageBox::Cancel)->click();});
        applyProposal->click(); QCOMPARE(doc.model()->harness(),assigned);
        QTimer::singleShot(0,&panel,[&]{if(auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))box->button(QMessageBox::Yes)->click();});
        applyProposal->click();
        const auto *newSleeve=library.sleeving(doc.model()->find<LayoutSegment>(branchId)->sleevingId);
        QVERIFY(newSleeve); QCOMPARE(newSleeve->sizeLabel,u"5039254029"_s);
        QVERIFY(!doc.constructionPreview()); QVERIFY(doc.staleConstructionPreview());
        QVERIFY(comparison->text().contains(u"stale")); QVERIFY(!accept->isEnabled());
        doc.undoStack()->undo(); QCOMPARE(doc.model()->harness(),assigned);
        doc.undoStack()->undo(); QCOMPARE(doc.model()->harness(),source);
        QVERIFY(!doc.constructionPreview()); QVERIFY(!comparison->text().contains(u"0.852 mm short"));
    }
    void explicitLengthReview()
    {
        const auto path=qEnvironmentVariable("TBH_146_OWNER_PROJECT"); if(path.isEmpty()) QSKIP("Owner project copy absent");
        Document doc; QString error; QVERIFY2(doc.open(path,&error),qPrintable(error));
        const auto before=doc.model()->harness(); const auto branchId=u"98e3c225-6d9f-46c0-9907-bf80dd75efd9"_s;
        const auto *segment=doc.model()->find<LayoutSegment>(branchId); QVERIFY(segment); QCOMPARE(segment->lengthMm,254.0);
        SelectionModel selection(doc.model()); LayoutView layout(&doc,&selection); layout.resize(1300,800); layout.show();
        auto invoke=[&](QMessageBox::StandardButton decision){
            const auto *item=layout.layoutScene()->segmentItem(branchId); QVERIFY(item);
            layout.resetTransform(); layout.centerOn(item->pointAt(.5)); const auto pos=layout.mapFromScene(item->pointAt(.5));
            bool reviewed=false;
            QTimer::singleShot(0,&layout,[&]{
                if(auto *menu=qobject_cast<QMenu *>(QApplication::activePopupWidget())) for(auto *action:menu->actions())
                    if(action->text()==u"Review and Repair Length") {
                        QTimer::singleShot(0,&layout,[&]{if(auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){
                            reviewed=box->text().contains(u"158.11 mm")&&box->text().contains(u"254.00 mm");
                            capture(*box,u"length-review.png"); box->button(decision)->click();
                        }});
                        QTest::mouseClick(menu,Qt::LeftButton,{},menu->actionGeometry(action).center()); break;
                    }
            });
            QContextMenuEvent event(QContextMenuEvent::Mouse,pos,layout.viewport()->mapToGlobal(pos));
            QApplication::sendEvent(layout.viewport(),&event); QVERIFY(reviewed);
        };
        invoke(QMessageBox::Cancel); QCOMPARE(doc.model()->harness(),before); QVERIFY(!doc.isModified());
        invoke(QMessageBox::Apply); QCOMPARE(doc.model()->harness().layoutSegments,before.layoutSegments);
        QCOMPARE(doc.model()->harness().wires,before.wires); QVERIFY(doc.isModified());
        const auto *changed=doc.model()->find<LayoutSegment>(branchId);
        const auto *a=doc.model()->find<LayoutNode>(changed->nodeA),*b=doc.model()->find<LayoutNode>(changed->nodeB);
        QVERIFY(qAbs(calc::layoutLength(a->position,b->position,changed->bend)-254)<.02);
        doc.undoStack()->undo(); QCOMPARE(doc.model()->harness(),before);
    }

    void eligibleAcceptedSleeve()
    {
        Document doc; doc.model()->setUserLibrary(libraryStore::defaultLibrary());
        Harness h; h.settings.cutLengthAdderPercent=20;
        h.connectors={connector(u"a"_s,18),connector(u"b"_s,18)};
        h.layoutNodes={node(u"left"_s,LayoutNodeType::Connector,u"a"_s),node(u"right"_s,LayoutNodeType::Connector,u"b"_s)};
        h.layoutNodes[1].position={1000,0};
        h.layoutSegments={segment(u"trunk"_s,u"left"_s,u"right"_s,1000)};
        for(int i=1;i<=18;++i) {
            auto w=wire(u"w%1"_s.arg(i),PinRef{u"a"_s,u"a%1"_s.arg(i)},PinRef{u"b"_s,u"b%1"_s.arg(i)});
            w.extra={{u"measuredOdMm"_s,1.4},{u"odMeasurementSource"_s,u"Fixture measurement"_s}};
            h.wires.push_back(w);
        }
        const auto *sleeve=halfInch(doc.model()->library()); QVERIFY(sleeve);
        h.layoutSegments.front().sleevingId=sleeve->id;
        h.layoutSegments.front().extra[u"primaryPassOverMm"_s]=9.0;
        doc.model()->reset(h);
        const auto before=doc.model()->harness();
        BundlePreview preview(&doc); preview.resize(1300,850); preview.show();
        SegmentPanel panel(&doc); panel.resize(650,950); panel.setSegment(u"trunk"_s); panel.show();
        auto *calculate=button(preview,u"Calculate All"),*accept=button(preview,u"Accept selected plan");
        QVERIFY(calculate&&accept); calculate->click(); QTRY_VERIFY_WITH_TIMEOUT(calculate->isEnabled(),20000);
        if (const auto *previewPlan=doc.constructionPreview()) {
            qInfo()<<"Eligible fixture plan issues"<<previewPlan->issues;
            for(const auto &run:previewPlan->runs) qInfo()<<"Eligible fixture run"<<run.bareOdMm<<run.issues;
        }
        QVERIFY(accept->isEnabled());
        auto *comparison=named<QLabel>(panel,u"Branch sizing comparison"); QVERIFY(comparison);
        QTimer::singleShot(0,&preview,[&]{if(auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))box->button(QMessageBox::Yes)->click();});
        accept->click();
        const auto accepted=calc::currentAcceptedConstruction(doc.model()->harness(),doc.model()->library()); QVERIFY(!accepted.isEmpty());
        const auto plan=calc::readAcceptedConstruction(accepted); QVERIFY(!plan.runs.empty());
        const auto usage=calc::wiresBySegment(doc.model()->harness(),calc::LayoutGraph(doc.model()->harness()));
        const auto basis=calc::protectionBundleDiameter(doc.model()->harness(),doc.model()->library(),h.layoutSegments.front(),usage.value(u"trunk"_s));
        QVERIFY(basis.acceptedConstruction); QCOMPARE(basis.diameterMm,plan.runs.front().bareOdMm);
        QCOMPARE(calc::evaluateProtection(h.layoutSegments.front(),doc.model()->library(),basis,10,true).primaryFit,calc::SleevingFit::Fits);
        auto incompatible=doc.model()->harness();
        incompatible.layoutSegments.front().extra[u"primaryPassOverMm"_s]=13.0;
        QVERIFY(!calc::constructionProtectionIssues(incompatible,doc.model()->library(),plan.runs.front()).isEmpty());
        incompatible.layoutSegments.front().extra[u"primaryPassOverMm"_s]=9.0;
        incompatible.settings.sleevingDiameterMarginPercent=100;
        QVERIFY(!calc::constructionProtectionIssues(incompatible,doc.model()->library(),plan.runs.front()).isEmpty());
        QVERIFY(comparison->text().contains(u"Accepted layered estimate")); capture(*comparison,u"F3-accepted-layout.png");
        const auto savedBom=bom::bomToCsv(bom::buildBom(doc.model()->harness(),doc.model()->library()),Units::Millimeters);
        QTemporaryDir temp; QVERIFY(temp.isValid()); const auto saved=evidence(u"F3-eligible-copy.tbh").isEmpty()?temp.filePath(u"eligible.tbh"_s):evidence(u"F3-eligible-copy.tbh");
        QVERIFY(doc.writeCopy(saved,nullptr));
        doc.undoStack()->undo(); QCOMPARE(doc.model()->harness(),before);
        QVERIFY(!calc::protectionBundleDiameter(doc.model()->harness(),doc.model()->library(),h.layoutSegments.front(),usage.value(u"trunk"_s)).acceptedConstruction);
        Document reopened; reopened.model()->setUserLibrary(libraryStore::defaultLibrary()); QVERIFY(reopened.open(saved,nullptr));
        QCOMPARE(bom::bomToCsv(bom::buildBom(reopened.model()->harness(),reopened.model()->library()),Units::Millimeters),savedBom);
        QVERIFY(!calc::currentAcceptedConstruction(reopened.model()->harness(),reopened.model()->library()).isEmpty());
        BundlePreview restored(&reopened); restored.resize(1300,850); restored.show();
        auto *summary=named<QLabel>(restored,u"Construction comparison and measurements"); QVERIFY(summary);
        QVERIFY(summary->text().contains(u"Accepted planning estimate"));
        capture(*summary,u"F3-accepted-reopened-preview.png");
    }
};
QTEST_MAIN(Followup)
#include "tst_review146followup.moc"

