// SPDX-License-Identifier: GPL-3.0-or-later
#include "BuildInfo.h"
#include "DevelopmentProfile.h"
#include "Document.h"
#include "LibraryStore.h"
#include "bom/Bom.h"
#include "calc/PartFit.h"
#include "commands/CatalogPlacement.h"
#include "io/CatalogCsv.h"
#include "io/DeviceApplications.h"
#include "io/HarnessJson.h"
#include "io/TbhFile.h"
#include "model/ConnectorCatalog.h"
#include "model/Library.h"
#include "print/PdfExport.h"
#include "ui/DeviceBrowser.h"
#include "ui/ConnectorPreview.h"
#include <QComboBox>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLineEdit>
#include <QPushButton>
#include <QSet>
#include <QTemporaryDir>
#include <QTest>
#include "calc/PartFit.h"
#include "calc/Protection.h"
#include <QTextBrowser>
#include <QTextStream>
#include <algorithm>

using namespace tbh;
using namespace tbh::app;
using namespace Qt::StringLiterals;

namespace {
const io::DeviceDefinition *definition(QStringView id)
{
    const auto &all=io::deviceDefinitions();
    const auto found=std::find_if(all.begin(),all.end(),[&](const auto &d){return d.id==id;});
    return found==all.end()?nullptr:&*found;
}
const io::DevicePinDefinition *pin(const io::DeviceConnectorDefinition &port,QStringView label)
{
    const auto found=std::find_if(port.pins.begin(),port.pins.end(),[&](const auto &p){return p.label==label;});
    return found==port.pins.end()?nullptr:&*found;
}
template<class T> T *named(QWidget &parent,QStringView name)
{
    for(auto *widget:parent.findChildren<T *>())if(widget->accessibleName()==name)return widget;
    return nullptr;
}
}

class Review145 : public QObject {
    Q_OBJECT
    QTemporaryDir profile;
private slots:
    void initTestCase()
    {
        QVERIFY(profile.isValid());
        QVERIFY(configureIsolatedProfile(profile.path()));
        configureAcceptanceProfile(QString::fromLatin1(buildInfo::catalogRevision));
        QCOMPARE(QCoreApplication::organizationName(),u"Twisted Builds Test"_s);
        QCOMPARE(QCoreApplication::applicationName(),u"Harness Designer CatalogReview1.51"_s);
        QCOMPARE(QString::fromLatin1(buildInfo::catalogRevision),u"1.51"_s);
    }

    void heldProfilesCannotPlace()
    {
        Document doc;
        auto *model=doc.model();
        model->setUserLibrary(libraryStore::defaultLibrary());
        const auto before=model->harness();
        const auto sheet=before.schematic.sheets.front().id;
        int count=0,unlabelled=0;
        for(const auto &d:io::deviceDefinitions()){
            if(!d.reviewOnly)continue;
            ++count;
            QVERIFY(!io::devicePlacementAllowed(d));
            CatalogPlacementRequest request;request.device=d;
            QString error;
            QVERIFY(!prepareCatalogPlacement(before,model->library(),request,sheet,{},&error));
            QVERIFY(!error.isEmpty());
            request.layout=true;
            QVERIFY(!prepareCatalogPlacement(before,model->library(),request,sheet,{},&error));
            for(const auto &port:d.connectors){
                unlabelled+=port.unlabelledPositions;
                QVERIFY(port.deviceFace.isEmpty());
                QVERIFY(makeDeviceConnector(d,port,model->library(),u"test"_s,u"test"_s).id.isEmpty());
                QSet<QString> labels;
                for(const auto &p:port.pins){
                    QVERIFY(!p.label.isEmpty());
                    QVERIFY(!labels.contains(p.label));
                    labels.insert(p.label);
                    QCOMPARE(!p.baseFunction.isEmpty(),p.referenceStatus==u"documented");
                }
            }
        }
        QCOMPARE(count,55);
        QVERIFY(unlabelled>=199);
        QCOMPARE(model->harness(),before);
    }

    void moristechPairedTerminals()
    {
        const auto *p32=definition(u"moristech.p32-black-box-pdm.review");
        const auto *p30=definition(u"moristech.p30-black-box-pdm.review");
        const auto *p14=definition(u"moristech.p14-black-box-pdm.review");
        QVERIFY(p32&&p30&&p14);
        QCOMPARE(p32->connectors.size(),size_t(3));
        const auto &a=p32->connectors[0],&c=p32->connectors[1],&b=p32->connectors[2];
        QCOMPARE(a.role,u"P32_A"_s);QCOMPARE(a.housingPartNumber,u"4-1437290-0"_s);
        QVERIFY(a.referenceNote.contains(u"P23_A"));
        QCOMPARE(c.role,u"P32_C"_s);QCOMPARE(b.role,u"P32_B"_s);
        QCOMPARE(b.housingPartNumber,u"4-1437290-1"_s);
        QCOMPARE(c.housingPartNumber,u"DTP06-4S"_s);
        for(const auto label:{u"A8",u"A9"}){
            const auto *p=pin(a,label);QVERIFY(p);QCOMPARE(p->pairedOutput,u"Output 5"_s);QCOMPARE(p->direction,u"output"_s);
        }
        for(const auto label:{u"B1",u"B2"}){
            const auto *p=pin(b,label);QVERIFY(p);QCOMPARE(p->pairedOutput,u"Output 6"_s);
        }
        QCOMPARE(p30->connectors[0].pins.size(),size_t(23));
        QCOMPARE(p30->connectors[1].pins.size(),size_t(35));
        QVERIFY(p30->connectors[0].housingPartNumber.isEmpty());
        QCOMPARE(p30->connectors[0].orderingDesignation,u"770680-1"_s);
        QCOMPARE(std::count_if(p14->connectors[0].pins.begin(),p14->connectors[0].pins.end(),[](const auto &p){return !p.pairedOutput.isEmpty();}),12);
        const auto library=libraryStore::defaultLibrary();
        const auto text=devicePinoutHtml(*p32,a,library);
        QVERIFY(text.contains(u"Both contacts required"));
        QVERIFY(text.contains(u"Logical source references"));
    }

    void priorityConflictsAndVariants()
    {
        const auto *quad=definition(u"rife.quad-block.review");
        const auto *dual=definition(u"rife.double-sensor-block-2-m5-inputs.review");
        QVERIFY(quad&&dual);
        for(const auto *d:{quad,dual}){
            const auto *p4=pin(d->connectors[0],u"4"),*p6=pin(d->connectors[0],u"6");
            QVERIFY(p4&&p6);
            QVERIFY(p4->baseFunction.contains(u"Sensor 1"));
            QCOMPARE(p4->direction,u"output"_s);
            QVERIFY(p6->baseFunction.contains(u"Ground"));
            QCOMPARE(p6->direction,u"return"_s);
        }
        const auto *apex=definition(u"motorsport-electronics.apex-24-pdm.review");
        const auto *hp=definition(u"hp-electronik.powerbox-hp8440.review");
        QVERIFY(apex&&hp);
        QCOMPARE(apex->connectors[1].unlabelledPositions,2);
        QVERIFY(!pin(apex->connectors[1],u"B18"));QVERIFY(!pin(apex->connectors[1],u"B19"));
        QVERIFY(apex->connectors[1].referenceNote.contains(u"B18"));QVERIFY(apex->connectors[1].referenceNote.contains(u"B19"));
        QCOMPARE(pin(apex->connectors[0],u"A3")->referenceStatus,u"nc"_s);
        QCOMPARE(pin(apex->connectors[0],u"A22")->referenceStatus,u"nc"_s);
        QVERIFY(!pin(hp->connectors[3],u"17"));
        QVERIFY(hp->connectors[3].referenceNote.contains(u"Con4-17"));
        const auto *expanded=definition(u"haltech.ic-7.review"),*legacy=definition(u"haltech.ic-7.legacy-review");
        QVERIFY(expanded&&legacy);
        QCOMPARE(pin(expanded->connectors[0],u"2")->referenceStatus,u"conflict"_s);
        QCOMPARE(pin(expanded->connectors[0],u"17")->baseFunction,u"AVI9"_s);
        QCOMPARE(pin(legacy->connectors[0],u"17")->referenceText,u"Park lights"_s);
        for(int i=6;i<=16;++i)QCOMPARE(pin(expanded->connectors[0],QString::number(i))->referenceStatus,u"na"_s);
        const auto *g4=definition(u"link-ecu.g4-storm.review"),*g4x=definition(u"link-ecu.g4x-stormx.review");
        QVERIFY(g4&&g4x);
        QCOMPARE(pin(g4->connectors[1],u"2")->referenceStatus,u"na"_s);
        QCOMPARE(g4x->connectors[1].unlabelledPositions,8);
        const auto *injector=definition(u"injector-dynamics.1050-xds.review");
        QVERIFY(injector);QCOMPARE(injector->connectors[0].unlabelledPositions,2);
        QVERIFY(injector->connectors[0].pins.empty());
    }

    void deviceBrowserAndGenericAssociations()
    {
        const auto library=libraryStore::defaultLibrary();
        DeviceBrowser browser;browser.setLibrary(library);browser.resize(1200,780);browser.show();
        auto *search=named<QLineEdit>(browser,u"Device search");
        auto *navigation=named<QComboBox>(browser,u"Device navigation filter");
        auto *preview=named<QTextBrowser>(browser,u"Device pinout preview");
        QVERIFY(search&&navigation&&preview);
        navigation->setCurrentIndex(3);
        search->setText(u"Moristech P32"_s);
        QVERIFY(browser.selection().device&&browser.selection().device->reviewOnly);
        QVERIFY(preview->toPlainText().contains(u"Review only"));
        QVERIFY(preview->toPlainText().contains(u"Output 5"));
        QVERIFY(preview->toPlainText().contains(u"parallel"));
        for(auto *button:browser.findChildren<QPushButton *>())
            if(button->text()==u"Add to Schematic"||button->text()==u"Add to Layout"||button->text()==u"Add Complete Device")
                QVERIFY(!button->isEnabled());
        const auto *record=documentedConnector(library,u"TE Connectivity"_s,u"DT06-6S"_s);
        QVERIFY(record);
        const auto applications=io::connectorApplications(*record,library);
        QCOMPARE(std::count_if(applications.begin(),applications.end(),[](const auto &a){
            return a.device->manufacturer.compare(u"RIFE",Qt::CaseInsensitive)==0&&a.device->reviewOnly;
        }),2);
        const auto screenshots=qEnvironmentVariable("TBH_145_EVIDENCE_DIR");
        if(!screenshots.isEmpty())QVERIFY(browser.grab().save(QDir(screenshots).filePath(u"moristech-held-preview.png"_s)));
    }

    void verifiedBaseSensorRoundTrip()
    {
        const auto *sensor=definition(u"syltech.mscs-4p-g10-n8-rev-2-02-base");
        QVERIFY(sensor&&io::devicePlacementAllowed(*sensor));
        Document doc;auto *model=doc.model();model->setUserLibrary(libraryStore::defaultLibrary());
        const auto before=model->harness();
        const auto sheet=before.schematic.sheets.front().id;
        CatalogPlacementRequest request;request.device=*sensor;request.mate=true;request.layout=true;
        QString error;
        auto plan=prepareCatalogPlacement(before,model->library(),request,sheet,{},&error);
        QVERIFY2(plan,qPrintable(error));QVERIFY(commitCatalogPlacement(&doc,*plan,{50,80},nullptr));
        const auto after=model->harness();
        QCOMPARE(after.connectors.size(),size_t(1));
        auto c=after.connectors[0];
        QCOMPARE(c.partNumber,u"DTM06-4S"_s);
        QCOMPARE(c.pins[0].label,u"1"_s);QCOMPARE(c.pins[0].baseFunction,u"Pressure Output"_s);
        QCOMPARE(c.pins[3].baseFunction,u"Power 5VDC"_s);
        QCOMPARE(c.pins[0].extra.value(u"deviceDirection").toString(),u"output"_s);
        QCOMPARE(c.pins[3].extra.value(u"deviceDirection").toString(),u"input"_s);
        const auto &face=sensor->connectors[0].deviceFace;
        const auto positions=face.value(u"positions").toArray();
        QCOMPARE(positions.at(0).toObject().value(u"label").toString(),u"1"_s);
        QCOMPARE(positions.at(0).toObject().value(u"x").toDouble(),1.0);
        QCOMPARE(positions.at(3).toObject().value(u"label").toString(),u"4"_s);
        QCOMPARE(positions.at(3).toObject().value(u"x").toDouble(),0.0);
        doc.undoStack()->undo();QCOMPARE(model->harness(),before);
        doc.undoStack()->redo();QCOMPARE(model->harness(),after);
        QTemporaryDir temp;QVERIFY(temp.isValid());
        auto h=after;h.connectors[0].pins[0].circuitText=u"Owner pressure alias / 01"_s;
        const auto path=temp.filePath(u"owner-copy.tbh"_s);
        QVERIFY2(io::writeTbhFile(path,h,&error),qPrintable(error));
        auto reopened=io::readTbhFile(path,&error);QVERIFY2(reopened,qPrintable(error));
        QCOMPARE(reopened->connectors[0].pins[0].circuitText,u"Owner pressure alias / 01"_s);
        QCOMPARE(reopened->connectors[0].pins[0].baseFunction,u"Pressure Output"_s);
        QCOMPARE(reopened->connectors[0].pins[0].extra.value(u"deviceDirection").toString(),u"output"_s);
        QCOMPARE(reopened->connectors[0].deviceMember->definitionId,sensor->id);
    }

    void exactPartInventoryAndRepeatUpgrade()
    {
        namespace cat=io::catalog;
        QString error;const auto factory=libraryStore::defaultLibrary(&error);
        QVERIFY2(error.isEmpty(),qPrintable(error));QCOMPARE(factory.catalogParts.size(),size_t(2048));
        const QStringList numbers{u"770680-1"_s,u"776164-1"_s,u"770520-1"_s,u"770520-3"_s};
        auto old=factory;
        std::erase_if(old.catalogParts,[&](const auto &p){return numbers.contains(p.value(u"partNumber").toString());});
        auto &record=old.catalogParts.front();
        record[u"locked"_s]=true;record[u"userLabel"_s]=u"Owner Custom Alias"_s;
        record[u"applicationAliases"_s]=QJsonArray{u"Owner Case-A"_s,u"owner case-a"_s};
        record[u"description"_s]=u"Owner custom description"_s;
        const auto original=record;
        auto preview=cat::previewCsv(cat::exportCsv(factory),old,false);
        QVERIFY2(preview.error.isEmpty(),qPrintable(preview.error));
        QCOMPARE(std::count_if(preview.rows.begin(),preview.rows.end(),[](const auto &r){return r.change==cat::Change::Add;}),4);
        auto after=cat::apply(old,preview);
        QCOMPARE(after.catalogParts.size(),factory.catalogParts.size());
        QVERIFY(std::find(after.catalogParts.begin(),after.catalogParts.end(),original)!=after.catalogParts.end());
        auto again=cat::previewCsv(cat::exportCsv(factory),after,false);
        QCOMPARE(std::count_if(again.rows.begin(),again.rows.end(),[](const auto &r){return r.change==cat::Change::Add;}),0);
        QCOMPARE(cat::apply(after,again),after);
        for(const auto &number:numbers)
            QCOMPARE(std::count_if(after.catalogParts.begin(),after.catalogParts.end(),[&](const auto &p){return p.value(u"partNumber").toString()==number;}),1);
    }

    void review148ExactHardwareAndApplication()
    {
        const auto *edl=definition(u"ecumaster.edl-1");
        const auto *m170=definition(u"motec.m170.review");
        const auto *track=definition(u"maxxecu.gen2-track.review");
        const auto *t12=definition(u"dtafast.t12.review");
        const auto *plus=definition(u"dtafast.t12-plus.review");
        const auto *e888=definition(u"motec.e888.review");
        const auto *race=definition(u"maxxecu.gen2-race.review");
        const auto *sport=definition(u"maxxecu.gen2-sport.review");
        const auto *tps=definition(u"bosch.tps-sensor-0-280-122-001-0280122001.review");
        QVERIFY(edl && m170 && track && t12 && plus && e888 && race && sport && tps);
        QCOMPARE(edl->connectors.size(),size_t(1));
        const auto &port=edl->connectors.front();
        QCOMPARE(port.housingPartNumber,u"34793-0040"_s);
        QCOMPARE(port.matePartNumber,u"34791-0040"_s);
        QVERIFY(port.providedWithDevice);
        QCOMPARE(port.deviceFace.value(u"view").toString(),u"mating"_s);
        QCOMPARE(port.deviceFace.value(u"positions").toArray().size(),4);
        const QStringList functions{u"Ground"_s,u"RXD"_s,u"TXD"_s,u"Power supply (5-20V)"_s};
        QVERIFY(io::deviceSearchRelevance(*edl,nullptr,u"D165"_s));
        QVERIFY(io::deviceSearchRelevance(*edl,nullptr,u"34791-0040"_s));
        QVERIFY(io::deviceSearchRelevance(*m170,nullptr,u"65043"_s));
        QVERIFY(io::deviceSearchRelevance(*plus,nullptr,u"T12+"_s));
        QVERIFY(!io::deviceSearchRelevance(*t12,nullptr,u"T12+"_s));
        for(const auto *d:{m170,track,t12,plus}) QVERIFY(!io::devicePlacementAllowed(*d));
        QCOMPARE(m170->connectors.front().pins.size(),size_t(66));
        QCOMPARE(pin(m170->connectors.front(),u"A01")->baseFunction,u"IGN_LS1"_s);
        QCOMPARE(pin(m170->connectors.front(),u"A66")->baseFunction,u"INJ_PH4"_s);
        QVERIFY(!pin(m170->connectors.front(),u"A1"));
        QCOMPARE(m170->connectors.front().matePartNumber,u"AS618-35SN"_s);
        const auto &mx3=track->connectors.at(2);
        QCOMPARE(pin(mx3,u"13")->referenceStatus,u"conflict"_s);
        QVERIFY(pin(mx3,u"13")->baseFunction.isEmpty());
        QCOMPARE(std::count_if(mx3.pins.begin(),mx3.pins.end(),[](const auto &p){return p.referenceStatus==u"nonroutable";}),8);
        QVERIFY(!io::devicePlacementAllowed(*race) && !io::devicePlacementAllowed(*sport));
        QCOMPARE(race->connectors.size(),size_t(4)); QCOMPARE(sport->connectors.size(),size_t(2));
        QCOMPARE(pin(race->connectors[2],u"13")->baseFunction,u"WBO2 sensor 2 SHIELD"_s);
        QCOMPARE(pin(sport->connectors[1],u"17")->referenceStatus,u"nonroutable"_s);
        QCOMPARE(pin(track->connectors[1],u"17")->baseFunction,u"AIN 13"_s);
        for(const auto &p:t12->connectors){QCOMPARE(p.unlabelledPositions,34);QVERIFY(p.pins.empty());}
        QCOMPARE(pin(plus->connectors.at(0),u"31")->baseFunction,u"Ignition 12v In"_s);
        QVERIFY(!io::devicePlacementAllowed(*e888));
        for(const auto &label:{u"8",u"9"}) QCOMPARE(pin(e888->connectors[0],label)->referenceStatus,u"nonroutable"_s);
        for(const auto &label:{u"14",u"17",u"26"}) QCOMPARE(pin(e888->connectors[1],label)->referenceStatus,u"nonroutable"_s);
        QCOMPARE(e888->connectors[0].unlabelledPositions+e888->connectors[1].unlabelledPositions,0);
        QVERIFY(!io::devicePlacementAllowed(*tps));
        QCOMPARE(pin(tps->connectors[0],u"3")->baseFunction,u"Potentiometer wiper signal"_s);
        QCOMPARE(pin(tps->connectors[0],u"1")->alternativeFunctions,(QStringList{u"Ground (circuit 1)"_s,u"+5 V (circuit 2)"_s}));
        QCOMPARE(pin(tps->connectors[0],u"2")->alternativeFunctions,(QStringList{u"+5 V (circuit 1)"_s,u"Ground (circuit 2)"_s}));

        QString error;
        const auto factory=libraryStore::defaultLibrary(&error);
        QVERIFY2(error.isEmpty(),qPrintable(error));
        const auto hasMate=[](const QJsonObject &housing,const QJsonObject &mate){
            const auto mates=housing.value(u"compatibleMates").toArray();
            return std::any_of(mates.begin(),mates.end(),[&](const auto &entry){
                const auto record=entry.toObject();
                return record.value(u"manufacturer")==mate.value(u"manufacturer") &&
                    record.value(u"partNumber")==mate.value(u"partNumber") && record.value(u"kind")==mate.value(u"type");
            });
        };
        for(const auto &[a,b]: {std::pair{u"6473423-1"_s,u"1473416-1"_s},std::pair{u"6473423-2"_s,u"1473416-2"_s},
                              std::pair{u"AS618-35SN"_s,u"AS018-35PN"_s},std::pair{u"AS618-35PN"_s,u"AS018-35SN"_s}}){
            const auto *left=documentedConnector(factory,u"TE Connectivity"_s,a);
            const auto *right=documentedConnector(factory,u"TE Connectivity"_s,b);
            QVERIFY(left && right);
            QVERIFY2(hasMate(*left,*right) && hasMate(*right,*left),qPrintable(a));
            QCOMPARE(left->value(u"keyCode"),right->value(u"keyCode"));
        }
        const auto *header=documentedConnector(factory,u"Molex"_s,u"34793-0040"_s);
        QVERIFY(header);
        for(const auto &number:{u"34791-0040"_s,u"34791-0140"_s}){
            const auto *housing=documentedConnector(factory,u"Molex"_s,number);
            QVERIFY(housing); QVERIFY(hasMate(*header,*housing) && hasMate(*housing,*header));
            QCOMPARE(compatibleConnectorAccessories(factory,*housing,u"contact").size(),size_t(6));
            QVERIFY(compatibleConnectorAccessories(factory,*housing,u"seal").empty());
        }
        auto effective=factory;
        addCatalogSelectorParts(effective);
        for(const auto &number:{u"560023-0748"_s,u"560023-0750"_s}) {
            const auto *terminal=effective.pinPart(PinPartKind::Terminal,number);
            QVERIFY(terminal && terminal->wireMin && terminal->wireMax);
            QCOMPARE(calc::wireSizeFit(*terminal,Gauge{0.35,GaugeSystem::Mm2}),calc::Fit::Fits);
            QCOMPARE(calc::wireSizeFit(*terminal,Gauge{0.22,GaugeSystem::Mm2}),calc::Fit::TooSmall);
            QCOMPARE(calc::wireSizeFit(*terminal,Gauge{0.50,GaugeSystem::Mm2}),calc::Fit::TooLarge);
            QCOMPARE(calc::insulationFit(*terminal,1.20),calc::Fit::Fits);
            QCOMPARE(calc::insulationFit(*terminal,0.95),calc::Fit::TooSmall);
            QCOMPARE(calc::insulationFit(*terminal,1.60),calc::Fit::TooLarge);
        }
        DeviceBrowser browser; browser.setLibrary(factory); browser.resize(1120,760); browser.show();
        auto *search=named<QLineEdit>(browser,u"Device search");
        auto *preview=named<QTextBrowser>(browser,u"Device pinout preview");
        QVERIFY(search && preview);
        search->setText(u"D165"_s);
        QVERIFY(browser.selection().device && browser.selection().device->id==edl->id);
        QVERIFY(preview->toPlainText().contains(u"Latch up, device mating face"));
        QVERIFY(preview->toPlainText().contains(u"34791-0040"));
        for(const auto &function:functions) QVERIFY(preview->toPlainText().contains(function));
        const auto screenshotFolder=qEnvironmentVariable("TBH_148_EVIDENCE_DIR");
        if(!screenshotFolder.isEmpty()) {
            // Let the word-wrapped coverage label settle into the expanded layout.
            QCoreApplication::processEvents();
            QVERIFY(browser.grab().save(QDir(screenshotFolder).filePath(u"EDL-1-device-browser.png"_s)));
        }
        search->setText(u"T12+"_s);
        QVERIFY(browser.selection().device && browser.selection().device->id==plus->id);
        QVERIFY(preview->toPlainText().contains(u"Review only"));
        for(auto *button:browser.findChildren<QPushButton *>())
            if(button->text()==u"Add to Schematic" || button->text()==u"Add to Layout" || button->text()==u"Add Complete Device") QVERIFY(!button->isEnabled());
        browser.hide();
        Document doc; auto *model=doc.model(); model->setUserLibrary(factory);
        const auto before=model->harness(); const auto sheet=before.schematic.sheets.front().id;
        for(bool mate:{false,true}){
            CatalogPlacementRequest request; request.device=*edl; request.mate=mate;
            auto plan=prepareCatalogPlacement(before,model->library(),request,sheet,{},&error);
            QVERIFY2(plan,qPrintable(error)); QVERIFY(commitCatalogPlacement(&doc,*plan,{100,100},nullptr));
            const auto placed=model->harness(); QCOMPARE(placed.connectors.size(),size_t(1));
            const auto &c=placed.connectors.front();
            QCOMPARE(c.partNumber,mate?port.matePartNumber:port.housingPartNumber);
            QCOMPARE(c.extra.value(u"deviceProvidedHousing").toBool(),!mate);
            QCOMPARE(c.pins.size(),size_t(4));
            for(size_t i=0;i<c.pins.size();++i){
                QCOMPARE(c.pins[i].label,QString::number(i+1));
                QCOMPARE(c.pins[i].baseFunction,functions[qsizetype(i)]);
                QVERIFY(c.pins[i].extra.value(u"deviceWireColor").toString().isEmpty());
            }
            const auto hover=connectorPreviewTooltip(&doc,c.id);
            QVERIFY(hover.contains(u"data:image/png;base64,"));
            if(mate) QVERIFY(hover.contains(u"Logical positions only") && hover.contains(u"orientation are unverified"));
            else QVERIFY(hover.contains(u"Manufacturer device view") && hover.contains(u"EDL-1 User Manual"));
            const auto bill=bom::buildBom(placed,model->library());
            const auto line=std::find_if(bill.parts.begin(),bill.parts.end(),[&](const auto &p){return p.category==bom::PartCategory::Connector && p.partNumber==c.partNumber;});
            QCOMPARE(line!=bill.parts.end(),mate);
            if(mate) QCOMPARE(line->quantity,1);
            request.layout=true;
            auto layout=prepareCatalogPlacement(placed,model->library(),request,sheet,c.deviceMember->instanceId,&error);
            QVERIFY2(layout,qPrintable(error)); QVERIFY(commitCatalogPlacement(&doc,*layout,{0,0},nullptr));
            QCOMPARE(model->harness().connectors,placed.connectors);
            QTemporaryDir saved; QVERIFY(saved.isValid());
            const auto pdfPath=screenshotFolder.isEmpty()?saved.filePath(u"EDL-1.pdf"_s):
                QDir(screenshotFolder).filePath(mate?u"EDL-1-harness-mate.pdf"_s:u"EDL-1-device-header.pdf"_s);
            auto printed=model->harness();
            printed.connectors.front().pins.front().circuitText=u"Owner EDL ground"_s;
            HarnessModel printModel; printModel.setUserLibrary(factory); printModel.reset(printed);
            QVERIFY2(exportBuildPackage(printModel,pdfPath,PdfExportOptions{},&error)>0,qPrintable(error));
            QVERIFY(QFileInfo(pdfPath).size()>0);
            const auto path=saved.filePath(u"EDL-1.tbh"_s); QVERIFY(doc.writeCopy(path,&error));
            auto restored=io::readTbhFile(path,&error); QVERIFY2(restored,qPrintable(error));
            QCOMPARE(restored->connectors,model->harness().connectors);
            if(!screenshotFolder.isEmpty()) {
                const auto fixture=QDir(screenshotFolder).filePath(mate?u"EDL-1-harness-mate.tbh"_s:u"EDL-1-device-header.tbh"_s);
                QVERIFY2(io::writeTbhFile(fixture,printed,&error),qPrintable(error));
                const auto copy=io::readTbhFile(fixture,&error); QVERIFY2(copy,qPrintable(error));
                QCOMPARE(copy->connectors.front().pins.front().baseFunction,u"Ground"_s);
                QCOMPARE(copy->connectors.front().pins.front().circuitText,u"Owner EDL ground"_s);
            }
            doc.undoStack()->undo(); QCOMPARE(model->harness(),placed);
            doc.undoStack()->undo(); QCOMPARE(model->harness(),before);
        }
    }

    void copiedOwnerUpgradeTwice()
    {
        const auto source=qEnvironmentVariable("TBH_145_OWNER_PROFILE_COPY");
        if(source.isEmpty())QSKIP("Authorized local owner-profile copy not supplied.");
        QFile raw(source);QVERIFY(raw.open(QIODevice::ReadOnly));
        const auto original=raw.readAll();raw.close();
        QTemporaryDir isolated;QVERIFY(isolated.isValid());
        QVERIFY(configureIsolatedProfile(isolated.path()));
        const auto dest=libraryStore::userLibraryPath();
        const auto relative=QDir(isolated.path()).relativeFilePath(QFileInfo(dest).absoluteFilePath());
        QVERIFY(!QDir::isAbsolutePath(relative) && !relative.startsWith(u"../"));
        QVERIFY(!QFileInfo::exists(dest));
        QVERIFY(QDir().mkpath(QFileInfo(dest).absolutePath()));
        QVERIFY(QFile::copy(source,dest));
        QString error;
        const auto installed=libraryStore::loadUserLibrary(&error);QVERIFY2(error.isEmpty(),qPrintable(error));
        const auto factory=libraryStore::defaultLibrary(&error);QVERIFY2(error.isEmpty(),qPrintable(error));
        namespace cat=io::catalog;
        const auto first=cat::previewCsv(cat::exportCsv(factory),installed,false);
        QVERIFY2(first.error.isEmpty(),qPrintable(first.error));
        const auto count=[](const auto &preview,cat::Change change){
            return std::count_if(preview.rows.begin(),preview.rows.end(),[&](const auto &r){return r.change==change;});
        };
        QCOMPARE(installed.catalogParts.size(),size_t(1998));
        QCOMPARE(count(first,cat::Change::Add),50);
        QVERIFY(count(first,cat::Change::Conflict)>=16);
        const auto upgraded=cat::apply(installed,first);
        QCOMPARE(upgraded.catalogParts.size(),size_t(2048));
        for(const auto &r:installed.catalogParts)
            QVERIFY(std::find(upgraded.catalogParts.begin(),upgraded.catalogParts.end(),r)!=upgraded.catalogParts.end());
        QCOMPARE(upgraded.connectorParts,installed.connectorParts);
        QCOMPARE(upgraded.pinParts,installed.pinParts);
        QCOMPARE(upgraded.bootParts,installed.bootParts);
        auto beforeEffective=installed,afterEffective=upgraded;
        addCatalogSelectorParts(beforeEffective);addCatalogSelectorParts(afterEffective);
        for(const auto number:{u"770680-1",u"776164-1"})
            QCOMPARE(std::count_if(afterEffective.connectorParts.begin(),afterEffective.connectorParts.end(),
                [&](const auto &housing){return housing.partNumber==number;}),1);
        QVERIFY2(libraryStore::saveUserLibrary(upgraded,&error,&installed),qPrintable(error));
        const auto reopened=libraryStore::loadUserLibrary(&error);
        QCOMPARE(reopened,upgraded);
        const auto second=cat::previewCsv(cat::exportCsv(factory),reopened,false);
        QCOMPARE(count(second,cat::Change::Add),0);
        QCOMPARE(count(second,cat::Change::Conflict),count(first,cat::Change::Conflict));
        const auto repeat=cat::apply(reopened,second);
        QCOMPARE(repeat,reopened);
        QVERIFY2(libraryStore::saveUserLibrary(repeat,&error,&reopened),qPrintable(error));
        QFile backup(libraryStore::userLibraryBackupPath());QVERIFY(backup.open(QIODevice::ReadOnly));
        QCOMPARE(backup.readAll(),original);
        QFile final(dest);QVERIFY(final.open(QIODevice::ReadOnly));const auto finalBytes=final.readAll();final.close();
        QVERIFY(raw.open(QIODevice::ReadOnly));QCOMPARE(raw.readAll(),original);
        const auto out=qEnvironmentVariable("TBH_145_EVIDENCE_DIR");
        if(!out.isEmpty()){
            QFile report(QDir(out).filePath(u"owner-upgrade-twice.txt"_s));
            QVERIFY(report.open(QIODevice::WriteOnly|QIODevice::Text));
            QTextStream stream(&report);
            stream<<"Before "<<installed.catalogParts.size()<<" / factory "<<factory.catalogParts.size()
                <<"\nFirst missing "<<count(first,cat::Change::Add)<<" / conflicting "<<count(first,cat::Change::Conflict)
                <<"\nAfter "<<reopened.catalogParts.size()<<"\nSecond missing "<<count(second,cat::Change::Add)
                <<" / conflicting "<<count(second,cat::Change::Conflict)
                <<"\nNative housings "<<installed.connectorParts.size()<<" -> "<<reopened.connectorParts.size()
                <<"\nEffective housing choices "<<beforeEffective.connectorParts.size()<<" -> "<<afterEffective.connectorParts.size()
                <<"\nNative contacts "<<installed.pinParts.size()<<" -> "<<reopened.pinParts.size()
                <<"\nEffective contacts "<<beforeEffective.pinParts.size()<<" -> "<<afterEffective.pinParts.size()
                <<"\nRepeated save identical; original native records preserved; backup matches original.\n"
                <<"Input SHA-256 "<<QCryptographicHash::hash(original,QCryptographicHash::Sha256).toHex()
                <<"\nUpgraded copy SHA-256 "<<QCryptographicHash::hash(finalBytes,QCryptographicHash::Sha256).toHex()<<"\n";
        }
        const auto output=qEnvironmentVariable("TBH_145_OWNER_UPGRADED_COPY");
        if(!output.isEmpty()){
            QFile previous(output);
            if(previous.exists()){QVERIFY(previous.open(QIODevice::ReadOnly));QCOMPARE(previous.readAll(),finalBytes);}
            else QVERIFY(QFile::copy(dest,output));
        }
        QVERIFY(configureIsolatedProfile(profile.path()));
    }

    void review148PreviousBuildUpgradeTwice()
    {
        namespace cat=io::catalog;
        const auto source=qEnvironmentVariable("TBH_148_UPGRADED_PROFILE");
        if(source.isEmpty()) QSKIP("Preserved 1.47 profile copy not supplied.");
        QFile original(source); QVERIFY(original.open(QIODevice::ReadOnly));
        const auto input=original.readAll(); original.close();
        QTemporaryDir isolated; QVERIFY(isolated.isValid()); QVERIFY(configureIsolatedProfile(isolated.path()));
        const auto destination=libraryStore::userLibraryPath();
        const auto relative=QDir(isolated.path()).relativeFilePath(QFileInfo(destination).absolutePath());
        QVERIFY(!QDir::isAbsolutePath(relative) && !relative.startsWith(u"../"));
        QVERIFY(QDir().mkpath(QFileInfo(destination).absolutePath())); QVERIFY(QFile::copy(source,destination));
        QString error;
        const auto before=libraryStore::loadUserLibrary(&error); QVERIFY2(error.isEmpty(),qPrintable(error));
        const auto factory=libraryStore::defaultLibrary(&error); QVERIFY2(error.isEmpty(),qPrintable(error));
        QCOMPARE(before.catalogParts.size(),size_t(2024));
        const auto acceptancePreview=cat::previewCsv(cat::exportCsv(factory),before,false);
        QVERIFY2(acceptancePreview.error.isEmpty(),qPrintable(acceptancePreview.error));
        const auto acceptance=cat::apply(before,acceptancePreview);
        QCOMPARE(acceptance.catalogParts.size(),size_t(2048));
        auto beforeEffective=before,afterEffective=acceptance;
        addCatalogSelectorParts(beforeEffective);addCatalogSelectorParts(afterEffective);
        const auto acceptanceOutput=qEnvironmentVariable("TBH_148_OWNER_UPGRADED_COPY");
        if(!acceptanceOutput.isEmpty()){
            const auto bytes=io::serializeLibrary(acceptance);
            const auto decoded=io::deserializeLibrary(bytes,&error); QVERIFY2(decoded,qPrintable(error));
            QCOMPARE(*decoded,acceptance);
            QFile file(acceptanceOutput);
            if(file.exists()){QVERIFY(file.open(QIODevice::ReadOnly));QCOMPARE(file.readAll(),bytes);}
            else {QVERIFY(file.open(QIODevice::WriteOnly|QIODevice::NewOnly));QCOMPARE(file.write(bytes),bytes.size());}
        }
        auto edited=before;
        auto &locked=edited.catalogParts.front();locked[u"locked"]=true;locked[u"userLabel"]=u"1.48 owner test alias"_s;
        const auto custom=locked;
        QVERIFY2(libraryStore::saveUserLibrary(edited,&error,&before),qPrintable(error));
        const auto first=cat::previewCsv(cat::exportCsv(factory),edited,false); QVERIFY2(first.error.isEmpty(),qPrintable(first.error));
        const auto count=[](const auto &p,cat::Change c){return std::count_if(p.rows.begin(),p.rows.end(),[c](const auto &r){return r.change==c;});};
        QCOMPARE(count(first,cat::Change::Add),24);
        const auto upgraded=cat::apply(edited,first); QCOMPARE(upgraded.catalogParts.size(),size_t(2048));
        for(const auto &r:edited.catalogParts) QVERIFY(std::find(upgraded.catalogParts.begin(),upgraded.catalogParts.end(),r)!=upgraded.catalogParts.end());
        QCOMPARE(upgraded.connectorParts,edited.connectorParts); QCOMPARE(upgraded.pinParts,edited.pinParts);
        QCOMPARE(upgraded.bootParts,edited.bootParts); QCOMPARE(upgraded.wireTypes,edited.wireTypes); QCOMPARE(upgraded.sleevings,edited.sleevings);
        QVERIFY2(libraryStore::saveUserLibrary(upgraded,&error,&edited),qPrintable(error));
        const auto reopened=libraryStore::loadUserLibrary(&error); QCOMPARE(reopened,upgraded);
        const auto second=cat::previewCsv(cat::exportCsv(factory),reopened,false);
        QCOMPARE(count(second,cat::Change::Add),0); QCOMPARE(count(second,cat::Change::Conflict),count(first,cat::Change::Conflict));
        QCOMPARE(cat::apply(reopened,second),reopened);
        QVERIFY2(libraryStore::saveUserLibrary(reopened,&error,&upgraded),qPrintable(error));
        QList<int> selected;
        for(const auto &r:second.rows) if(r.change==cat::Change::Conflict && r.incoming.value(u"partNumber").toString()==u"6473423-1") selected.append(r.line);
        QCOMPARE(selected.size(),1);
        const auto resolved=cat::apply(reopened,second,selected);
        const auto *header=documentedConnector(resolved,u"TE Connectivity"_s,u"6473423-1"_s);
        QVERIFY(header); QCOMPARE(header->value(u"keyCode").toString(),u"3"_s);
        QVERIFY(std::find(resolved.catalogParts.begin(),resolved.catalogParts.end(),custom)!=resolved.catalogParts.end());
        QVERIFY2(libraryStore::saveUserLibrary(resolved,&error,&reopened),qPrintable(error));
        // Restore the preceding snapshot inside this disposable profile.
        QFile backup(libraryStore::userLibraryBackupPath()); QVERIFY(backup.open(QIODevice::ReadOnly));
        const auto saved=backup.readAll(); backup.close();
        QFile active(destination); QVERIFY(active.open(QIODevice::WriteOnly|QIODevice::Truncate));
        QCOMPARE(active.write(saved),saved.size()); active.close();
        QCOMPARE(libraryStore::loadUserLibrary(&error),reopened);
        QVERIFY(original.open(QIODevice::ReadOnly)); QCOMPARE(original.readAll(),input);
        const auto output=qEnvironmentVariable("TBH_148_EVIDENCE_DIR");
        if(!output.isEmpty()){
            QFile report(QDir(output).filePath(u"owner-1.47-upgrade-twice.txt"_s)); QVERIFY(report.open(QIODevice::WriteOnly|QIODevice::Text));
            QTextStream stream(&report);
            stream<<"Before "<<before.catalogParts.size()<<"\nFirst add "<<count(first,cat::Change::Add)<<" conflict "<<count(first,cat::Change::Conflict)<<" locked "<<count(first,cat::Change::Locked)
                  <<"\nAfter "<<reopened.catalogParts.size()<<"\nSecond add "<<count(second,cat::Change::Add)<<" conflict "<<count(second,cat::Change::Conflict)
                  <<"\nNative housings "<<before.connectorParts.size()<<" -> "<<acceptance.connectorParts.size()
                  <<"\nNative contacts "<<before.pinParts.size()<<" -> "<<acceptance.pinParts.size()
                  <<"\nEffective housing choices "<<beforeEffective.connectorParts.size()<<" -> "<<afterEffective.connectorParts.size()
                  <<"\nEffective contacts "<<beforeEffective.pinParts.size()<<" -> "<<afterEffective.pinParts.size()
                  <<"\nNative records, custom alias and lock retained; selected header correction and snapshot restore verified. Original unchanged.\n";
        }
        QVERIFY(configureIsolatedProfile(profile.path()));
    }
    void review150FactoryAndUpgrade()
    {
        namespace cat = io::catalog;
        QString error;
        const auto stock = libraryStore::defaultLibrary(&error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QSet<QString> identities, relations;
        int currentReferences = 0, pairHolds = 0;
        for (const auto &part : stock.catalogParts) {
            const auto ref = catalogReference(part);
            QVERIFY(!identities.contains(ref));
            identities.insert(ref);
            const auto details = part.value(u"details").toObject();
            for (const auto &entry : details.value(u"currentRatingReferences").toArray()) {
                ++currentReferences;
                const auto rating = entry.toObject();
                QCOMPARE(rating.value(u"autoSelect"), QJsonValue(false));
                QCOMPARE(rating.value(u"installedApproved"), QJsonValue(false));
                QVERIFY(!rating.value(u"source").toString().isEmpty());
            }
            pairHolds += details.value(u"bootPairHolds").toArray().size();
            for (const auto &entry : details.value(u"hardwareRelationships").toArray()) {
                const auto relation = entry.toObject();
                const auto id = relation.value(u"id").toString();
                const auto target = relation.value(u"targetRef").toString();
                QCOMPARE(relation.value(u"accessoryRef").toString(), ref);
                QVERIFY(!id.isEmpty() && !relations.contains(id) && target != ref);
                QVERIFY(catalogPartByReference(stock, target));
                relations.insert(id);
            }
        }
        QCOMPARE(identities.size(), 2048);
        QCOMPARE(currentReferences, 783);
        QCOMPARE(pairHolds, 24);
        QCOMPARE(relations.size(), 7);
        const auto lookup = [&](const QString &number) {
            const auto it = std::find_if(stock.catalogParts.begin(), stock.catalogParts.end(), [&](const auto &record) {
                return record.value(u"partNumber").toString() == number;
            });
            return it == stock.catalogParts.end() ? QJsonObject{} : *it;
        };
        const auto tie = lookup(u"PLT4H-TL76"_s);
        QVERIFY(calc::hardwareScreen(lookup(u"151-03098"_s), tie).contains(u"exceeds"));
        QVERIFY(calc::hardwareScreen(lookup(u"151-00554"_s), tie).contains(u"2.4 mm"));
        QVERIFY(calc::hardwareScreen(lookup(u"151-01530"_s), lookup(u"151-01643"_s), {12,12,false}).contains(u"outside"));
        Pin pin;
        pin.label = u"1"_s;
        Wire wire;
        wire.gauge = {22, GaugeSystem::Awg};
        const auto nickel = lookup(u"0460-202-20141"_s);
        QVERIFY(!calc::cavityRestriction({}, nickel, pin, {&wire}, stock).isEmpty());
        QVERIFY(calc::cavityRestriction({}, lookup(u"0460-202-2031"_s), pin, {&wire}, stock).contains(u"gold"));
        wire.gauge = {20, GaugeSystem::Awg};
        QVERIFY(calc::cavityRestriction({}, nickel, pin, {&wire}, stock).isEmpty());
        Connector pmu;
        pmu.deviceMember = DeviceMembership{u"pmu"_s, u"ecumaster.pmu-24-dl"_s, 1, u"Main"_s, u"1.4"_s};
        const auto terminal = lookup(u"211CC3S2120"_s);
        wire.gauge = {16, GaugeSystem::Awg};
        QVERIFY(!calc::cavityRestriction({}, terminal, pin, {&wire}, stock, &pmu).isEmpty());
        wire.extra[u"measuredOdMm"] = 2.5;
        wire.extra[u"odMeasurementSource"] = u"Fixture"_s;
        wire.extra[u"measuredConductorAreaMm2"] = 1.5;
        QVERIFY(calc::cavityRestriction({}, terminal, pin, {&wire}, stock, &pmu).isEmpty());
        wire.extra[u"measuredConductorAreaMm2"] = 0.9;
        QVERIFY(!calc::cavityRestriction({}, terminal, pin, {&wire}, stock, &pmu).isEmpty());
        wire.extra[u"measuredConductorAreaMm2"] = 1.5;
        wire.extra[u"measuredOdMm"] = 3.01;
        QVERIFY(!calc::cavityRestriction({}, terminal, pin, {&wire}, stock, &pmu).isEmpty());
        wire.extra[u"measuredOdMm"] = 2.5;
        wire.gauge = {19, GaugeSystem::Awg};
        QVERIFY(!calc::cavityRestriction({}, terminal, pin, {&wire}, stock, &pmu).isEmpty());
        QVERIFY(!calc::cavityRestriction({}, lookup(u"605378-AL"_s), pin, {&wire}, stock).isEmpty());
        wire.gauge = {22, GaugeSystem::Awg};
        wire.extra[u"measuredOdMm"] = 1.829;
        QVERIFY(!calc::cavityRestriction({}, lookup(u"205089-1"_s), pin, {&wire}, stock).isEmpty());
        const auto housing = lookup(u"8STA61620PN"_s);
        const QJsonObject contact{{u"details"_s,QJsonObject{{u"contactSize"_s,12}}}};
        QVERIFY(!calc::cavityRestriction(housing, contact, pin, {}, stock).isEmpty());
        pin.label = u"A"_s;
        QVERIFY(calc::cavityRestriction(housing, contact, pin, {}, stock).isEmpty());
        const auto *insert = documentedConnector(stock, u"Eaton"_s, u"8STA61620PN"_s);
        QVERIFY(insert);
        const auto labels = connectorCavities(*insert).labels;
        QCOMPARE(labels.size(), 20);
        QCOMPARE(labels.at(15), u"16"_s);
        QCOMPARE(labels.at(16), u"A"_s);
        QCOMPARE(labels.constLast(), u"D"_s);

        const auto source = qEnvironmentVariable("TBH_150_148_PROFILE");
        if (source.isEmpty()) QSKIP("Preserved 1.48 profile copy not supplied.");
        QFile original(source);
        QVERIFY(original.open(QIODevice::ReadOnly));
        const auto bytes = original.readAll();
        original.close();
        QTemporaryDir isolated;
        QVERIFY(isolated.isValid());
        QVERIFY(configureIsolatedProfile(isolated.path()));
        const auto destination = libraryStore::userLibraryPath();
        QVERIFY(QDir().mkpath(QFileInfo(destination).absolutePath()));
        QVERIFY(QFile::copy(source, destination));
        const auto before = libraryStore::loadUserLibrary(&error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(before.catalogParts.size(), size_t(2040));
        const auto incoming = cat::exportCsv(stock);
        const auto preview = cat::previewCsv(incoming, before, false);
        QVERIFY2(preview.error.isEmpty(), qPrintable(preview.error));
        QCOMPARE(libraryStore::loadUserLibrary(&error), before);
        QList<int> reviewed;
        for (const auto &row : preview.rows)
            if (row.change == cat::Change::Conflict && libraryStore::factoryRecordHistory(row.existing).contains(row.existing))
                reviewed.append(row.line);
        const auto upgraded = cat::apply(before, preview, reviewed);
        QCOMPARE(upgraded.catalogParts.size(), size_t(2048));
        QCOMPARE(upgraded.connectorParts, before.connectorParts);
        QCOMPARE(upgraded.pinParts, before.pinParts);
        QCOMPARE(upgraded.bootParts, before.bootParts);
        QCOMPARE(upgraded.sleevings, before.sleevings);
        QCOMPARE(upgraded.wireTypes, before.wireTypes);
        QVERIFY2(libraryStore::saveUserLibrary(upgraded, &error, &before), qPrintable(error));
        const auto reopened = libraryStore::loadUserLibrary(&error);
        QCOMPARE(reopened, upgraded);
        for (int attempt = 0; attempt < 2; ++attempt) {
            const auto repeat = cat::previewCsv(incoming, reopened, false);
            QCOMPARE(cat::apply(reopened, repeat), reopened);
        }
        QFile backup(libraryStore::userLibraryBackupPath());
        QVERIFY(backup.open(QIODevice::ReadOnly));
        QCOMPARE(backup.readAll(), bytes);
        QVERIFY(original.open(QIODevice::ReadOnly));
        QCOMPARE(original.readAll(), bytes);
        qInfo() << "Loaded 2040, staged 8 additions and" << reviewed.size() << "safe factory replacements; repeat added zero.";
        QVERIFY(configureIsolatedProfile(profile.path()));
    }
};
QTEST_MAIN(Review145)
#include "tst_review145.moc"
