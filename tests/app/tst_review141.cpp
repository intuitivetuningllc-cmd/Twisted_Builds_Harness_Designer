 // SPDX-License-Identifier: GPL-3.0-or-later
#include "../core/SampleHarness.h"
#include "Autosave.h"
#include "Document.h"
#include "LibraryStore.h"
#include "DevelopmentProfile.h"
#include "UiWatchdog.h"
#include "calc/Construction.h"
#include "calc/WireLength.h"
#include "calc/Bundle.h"
#include "calc/Protection.h"
#include "calc/PartFit.h"
#include "bom/Bom.h"
#include "bom/BomCsv.h"
#include "diagnostics/LocalDiagnostics.h"
#include "io/CatalogCsv.h"
#include "io/TbhFile.h"
#include "model/Library.h"
#include "print/PdfExport.h"
#include "ui/BundlePreview.h"
#include "ui/LibraryDialog.h"
#include "ui/RecoveryDialog.h"
#include "layout/LayoutView.h"
#include "layout/LayoutScene.h"
#include "layout/LayoutItems.h"
#include "ui/properties/LayoutPanels.h"
#include "ui/properties/HousingBootPanel.h"
#include "model/ConnectorCatalog.h"
#include "schematic/SchematicView.h"
#include "schematic/SchematicScene.h"
#include "schematic/SchematicItems.h"
#include "SelectionModel.h"
#include "commands/EntityCommands.h"
#include <QContextMenuEvent>
#include <QMenu>
#include "commands/HarnessCommands.h"
#include <QApplication>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTimer>
#include <QTest>
#include <QLineF>
#include <cmath>
#include <thread>

using namespace tbh;
using namespace tbh::app;
using namespace tbh::testing;
using namespace tbh::calc;
using namespace Qt::StringLiterals;

namespace {
Harness straight(int count = 18)
{
    Harness h;
    h.info.name = u"18-wire construction regression"_s;
    h.settings.cutLengthAdderPercent = 20;
    h.connectors = {connector(u"a"_s,count),connector(u"b"_s,count)};
    h.connectors[1].schematicPinsLeft = true;
    h.schematic.placements[u"a"_s].position = {-600,-100};
    h.schematic.placements[u"b"_s].position = {600,100};
    h.layoutNodes = {node(u"left"_s,LayoutNodeType::Connector,u"a"_s),node(u"right"_s,LayoutNodeType::Connector,u"b"_s)};
    h.layoutNodes[0].position = {-500,0};
    h.layoutNodes[1].position = {500,0};
    h.layoutSegments = {segment(u"trunk"_s,u"left"_s,u"right"_s,1000)};
    for (int i = 0; i < count; ++i) {
        auto w = wire(u"w%1"_s.arg(i),PinRef{u"a"_s,h.connectors[0].pins[size_t(i)].id},PinRef{u"b"_s,h.connectors[1].pins[size_t(i)].id});
        w.circuitId = u"C%1"_s.arg(i+1);
        w.gauge = {20,GaugeSystem::Awg};
        w.baseColor = i%2 ? u"RED"_s : u"BLU"_s;
        w.extra = {{u"measuredOdMm"_s,1.4},{u"odMeasurementSource"_s,u"Regression measured diameter"_s}};
        h.wires.push_back(w);
    }
    return h;
}
Harness large()
{
    Harness h;
    h.info.name = u"PDF and construction dimensional regression"_s;
    for (int i = 0; i < 14; ++i) {
        auto c = connector(u"J%1"_s.arg(i+1),16);
        c.schematicPinsLeft = i >= 7;
        h.connectors.push_back(c);
        h.schematic.placements[c.id].position = {i < 7 ? -1100.0 : 1500.0,-1000.0+(i%7)*420.0};
        auto n = node(u"leaf%1"_s.arg(i),LayoutNodeType::Connector,c.id);
        n.position = {-650.0+i*109.6,i%2 ? 180.0 : -190.0};
        h.layoutNodes.push_back(n);
    }
    for (int i = 0; i < 14; ++i) {
        const QString id = u"trunk%1"_s.arg(i);
        if (i < 9) {
            Splice s; s.id=u"S%1"_s.arg(i+1);s.label=s.id;
            h.splices.push_back(s);
            h.schematic.placements[s.id].position={-400.0+(i%3)*430, -650.0+(i/3)*800};
        }
        auto n = node(id,i<9?LayoutNodeType::Splice:LayoutNodeType::Branch,i<9?h.splices[size_t(i)].id:QString());
        n.position = {-650.0+i*109.6,0};
        h.layoutNodes.push_back(n);
        h.layoutSegments.push_back(segment(u"L%1"_s.arg(i),h.layoutNodes[size_t(i)].id,id,i%2?180:190));
        if (i) h.layoutSegments.push_back(segment(u"T%1"_s.arg(i),u"trunk%1"_s.arg(i-1),id,109.6));
    }
    for (int i = 0; i < 101; ++i) {
        const int source = i % 7, target = 7 + (i+2)%7;
        const auto &a = h.connectors[size_t(source)], &b = h.connectors[size_t(target)];
        const WireEnd end = i<66 ? WireEnd(PinRef{b.id,b.pins[size_t(i/7)].id}) : WireEnd(SpliceRef{h.splices[size_t((i-66)%7)].id});
        auto w=wire(u"W%1"_s.arg(i),PinRef{a.id,a.pins[size_t(i/7)].id},end);
        w.circuitId=u"C%1"_s.arg(i+1,3,10,QChar(u'0'));w.gauge={20,GaugeSystem::Awg};w.baseColor=i%2?u"RED"_s:u"BLU"_s;
        w.extra={{u"measuredOdMm"_s,1.4},{u"odMeasurementSource"_s,u"Regression"_s}};
        h.wires.push_back(w);
    }
    return h;
}
QPushButton *button(QWidget &parent,const QString &name)
{
    for(auto *b:parent.findChildren<QPushButton *>()) if(b->text()==name) return b;
    return nullptr;
}
void capture(QWidget &w,const QString &name)
{
    const auto dir=qEnvironmentVariable("TBH_141_EVIDENCE_DIR");
    if(!dir.isEmpty()) { QCoreApplication::processEvents(); w.grab().save(QDir(dir).filePath(name+u".png"_s)); }
}
}

class Review141 : public QObject {
    Q_OBJECT
    QTemporaryDir profile;
private slots:
    void initTestCase()
    {
        QVERIFY(profile.isValid());
        QVERIFY(configureIsolatedProfile(profile.path()));
        configureProductionProfile();
    }
    void constructionGeometry()
    {
        const auto h=straight();
        ConstructionOptions options;
        const auto smallest=planConstruction(h,h.library,options);
        QCOMPARE(smallest.runs.size(),size_t(1));
        const auto &r=smallest.runs.front();
        QVERIFY2(r.eligible(),qPrintable(r.issues.join(u"; "_s)));
        QCOMPARE(r.layers.size(),size_t(3));
        QCOMPARE(r.layers[0].positions.size(),size_t(1));
        QCOMPARE(r.layers[1].positions.size(),size_t(6));
        QCOMPARE(r.layers[2].positions.size(),size_t(11));
        QCOMPARE(r.fillerCount,0);
        QVERIFY(collisionFree(r));
        QVERIFY(std::abs(r.bareOdMm-7)<1e-6);
        options.mode=ConstructionMode::Smoothest;
        options.fillerStock={{u"Approved test filler"_s,u"FIXTURE"_s,1.4,0,2}};
        const auto smooth=planConstruction(h,h.library,options);
        const auto &s=smooth.runs.front();
        QVERIFY2(s.eligible(),qPrintable(s.issues.join(u"; "_s)));
        QCOMPARE(s.fillerCount,1);
        QCOMPARE(s.layers[2].positions.size(),size_t(12));
        QVERIFY(std::abs(s.layers[1].pitchMm-42)<1e-6);
        QVERIFY(std::abs(s.layers[2].pitchMm-70)<1e-6);
        QVERIFY(std::abs(s.fillerLengthMm-1031.10)<0.02);
        QVERIFY(collisionFree(s));
        auto accepted=h;
        accepted.settings.extra[u"acceptedConstructionPlan"]=acceptedConstructionJson(smooth,{s.id});
        QVERIFY(!currentAcceptedConstruction(accepted,h.library).isEmpty());
        const auto restored=readAcceptedConstruction(currentAcceptedConstruction(accepted,h.library));
        QCOMPARE(restored.runs.front().fillerCount,1);
        QVERIFY(collisionFree(restored.runs.front()));
        QCOMPARE(bom::buildBom(accepted,h.library).fillers.size(),size_t(1));
        QTemporaryDir dir;
        QVERIFY(io::writeTbhFile(dir.filePath(u"construction.tbh"_s),accepted,nullptr));
        const auto reopened=io::readTbhFile(dir.filePath(u"construction.tbh"_s),nullptr);
        QVERIFY(reopened);
        QVERIFY(!currentAcceptedConstruction(*reopened,h.library).isEmpty());
        accepted.layoutSegments.front().lengthMm=900;
        QVERIFY(currentAcceptedConstruction(accepted,h.library).isEmpty());
        const auto invalid=planConstruction(accepted,h.library,options);
        QVERIFY(!invalid.runs.front().eligible());
        std::stop_source cancel;cancel.request_stop();
        QVERIFY(planConstruction(h,h.library,options,cancel.get_token()).cancelled);
        auto mixed=h;
        mixed.wires.front().extra[u"measuredOdMm"]=2.4;
        options.mode=ConstructionMode::Smallest;
        const auto m=planConstruction(mixed,mixed.library,options);
        QVERIFY(m.runs.front().eligible());
        QVERIFY(collisionFree(m.runs.front()));
        const auto &slot=r.layers[1].positions[2];
        options.locks.insert(r.id+u'/'+slot.element.id,{1,2});
        const auto locked=planConstruction(h,h.library,options);
        QVERIFY(locked.runs.front().eligible());
        QCOMPARE(locked.runs.front().layers[1].positions[2].element.id,slot.element.id);
        options.locks[r.id+u'/'+slot.element.id]={2,2};
        const auto moved=planConstruction(h,h.library,options);
        QVERIFY(moved.runs.front().eligible());
        QCOMPARE(moved.runs.front().layers[2].positions[2].element.id,slot.element.id);
        options.layMultiplier=14;
        QVERIFY(!planConstruction(h,h.library,options).runs.front().eligible());
        options.layOverrideSource=u"Fixture documented lay override"_s;
        const auto override=planConstruction(h,h.library,options);
        QVERIFY(override.runs.front().eligible());
        QVERIFY(std::abs(override.runs.front().layers[2].pitchMm-98)<1e-6);
    }
    void wireAllowance()
    {
        auto h=straight(2);
        QCOMPARE(wireLength(h,LayoutGraph(h),h.wires[0]).cutMm,1200.0);
        h.cables={cable(u"pair"_s,u"Pair"_s,{h.wires[0].id,h.wires[1].id})};
        QCOMPARE(wireLength(h,LayoutGraph(h),h.wires[0]).cutMm,1250.0);
        h.settings.calculatedLayTakeUp=true;
        h.cables[0].layLengthMm=14;
        const auto lay=wireLength(h,LayoutGraph(h),h.wires[0],&h.library);
        QVERIFY(lay.calculatedLayUsed);
        QVERIFY(std::abs(lay.twistTakeUpMm-(idealHelicalLength(1000,0.7,14)-1000))<0.001);
        h.cables[0].source=CableSource::Bought;
        h.cables[0].jacketOdMm=4;
        h.cables[0].partNumber=u"BOUGHT"_s;
        QCOMPARE(wireLength(h,LayoutGraph(h),h.wires[0]).twistTakeUpMm,0.0);
        const auto b=bom::buildBom(h,h.library);
        QCOMPARE(b.cables.size(),size_t(1));
        QCOMPARE(b.cables.front().lengthMm,1200.0);
        QCOMPARE(b.cables.front().lengthWithWasteMm,1260.0);
        QVERIFY(b.wires.empty());
        auto partial=straight(2);
        partial.connectors.push_back(connector(u"c"_s,1));
        partial.wires[1].endB=PinRef{u"c"_s,u"c1"_s};
        auto split=node(u"split"_s,LayoutNodeType::Branch,{});
        split.position={0,0};
        auto branch=node(u"endc"_s,LayoutNodeType::Connector,u"c"_s);
        branch.position={0,500};partial.layoutNodes.push_back(split);partial.layoutNodes.push_back(branch);
        partial.layoutSegments={segment(u"shared"_s,u"left"_s,u"split"_s,500),
            segment(u"b"_s,u"split"_s,u"right"_s,500),segment(u"c"_s,u"split"_s,u"endc"_s,500)};
        partial.cables={cable(u"pair"_s,u"Pair"_s,{partial.wires[0].id,partial.wires[1].id})};
        QCOMPARE(wireLength(partial,LayoutGraph(partial),partial.wires[0]).cutMm,1225.0);
        const auto branchPlan=planConstruction(partial,partial.library,{});
        QVERIFY(branchPlan.runs.size()>=3);
        QVERIFY(std::any_of(branchPlan.runs.begin(),branchPlan.runs.end(),[](const auto &r){return !r.transitions.isEmpty();}));
        QVERIFY(std::any_of(branchPlan.runs.begin(),branchPlan.runs.end(),[](const auto &r){return !r.issues.isEmpty();}));
        h.settings.cutLengthAdderPercent.reset();
        h.cables.clear();
        QCOMPARE(wireLength(h,LayoutGraph(h),h.wires[0]).cutMm,1000.0);
    }
    void catalogueAndFit()
    {
        auto stock=libraryStore::defaultLibrary();
        QCOMPARE(stock.catalogParts.size(),size_t(2048));
        auto mixed=stock;
        ConnectorPart old;old.manufacturer=u"TE Deutsch"_s;old.partNumber=u"DTM04-4P"_s;old.cavityLabels={u"4"_s};
        mixed.connectorParts.push_back(old);
        const auto raw=io::catalog::records(mixed);
        const auto presentation=io::catalog::presentation(mixed);
        QVERIFY(presentation.rows.size()<raw.size());
        QVERIFY(!presentation.nativeAlternatives.isEmpty());
        QCOMPARE(mixed.connectorParts.back().cavityLabels,(QStringList{u"4"_s}));
        QCOMPARE(bootRecoveryMargin(12,10),RecoveryMargin::Normal);
        QCOMPARE(bootRecoveryMargin(11,10),RecoveryMargin::Warning);
        QCOMPARE(bootRecoveryMargin(10.99,10),RecoveryMargin::Outside);
        QCOMPARE(bootRecoveryMargin(0,10),RecoveryMargin::Missing);
        const auto *dt=documentedConnector(stock,u"TE Connectivity"_s,u"DT06-4S"_s);
        QVERIFY(dt);QCOMPARE(documentedContactCount(stock,*dt,u"16"_s),4);
        QCOMPARE(documentedContactCount(stock,*dt,u"20"_s),0);
        {
            LibraryDialog dialog(stock);dialog.resize(1250,800);dialog.show();
            QLineEdit *query=nullptr,*contactSize=nullptr;QSpinBox *quantity=nullptr;QTableWidget *table=nullptr;
            for(auto *edit:dialog.findChildren<QLineEdit *>()) {
                if(edit->accessibleName()==u"Required contact size") contactSize=edit;
                if(edit->accessibleName()==u"Search parts and sources") query=edit;
            }
            for(auto *spin:dialog.findChildren<QSpinBox *>())if(spin->accessibleName()==u"Minimum contact quantity")quantity=spin;
            for(auto *candidate:dialog.findChildren<QTableWidget *>())if(candidate->accessibleName()==u"Catalog results")table=candidate;
            QVERIFY(query&&contactSize&&quantity&&table);
            query->setText(u"DT06-4S"_s);contactSize->setText(u"16"_s);quantity->setValue(4);
            const auto exact=[&]{for(int i=0;i<table->rowCount();++i)if(table->item(i,2)->text()==u"DT06-4S")return true;return false;};
            QVERIFY(exact());capture(dialog,u"reverse-contact-lookup"_s);
            quantity->setValue(5);QVERIFY(!exact());quantity->setValue(4);
            contactSize->setText(u"20"_s);QVERIFY(!exact());
        }
        addCatalogSelectorParts(stock);
        const auto rec=recommendSleeving(stock,u"DR-25"_s,15.2,10,15.2,SleevingSizingPolicy::SmallestSuitable);
        QVERIFY(rec.sleeving);
        QCOMPARE(rec.sleeving->sizeLabel,u"5039254029"_s);
        QVERIFY(std::abs(rec.requiredInnerDiameterMm-16.72)<1e-6);
        const auto find=[&](QStringView pn) -> const QJsonObject* {
            for(const auto &part:stock.catalogParts)if(part.value(u"partNumber").toString()==pn)return &part;
            return nullptr;
        };
        // On a fully routed clean trunk, the same 15.2 mm sizing is available
        // through the normal property panel and keeps the exact selected article.
        auto test=straight(66);
        for (auto &w:test.wires) w.extra[u"measuredOdMm"] = 15.2 * std::sqrt(0.70/66);
        Document doc; doc.model()->setUserLibrary(stock); doc.model()->reset(test);
        SegmentPanel panel(&doc); panel.resize(560,800); panel.setSegment(u"trunk"_s); panel.show();
        QComboBox *family=nullptr;
        for(auto *box:panel.findChildren<QComboBox *>())if(box->accessibleName()==u"Sleeving type")family=box;
        QVERIFY(family);
        QCOMPARE(family->findData(u"DR-25"_s)>=0,true);
        family->setCurrentIndex(family->findData(u"DR-25"_s));emit family->activated(family->currentIndex());
        auto *use=button(panel,u"Use Recommended Size"_s);QVERIFY(use&&use->isEnabled());use->click();
        const auto *assigned=doc.model()->library().sleeving(doc.model()->harness().layoutSegments.front().sleevingId);
        QVERIFY(assigned);QCOMPARE(assigned->sizeLabel,u"5039254029"_s);
        for(auto *combo:panel.findChildren<QComboBox *>()) if(combo->accessibleName()==u"Sleeving size")
            QVERIFY(!combo->currentText().contains(u"5039254029"));
        capture(panel,u"dr25-clean-recommendation"_s);
        const auto *ring=find(u"60770-2");const auto *splice=find(u"62306-2");
        QVERIFY(ring&&splice);
        auto h=straight(4);h.wires[0].gauge={18,GaugeSystem::Awg};h.wires[1].gauge={18,GaugeSystem::Awg};
        h.wires[0].extra[u"measuredOdMm"]=3.0;h.wires[0].extra[u"conductorMaterial"]=u"Copper"_s;
        QCOMPARE(evaluateCrimpCandidate(*ring,stock,{&h.wires[0]},u"M6"_s).state,CrimpCandidateState::Excluded);
        QCOMPARE(evaluateCrimpCandidate(*ring,stock,{&h.wires[0]},u"#8"_s).state,CrimpCandidateState::Excluded);
        QVERIFY(evaluateCrimpCandidate(*ring,stock,{&h.wires[0]},u"#6"_s).state!=CrimpCandidateState::Excluded);
        QCOMPARE(evaluateCrimpCandidate(*ring,stock,{&h.wires[0],&h.wires[1]},u"#6"_s).state,CrimpCandidateState::Excluded);
        const auto *eight=find(u"60771-2"),*m6=find(u"928927-4");
        QVERIFY(eight&&m6);
        QVERIFY(evaluateCrimpCandidate(*eight,stock,{&h.wires[0]},u"#8"_s).state!=CrimpCandidateState::Excluded);
        QCOMPARE(evaluateCrimpCandidate(*eight,stock,{&h.wires[0]},u"#6"_s).state,CrimpCandidateState::Excluded);
        auto larger=h.wires[0];larger.gauge={12,GaugeSystem::Awg};larger.extra[u"measuredOdMm"]=4.2;
        QVERIFY(evaluateCrimpCandidate(*m6,stock,{&larger},u"M6"_s).state!=CrimpCandidateState::Excluded);
        QCOMPARE(evaluateCrimpCandidate(*m6,stock,{&larger},u"#6"_s).state,CrimpCandidateState::Excluded);
        const auto p=evaluateCrimpCandidate(*splice,stock,{&h.wires[0],&h.wires[1]});
        QVERIFY(p.combinedCma>1500&&p.combinedCma<5000);
        QVERIFY(p.state!=CrimpCandidateState::Excluded);
        QCOMPARE(evaluateCrimpCandidate(*splice,stock,{&h.wires[0],&h.wires[1],&h.wires[2],&h.wires[3]}).state,CrimpCandidateState::Excluded);
    }
    void bootCoverage()
    {
        const auto stock = libraryStore::defaultLibrary();
        const QStringList housings{u"DTM04-4P"_s,u"DTM06-4S"_s,u"DTM06-4S-E007"_s,u"DT06-4S"_s,u"DT06-4S-E008"_s,u"4-1437290-1"_s};
        for (const auto &pn : housings) {
            const auto *record = documentedConnector(stock,u"TE Connectivity"_s,pn);
            QVERIFY2(record,qPrintable(pn));
            auto h=straight(4);
            auto &c=h.connectors.front();
            const int pins = record->value(u"cavityCount").toInt();
            if (pins > 4) c=connector(c.id,pins);
            c.manufacturer=u"TE Connectivity"_s;c.partNumber=pn;c.extra[u"catalogRef"]=catalogReference(*record);
            setConnectorBootMode(c,BootSelectionMode::Automatic);
            Document doc;doc.model()->setUserLibrary(stock);doc.model()->reset(h);
            HousingBootPanel panel(&doc);panel.resize(780,600);panel.setConnector(c.id);panel.show();
            QComboBox *boots=nullptr,*angle=nullptr,*mode=nullptr;
            for(auto *combo:panel.findChildren<QComboBox *>()) {
                if(combo->accessibleName()==u"Connector boot")boots=combo;
                if(combo->accessibleName()==u"Boot exit angle")angle=combo;
                if(combo->accessibleName()==u"Boot selection mode")mode=combo;
            }
            QVERIFY(boots&&angle&&mode);
            QCOMPARE(mode->currentData().toString(),u"automatic"_s);
            QVERIFY(angle->currentData().toString().isEmpty());
            QCOMPARE(boots->currentIndex(),0);
            int measured=0;
            for(int i=1;i<boots->count();++i){
                const auto state=ConnectorBootCandidateState(boots->itemData(i,Qt::UserRole+1).toInt());
                QVERIFY(state!=ConnectorBootCandidateState::Incompatible);
                if (state==ConnectorBootCandidateState::Held) {
                    QVERIFY(boots->itemData(i,Qt::UserRole+2).toBool());
                    QVERIFY(boots->itemText(i).contains(u"selection held"));
                    QVERIFY(boots->itemText(i).contains(u"878798-000"));
                    emit boots->activated(i);
                    QVERIFY(doc.model()->harness().connectors.front().extra.value(u"bootPartNumber").toString().isEmpty());
                }
                if(state==ConnectorBootCandidateState::AdditionalInformation)++measured;
            }
            QVERIFY2(measured>0,qPrintable(pn));
            if(pn==u"DTM04-4P"){
                QVERIFY(boots->findText(u"DTM4P-BT"_s,Qt::MatchStartsWith)>0);
                QVERIFY(boots->findText(u"DTM4P-BT-BK"_s,Qt::MatchStartsWith)>0);
            }
            QVERIFY(doc.model()->harness().connectors.front().extra.value(u"bootPartNumber").toString().isEmpty());
            capture(panel,u"boot-screen-"_s+pn);
        }
    }
    void recoveryBackup()
    {
        QTemporaryDir dir;QString error;
        auto saved=straight(2), recovered=saved;recovered.info.name=u"Recovered fixture"_s;
        const auto original=dir.filePath(u"original.tbh"_s), copy=dir.filePath(u"recovery.tbh"_s);
        QVERIFY(io::writeTbhFile(original,saved,&error));QVERIFY(io::writeTbhFile(copy,recovered,&error));
        RecoveryInfo info;info.originalPath=original;info.recoveryFile=copy;info.originalTimestamp=QFileInfo(original).lastModified();
        QString backup;
        QVERIFY2(Autosave::restoreWithBackup(info,&backup,&error),qPrintable(error));
        QCOMPARE(io::readTbhFile(backup,&error)->info.name,saved.info.name);
        QCOMPARE(io::readTbhFile(original,&error)->info.name,recovered.info.name);
        info.originalTimestamp=QDateTime::fromMSecsSinceEpoch(0);
        QVERIFY(!Autosave::restoreWithBackup(info,&backup,&error));
        Document document;
        QVERIFY(document.saveAs(original,&error));
        Autosave autosave(&document);
        auto changed=document.model()->harness().info;changed.name=u"Recovery dialog fixture"_s;
        document.undoStack()->push(new SetHarnessInfoCommand(document.model(),changed));
        QVERIFY(autosave.saveNow(&error));
        const auto recoveryDir=QDir(Autosave::recoveryDirectory());
        const auto base=QFileInfo(autosave.recoveryFile()).completeBaseName();
        QVERIFY(QFile::copy(autosave.recoveryFile(),recoveryDir.filePath(u"fixture-orphan.tbh"_s)));
        QVERIFY(QFile::copy(recoveryDir.filePath(base+u".json"_s),recoveryDir.filePath(u"fixture-orphan.json"_s)));
        RecoveryDialog dialog;QVERIFY(!dialog.isEmpty());dialog.show();
        capture(dialog,u"recovery-comparison"_s);
        auto *open=button(dialog,u"Open recovered copy"_s);QVERIFY(open);open->click();
        QCOMPARE(dialog.choice(),RecoveryDialog::Choice::OpenCopy);
        Document clone;QVERIFY(clone.openRecovered(dialog.chosen().recoveryFile,{},&error));
        QVERIFY(clone.filePath().isEmpty());QVERIFY(clone.isModified());
        QCOMPARE(clone.model()->harness().info.name,changed.name);
        QVERIFY(io::readTbhFile(original,&error)->info.name!=changed.name);
        Autosave::removeRecovery(dialog.chosen());
    }
    void bundlePreviewSnapshot()
    {
        Document doc;
        auto h=straight();
        doc.model()->reset(h);
        BundlePreview preview(&doc);preview.resize(1250,750);preview.show();
        auto *run=button(preview,u"Calculate All"_s),*accept=button(preview,u"Accept selected plan"_s),*cancel=button(preview,u"Cancel"_s);
        QVERIFY(run&&accept&&cancel);
        const auto before=doc.model()->harness();
        const auto beforeBom=bom::bomToCsv(bom::buildBom(before,doc.model()->library()),Units::Millimeters);
        run->click();
        QTRY_VERIFY_WITH_TIMEOUT(run->isEnabled(),10000);
        QVERIFY(doc.model()->harness()==before);
        QVERIFY(accept->isEnabled());
        QCOMPARE(bom::bomToCsv(bom::buildBom(doc.model()->harness(),doc.model()->library()),Units::Millimeters),beforeBom);
        capture(preview,u"bundle-smallest"_s);
        QTimer::singleShot(0,&preview,[]{if(auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))box->button(QMessageBox::Cancel)->click();});
        accept->click();
        QVERIFY(doc.model()->harness()==before);
        QTimer::singleShot(0,&preview,[]{if(auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))box->button(QMessageBox::Yes)->click();});
        accept->click();
        QVERIFY(!currentAcceptedConstruction(doc.model()->harness(),doc.model()->library()).isEmpty());
        doc.undoStack()->undo();QVERIFY(doc.model()->harness()==before);
        run->click();cancel->click();
        QTRY_VERIFY_WITH_TIMEOUT(run->isEnabled(),10000);
        QVERIFY(doc.model()->harness()==before);
        run->click();
        QTRY_VERIFY_WITH_TIMEOUT(run->isEnabled(),10000);
        auto settings=doc.model()->harness().settings;settings.cutLengthAdderPercent=21;
        doc.undoStack()->push(new SetHarnessSettingsCommand(doc.model(),settings));
        QVERIFY(!accept->isEnabled());
        doc.undoStack()->undo();
        auto *stock=button(preview,u"Manual filler..."_s);auto *compare=button(preview,u"Compare"_s);
        QVERIFY(stock&&compare);
        QTimer::singleShot(0,&preview,[]{
            if(auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget())){
                const auto edits=dialog->findChildren<QLineEdit *>();
                if(!edits.empty())edits.front()->setText(u"Approved 1.4 mm filler"_s);
                if(auto *buttons=dialog->findChild<QDialogButtonBox *>())buttons->button(QDialogButtonBox::Ok)->click();
            }
        });
        stock->click();compare->click();QTRY_VERIFY_WITH_TIMEOUT(run->isEnabled(),10000);
        QComboBox *mode=nullptr;
        for(auto *combo:preview.findChildren<QComboBox *>())if(combo->accessibleName()==u"Construction optimization mode")mode=combo;
        QVERIFY(mode);mode->setCurrentIndex(1);
        QVERIFY(accept->isEnabled());QVERIFY(doc.model()->harness()==before);
        QCOMPARE(bom::bomToCsv(bom::buildBom(doc.model()->harness(),doc.model()->library()),Units::Millimeters),beforeBom);
        capture(preview,u"bundle-smoothest-comparison"_s);
        QTableWidget *elements=nullptr;
        for(auto *table:preview.findChildren<QTableWidget *>())
            if(table->accessibleName()==u"Construction layer and element table")elements=table;
        QVERIFY(elements&&elements->rowCount()==19);
        for(int row=0;row<elements->rowCount();++row)if(elements->item(row,0)->text()==u"F1")elements->selectRow(row);
        capture(preview,u"bundle-filler-details"_s);
        QTimer::singleShot(0,&preview,[]{if(auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))box->button(QMessageBox::Yes)->click();});
        accept->click();
        const auto after=bom::buildBom(doc.model()->harness(),doc.model()->library());
        QCOMPARE(after.fillers.size(),size_t(1));QVERIFY(std::abs(after.fillers.front().material.totalMm-1031.10)<0.02);
        const auto plan=currentAcceptedConstruction(doc.model()->harness(),doc.model()->library());
        QVERIFY(!plan.isEmpty());
        const auto report=constructionReport(readAcceptedConstruction(plan));
        QVERIFY(report.contains(u"1031"));QVERIFY(report.contains(u"quantity 1"));
        QTemporaryDir local;
        const auto path=qEnvironmentVariable("TBH_141_EVIDENCE_DIR",local.path());
        const auto project=QDir(path).filePath(u"18-wire-accepted-construction.tbh"_s);
        QVERIFY(doc.writeCopy(project,nullptr));
        QFile reportFile(QDir(path).filePath(u"18-wire-construction-report.txt"_s));
        QVERIFY(reportFile.open(QIODevice::WriteOnly|QIODevice::Truncate));QVERIFY(reportFile.write(report.toUtf8())>0);reportFile.close();
        Document reopened;reopened.model()->setUserLibrary(libraryStore::defaultLibrary());
        QVERIFY(reopened.open(project,nullptr));
        QVERIFY(!currentAcceptedConstruction(reopened.model()->harness(),reopened.model()->library()).isEmpty());
        BundlePreview restored(&reopened);restored.resize(1250,750);restored.show();
        QTableWidget *restoredElements=nullptr;
        for(auto *table:restored.findChildren<QTableWidget *>())
            if(table->accessibleName()==u"Construction layer and element table")restoredElements=table;
        QVERIFY(restoredElements);QCOMPARE(restoredElements->rowCount(),19);
        QCOMPARE(bom::buildBom(reopened.model()->harness(),reopened.model()->library()).fillers.size(),size_t(1));
    }
    void largeHarnessAndPdf()
    {
        auto h=large();
        QCOMPARE(h.connectors.size(),size_t(14));QCOMPARE(h.wires.size(),size_t(101));QCOMPARE(h.splices.size(),size_t(9));
        QCOMPARE(h.layoutNodes.size(),size_t(28));QCOMPARE(h.layoutSegments.size(),size_t(27));
        QTemporaryDir temp;
        const QString path=qEnvironmentVariable("TBH_141_EVIDENCE_DIR",temp.path());
        QElapsedTimer timer;timer.start();
        const auto p=planConstruction(h,h.library,{});
        qInfo()<<"Large construction planning ms"<<timer.elapsed()<<"runs"<<p.runs.size();
        QVERIFY(!p.runs.empty());
        const auto usage=wiresBySegment(h,LayoutGraph(h));
        QCOMPARE(usage.value(u"T7"_s).size(),size_t(66));
        auto s=std::find_if(h.layoutSegments.begin(),h.layoutSegments.end(),[](const auto &seg){return seg.id==u"T7";});
        s->lengthMm=70.96;
        const auto mismatch=planConstruction(h,h.library,{});
        QVERIFY(std::any_of(mismatch.runs.begin(),mismatch.runs.end(),[](const auto &r){return r.issues.join(u" "_s).contains(u"70.96 mm");}));
        s->lengthMm=109.6;
        QVERIFY(io::writeTbhFile(QDir(path).filePath(u"14-101-9-28-27.tbh"_s),h,nullptr));
        HarnessModel model;model.reset(h);
        for(const auto size:{QPageSize::Letter,QPageSize::Tabloid}){
            PdfExportOptions options;options.pageSize=QPageSize(size);timer.restart();
            const auto file=QDir(path).filePath(size==QPageSize::Letter?u"Letter.pdf"_s:u"Tabloid.pdf"_s);
            QString error;const int pages=exportBuildPackage(model,file,options,&error);
            qInfo()<<file<<"pages"<<pages<<"ms"<<timer.elapsed();
            QVERIFY2(pages>5,qPrintable(error));QVERIFY(QFileInfo(file).size()>10000);
        }
    }
    void rotation()
    {
        Document doc; auto h=straight(4);
        doc.model()->reset(h);
        SelectionModel selection(doc.model());
        SchematicView view(&doc,&selection);view.resize(1200,750);view.show();view.zoomToFit();
        auto *item=view.schematicScene()->connectorItem(u"a"_s);QVERIFY(item);
        const auto pin=item->pinAnchor(0);
        const auto contextRotation=[&](const QString &name){
            auto *c=view.schematicScene()->connectorItem(u"a"_s);
            const auto pos=view.mapFromScene(c->sceneBoundingRect().center());
            bool found=false;
            QTimer::singleShot(15,&view,[&]{
                auto *menu=qobject_cast<QMenu *>(QApplication::activePopupWidget());
                if(!menu)return;
                for(auto *action:menu->actions())if(action->text()==u"Rotate"&&action->menu())
                    for(auto *choice:action->menu()->actions())if(choice->text()==name){found=true;choice->trigger();break;}
                menu->close();
            });
            QContextMenuEvent event(QContextMenuEvent::Mouse,pos,view.viewport()->mapToGlobal(pos));
            QApplication::sendEvent(view.viewport(),&event);
            return found;
        };
        QVERIFY(contextRotation(u"Rotate 90 degrees"_s));
        QCOMPARE(doc.model()->placement(u"a"_s)->extra.value(u"rotationDegrees").toInt(),90);
        item=view.schematicScene()->connectorItem(u"a"_s);QVERIFY(item);
        QVERIFY(std::abs(item->pinAnchor(0).outward().y())>0.99);
        QVERIFY(pin.point!=item->pinAnchor(0).point);
        QVERIFY(contextRotation(u"Rotate 45 degrees"_s));
        QCOMPARE(doc.model()->placement(u"a"_s)->extra.value(u"rotationDegrees").toInt(),135);
        QVERIFY(doc.model()->harness().wires==h.wires);
        QVERIFY(doc.model()->harness().layoutSegments==h.layoutSegments);
        capture(view,u"connector-rotation-135"_s);
        doc.undoStack()->undo();QCOMPARE(doc.model()->placement(u"a"_s)->extra.value(u"rotationDegrees").toInt(),90);
        doc.undoStack()->redo();QCOMPARE(doc.model()->placement(u"a"_s)->extra.value(u"rotationDegrees").toInt(),135);
        QTemporaryDir dir;
        QVERIFY(doc.saveAs(dir.filePath(u"rotated.tbh"_s),nullptr));
        Document reopened;QVERIFY(reopened.open(dir.filePath(u"rotated.tbh"_s),nullptr));
        QCOMPARE(reopened.model()->placement(u"a"_s)->extra.value(u"rotationDegrees").toInt(),135);
        QVERIFY(contextRotation(u"Reset rotation"_s));QCOMPARE(doc.model()->placement(u"a"_s)->extra.value(u"rotationDegrees").toInt(),0);
        LayoutView layout(&doc,&selection);layout.resize(1200,750);layout.show();layout.zoomToFit();
        auto *node=layout.layoutScene()->nodeItem(u"left"_s);QVERIFY(node);
        const auto point=layout.mapFromScene(node->sceneBoundingRect().center());
        bool found=false;
        QTimer::singleShot(15,&layout,[&]{
            auto *menu=qobject_cast<QMenu *>(QApplication::activePopupWidget());
            if(!menu)return;
            for(auto *action:menu->actions())if(action->text()==u"Rotate"&&action->menu())
                for(auto *choice:action->menu()->actions())if(choice->text()==u"Rotate 90 degrees"){found=true;choice->trigger();break;}
            menu->close();
        });
        QContextMenuEvent event(QContextMenuEvent::Mouse,point,layout.viewport()->mapToGlobal(point));
        QApplication::sendEvent(layout.viewport(),&event);
        QVERIFY(found);
        QCOMPARE(doc.model()->find<LayoutNode>(u"left"_s)->extra.value(u"rotationDegrees").toInt(),90);
        QCOMPARE(doc.model()->find<LayoutNode>(u"left"_s)->position,h.layoutNodes.front().position);
        QVERIFY(doc.model()->harness().layoutSegments==h.layoutSegments);
        capture(layout,u"layout-rotation-90"_s);
        doc.undoStack()->undo();QCOMPARE(doc.model()->find<LayoutNode>(u"left"_s)->extra.value(u"rotationDegrees").toInt(),0);
    }
    void diagnosticReport()
    {
        QTemporaryDir dir;
        diagnostics::initialize(dir.path(),u"test CatalogReview1.41"_s);
        diagnostics::setPerformanceRecording(true);
        {diagnostics::Span timed(u"construction.plan");}
        diagnostics::event(u"fixture/private/project.tbh",12);
        { UiWatchdog watch; QTest::qWait(250); std::this_thread::sleep_for(std::chrono::milliseconds(1900)); QTest::qWait(250); }
        QFile log(diagnostics::logPath());QVERIFY(log.open(QIODevice::Append));QVERIFY(log.write(QByteArray(1024*1024,'x'))>0);log.close();
        diagnostics::event(u"construction.plan",7);
        QVERIFY(QFileInfo::exists(diagnostics::logPath()+u".1"_s));
        const auto exportPath=dir.filePath(u"report.txt"_s);
        QVERIFY(diagnostics::exportReport(exportPath,nullptr));
        QFile file(exportPath);QVERIFY(file.open(QIODevice::ReadOnly));
        const auto report=file.readAll();
        QVERIFY(report.contains("construction.plan"));QVERIFY(report.contains("ui.event-loop.stall"));
        QVERIFY(!report.contains("fixture/private/project.tbh"));
    }
};
QTEST_MAIN(Review141)
#include "tst_review141.moc"
