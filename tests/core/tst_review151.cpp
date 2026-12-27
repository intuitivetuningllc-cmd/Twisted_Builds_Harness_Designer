// SPDX-License-Identifier: GPL-3.0-or-later
#include "calc/Amperage.h"
#include "calc/Qualification.h"
#include "calc/PartFit.h"
#include "calc/Protection.h"
#include "model/Library.h"
#include "io/Review151.h"
#include "io/DeviceDefinition.h"
#include "io/HarnessJson.h"
#include "io/Interchange.h"
#include "io/FileFormat.h"
#include "io/TbhFile.h"
#include <QTemporaryDir>
#include <QFile>
#include <QDir>
#include <QJsonDocument>
#include <QTest>
#include <cmath>

using namespace tbh;
using namespace tbh::calc;
using namespace Qt::StringLiterals;
namespace review = tbh::io::review;

class Review151 : public QObject
{
    Q_OBJECT
    static Bias confirmed()
    {
        return {5,5.15,5600,5544,true,true};
    }

    static Connector device(const QString &id, const QString &role, const QString &instance)
    {
        for (const auto &definition : io::deviceDefinitions()) {
            if (definition.id != id) continue;
            for (const auto &port : definition.connectors) {
                if (port.role != role) continue;
                Connector c;
                c.id = instance + role;
                c.label = role;
                c.deviceMember = DeviceMembership{instance,id,definition.definitionVersion,role,
                    definition.source.revision,definition.source.url.toString(),port.functionPage,{}};
                for (const auto &p : port.pins) {
                    Pin pin;
                    pin.id = pin.label = p.label.isEmpty() ? role + QString::number(p.position) : p.label;
                    pin.baseFunction = p.baseFunction;
                    c.pins.push_back(pin);
                }
                return c;
            }
        }
        return {};
    }

    static Wire load(const QString &connector, const QString &pin, double amps)
    {
        Wire w;
        w.id = connector+pin;
        w.endA = PinRef{connector,pin};
        w.endB = FreeEndRef{w.id+u"-load"_s};
        w.extra[u"electricalLoad"] = QJsonObject{{u"runningA"_s, amps}};
        return w;
    }

private slots:
    void evidenceAndConflicts()
    {
        Library library;
        const auto original=review::sensor(u"S0002");
        auto custom=original;
        custom[u"origin"]=u"user"_s;
        custom[u"id"]=u"user-example"_s;
        custom[u"notes"]=u"Owner note"_s;
        custom[u"aliases"]=QJsonArray{u"Owner alias"_s};
        custom[u"source"]=u"Owner measurement"_s;
        custom[u"ownerMinV"]=4.8;
        custom[u"ownerMaxV"]=5.3;
        custom[u"ownerMaximumMa"]=2.0;
        QVERIFY(review::saveCustomSensor(library,custom));
        QCOMPARE(review::conflicts(library).size(),size_t(1));
        QVERIFY(review::sensor(library,u"S0002").isEmpty());
        QVERIFY(review::evidenceFields(library,u"sensors",u"S0002").empty());
        const auto conflict=review::conflicts(library).front();
        auto local=library, reference=library;
        QVERIFY(review::resolveSensor(local,conflict,review::SensorDecision::KeepLocal));
        QCOMPARE(review::sensorSearch(local,u"Owner alias"),QStringList{u"user-example"_s});
        QVERIFY(review::sensor(local,u"S0002").isEmpty());
        QVERIFY(review::evidenceFields(local,u"sensors",u"S0002").empty());
        QVERIFY(review::conflicts(local).empty());
        const auto owner=review::sensor(local,u"user-example");
        QCOMPARE(owner.value(u"notes").toString(),u"Owner note"_s);
        QVERIFY(!owner.contains(u"points"));
        QCOMPARE(sensorCurrent(owner,confirmed()).operatingMa.value(),2.);
        auto unconfirmed=confirmed();
        unconfirmed.confirmed=false;
        QVERIFY(sensorCurrent(owner,unconfirmed).blocked);
        QVERIFY(review::resolveSensor(reference,conflict,review::SensorDecision::KeepReference));
        QCOMPARE(review::sensor(reference,u"S0002"),original);
        QCOMPARE(reference.libraryExtra.value(u"legacySensorSnapshots").toArray().size(),1);
        QVERIFY(!review::resolveSensor(reference,conflict,review::SensorDecision::KeepBoth));
        QVERIFY(review::resolveSensor(library,conflict,review::SensorDecision::KeepBoth));
        QCOMPARE(review::sensor(library,u"S0002"),original);
        QVERIFY(!review::sensor(library,u"user-example").isEmpty());
        const auto serialized=io::interchange::exportLibrary(library);
        QCOMPARE(io::interchange::importLibrary(serialized,nullptr).value(),library);
        auto fields=review::evidenceFields(reference,u"sensors",u"S0002");
        QVERIFY(fields.size()>2);
        const auto initial=reference;
        auto modified=fields[1];
        modified.incoming=u"Changed"_s;
        QVERIFY(!review::acceptEvidence(reference,{fields[0],modified}));
        QCOMPARE(initial,reference);
        QVERIFY(review::acceptEvidence(reference,{fields[0]}));
        QCOMPARE(review::acceptedEvidence(reference,u"sensors",u"S0002").size(),1);
        QVERIFY(!review::acceptEvidence(reference,{fields[0]}));
        QCOMPARE(review::evidenceFields(reference,u"sensors",u"S0002").size(),fields.size()-1);
        QCOMPARE(io::deserializeLibrary(io::serializeLibrary(reference),nullptr).value(),reference);
        auto changed=reference;
        auto supplemental=changed.libraryExtra.value(u"supplement151").toObject();
        auto entry=supplemental.value(u"sensors/S0002").toObject();
        auto field=entry.value(fields[0].field).toObject();
        field[u"value"]=u"Wrong"_s;
        entry[fields[0].field]=field;
        supplemental[u"sensors/S0002"]=entry;
        changed.libraryExtra[u"supplement151"]=supplemental;
        QVERIFY(review::acceptedEvidence(changed,u"sensors",u"S0002").isEmpty());
    }

    void stagedRatingEvidence()
    {
        Library library;
        const auto ratings=review::index().value(u"ratings").toObject();
        const auto matched=std::find_if(ratings.begin(),ratings.end(),[](const auto &row) {
            return row.toObject().value(u"match").toString()==u"Matched";
        });
        QVERIFY(matched!=ratings.end());
        const auto fields=review::evidenceFields(library,u"ratings",matched.key());
        QVERIFY(!fields.empty());
        QVERIFY(review::acceptEvidence(library,{fields.front()}));
        const auto accepted=review::acceptedEvidence(library,u"ratings",matched.key());
        QCOMPARE(accepted.value(fields.front().field),fields.front().incoming);
        QCOMPARE(accepted.size(),1);
        const auto saved=io::interchange::importLibrary(io::interchange::exportLibrary(library),nullptr);
        QVERIFY(saved);
        QCOMPARE(review::acceptedEvidence(*saved,u"ratings",matched.key()),accepted);
        for (auto it=ratings.begin();it!=ratings.end();++it) {
            if (it.value().toObject().value(u"match").toString()==u"Matched") continue;
            for (const auto &row : review::evidenceFields(library,u"ratings",it.key()))
                QVERIFY(row.field!=u"limit_A" && row.field!=u"peak_A" && row.field!=u"peak_seconds");
        }
    }

    void cavityChecks()
    {
        Library library;
        Connector connector;
        connector.id = u"j"_s;
        connector.manufacturer = u"Fixture"_s;
        connector.partNumber = u"X1"_s;
        auto part = [&](const QString &type,const QString &order) {
            return QJsonObject{{u"manufacturer"_s,connector.manufacturer},{u"partNumber"_s,order},
                {u"category"_s,type==u"connector" ? u"connectors"_s : u"contacts-seals-plugs"_s},
                {u"type"_s,type},{u"verification"_s,u"source-backed"_s},
                {u"compatibleConnectors"_s,QJsonArray{connector.partNumber}}};
        };
        auto housing = part(u"connector"_s,connector.partNumber);
        housing[u"cavities"]=QJsonArray{u"1"_s,u"2"_s};
        housing[u"cavityCount"]=2;
        housing[u"seals"]=QJsonArray{u"S1"_s};
        housing[u"details"]=QJsonObject{{u"contactSizeLabels"_s,QJsonObject{{u"16"_s,QJsonArray{u"1"_s}},
            {u"20"_s,QJsonArray{u"2"_s}}}},{u"housingInsulationRangeMm"_s,QJsonArray{1.2,2.5}}};
        auto terminal=part(u"contact"_s,u"T1"_s);
        terminal[u"details"]=QJsonObject{{u"contactSize"_s,u"16"_s}};
        terminal[u"wireFrom"]=u"18 AWG"_s;
        terminal[u"wireTo"]=u"16 AWG"_s;
        terminal[u"insulationMinMm"]=1.5;
        terminal[u"insulationMaxMm"]=2.1;
        terminal[u"tooling"]=QJsonArray{QJsonObject{{u"tool"_s,u"X"_s},{u"die"_s,u"1"_s},{u"awg"_s,QJsonArray{18}}}};
        auto seal=part(u"connector-seal"_s,u"S1"_s);
        seal[u"insulationMinMm"]=1.6;
        seal[u"insulationMaxMm"]=2.0;
        library.catalogParts={housing,terminal,seal};
        Pin pin;
        pin.id=pin.label=u"1"_s;
        pin.terminalPartNumber=u"T1"_s;
        pin.sealPartNumber=u"S1"_s;
        connector.pins={pin};
        auto wire=load(connector.id,pin.id,0.1);
        wire.gauge={18,GaugeSystem::Awg};
        wire.extra[u"measuredOdMm"]=1.8;
        wire.extra[u"odMeasurementSource"]=u"Fixture"_s;
        const std::vector<const Wire *> wires{&wire};
        QCOMPARE(qualifyCavity(library,connector,pin,wires).state(),CheckState::Unknown);
        pin.extra[u"termination151"]=QJsonObject{{u"tool"_s,u"X"_s},{u"die"_s,u"1"_s},{u"inspected"_s,true},
            {u"fingerprint"_s,terminationFingerprint(connector,pin,wires)}};
        const auto accepted=qualifyCavity(library,connector,pin,wires);
        QVERIFY2(accepted.state()==CheckState::Pass,qPrintable(accepted.description()));
        // The trial socket is sized for the same cavity, but the interface must also match.
        auto keyed = library;
        auto &body = keyed.catalogParts[0];
        auto &contact = keyed.catalogParts[1];
        body[u"contacts"]=u"female"_s;
        body[u"keyCode"]=u"A"_s;
        auto shape=body.value(u"details").toObject();
        shape[u"contactGeometry"]=u"round-16"_s;
        shape[u"insertionSide"]=u"wire-entry"_s;
        body[u"details"]=shape;
        contact[u"contacts"]=u"male"_s;
        contact[u"keyCode"]=u"A"_s;
        auto profile=contact.value(u"details").toObject();
        profile[u"contactGeometry"]=u"round-16"_s;
        profile[u"insertionSide"]=u"wire-entry"_s;
        contact[u"details"]=profile;
        QCOMPARE(qualifyCavity(keyed,connector,pin,wires).state(),CheckState::Fail);
        contact[u"contacts"]=u"female"_s;
        QCOMPARE(qualifyCavity(keyed,connector,pin,wires).state(),CheckState::Pass);
        contact[u"keyCode"]=u"B"_s;
        QCOMPARE(qualifyCavity(keyed,connector,pin,wires).state(),CheckState::Fail);
        contact[u"keyCode"]=u"A"_s;
        profile[u"insertionSide"]=u"mating-face"_s;
        contact[u"details"]=profile;
        QCOMPARE(qualifyCavity(keyed,connector,pin,wires).state(),CheckState::Fail);
        profile[u"insertionSide"]=u"wire-entry"_s;
        profile[u"contactGeometry"]=u"flat-16"_s;
        contact[u"details"]=profile;
        QCOMPARE(qualifyCavity(keyed,connector,pin,wires).state(),CheckState::Fail);
        profile.remove(u"contactGeometry");
        contact[u"details"]=profile;
        QCOMPARE(qualifyCavity(keyed,connector,pin,wires).state(),CheckState::Unknown);

        // Only a valid schema 1 library can survive the native project round trip.
        for (auto &entry : keyed.catalogParts) entry[u"schemaVersion"]=1;
        body.remove(u"compatibleConnectors");
        contact.remove(u"contacts");
        contact.remove(u"keyCode");
        profile[u"contactGeometry"]=u"round-16"_s;
        profile[u"contacts"]=u"female"_s;
        profile[u"keyCode"]=u"A"_s;
        contact[u"details"]=profile;
        Harness assembly;
        connector.pins.front()=pin;
        assembly.connectors.push_back(connector);
        assembly.library=keyed;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QString error;
        const auto path=dir.filePath(u"interface.tbh"_s);
        QVERIFY2(io::writeTbhFile(path,assembly,&error),qPrintable(error));
        const auto reopened=io::readTbhFile(path,&error);
        QVERIFY2(reopened.has_value(),qPrintable(error));
        const auto &saved=reopened->connectors.front();
        QCOMPARE(qualifyCavity(reopened->library,saved,saved.pins.front(),wires).state(),CheckState::Pass);
        for (const auto &change : {std::pair{u"contacts"_s,u"male"_s},std::pair{u"keyCode"_s,u"B"_s}}) {
            auto wrong=reopened->library;
            auto details=profile;
            details[change.first]=change.second;
            wrong.catalogParts[1][u"details"]=details;
            QCOMPARE(qualifyCavity(wrong,saved,saved.pins.front(),wires).state(),CheckState::Fail);
        }
        profile.remove(u"contacts");
        keyed.catalogParts[1][u"details"]=profile;
        QCOMPARE(qualifyCavity(keyed,connector,pin,wires).state(),CheckState::Unknown);
        wire.extra[u"measuredOdMm"]=2.01;
        const auto outside=qualifyCavity(library,connector,pin,wires);
        QCOMPARE(outside.state(),CheckState::Fail);
        QVERIFY(outside.description().contains(u"S1"));
        QVERIFY(outside.description().contains(u"changed termination"));
        wire.extra[u"measuredOdMm"]=1.8;
        pin.label=u"2"_s;
        QCOMPARE(qualifyCavity(library,connector,pin,wires).state(),CheckState::Fail);
        pin.label=u"1"_s;
        pin.isCavityPlug=true;
        QCOMPARE(qualifyCavity(library,connector,pin,wires).state(),CheckState::Fail);
        pin.isCavityPlug=false;
        pin.extra[u"termination151"]=QJsonObject{{u"tool"_s,u"X"_s},{u"die"_s,u"wrong"_s}};
        QCOMPARE(qualifyCavity(library,connector,pin,wires).state(),CheckState::Fail);
        pin.extra={};
        wire.extra[u"measuredConductorAreaMm2"]=0.3;
        library.catalogParts[1][u"details"]=QJsonObject{{u"contactSize"_s,u"16"_s},{u"contactApplicationBands"_s,
            QJsonArray{QJsonObject{{u"conductorAreaMm2"_s,0.3},{u"insulationMinMm"_s,1.4},
                {u"insulationMaxMm"_s,1.7},{u"minInclusive"_s,true},{u"maxInclusive"_s,true}}}}};
        QCOMPARE(qualifyCavity(library,connector,pin,wires).state(),CheckState::Fail);
    }

    void installation()
    {
        const QJsonObject housing{{u"manufacturer"_s,u"Fixture"_s},{u"partNumber"_s,u"X"_s},
            {u"type"_s,u"connector"_s},{u"category"_s,u"connectors"_s}};
        QJsonObject boot{{u"verification"_s,u"source-backed"_s},{u"bootKind"_s,u"straight"_s},
            {u"serviceMinC"_s,-40},{u"serviceMaxC"_s,125},
            {u"sources"_s,QJsonArray{QJsonObject{{u"authority"_s,u"manufacturer"_s},{u"kind"_s,u"drawing"_s},
                 {u"url"_s,u"https://example.invalid/drawing"_s},{u"locator"_s,u"Sheet 1"_s}}}},
            {u"openings"_s,QJsonArray{
                QJsonObject{{u"label"_s,u"H"_s},{u"axis"_s,u"diameter"_s},{u"expandedIdMm"_s,15},{u"recoveredIdMm"_s,6}},
                QJsonObject{{u"label"_s,u"J"_s},{u"axis"_s,u"diameter"_s},{u"expandedIdMm"_s,10},{u"recoveredIdMm"_s,3}}}}};
        QJsonObject drawing{{u"housingRef"_s,catalogReference(housing)},{u"sourceIndex"_s,0},
            {u"profile"_s,u"round-shrink"_s},{u"assemblySequence"_s,u"Before termination"_s},{u"orientationDeg"_s,0},
            {u"processConditions"_s,u"Fixture"_s},{u"processVerified"_s,true},{u"adhesiveVerified"_s,true},
            {u"retentionVerified"_s,true},{u"clearanceVerified"_s,true},{u"clockingVerified"_s,true},
            {u"installationTemperatureC"_s,100},{u"installationMinC"_s,90},{u"installationMaxC"_s,110},
            {u"operatingMinC"_s,-10},{u"operatingMaxC"_s,90},{u"bendRadiusMm"_s,16},{u"minimumBendRadiusMm"_s,15},
            {u"seatMinMm"_s,8},{u"seatMaxMm"_s,9},{u"allowedSeatMinMm"_s,7},{u"allowedSeatMaxMm"_s,10},
            {u"engagementMinMm"_s,6},{u"requiredEngagementMm"_s,6},{u"passOverMaxMm"_s,12},
            {u"suppliedMinMm"_s,15},{u"entryLossMm"_s,1},
            {u"outlets"_s,QJsonArray{QJsonObject{{u"label"_s,u"J"_s},{u"substrateMinMm"_s,4},{u"substrateMaxMm"_s,7}}}},
            {u"outletRoutes"_s,QJsonObject{{u"J"_s,QJsonObject{{u"passOverMaxMm"_s,6},{u"entryLossMm"_s,0}}}}}};
        std::vector<BootOutlet> outlets{{u"branch"_s,u"J"_s,{5.,6.,false},{}}};
        const auto classify = [&] {
            boot[u"details"]=QJsonObject{{u"installedFit"_s,QJsonArray{drawing}}};
            return classifyConnectorBoot(housing,nullptr,boot,outlets,10,true);
        };
        QCOMPARE(qualifyInstallation(boot,drawing,outlets,10).state(),CheckState::Pass);
        QCOMPARE(classify().state,ConnectorBootCandidateState::Recommended);
        drawing.remove(u"clockingVerified");
        drawing[u"bendRadiusMm"]=14;
        drawing[u"entryLossMm"]=1.8;
        drawing[u"operatingMaxC"]=126;
        const auto failed=qualifyInstallation(boot,drawing,outlets,10);
        QCOMPARE(failed.state(),CheckState::Fail);
        QCOMPARE(failed.failed.size(),3);
        QVERIFY(failed.pending.contains(u"clocking"_s));
        QCOMPARE(classify().state,ConnectorBootCandidateState::Incompatible);
        drawing[u"bendRadiusMm"]=16;
        drawing[u"operatingMaxC"]=90;
        drawing[u"entryLossMm"]=1;
        QVERIFY(classify().state!=ConnectorBootCandidateState::Recommended);
        drawing[u"clockingVerified"]=true;
        outlets.front().diameter.estimated=true;
        QCOMPARE(qualifyInstallation(boot,drawing,outlets,10).state(),CheckState::Unknown);
        outlets.front().diameter.estimated=false;
        outlets.front().diameter.minimumMm=4;
        QCOMPARE(qualifyInstallation(boot,drawing,outlets,10).state(),CheckState::Warning);
        outlets.front().diameter.minimumMm=3.999;
        QCOMPARE(qualifyInstallation(boot,drawing,outlets,10).state(),CheckState::Fail);
        drawing[u"retentionVerified"]=false;
        drawing.remove(u"entryLossMm");
        const auto incomplete=qualifyInstallation(boot,drawing,outlets,10);
        QVERIFY(incomplete.failed.contains(u"retention"_s));
        QVERIFY(incomplete.pending.contains(u"H diameter passage"_s));
        QCOMPARE(bootRecoveryMargin(4.3,3.3),RecoveryMargin::Warning);
        QCOMPARE(bootRecoveryMargin(5.3,3.3),RecoveryMargin::Normal);
    }

    void interchange()
    {
        using namespace io::interchange;
        Harness project;
        project.createdAt = QDateTime::currentDateTimeUtc();
        project.info.name = u"Ünicode 001"_s;
        project.extra[u"ownerData"] = u"Preserve"_s;
        project.library.libraryExtra[u"custom"] = QJsonArray{1,2,3};
        project.otherEntries[u"data/extension.bin"_s] = QByteArray("A\0B",3);
        QString error;
        auto invalid = project;
        invalid.otherEntries[u"../outside"_s] = "unsafe";
        QVERIFY(exportProject(invalid).isEmpty());
        invalid = project;
        invalid.otherEntries[u"wires.json"_s] = "collision";
        QVERIFY(exportProject(invalid).isEmpty());
        const auto data = exportProject(project);
        auto document = QJsonDocument::fromJson(data).object();
        QCOMPARE(document.value(u"schemaVersion").toInt(),3);
        const auto restored = importProject(data,&error);
        QVERIFY2(restored,qPrintable(error));
        QCOMPARE(exportProject(*restored),data);
        QCOMPARE(restored->library,project.library);
        QCOMPARE(restored->otherEntries,project.otherEntries);
        const auto library = exportLibrary(project.library);
        QCOMPARE(importLibrary(library,&error).value(),project.library);
        QVERIFY(!importLibrary(data,&error));
        QVERIFY(!importProject(library,&error));
        document[u"schemaVersion"] = 7;
        QVERIFY(!importProject(QJsonDocument(document).toJson(),&error));
        document[u"schemaVersion"] = 3;
        document[u"extensions"] = QJsonObject{{u"../outside"_s,u"YWJj"_s}};
        QVERIFY(!importProject(QJsonDocument(document).toJson(),&error));
        document[u"extensions"] = QJsonObject{};
        document[u"project"] = QJsonObject{};
        QVERIFY(!importProject(QJsonDocument(document).toJson(),&error));
        QVERIFY(!importProject(QByteArray("{\"schemaVersion\":3,\"schemaVersion\":3}"),&error));
        QTemporaryDir place;
        QVERIFY(place.isValid());
        const auto file = place.filePath(u"copy.tbh"_s);
        QVERIFY(io::writeTbhFile(file,*restored,&error));
        QFile native(file);
        QVERIFY(native.open(QIODevice::ReadOnly));
        const auto entries = io::readZip(native.readAll(),&error);
        QVERIFY(entries);
        QCOMPARE(QJsonDocument::fromJson(entries->at(u"manifest.json"_s)).object().value(u"schemaVersion").toInt(),7);
    }

    void inventory()
    {
        const auto &data = review::index();
        QCOMPARE(data.value(u"connectors").toObject().size(),493);
        QCOMPARE(data.value(u"boots").toObject().size(),165);
        QCOMPARE(data.value(u"supplier").toObject().size(),2839);
        const auto sensors = data.value(u"sensors").toObject();
        QCOMPARE(sensors.size(),271);
        int held = 0, pins = 0, oxygen = 0, samples = 0, audit = 0, bands = 0, estimates = 0;
        for (const auto &item : sensors) {
            const auto sensor = item.toObject();
            held += sensor.value(u"status").toString() == u"hold";
            oxygen += sensor.contains(u"oxygen_type");
            pins += int(sensor.value(u"SensorTerminals").toArray().size());
            samples += int(sensor.value(u"points").toArray().size());
            audit += int(sensor.value(u"auditPoints").toArray().size());
            bands += int(sensor.value(u"SensorCheckpointBands").toArray().size());
            estimates += int(sensor.value(u"SensorEstimates").toArray().size());
        }
        QCOMPARE(held,33);
        QCOMPARE(oxygen,5);
        QCOMPARE(pins,615);
        QCOMPARE(samples+audit,3117);
        QCOMPARE(bands,73);
        QCOMPARE(estimates,221);
        QCOMPARE(review::sensorSearch(u"0 280 130 039").first(),u"S0002"_s);
        QCOMPARE(review::sensorSearch(u"LDM 153299").first(),u"S0030"_s);
        QCOMPARE(review::sensorSearch(u"1307535").first(),u"S0208"_s);
        QCOMPARE(review::sensorSearch(u"2910002943700").first(),u"S0247"_s);
        QVERIFY(!review::sensorSearch(u"320.026").isEmpty());
        QVERIFY(review::sensor(u"S0258").value(u"points").toArray().isEmpty());
        QVERIFY(review::sensor(u"S0262").value(u"points").toArray().isEmpty());
    }

    void dividerAndTps()
    {
        QVERIFY(!divider(5,0,10));
        QVERIFY(!divider(5,1000,-1));
        QVERIFY(std::abs(divider(5,1000,2500)->currentMa-1.42857142857)<1e-9);
        QVERIFY(std::abs(divider(5,1000,100)->currentMa-4.54545454545)<1e-9);
        auto bias = confirmed();
        bias.pullup = bias.minimumPullup = 1000;
        const auto bosch = sensorCurrent(review::sensor(u"S0002"),bias,{{0,1},{130,3}});
        QVERIFY(bosch.excitationExceeded);
        QVERIFY(bosch.averageMa && *bosch.averageMa > 3);
        QVERIFY(std::abs(*bosch.highestSampleMa-5000.0/1089)<1e-8);
        const auto ldm = sensorCurrent(review::sensor(u"S0030"),bias,{{0,1},{130,3}});
        QVERIFY(ldm.samples[0]>ldm.samples[1]);
        QVERIFY(!ldm.averageMa);
        QVERIFY(coincidentMaximum({bosch,ldm}) < independentMaximum({bosch,ldm}));
        QVERIFY(sensorCurrent(review::sensor(u"S0030"),bias,{{-10,1}}).blocked);
        QVERIFY(sensorCurrent(review::sensor(u"S0002"),bias,{{100,0}}).blocked);
        QVERIFY(sensorCurrent(review::sensor(u"S0002"),bias,{{300,2}}).blocked);
        QVERIFY(tpsCurrent(5,5.15,5000,4000,true,true,true).blocked);
        QCOMPARE(tpsCurrent(5,5.15,5000,4000,false,true,true).operatingMa.value(),1.2875);
        QVERIFY(!tpsCurrent(5,5.15,5000,0,false,true,true).operatingMa);
    }

    void missingSeparateHallBias()
    {
        const auto hall = review::sensor(u"S0070");
        Bias bias{12,12,2400,2400,true,true,false,false,true,true,true,0,0};
        // A missing independent rail has no known voltage. The 12 V supply cannot fill it.
        const auto missing = sensorCurrent(hall,bias);
        QVERIFY(missing.blocked);
        QVERIFY(!missing.pullupMa);
        for (const auto [nominal, maximum] : std::initializer_list<std::pair<double,double>>{
                 {0,5},{5,0},{-1,5},{5,-1},{6,5},{5,25},{4,5},{NAN,5},{5,INFINITY}}) {
            bias.externalVoltage = nominal;
            bias.externalMaximumVoltage = maximum;
            const auto invalid = sensorCurrent(hall,bias);
            QVERIFY(invalid.blocked);
            QVERIFY(!invalid.pullupMa);
        }
        bias.externalVoltage = bias.externalMaximumVoltage = 5;
        bias.pullup = bias.minimumPullup = 1000;
        const auto separate = sensorCurrent(hall,bias);
        // 5 V / 1 kΩ = 5 mA on the pull-up rail. Cherry operates at up to 6 mA.
        QCOMPARE(separate.operatingMa.value(),6.);
        QCOMPARE(separate.pullupMa.value(),5.);
        bias.minimumPullup = 200;
        QVERIFY(sensorCurrent(hall,bias).blocked);
        bias.minimumPullup = 0;
        QVERIFY(sensorCurrent(hall,bias).blocked);
        bias.minimumPullup = 1000;
        bias.separateBias = false;
        bias.voltage = bias.maximumVoltage = 5;
        QCOMPARE(sensorCurrent(hall,bias).operatingMa.value(),11.);
        bias.voltage = bias.maximumVoltage = 12;
        bias.pullup = bias.minimumPullup = 2400;
        QCOMPARE(sensorCurrent(hall,bias).operatingMa.value(),11.);
    }

    void passiveTravel()
    {
        TpsTrack track{5,5,5000,5000,10,90,false,true,true};
        // 5 V times 10% and 90% gives 0.5 V and 4.5 V. 5 V / 5 kΩ = 1 mA.
        auto reading = tpsReading(track);
        QCOMPARE(reading.startV.value(),0.5);
        QCOMPARE(reading.endV.value(),4.5);
        QCOMPARE(reading.current.operatingMa.value(),1.);
        track.startPercent = 90;
        track.endPercent = 10;
        track.resistance = track.minimumResistance = 2500;
        reading = tpsReading(track);
        QCOMPARE(reading.startV.value(),4.5);
        QCOMPARE(reading.endV.value(),0.5);
        QCOMPARE(reading.current.operatingMa.value(),2.);
        track.resistance = 0;
        reading = tpsReading(track);
        QVERIFY(reading.current.blocked);
        QVERIFY(!reading.current.operatingMa);
        QCOMPARE(reading.startV.value(),4.5);
        track.resistance = 5000;
        track.endPercent = -1;
        QVERIFY(tpsReading(track).current.blocked);
        track.endPercent = 101;
        QVERIFY(tpsReading(track).current.blocked);
        track.endPercent = NAN;
        QVERIFY(tpsReading(track).current.blocked);
        track.endPercent = 10;
        track.active = true;
        QVERIFY(!tpsReading(track).startV);
        track.active = false;
        track.unloaded = false;
        QVERIFY(tpsReading(track).current.blocked);
        track.unloaded = true;
        track.independent = false;
        QVERIFY(tpsReading(track).current.blocked);
    }

    void customRevision()
    {
        Library library;
        const auto id = u"user-qa1"_s;
        QJsonObject owner{{u"id"_s,id},{u"brand"_s,u"QA"_s},{u"part"_s,u"Custom001"_s},
            {u"source"_s,u"QA fixture"_s},{u"ownerMinV"_s,4.5},{u"ownerMaxV"_s,5.5},{u"ownerMaximumMa"_s,2}};
        QVERIFY(review::saveCustomSensor(library,owner));
        Harness project;
        Connector source, sensor;
        source.id = u"feed"_s;
        sensor.id = u"J2"_s;
        Pin pin;
        pin.id = pin.label = u"1"_s;
        sensor.pins.push_back(pin);
        pin.extra[u"supply151"]=QJsonObject{{u"voltageV"_s,5},{u"limitA"_s,0.003},
            {u"reference"_s,u"Fixture"_s},{u"confirmed"_s,true}};
        source.pins.push_back(pin);
        project.connectors = {source,sensor};
        auto wire = load(source.id,pin.id,0);
        wire.endB = PinRef{sensor.id,pin.id};
        wire.extra = {};
        project.wires = {wire};
        auto &saved = project.connectors.back();
        QJsonObject config{{u"id"_s,id},{u"brand"_s,u"QA"_s},{u"part"_s,u"Custom001"_s},
            {u"localRecord"_s,review::sensor(library,id)},{u"feed"_s,u"red"_s},
            {u"mapping"_s,QJsonObject{{u"red"_s,u"1"_s}}},
            {u"bias"_s,QJsonObject{{u"voltage"_s,5},{u"maximumVoltage"_s,5},{u"confirmed"_s,true}}},
            {u"circuit"_s,QString::fromLatin1(circuitFingerprint(project,sensor.id))}};
        saved.extra[u"sensor151"] = config;
        QVERIFY(sensorConfigurationCurrent(project,saved,&library));
        QCOMPARE(traceRails(project,&library).front().sustainedMa,2.);
        const auto original = library;
        const auto prior = library.libraryExtra.value(u"sensorRecords").toArray().first().toObject();
        owner[u"source"] = u"QA changed source"_s;
        owner[u"ownerMaximumMa"] = 4;
        QVERIFY(review::saveCustomSensor(library,owner,prior));
        QVERIFY(!sensorConfigurationCurrent(project,saved,&library));
        const auto stale = traceRails(project,&library).front();
        QCOMPARE(stale.unknownSustained,1);
        QVERIFY(railSummary(stale).contains(u"Remaining capacity unknown"));
        QVERIFY(!sensorConfigurationCurrent(project,saved));
        QVERIFY(sensorConfigurationCurrent(project,saved,&original));
        auto missing = library;
        missing.libraryExtra.remove(u"sensorRecords");
        QVERIFY(!sensorConfigurationCurrent(project,saved,&missing));
        config[u"reviewedOverride"] = sensorRevision(review::sensor(library,id));
        saved.extra[u"sensor151"] = config;
        QCOMPARE(traceRails(project,&library).front().sustainedMa,2.);
        config.remove(u"reviewedOverride");
        config[u"localRecord"] = review::sensor(library,id);
        saved.extra[u"sensor151"] = config;
        const auto revised = traceRails(project,&library).front();
        // 4 mA confirmed against a 3 mA limit gives a 1 mA overload.
        QCOMPARE(revised.sustainedMa,4.);
        QVERIFY(revised.overload);
        QVERIFY(railSummary(revised).contains(u"1 mA over"));
        const auto next = library.libraryExtra.value(u"sensorRecords").toArray().first().toObject();
        owner[u"source"] = u"Another source"_s;
        QVERIFY(review::saveCustomSensor(library,owner,next));
        QVERIFY(!sensorConfigurationCurrent(project,saved,&library));
        QVERIFY(!sensorConfigurationCurrent(project,saved,&original));
    }

    void budgets()
    {
        int active = 0, dividerCount = 0, blockedCount = 0, heldPassive = 0, upper = 0;
        const auto directory = qEnvironmentVariable("TBH_151_SCREENSHOTS");
        QFile report(QDir(directory).filePath(u"Native-Budgets.csv"_s));
        if (!directory.isEmpty()) {
            QVERIFY(report.open(QIODevice::WriteOnly));
            report.write("id,brand,part,status,mode,voltage,maximumVoltage,pullup,minimumPullup,operating_mA,average_mA,startup_mA,blocked\n");
        }
        const auto capture = [&](const QJsonObject &record,const Bias &bias,const SensorCurrent &value) {
            if (!report.isOpen()) return;
            const auto number = [](std::optional<double> n) {return n ? QString::number(*n,'g',12) : QString();};
            const QStringList fields{record.value(u"id").toString(),record.value(u"brand").toString(),
                record.value(u"part").toString(),record.value(u"status").toString(),record.value(u"budgetMode").toString(),
                number(bias.voltage),number(bias.maximumVoltage),number(bias.pullup),number(bias.minimumPullup),
                number(value.operatingMa),number(value.averageMa),number(value.startupMa),value.blocked ? u"yes"_s : u"no"_s};
            report.write(fields.join(u',').toUtf8()+'\n');
        };
        const auto sensors = review::index().value(u"sensors").toObject();
        for (auto it=sensors.begin();it!=sensors.end();++it) {
            const auto record = it.value().toObject();
            auto bias = confirmed();
            if (record.contains(u"budget_upper_mA")) {
                bias.voltage = bias.maximumVoltage = record.value(u"supplyMin").toDouble();
                const auto good = sensorCurrent(record,bias);
                QVERIFY2(good.operatingMa,qPrintable(it.key()));
                QCOMPARE(*good.operatingMa,record.value(u"budget_upper_mA").toString().toDouble());
                QVERIFY(!good.averageMa && !good.startupMa);
                bias.maximumVoltage = record.value(u"supplyMax").toDouble()+0.01;
                QVERIFY(sensorCurrent(record,bias).blocked);
                ++upper;
            }
            const auto mode = record.value(u"budgetMode").toString();
            if (mode == u"divider") {
                bias = confirmed();
                if (record.value(u"curve_kind").toString() == u"model") {
                    bias.pullup = 2000;
                    bias.minimumPullup = 1980;
                }
                const auto result = sensorCurrent(record,bias,{},true);
                QVERIFY2(result.operatingMa,qPrintable(it.key()));
                QCOMPARE(*result.operatingMa,1000*bias.maximumVoltage/bias.minimumPullup);
                if (record.value(u"status").toString() == u"hold") {
                    QVERIFY(!result.averageMa);
                    ++heldPassive;
                }
                bias.shared = true;
                QVERIFY(sensorCurrent(record,bias).blocked);
                bias.shared = false;
                capture(record,bias,result);
                ++dividerCount;
            } else if (mode == u"active") {
                QVERIFY(sensorCurrent(record,confirmed()).blocked);
                bias.voltage = bias.maximumVoltage = 12;
                QCOMPARE(sensorCurrent(record,bias).operatingMa.value(),10.);
                capture(record,bias,sensorCurrent(record,bias));
                ++active;
            } else if (mode == u"blocked") {
                QVERIFY(sensorCurrent(record,confirmed()).blocked);
                capture(record,confirmed(),sensorCurrent(record,confirmed()));
                ++blockedCount;
            }
        }
        QCOMPARE(active,44);
        QCOMPARE(dividerCount,100);
        QCOMPARE(blockedCount,8);
        QCOMPARE(heldPassive,25);
        QCOMPARE(upper,105);
        QVERIFY(sensorCurrent(review::sensor(u"S0093"),confirmed()).blocked);
        auto bias=confirmed();
        bias.voltage=bias.maximumVoltage=12;
        QCOMPARE(sensorCurrent(review::sensor(u"S0093"),bias).operatingMa.value(),10.);
        bias=confirmed();
        bias.cherry=true;
        bias.externalPullup=true;
        bias.pullup=1000;
        bias.minimumPullup=990;
        const auto hall=sensorCurrent(review::sensor(u"S0070"),bias);
        QVERIFY(std::abs(*hall.operatingMa-11.2020202)<1e-6);
        QVERIFY(!hall.averageMa && !hall.startupMa);
        bias.separateBias=true;
        // Independent supply must have explicit bounds, even when nominally equal to the main supply.
        QVERIFY(sensorCurrent(review::sensor(u"S0070"),bias).blocked);
        bias.externalVoltage=5;
        bias.externalMaximumVoltage=5.15;
        QCOMPARE(sensorCurrent(review::sensor(u"S0070"),bias).operatingMa.value(),6.);
        bias.voltage = bias.maximumVoltage = 12;
        QCOMPARE(sensorCurrent(review::sensor(u"S0070"),bias).operatingMa.value(),6.);
        bias.separateBias = false;
        QVERIFY(std::abs(*sensorCurrent(review::sensor(u"S0070"),bias).operatingMa - 18.12121212) < 1e-6);
        bias.confirmed = false;
        QVERIFY(sensorCurrent(review::sensor(u"S0070"),bias).blocked);
        bias.confirmed = true;
        bias.minimumPullup=1;
        QVERIFY(sensorCurrent(review::sensor(u"S0070"),bias).blocked);
        bias.minimumPullup=0;
        QVERIFY(sensorCurrent(review::sensor(u"S0070"),bias).blocked);
        bias=confirmed();
        bias.voltage=4.5;
        bias.cherry=true;
        QVERIFY(sensorCurrent(review::sensor(u"S0070"),bias).blocked);
    }

    void referenceCurrents()
    {
        const auto folder = qEnvironmentVariable("TBH_151_FIXTURES");
        if (folder.isEmpty()) QSKIP("Private reference tables unavailable");
        const auto output = qEnvironmentVariable("TBH_151_SCREENSHOTS");
        QFile report(QDir(output).filePath(u"Native-Current-Checks.csv"_s));
        if (!output.isEmpty()) {
            QVERIFY(report.open(QIODevice::WriteOnly));
            report.write("table,id,part,temperature,metric,expected,actual,delta\n");
        }
        int checked = 0;
        const auto expected = [&](const QString &name, const QStringList &row, const QString &metric,
                                  double observed, double reference) {
            const auto delta = std::abs(observed-reference);
            QVERIFY2(delta < 0.000000011, qPrintable(name+u" "_s+row.join(u' ')+u" "_s+QString::number(observed,'g',15)));
            if (report.isOpen()) {
                const auto id = name == u"SensorRed" ? QString() : row[0];
                const auto part = name == u"SensorInternalModel" || name == u"SensorRed" ? QString() : row[1];
                const auto temp = name == u"SensorVDOCurrent" ? row[4] : name == u"SensorInternalModel" ? row[1]
                    : name == u"SensorHall" || name == u"SensorRed" ? QString() : row[2];
                const QStringList fields{name,id,part,temp,metric,QString::number(reference,'g',15),
                    QString::number(observed,'g',15),QString::number(delta,'g',15)};
                report.write(fields.join(u',').toUtf8()+'\n');
            }
            ++checked;
        };
        const auto table = [&](const QString &name, int count, auto verify) {
            QFile file(folder+u"/data/"_s+name+u".csv"_s);
            QVERIFY(file.open(QIODevice::ReadOnly));
            file.readLine();
            int lines = 0;
            while (!file.atEnd()) {
                const auto row = QString::fromUtf8(file.readLine()).trimmed().split(u',');
                verify(name,row);
                ++lines;
            }
            QCOMPARE(lines,count);
        };
        table(u"SensorChecks"_s,3114,[&](const auto &name,const QStringList &row) {
            const auto value = divider(row[4].toDouble(),row[5].toDouble(),row[3].toDouble());
            QVERIFY(value);
            expected(name,row,u"mA"_s,value->currentMa,row[6].toDouble());
            expected(name,row,u"V"_s,value->nodeV,row[7].toDouble());
            expected(name,row,u"mW"_s,value->sensorMw,row[8].toDouble());
        });
        table(u"SensorVDOCurrent"_s,2677,[&](const auto &name,const QStringList &row) {
            const auto ohm = row[5].toDouble(), tolerance = row[6].toDouble();
            const auto points = review::sensor(row[0]).value(u"points").toArray();
            const auto it = std::find_if(points.begin(),points.end(),[&](const auto &v) {
                return v.toObject().value(u"c").toDouble() == row[4].toDouble();
            });
            QVERIFY(it != points.end());
            QCOMPARE(it->toObject().value(u"ohm").toDouble(),ohm);
            QCOMPARE(it->toObject().value(u"toleranceOhm").toDouble(),tolerance);
            expected(name,row,u"min mA"_s,divider(5,5600,ohm+tolerance)->currentMa,row[9].toDouble());
            expected(name,row,u"max mA"_s,divider(5,5600,ohm-tolerance)->currentMa,row[10].toDouble());
        });
        table(u"SensorCheckpointBands"_s,73,[&](const auto &name,const QStringList &row) {
            expected(name,row,u"min mA"_s,divider(5,5600,row[4].toDouble())->currentMa,row[5].toDouble());
            expected(name,row,u"max mA"_s,divider(5,5600,row[3].toDouble())->currentMa,row[6].toDouble());
        });
        table(u"SensorSamples"_s,178,[&](const auto &name,const QStringList &row) {
            const double ohm = row[3].toDouble(), delta = ohm*row[4].toDouble()/100;
            const auto value = divider(5,5600,ohm);
            QVERIFY(value);
            expected(name,row,u"nominal mA"_s,value->currentMa,row[6].toDouble());
            if (!row[4].isEmpty()) {
                expected(name,row,u"min mA"_s,divider(5,5600,ohm+delta)->currentMa,row[7].toDouble());
                expected(name,row,u"max mA"_s,divider(5,5600,ohm-delta)->currentMa,row[8].toDouble());
            }
        });
        table(u"SensorInternalModel"_s,18,[&](const auto &name,const QStringList &row) {
            const auto value = divider(5,2000,row[2].toDouble());
            QVERIFY(value);
            expected(name,row,u"internal mA"_s,value->currentMa,row[3].toDouble());
            expected(name,row,u"internal V"_s,value->nodeV,row[4].toDouble());
            expected(name,row,u"internal mW"_s,value->sensorMw,row[5].toDouble());
        });
        table(u"SensorRed"_s,5,[&](const auto &name,const QStringList &row) {
            expected(name,row,u"pull-up mA"_s,divider(row[0].toDouble(),row[1].toDouble(),0)->currentMa,row[2].toDouble());
        });
        table(u"SensorHall"_s,5,[&](const auto &name,const QStringList &row) {
            auto bias = confirmed();
            bias.voltage = bias.maximumVoltage = row[3].toDouble();
            bias.pullup = bias.minimumPullup = row[4].toDouble();
            bias.externalPullup = bias.cherry = true;
            const auto value = sensorCurrent(review::sensor(row[0]),bias);
            QVERIFY(value.operatingMa && value.pullupMa);
            expected(name,row,u"pull-up mA"_s,*value.pullupMa,row[5].toDouble());
            expected(name,row,u"same rail mA"_s,*value.operatingMa,row[6].toDouble());
        });
        qInfo() << "Native numeric checks" << checked;
    }

    void retirement()
    {
        Library library;
        QJsonArray records;
        const auto folder = qEnvironmentVariable("TBH_151_FIXTURES");
        if (folder.isEmpty()) QSKIP("Private handoff fixtures not supplied");
        QFile file(folder+u"/RetiredVDO.csv"_s);
        QVERIFY(file.open(QIODevice::ReadOnly));
        file.readLine();
        while (!file.atEnd()) {
            const auto fields = QString::fromUtf8(file.readLine()).trimmed().split(u',');
            QVERIFY(review::retired(fields[0],fields[1],fields[2]));
            QVERIFY(review::sensor(fields[0]).isEmpty());
            QVERIFY(review::sensorSearch(fields[2]).isEmpty());
            records.append(QJsonObject{{u"origin"_s,u"bundled"_s},{u"id"_s,fields[0]}, {u"brand"_s,fields[1]}, {u"part"_s,fields[2]}});
        }
        QCOMPARE(records.size(),19);
        auto custom = records.first().toObject();
        custom[u"origin"] = u"user"_s;
        records.append(custom);
        auto conflict = records.first().toObject();
        conflict[u"part"] = u"A different order"_s;
        records.append(conflict);
        library.libraryExtra[u"sensorRecords"] = records;
        review::migrateSensorRecords(library);
        QCOMPARE(library.libraryExtra.value(u"sensorRecords").toArray().size(),2);
        QCOMPARE(library.libraryExtra.value(u"legacySensorSnapshots").toArray().size(),19);
        const auto snapshot = library;
        review::migrateSensorRecords(library);
        QCOMPARE(library,snapshot);
        QVERIFY(!review::sensorConflicts(library).isEmpty());
        QCOMPARE(io::deserializeLibrary(io::serializeLibrary(library),nullptr).value(),library);
    }

    void loggedAlignment()
    {
        SensorCurrent first, second;
        first.samples={1.,9.};
        first.dwellSeconds={3.,2.};
        first.highestSampleMa=9.;
        second.samples={7.,2.,1.};
        second.dwellSeconds={1.,2.,2.};
        second.highestSampleMa=7.;
        QCOMPARE(coincidentMaximum({first,second}).value(),10.);
        QCOMPARE(independentMaximum({first,second}).value(),16.);
        second.dwellSeconds.back()=3.;
        QVERIFY(!coincidentMaximum({first,second}));
        second.dwellSeconds.back()=0.;
        QVERIFY(!coincidentMaximum({first,second}));
        auto probe=review::sensor(u"S0057");
        probe[u"maximumPowerMw"]=0.0001;
        const auto result=sensorCurrent(probe,confirmed(),{{25.,1.}});
        QVERIFY(result.worstPowerMw && *result.worstPowerMw>*result.powerMw);
        QVERIFY(result.notes.join(u' ').contains(u"dissipation"));
    }

    void oxygenAndMateChecks()
    {
        Harness harness;
        Connector connector;
        connector.id=u"O2"_s;
        const auto order=review::sensorSearch(u"0 258 006 065").first();
        const auto sensor=review::sensor(order);
        QVERIFY(sensor.contains(u"oxygen_type"));
        auto config=QJsonObject{{u"id"_s,order},{u"part"_s,sensor.value(u"part")},{u"brand"_s,sensor.value(u"brand")},
            {u"interface"_s,u"calibrated"_s},{u"lengthMm"_s,600}};
        connector.extra[u"sensor151"]=config;
        QCOMPARE(sensorInterface(harness,{},connector).state(),CheckState::Unknown);
        config[u"lengthMm"]=950;
        connector.extra[u"sensor151"]=config;
        QCOMPARE(sensorInterface(harness,{},connector).state(),CheckState::Fail);
        config[u"interface"]=u"leads"_s;
        config[u"lengthMm"]=600;
        connector.extra[u"sensor151"]=config;
        QCOMPARE(sensorInterface(harness,{},connector).state(),CheckState::Fail);
        config[u"interface"]=u"downstream"_s;
        connector.partNumber=u"Incorrect"_s;
        connector.extra[u"sensor151"]=config;
        QCOMPARE(sensorInterface(harness,{},connector).state(),CheckState::Fail);
        connector.partNumber=sensor.value(u"mate").toString();
        QCOMPARE(sensorInterface(harness,{},connector).state(),CheckState::Unknown);
    }

    void independentSupplies()
    {
        Harness harness;
        Connector source;
        source.id=u"power"_s;
        source.label=u"Auxiliary"_s;
        const auto supply = [&](const QString &id,const QString &group,double volts,double amps) {
            Pin pin;
            pin.id=pin.label=id;
            pin.extra[u"supply151"]=QJsonObject{{u"voltageV"_s,volts},{u"limitA"_s,amps},
                {u"group"_s,group},{u"reference"_s,u"Fixture"_s},{u"confirmed"_s,true},{u"reservePercent"_s,10}};
            source.pins.push_back(pin);
        };
        supply(u"1"_s,u"A"_s,5,2);
        supply(u"2"_s,u"A"_s,5,2);
        supply(u"3"_s,u"B"_s,12,5);
        harness.connectors={source};
        harness.wires={load(source.id,u"1"_s,1.2),load(source.id,u"2"_s,0.7),load(source.id,u"3"_s,3)};
        auto rails=traceRails(harness);
        QCOMPARE(rails.size(),size_t(2));
        QCOMPARE(rails[0].limitMa.value(),2000.);
        QCOMPARE(rails[0].effectiveLimitMa.value(),1800.);
        QVERIFY(rails[0].overload);
        QVERIFY(!rails[1].overload);
        auto loadData=harness.wires[2].extra.value(u"electricalLoad").toObject();
        loadData[u"wireLimitA"]=4;
        loadData[u"driverLimitA"]=2;
        loadData[u"loopResistanceOhm"]=0.1;
        loadData[u"maximumDropV"]=0.2;
        loadData[u"startingDurationS"]=0.2;
        loadData[u"pulsePeriodS"]=0.1;
        harness.wires[2].extra[u"electricalLoad"]=loadData;
        rails=traceRails(harness);
        QVERIFY(rails[1].branchOverload);
        QCOMPARE(rails[1].effectiveLimitMa.value(),2000.);
        QVERIFY(railSummary(rails[1]).contains(u"Voltage drop"));
        QVERIFY(railSummary(rails[1]).contains(u"Pulse duration"));
        harness.wires[0].endB=SpliceRef{u"joined"_s};
        harness.wires[2].endB=SpliceRef{u"joined"_s};
        rails=traceRails(harness);
        QVERIFY(rails[0].topologyConflict && rails[1].topologyConflict);
        harness.wires={load(u"unconnected"_s,u"1"_s,1)};
        rails=traceRails(harness);
        QVERIFY(std::any_of(rails.begin(),rails.end(),[](const auto &r) {
            return !r.limitMa && r.issues.contains(u"No confirmed upstream source."_s);
        }));
    }

    void sharedReturnAndFuse()
    {
        Harness harness;
        auto source=device(u"ecumaster.emu-pro-8"_s,u"A"_s,u"ECU"_s);
        auto other=device(u"ecumaster.emu-pro-8"_s,u"C"_s,u"ECU"_s);
        harness.connectors={source,other};
        auto a=load(source.id,u"A12"_s,1.2);
        auto b=load(other.id,u"C27"_s,0.75);
        auto shared=load(u"ground"_s,u"return"_s,0.);
        shared.extra[u"electricalLoad"]=QJsonObject{{u"role"_s,u"return"_s},{u"returnLimitA"_s,1.9},{u"returnConfirmed"_s,true}};
        for (auto *wire : {&a,&b}) {
            auto data=wire->extra.value(u"electricalLoad").toObject();
            data[u"returnPathId"]=shared.id;
            wire->extra[u"electricalLoad"]=data;
        }
        harness.wires={a,b,shared};
        auto rails=traceRails(harness);
        QCOMPARE(rails.size(),size_t(2));
        QCOMPARE(rails[0].sustainedMa,1200.);
        QCOMPARE(rails[1].sustainedMa,750.);
        for (const auto &rail : rails) {
            QVERIFY(rail.branchOverload);
            QVERIFY(railSummary(rail).contains(u"1950 mA"));
        }
        auto path=shared.extra.value(u"electricalLoad").toObject();
        path[u"returnLimitA"]=1.95;
        harness.wires.back().extra[u"electricalLoad"]=path;
        for (const auto &rail : traceRails(harness)) QVERIFY(!rail.branchOverload);
        auto data=a.extra.value(u"electricalLoad").toObject();
        data[u"protection"]=u"Fixture pulse limits"_s;
        data[u"startingDurationS"]=0.25;
        data[u"startingA"]=4.0;
        data[u"fuseCurve"]=QJsonArray{QJsonObject{{u"seconds"_s,0.1},{u"amps"_s,5.0}},
                                      QJsonObject{{u"seconds"_s,0.5},{u"amps"_s,3.0}}};
        harness.wires.front().extra[u"electricalLoad"]=data;
        rails=traceRails(harness);
        QVERIFY(rails[0].branchOverload);
        QVERIFY(railSummary(rails[0]).contains(u"fuse limit"));
        QVERIFY(!rails[1].branchOverload);
        data[u"startingDurationS"]=1.0;
        harness.wires.front().extra[u"electricalLoad"]=data;
        QVERIFY(railSummary(traceRails(harness).front()).contains(u"Fuse pulse limit unknown"));
        harness.wires.pop_back();
        for (const auto &rail : traceRails(harness)) QVERIFY(rail.topologyConflict);
    }

    void separateBias()
    {
        Harness harness;
        Connector source;
        source.id=u"source"_s;
        source.label=u"Supply"_s;
        for (int i=0;i<2;++i) {
            Pin pin;
            pin.id=pin.label=QString::number(i+1);
            pin.extra[u"supply151"]=QJsonObject{{u"voltageV"_s,i==0 ? 12 : 5},{u"limitA"_s,1},
                {u"reference"_s,u"Fixture"_s},{u"confirmed"_s,true}};
            source.pins.push_back(pin);
        }
        Connector sensor;
        sensor.id=u"sensor"_s;
        for (const auto &label : {u"power"_s,u"signal"_s}) {
            Pin pin;
            pin.id=pin.label=label;
            sensor.pins.push_back(pin);
        }
        harness.connectors={source,sensor};
        harness.wires={load(source.id,u"1"_s,0),load(source.id,u"2"_s,0)};
        harness.wires.front().endB=PinRef{sensor.id,u"power"_s};
        harness.wires.back().endB=PinRef{sensor.id,u"signal"_s};
        for (auto &wire : harness.wires) wire.extra={};
        const auto record=review::sensor(u"S0070");
        const auto bias=QJsonObject{{u"voltage"_s,12},{u"maximumVoltage"_s,13},{u"pullup"_s,1000},
            {u"minimumPullup"_s,990},{u"externalVoltage"_s,5},{u"externalMaximumVoltage"_s,5.15},
            {u"cherry"_s,true},{u"externalPullup"_s,true},{u"separateBias"_s,true},{u"confirmed"_s,true},{u"isolated"_s,true}};
        auto config=QJsonObject{{u"id"_s,u"S0070"_s},{u"brand"_s,record.value(u"brand")},{u"part"_s,record.value(u"part")},
            {u"bias"_s,bias},{u"feed"_s,u"brown"_s},{u"signalFeed"_s,u"black"_s},
            {u"mapping"_s,QJsonObject{{u"brown"_s,u"power"_s},{u"black"_s,u"signal"_s}}},
            {u"circuit"_s,QString::fromLatin1(circuitFingerprint(harness,sensor.id))}};
        harness.connectors.back().extra[u"sensor151"]=config;
        const auto rails=traceRails(harness);
        QCOMPARE(rails.size(),size_t(2));
        QCOMPARE(rails[0].sustainedMa,6.);
        QVERIFY(std::abs(rails[1].sustainedMa-5.2020202)<1e-6);
        QVERIFY(!rails[0].unknownSustained && !rails[1].unknownSustained);
        auto invalid = harness;
        auto missing = bias;
        missing.remove(u"externalVoltage");
        missing.remove(u"externalMaximumVoltage");
        config[u"bias"] = missing;
        invalid.connectors.back().extra[u"sensor151"] = config;
        for (const auto &rail : traceRails(invalid)) {
            QCOMPARE(rail.unknownSustained,1);
            QVERIFY(railSummary(rail).contains(u"Incomplete budget"));
            QVERIFY(!railSummary(rail).contains(u"mA remaining"));
        }
        harness.connectors.front().pins[1].extra[u"supply151"]=QJsonObject{{u"voltageV"_s,12},{u"limitA"_s,1}};
        QVERIFY(!sensorConfigurationCurrent(harness,harness.connectors.back()));
        QCOMPARE(traceRails(harness)[0].unknownSustained,1);
    }

    void branchLoads()
    {
        Harness harness;
        harness.connectors.push_back(device(u"ecumaster.emu-pro-8"_s,u"A"_s,u"ECU"_s));
        auto feed = load(u"ECUA"_s,u"A12"_s,0.4);
        feed.extra = {};
        feed.endB = SpliceRef{u"join"_s};
        auto known = load(u"sensor"_s,u"power"_s,0.4);
        known.endA = feed.endB;
        known.extra[u"electricalLoad"] = QJsonObject{{u"runningA"_s,0.4},{u"startingA"_s,0.8},
            {u"standbyA"_s,0.1},{u"dutyPercent"_s,25},{u"count"_s,2},{u"physicalLoadId"_s,u"one"_s}};
        auto unknown = load(u"other"_s,u"power"_s,0.3);
        unknown.endA = feed.endB;
        unknown.extra = {};
        harness.wires = {feed,known,unknown};
        const auto rail = traceRails(harness).front();
        QCOMPARE(rail.sustainedMa,800.);
        QCOMPARE(rail.averageMa,350.);
        QCOMPARE(rail.startupMa,1600.);
        QCOMPARE(rail.unknownSustained,1);
        QCOMPARE(rail.unknownAverage,1);
        QCOMPARE(rail.unknownStartup,1);
        QVERIFY(railSummary(rail).contains(u"Incomplete budget"));
        harness.wires.back().extra[u"electricalLoad"] = QJsonObject{{u"signalOnly"_s,true}};
        QCOMPARE(traceRails(harness).front().unknownSustained,0);
        harness.wires.back().extra = known.extra;
        QCOMPARE(traceRails(harness).front().sustainedMa,800.);
        QVERIFY(railReport(harness).contains("Unknown average"));
    }

    void independentSignalDisconnect()
    {
        Harness h;
        Connector source, sensor;
        source.id = u"controller"_s;
        sensor.id = u"sender"_s;
        for (const auto &name : {u"power"_s,u"signal"_s,u"return"_s}) {
            Pin pin;
            pin.id = pin.label = name;
            sensor.pins.push_back(pin);
            if (name==u"power") pin.extra[u"supply151"]=QJsonObject{{u"voltageV"_s,12},
                {u"limitA"_s,.1},{u"confirmed"_s,true},{u"reference"_s,u"Synthetic"_s}};
            source.pins.push_back(pin);
            Wire wire;
            wire.id=wire.circuitId=name;
            wire.endA=PinRef{source.id,name};
            wire.endB=PinRef{sensor.id,name};
            wire.extra[u"electricalLoad"]=QJsonObject{{u"role"_s,name},{u"signalOnly"_s,name==u"signal"}};
            h.wires.push_back(wire);
        }
        h.connectors={source,sensor};
        const auto record=review::sensor(u"S0093");
        auto config=QJsonObject{{u"id"_s,u"S0093"_s},{u"brand"_s,record.value(u"brand")},{u"part"_s,record.value(u"part")},
            {u"feed"_s,u"red"_s},{u"mapping"_s,QJsonObject{{u"red"_s,u"power"_s}}},
            {u"bias"_s,QJsonObject{{u"voltage"_s,12},{u"maximumVoltage"_s,12},{u"confirmed"_s,true}}},
            {u"circuit"_s,QString::fromLatin1(circuitFingerprint(h,sensor.id))},
            {u"powerCircuit"_s,QString::fromLatin1(sensorPowerFingerprint(h,sensor.id))}};
        h.connectors.back().extra[u"sensor151"]=config;
        QCOMPARE(traceRails(h).front().sustainedMa,10.);
        h.wires.erase(h.wires.begin()+1);
        const auto disconnected=traceRails(h).front();
        QCOMPARE(disconnected.sustainedMa,10.);
        QVERIFY(disconnected.topologyConflict);
        QVERIFY(!sensorConfigurationCurrent(h,h.connectors.back()));
        h.wires.pop_back();
        QCOMPARE(traceRails(h).front().unknownSustained,1);
    }

    void sensorWiring()
    {
        Harness harness;
        harness.connectors.push_back(device(u"ecumaster.emu-pro-8"_s,u"A"_s,u"ECU"_s));
        Connector sensor;
        sensor.id = u"hall"_s;
        sensor.label = u"Hall"_s;
        Pin pin;
        pin.id = pin.label = u"power"_s;
        sensor.pins.push_back(pin);
        harness.connectors.push_back(sensor);
        auto supply = load(u"ECUA"_s,u"A12"_s,0.01);
        supply.extra = {};
        supply.endB = SpliceRef{u"junction"_s};
        auto branch = load(sensor.id,pin.id,0.01);
        branch.extra = {};
        branch.endB = supply.endB;
        harness.wires = {supply,branch};
        const auto record = review::sensor(u"S0070");
        const auto config = QJsonObject{{u"id"_s,u"S0070"_s},{u"brand"_s,record.value(u"brand")},
            {u"part"_s,record.value(u"part")},{u"feed"_s,u"brown"_s},
            {u"mapping"_s,QJsonObject{{u"brown"_s,pin.label}}},
            {u"circuit"_s,QString::fromLatin1(circuitFingerprint(harness,sensor.id))},
            {u"bias"_s,QJsonObject{{u"voltage"_s,5},{u"maximumVoltage"_s,5.15},{u"cherry"_s,true},{u"confirmed"_s,true}}}};
        harness.connectors.back().extra[u"sensor151"] = config;
        QCOMPARE(traceRails(harness).front().sustainedMa,6.);
        harness.connectors.front().label = u"Renamed"_s;
        QCOMPARE(traceRails(harness).front().sustainedMa,6.);
        harness.wires[0].endA = PinRef{u"ECUA"_s,u"A11"_s};
        QVERIFY(!sensorConfigurationCurrent(harness,harness.connectors.back()));
        harness.wires[0] = supply;
        QVERIFY(sensorConfigurationCurrent(harness,harness.connectors.back()));
        harness.connectors.front().deviceMember->sourceRevision = u"Other"_s;
        QVERIFY(!sensorConfigurationCurrent(harness,harness.connectors.back()));
        QCOMPARE(traceRails(harness).front().unknownSustained,1);
        QVERIFY(!traceRails(harness).front().limitMa);
    }

    void rails()
    {
        Harness harness;
        for (const auto &role : {u"A"_s,u"B"_s,u"C"_s})
            harness.connectors.push_back(device(u"ecumaster.emu-pro-8"_s,role,u"ECU"_s));
        harness.wires = {load(u"ECUA"_s,u"A12"_s,1.2),load(u"ECUB"_s,u"B12"_s,0.9),load(u"ECUC"_s,u"C27"_s,0.4)};
        auto rails = traceRails(harness);
        QCOMPARE(rails.size(),size_t(2));
        QCOMPARE(rails[0].sustainedMa,2100.);
        QCOMPARE(rails[0].limitMa.value(),2000.);
        QVERIFY(rails[0].overload);
        QVERIFY(!rails[1].overload);
        QCOMPARE(rails[1].sustainedMa,400.);
        harness.connectors.push_back(device(u"ecumaster.emu-pro-8"_s,u"A"_s,u"other"_s));
        harness.wires.push_back(load(u"otherA"_s,u"A12"_s,0.5));
        rails = traceRails(harness);
        QCOMPARE(rails.size(),size_t(3));
        QVERIFY(!rails[2].overload);
        harness.wires[0].endB = SpliceRef{u"tap"_s};
        harness.wires[2].endB = SpliceRef{u"tap"_s};
        rails = traceRails(harness);
        QVERIFY(rails[0].topologyConflict && rails[1].topologyConflict);
        harness = {};
        harness.connectors.push_back(device(u"ecumaster.pmu-24-dl"_s,u"Main"_s,u"PMU"_s));
        harness.wires = {load(u"PMUMain"_s,u"15"_s,0.5),load(u"PMUMain"_s,u"38"_s,30)};
        rails = traceRails(harness);
        QCOMPARE(rails[0].limitMa.value(),500.);
        QVERIFY(!rails[0].overload);
        QVERIFY(rails[1].overload);
        QCOMPARE(rails[1].peakMa.value(),120000.);
        QCOMPARE(rails[1].peakSeconds.value(),2.);
        harness.wires.front() = load(u"PMUMain"_s,u"15"_s,0.501);
        QVERIFY(traceRails(harness)[0].overload);
        harness.wires.front().extra={};
        QCOMPARE(traceRails(harness)[0].unknownSustained,1);
        harness = {};
        harness.connectors.push_back(device(u"ecumaster.emu-black"_s,u"Black"_s,u"EMU"_s));
        harness.wires = {load(u"EMUBlack"_s,u"34"_s,0.2)};
        QVERIFY(!traceRails(harness).front().limitMa);
    }
};

QTEST_GUILESS_MAIN(Review151)
#include "tst_review151.moc"
