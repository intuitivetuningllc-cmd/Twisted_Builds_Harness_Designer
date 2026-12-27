// SPDX-License-Identifier: GPL-3.0-or-later
#include "io/CatalogCsv.h"
#include "io/HarnessJson.h"
#include "io/TbhFile.h"
#include "io/PartsCsv.h"
#include "bom/Bom.h"
#include "calc/Bundle.h"
#include "calc/PartFit.h"
#include "model/HarnessModel.h"
#include "model/Library.h"
#include "model/ConnectorCatalog.h"
#include "calc/Protection.h"

#include <QFile>
#include <QJsonDocument>
#include <QSet>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
using namespace tbh;
using namespace tbh::io;
namespace cat = tbh::io::catalog;

class TestCatalogCsv : public QObject
{
    Q_OBJECT

private slots:
    void factoryReviewPreservesUserAliases()
    {
        QJsonObject installed{{u"schemaVersion"_s,1},{u"category"_s,u"connectors"_s},{u"type"_s,u"connector"_s},
            {u"manufacturer"_s,u"Fixture maker"_s},{u"partNumber"_s,u"H-4"_s},{u"verification"_s,u"source-backed"_s},
            {u"applicationAliases"_s,QJsonArray{u"Workshop keypad"_s}},
            {u"manufacturerAliases"_s,QJsonArray{u"Workshop manufacturer alias"_s}}};
        auto custom=installed;custom[u"partNumber"]=u"CUSTOM"_s;
        Library existing;existing.catalogParts={installed,custom};
        auto revised=installed;revised[u"description"]=u"Reviewed cavity layout"_s;
        revised[u"applicationAliases"]=QJsonArray{u"PKP3500"_s,u"ECUMaster rotary keyboard"_s};
        revised[u"manufacturerAliases"]=QJsonArray{u"Factory brand"_s};
        Library stock;stock.catalogParts={revised};
        const auto review=cat::previewCsv(cat::exportCsv(stock),existing,false);
        QVERIFY2(review.error.isEmpty(),qPrintable(review.error));QCOMPARE(review.rows.size(),size_t(1));
        QCOMPARE(review.rows.front().change,cat::Change::Conflict);
        const auto merged=cat::apply(existing,review,{review.rows.front().line});
        QCOMPARE(merged.catalogParts.size(),size_t(2));QCOMPARE(merged.catalogParts[1],custom);
        QCOMPARE(merged.catalogParts[0].value(u"applicationAliases").toArray(),(QJsonArray{u"PKP3500"_s,u"ECUMaster rotary keyboard"_s,u"Workshop keypad"_s}));
        QCOMPARE(merged.catalogParts[0].value(u"manufacturerAliases").toArray(),(QJsonArray{u"Factory brand"_s,u"Workshop manufacturer alias"_s}));
        QVERIFY(cat::searchRelevance(merged.catalogParts[0],u"Workshop keypad"_s));
        QVERIFY(cat::searchRelevance(merged.catalogParts[0],u"ECUMaster rotary keyboard"_s));
        auto keyed=revised;keyed[u"keyCode"]=u"D"_s;
        QVERIFY(cat::searchRelevance(keyed,u"keyd"_s));
        QVERIFY(!cat::searchRelevance(keyed,u"key A"_s));
        const auto repeat=cat::previewCsv(cat::exportCsv(stock),merged,false);
        QCOMPARE(repeat.rows.front().change,cat::Change::Duplicate);
        const auto deliberate=cat::previewCsv(cat::exportCsv(stock),merged,true);
        QCOMPARE(deliberate.rows.front().change,cat::Change::Conflict);
        QCOMPARE(cat::apply(merged,deliberate,{deliberate.rows.front().line}).catalogParts[0],revised);
    }
    void typedLegacyAssignmentsPreserveFutureFields()
    {
        Harness h;
        Connector connector;
        connector.id=u"connector"_s;
        connector.pins.push_back(Pin{u"p1"_s,u"1"_s});
        connector.extra={{u"bootPartNumber"_s,u"B1"_s},{u"bootCatalogRef"_s,u"catalog:example"_s},
                         {u"bootSelectionMode"_s,u"future-mode"_s},{u"future"_s,QJsonObject{{u"data"_s,7}}}};
        QCOMPARE(connectorBootAssignment(connector).mode,BootSelectionMode::Manual);
        setConnectorBootPart(connector,u"B2"_s,u"catalog:another"_s);
        QCOMPARE(connector.extra.value(u"bootSelectionMode").toString(),u"future-mode"_s);
        setConnectorBootMode(connector,BootSelectionMode::Locked);
        QCOMPARE(connectorBootAssignment(connector).partNumber,u"B2"_s);
        QCOMPARE(connectorBootAssignment(connector).mode,BootSelectionMode::Locked);
        h.connectors={connector};
        QTemporaryDir directory;
        const auto path=directory.filePath(u"typed.tbh"_s);
        QString error; QVERIFY2(io::writeTbhFile(path,h,&error),qPrintable(error));
        const auto reopened=io::readTbhFile(path,&error);
        QVERIFY2(reopened,qPrintable(error));
        QCOMPARE(reopened->connectors.front().extra,connector.extra);
        LayoutSegment segment;
        segment.extra[u"future"]=u"keep"_s;
        calc::setProtectionRequirements(segment,{true,false,true,false});
        QVERIFY(calc::protectionRequirements(segment).tapeRequired && calc::protectionRequirements(segment).tapeWaived);
        QCOMPARE(segment.extra.value(u"future").toString(),u"keep"_s);
    }
    void personalCatalogNamesRetainExactIdentity()
    {
        QJsonObject a{{u"schemaVersion"_s, 1}, {u"manufacturer"_s, u"Fixture maker"_s},
            {u"partNumber"_s, u"SE-01-A"_s}, {u"category"_s, u"connectors"_s}, {u"type"_s, u"connector"_s},
            {u"verification"_s, u"source-backed"_s}, {u"locked"_s, true}, {u"keyCode"_s, u"A"_s}};
        auto b = a;
        b[u"partNumber"] = u"SE-01-B"_s;
        b[u"keyCode"] = u"B"_s;
        Library stock;
        stock.catalogParts = {a, b};
        ConnectorPart nativeConnector{u"Native-1"_s, u"Fixture maker"_s};
        nativeConnector.cavityLabels = {u"1"_s};
        stock.connectorParts = {nativeConnector};
        const auto native = cat::records(stock).back();
        Library named = stock;
        cat::setUserLabel(named, a, u"S54 PPS"_s);
        cat::setUserLabel(named, native, u"Native workshop"_s);
        for (const auto &query : {u"pps s54"_s, u"S54, pps"_s, u"pp s5"_s, u"SE-01-A PPS"_s, u"fixture s54"_s})
            QVERIFY2(cat::searchRelevance(cat::withUserLabel(named, a), query), qPrintable(query));
        QVERIFY(cat::searchRelevance(cat::withUserLabel(named, a), u"SE-01-A"_s) == 0);
        QVERIFY(!cat::searchRelevance(cat::withUserLabel(named, b), u"S54"_s));
        QCOMPARE(named.catalogParts, stock.catalogParts);
        QVERIFY(deserializeLibrary(serializeLibrary(named), nullptr) == named);
        const auto ownCsv = cat::exportCsv(named);
        const auto preview = cat::previewCsv(ownCsv, stock);
        QVERIFY(preview.error.isEmpty());
        QVERIFY(preview.rows.front().userLabelOnly && preview.rows.front().change == cat::Change::Conflict);
        QVERIFY2(preview.rows.back().userLabelOnly, qPrintable(preview.rows.back().message));
        QCOMPARE(cat::apply(stock, preview), stock);
        const auto accepted = cat::apply(stock, preview, {preview.rows.front().line, preview.rows.back().line});
        QCOMPARE(accepted, named);
        for (const auto &row : cat::previewCsv(ownCsv, accepted).rows) QCOMPARE(row.change, cat::Change::Duplicate);

        auto revision = b;
        revision[u"locked"] = false;
        named.catalogParts[1] = revision;
        cat::setUserLabel(named, revision, u"S54 PPS"_s);
        revision[u"description"] = u"Updated technical reference"_s;
        Library update;
        update.catalogParts = {revision};
        const auto factory = cat::previewCsv(cat::exportCsv(update), named, false);
        QCOMPARE(factory.rows.front().change, cat::Change::Conflict);
        const auto newer = cat::apply(named, factory, {factory.rows.front().line});
        QCOMPARE(cat::withUserLabel(newer, revision).value(u"userLabel").toString(), u"S54 PPS"_s);
        QCOMPARE(newer.catalogParts[1], revision);

        cat::setUserLabel(named, a, {});
        auto older = a;
        older[u"userLabel"] = u"Legacy label"_s;
        QVERIFY(cat::withUserLabel(named, older).value(u"userLabel").isUndefined());
        QCOMPARE(cat::withUserLabel(named, b).value(u"userLabel").toString(), u"S54 PPS"_s);
    }

    void terminationAndLinedShrinkSearch()
    {
        const QJsonObject ring{{u"category"_s, u"crimp-terminations"_s}, {u"type"_s, u"ring"_s},
            {u"partNumber"_s, u"60771-2"_s}, {u"details"_s, QJsonObject{{u"studSize"_s, u"#8 / M4"_s}}}};
        for (const auto &query : {u"ring terminals"_s, u"RING TERMINAL"_s, u"terminals, ring"_s,
                                  u"eyelet"_s, u"ring lug"_s, u"crimp terminals"_s, u"M4 eyelets"_s})
            QVERIFY2(cat::searchRelevance(ring, query), qPrintable(query));
        QVERIFY(cat::searchRelevance(ring, u"60771-2"_s) == 0);
        QJsonObject other{{u"category"_s, u"connectors"_s}, {u"type"_s, u"connector"_s},
            {u"notes"_s, u"General wiring terminals"_s}};
        QVERIFY(!cat::searchRelevance(other, u"ring terminals"_s));
        other[u"notes"] = u"O-ring seal with crimp terminals"_s;
        QVERIFY(!cat::searchRelevance(other, u"ring terminals"_s));
        other[u"notes"] = u"Used with ring terminals"_s;
        QVERIFY(cat::searchRelevance(other, u"ring terminals"_s));
        other[u"notes"] = u"General wiring terminals"_s;
        other[u"userLabel"] = u"ring terminals"_s;
        QVERIFY(cat::searchRelevance(other, u"ring terminals"_s));

        QJsonObject tubing{{u"category"_s, u"heat-shrink"_s}, {u"type"_s, u"shrink-tubing"_s},
            {u"manufacturer"_s, u"TE Connectivity"_s}, {u"partNumber"_s, u"NB12034001"_s},
            {u"family"_s, u"RAYCHEM ATUM"_s}, {u"construction"_s, u"Dual wall"_s},
            {u"description"_s, u"ATUM-9/3-0-SP black adhesive-lined heat shrink"_s}};
        for (const auto &query : {u"glueline"_s, u"GLUE LINED"_s, u"dual-wall"_s, u"adhesive lined"_s,
                                  u"glueline, atum"_s})
            QVERIFY2(cat::searchRelevance(tubing, query), qPrintable(query));
        tubing[u"partNumber"] = u"OTHER"_s;
        tubing[u"description"] = u"Dual-wall tubing"_s;
        QVERIFY(!cat::searchRelevance(tubing, u"glueline"_s));
        QVERIFY(cat::searchRelevance(tubing, u"dual-wall"_s));
    }

    void orderingPrefixesKeepLeadingZeros()
    {
        const auto part = [](const QString &number, const QString &family, int count, const QString &contacts) {
            return QJsonObject{{u"partNumber"_s, number}, {u"family"_s, family}, {u"cavityCount"_s, count},
                {u"category"_s, u"connectors"_s}, {u"type"_s, u"connector"_s}, {u"manufacturer"_s, u"Test Maker"_s},
                {u"manufacturerAliases"_s, QJsonArray{u"TM"_s}}, {u"contacts"_s, contacts}};
        };
        auto plug = part(u"DTM04-4P"_s, u"Fixture DTM"_s, 4, u"male"_s);
        plug[u"keyCode"] = u"unlettered"_s;
        const auto socket = part(u"DTM06-4S"_s, u"Fixture DTM"_s, 4, u"female"_s);
        auto accessory = part(u"REAR-COVER"_s, u"Fixture accessories"_s, 4, {});
        accessory[u"category"] = u"boots-backshells"_s;
        accessory[u"description"] = u"Covers DTM04-4P, DT04-4P and DTP04-4P"_s;
        for (const auto &query : {u"dtm0"_s, u"DTM04"_s, u"dtm04-"_s, u"dtm04-4"_s, u"dtm04-4p"_s,
                                 u"TM dtm04-"_s, u"dtm04 key unlettered"_s}) {
            QVERIFY2(cat::searchRelevance(plug, query), qPrintable(query));
            QVERIFY2(!cat::searchRelevance(accessory, query), qPrintable(query));
        }
        QVERIFY(!cat::searchRelevance(socket, u"DTM04"_s));
        QVERIFY(!cat::searchRelevance(plug, u"dtm04 Other"_s));
        QVERIFY(!cat::searchRelevance(plug, u"dmt0"_s));
        const auto genuine = part(u"DMT04-04"_s, u"DMT"_s, 4, u"male"_s);
        QVERIFY(cat::searchRelevance(genuine, u"dmt0"_s));
        for (const auto &query : {u"dtm4"_s, u"dtm 4"_s, u"4, dtm"_s, u"TM dtm 4"_s}) {
            QVERIFY(cat::searchRelevance(plug, query));
            QVERIFY(cat::searchRelevance(socket, query));
        }
        QVERIFY(cat::searchRelevance(plug, u"dtm4p"_s));
        QVERIFY(!cat::searchRelevance(socket, u"dtm4p"_s));
        for (const QString &family : {u"DT"_s,u"DTP"_s}) {
            const auto housing = part(family + u"04-4P"_s, family, 4, u"male"_s);
            for (const auto &prefix : {u"0"_s,u"04"_s,u"04-"_s,u"04-4"_s}) {
                QVERIFY(cat::searchRelevance(housing, family + prefix));
                QVERIFY(!cat::searchRelevance(accessory, family + prefix));
                QVERIFY(!cat::searchRelevance(housing, family + u"06"_s));
            }
        }
    }

    void sharedConnectorHeaderTargetRejectsAmbiguity()
    {
        // Synthetic fixtures only: a connector and a header with the same
        // spelling target the same P/N-keyed legacy selector.
        QJsonObject header{{u"category"_s,u"connectors"_s},{u"type"_s,u"header"_s},
            {u"manufacturer"_s,u"Test fixture maker"_s},{u"partNumber"_s,u"PART-01"_s},
            {u"cavityCount"_s,34}};
        Library lib;
        lib.catalogParts = {header};
        addCatalogSelectorParts(lib);
        QCOMPARE(lib.connectorParts.size(), size_t(1));
        QCOMPARE(lib.connectorParts.front().cavityLabels.size(), 34);
        QCOMPARE(lib.connectorParts.front().extra.value(u"catalogRef").toString(), catalogReference(header));
        QVERIFY(lib.connectorParts.front().extra.value(u"cavityLabelsUnverified").toBool());
        const auto originalProjection = lib.connectorParts.front();
        auto collision = header;
        collision[u"type"] = u"connector"_s;
        lib.catalogParts.push_back(collision);
        addCatalogSelectorParts(lib);
        QVERIFY(lib.connectorParts.empty()); // also remove the stale embedded projection
        QCOMPARE(catalogSelection(lib,header).path, CatalogSelectionPath::None);
        QCOMPARE(catalogSelection(lib,collision).path, CatalogSelectionPath::None);
        QCOMPARE(lib.catalogParts.size(),size_t(2));
        Connector assigned;
        assigned.partNumber = u"PART-01"_s;
        assigned.manufacturer = u"Test fixture maker"_s;
        assigned.extra[u"catalogRef"] = catalogReference(header);
        QVERIFY(catalogConnectorRecord(lib, assigned) && *catalogConnectorRecord(lib, assigned) == header);
        // Same target across different manufacturers and case spellings.
        collision[u"manufacturer"] = u"Other test maker"_s;
        collision[u"partNumber"] = u"part-01"_s;
        lib.catalogParts[1] = collision;
        addCatalogSelectorParts(lib);
        QVERIFY(lib.connectorParts.empty());
        ConnectorPart custom = originalProjection;
        custom.extra = {};
        custom.manufacturer = u"Native custom"_s;
        lib.connectorParts = {custom, originalProjection};
        addCatalogSelectorParts(lib);
        QCOMPARE(lib.connectorParts.size(),size_t(1));
        QCOMPARE(lib.connectorParts.front(),custom);
        lib.catalogParts.pop_back();
        addCatalogSelectorParts(lib);
        QCOMPARE(lib.connectorParts.front(),custom);
        QCOMPARE(catalogSelection(lib,header).path,CatalogSelectionPath::None);
    }

    void schemasAndTypesRoundTrip()
    {
        QString archiveError;
        const auto templateZip = cat::templateArchive(&archiveError);
        QVERIFY2(templateZip, qPrintable(archiveError));
        const auto files = readZip(*templateZip, &archiveError);
        QVERIFY2(files, qPrintable(archiveError));
        QSet<QString> groups;
        Library all;
        for (const auto &type : cat::types()) {
            groups.insert(QString::fromLatin1(type.category));
            if (type.nativeArray)
                continue;
            all.catalogParts.push_back({
                {u"schemaVersion"_s, cat::schemaVersion}, {u"category"_s, QString::fromLatin1(type.category)},
                {u"type"_s, QString::fromLatin1(type.name)}, {u"manufacturer"_s, u"Fictional test fixture"_s},
                {u"partNumber"_s, u"0001"_s}});
        }
        groups.insert(QString());
        QCOMPARE(files->size(), size_t(3 * groups.size() + 1));
        for (const QString &group : groups) {
            const QString name = group.isEmpty() ? u"master"_s : group;
            QCOMPARE(files->at(name + u".csv"_s), cat::csvTemplate(group));
            QCOMPARE(files->at(name + u"-schema.json"_s), cat::dataDictionary(group));
            QCOMPARE(files->at(name + u"-ai-instructions.txt"_s), cat::researchInstructions(group));
            const auto blank = cat::previewCsv(files->at(name + u".csv"_s), {});
            QVERIFY2(blank.error.isEmpty(), qPrintable(blank.error));
            QVERIFY(blank.rows.empty());
            const auto schema = QJsonDocument::fromJson(cat::dataDictionary(group)).object();
            QCOMPARE(schema.value(u"version").toInt(), cat::schemaVersion);
            QString error;
            const auto tok = readCsvRecords(cat::csvTemplate(group), &error);
            QVERIFY(error.isEmpty());
            QCOMPARE(tok.front().cells.size(), schema.value(u"fields").toArray().size());
            const QByteArray csv = cat::exportCsv(all, group);
            const auto imported = cat::previewCsv(csv, {});
            QVERIFY2(imported.error.isEmpty(), qPrintable(imported.error));
            QVERIFY(!imported.rows.empty());
            for (const auto &row : imported.rows)
                QVERIFY2(row.change == cat::Change::Add, qPrintable(row.message));
            QCOMPARE(cat::exportCsv(cat::apply({}, imported), group), csv);
        }
        const auto example = cat::previewCsv(files->at(u"examples/test-only.csv"_s), {});
        QCOMPARE(example.rows.size(), size_t(1));
        QCOMPARE(example.rows.front().change, cat::Change::Add);
    }

    void independentlyAuthoredCsv()
    {
        // Handwritten external fixture. Values and company are fictional.
        const QByteArray data =
            "Part number,Manufacturer,Type,Category,Schema version,Description,Minimum service temperature (C),"
            "Maximum service temperature (C),Source records JSON,Thermal tests JSON,Type details JSON\r\n"
            "0008,Fictional Lab,protective-sleeve,sleeving,1,\"A \"\"test\"\", caf\xc3\xa9\r\nline 2\",-30,180,"
            "\"[{\"\"url\"\":\"\"https://example.com/source\"\",\"\"revision\"\":\"\"B\"\"}]\","
            "\"[{\"\"deltaC\"\":31,\"\"sourceC\"\":350,\"\"sourceIndex\"\":0}]\","
            "\"{\"\"future\"\":true}\"\r\n";
        const auto preview = cat::previewCsv(data, {});
        QVERIFY2(preview.error.isEmpty(), qPrintable(preview.error));
        QCOMPARE(preview.rows.size(), size_t(1));
        QVERIFY2(preview.rows.front().change == cat::Change::Add, qPrintable(preview.rows.front().message));
        const Library first = cat::apply({}, preview);
        QCOMPARE(first.catalogParts.size(), size_t(1));
        QCOMPARE(first.catalogParts.front().value(u"partNumber").toString(), u"0008"_s);
        QCOMPARE(first.catalogParts.front().value(u"description").toString(), u"A \"test\", caf\u00e9\r\nline 2"_s);
        const auto json = deserializeLibrary(serializeLibrary(first), nullptr);
        QVERIFY(json && *json == first);
        const QByteArray exported = cat::exportCsv(first);
        const Library second = cat::apply({}, cat::previewCsv(exported, {}));
        QVERIFY(first == second);
        QCOMPARE(cat::exportCsv(second), exported);
    }

    void conflictsAndErrors()
    {
        const QByteArray header = "Schema version,Category,Type,Manufacturer,Part number,Description,Locked\r\n";
        const QByteArray a = "1,tape-wrap,tape,Fixture,0001,Original,true\r\n";
        const QByteArray b = "1,tape-wrap,tape,Fixture,0002,Original,\r\n";
        const Library base = cat::apply({}, cat::previewCsv(header + a + b, {}));
        QCOMPARE(base.catalogParts.size(), size_t(2));
        const auto preview = cat::previewCsv(header
            + "1,tape-wrap,tape,fixture,0001,New,true\r\n1,tape-wrap,tape,fixture,0002,New,\r\n", base);
        QCOMPARE(preview.rows.size(), size_t(2));
        QVERIFY(preview.rows[0].change == cat::Change::Locked);
        QVERIFY(preview.rows[1].change == cat::Change::Conflict);
        QVERIFY(cat::apply(base, preview) == base);
        const Library replaced = cat::apply(base, preview, {2, 3});
        QCOMPARE(replaced.catalogParts[0].value(u"description").toString(), u"Original"_s);
        QCOMPARE(replaced.catalogParts[1].value(u"description").toString(), u"New"_s);
        const auto duplicate = cat::previewCsv(header + a + a, base);
        QVERIFY(duplicate.rows[0].change == cat::Change::Duplicate);
        QVERIFY(duplicate.rows[1].change == cat::Change::Duplicate);
        const auto ambiguous = cat::previewCsv(header + b + "1,tape-wrap,tape,Fixture,0002,Other,\r\n", {});
        QVERIFY(ambiguous.rows[0].change == cat::Change::Invalid);
        QVERIFY(ambiguous.rows[1].change == cat::Change::Invalid);
        QVERIFY(cat::apply({}, ambiguous).catalogParts.empty());
        QVERIFY(!cat::previewCsv(header + a + "1,tape-wrap,tape,Fixture,\"bad\r\n", base).error.isEmpty());
        QVERIFY(!cat::previewCsv("Schema version,Category,Type,Unsupported\n", base).error.isEmpty());
        const auto unsupported = cat::previewCsv(header + "2,tape-wrap,tape,Fixture,0003,,\n", base);
        QVERIFY(unsupported.rows.front().change == cat::Change::Invalid);
        QVERIFY(!cat::isWebUrl(u"file:///tmp/drawing.pdf"_s));
        QVERIFY(!cat::isWebUrl(u"https://user:pass@example.com/drawing.pdf"_s));
        QVERIFY(cat::isWebUrl(u"https://example.com/drawing.pdf"_s));

        const auto claimed = cat::previewCsv(
            "Schema version,Category,Type,Manufacturer,Part number,Verification status,Datasheet URL\n"
            "1,heat-shrink,shrink-tubing,Fixture,0003,reviewed,https://example.com/source\n", {});
        const auto unreviewed = cat::apply({}, claimed);
        QCOMPARE(unreviewed.catalogParts.size(), size_t(1));
        QCOMPARE(unreviewed.catalogParts.front().value(u"verification").toString(), u"source-backed"_s);
    }

    void legacyAndNomexPack()
    {
        const auto legacy = deserializeLibrary(R"({
            "wireTypes":[{"id":"0001","name":"Wire","extraVendorKey":9}],
            "pinParts":[{"kind":"seal","partNumber":"S1"},{"kind":"terminal","partNumber":"T001"}],
            "futureRoot":{"keep":true}})", nullptr);
        QVERIFY(legacy);
        const auto restored = cat::apply({}, cat::previewCsv(cat::exportCsv(*legacy), {}));
        QVERIFY(restored.wireTypes == legacy->wireTypes);
        QVERIFY(restored.pinParts == legacy->pinParts);
        auto changedDisplay = cat::records(*legacy).front();
        changedDisplay[u"partNumber"] = u"wrong"_s;
        QVERIFY(!cat::recordError(changedDisplay).isEmpty());
        QCOMPARE(legacy->libraryExtra.value(u"futureRoot").toObject().value(u"keep").toBool(), true);
        const auto legacyAgain = deserializeLibrary(serializeLibrary(*legacy), nullptr);
        QVERIFY(legacyAgain && *legacyAgain == *legacy);

        QFile pack(QFINDTESTDATA("../../resources/catalog/nomex-2026-12.json"));
        QVERIFY(pack.open(QIODevice::ReadOnly));
        const QByteArray data = pack.readAll();
        const auto preview = cat::previewPack(data, *legacy);
        QVERIFY2(preview.error.isEmpty(), qPrintable(preview.error));
        QCOMPARE(preview.rows.size(), size_t(23));
        const auto populated = cat::apply(*legacy, preview);
        QCOMPARE(populated.catalogParts.size(), size_t(23));
        QCOMPARE(populated.catalogVersions, (QStringList{u"nomex-2026-12.1"_s}));
        QVERIFY(populated.wireTypes == legacy->wireTypes);
        QVERIFY(populated.libraryExtra == legacy->libraryExtra);
        const auto repeat = cat::previewPack(data, populated);
        for (const auto &row : repeat.rows)
            QVERIFY(row.change == cat::Change::Duplicate);
        QVERIFY(cat::apply(populated, repeat) == populated);
    }

    void manufacturerTePackRoundTrip()
    {
        QFile pack(QFINDTESTDATA("../../resources/catalog/te-components-2026-12.json"));
        QVERIFY(pack.open(QIODevice::ReadOnly));
        const auto preview = cat::previewPack(pack.readAll(), {});
        QVERIFY2(preview.error.isEmpty(), qPrintable(preview.error));
        QCOMPARE(preview.rows.size(), size_t(4));
        for (const auto &row : preview.rows)
            QVERIFY2(row.change == cat::Change::Add, qPrintable(row.message));
        const Library first = cat::apply({}, preview);
        QCOMPARE(first.catalogVersions, (QStringList{u"te-components-2026-12.1"_s}));
        const auto rings = catalogRingTerminals(first);
        QCOMPARE(rings.size(), size_t(1));
        QCOMPARE(rings.front()->value(u"partNumber").toString(), u"60771-2"_s);
        const QByteArray csv = cat::exportCsv(first);
        const auto restored = cat::apply({}, cat::previewCsv(csv, {}));
        QCOMPARE(restored.catalogParts.size(), size_t(4));
        QVERIFY(restored.catalogParts == first.catalogParts);
        QCOMPARE(cat::exportCsv(restored), csv);
    }

    void pro8BcMatingHeaderUpdatePack()
    {
        // A separate offline update: no automatic change to the accepted
        // starter catalog, existing housing records or user's library.
        QFile baselineFile(QFINDTESTDATA("../../resources/catalog/te-connectors-2026-12.json"));
        QFile updateFile(QFINDTESTDATA("../../resources/catalog/updates/te-pro8-bc-mates-2026-12.json"));
        QVERIFY(baselineFile.open(QIODevice::ReadOnly));
        QVERIFY(updateFile.open(QIODevice::ReadOnly));
        const auto baselinePreview=cat::previewPack(baselineFile.readAll(),{});
        QVERIFY2(baselinePreview.error.isEmpty(),qPrintable(baselinePreview.error));
        const Library baseline=cat::apply({},baselinePreview);
        const QByteArray data=updateFile.readAll();
        const auto preview=cat::previewPack(data,baseline);
        QVERIFY2(preview.error.isEmpty(),qPrintable(preview.error));
        QCOMPARE(preview.packVersion,u"te-pro8-bc-mates-2026-12.1"_s);
        QCOMPARE(preview.rows.size(),size_t(7));
        const auto record=[](const Library &lib,const QString &pn){
            for(const auto &p:lib.catalogParts)
                if(p.value(u"manufacturer").toString()==u"TE Connectivity" && p.value(u"partNumber").toString()==pn)return p;
            return QJsonObject{};
        };
        const auto b=u"1473416-1"_s,c=u"4-1437290-0"_s,a=u"4-1437290-1"_s;
        QList<int> replace;
        QSet<QString> additions;
        for(const auto &row:preview.rows){
            QVERIFY2(cat::recordError(row.incoming).isEmpty(),qPrintable(cat::recordError(row.incoming)));
            const auto pn=row.incoming.value(u"partNumber").toString();
            if(pn==b||pn==c){QVERIFY(row.change==cat::Change::Conflict); replace.append(row.line);}
            else{QVERIFY2(row.change==cat::Change::Add,qPrintable(row.message));additions.insert(pn);}
        }
        QCOMPARE(replace.size(),qsizetype(2));
        QCOMPARE(additions,(QSet<QString>{u"6473423-1"_s,u"6473418-2"_s,u"6437288-1"_s,u"2-6437285-5"_s,u"2-6447232-3"_s}));
        const auto keep=cat::apply(baseline,preview);
        QCOMPARE(record(keep,b),record(baseline,b));
        QCOMPARE(record(keep,c),record(baseline,c));
        const auto updated=cat::apply(baseline,preview,replace);
        QCOMPARE(updated.catalogParts.size(),baseline.catalogParts.size()+size_t(5));
        for(const auto &pn:{a,u"6437288-2"_s,u"2-6437285-6"_s,u"2-6447232-4"_s})
            QCOMPARE(record(updated,pn),record(baseline,pn));
        for(const auto &housing:{b,c}){
            const auto p=record(updated,housing);
            QCOMPARE(p.value(u"applicationAliases"),record(baseline,housing).value(u"applicationAliases"));
            QCOMPARE(p.value(u"details").toObject().value(u"deviceReference"),record(baseline,housing).value(u"details").toObject().value(u"deviceReference"));
            const auto mates=p.value(u"compatibleMates").toArray();
            QCOMPARE(mates.size(),housing==b?qsizetype(2):qsizetype(3));
            for(const auto &value:mates){
                const auto header=record(updated,value.toObject().value(u"partNumber").toString());
                QCOMPARE(header.value(u"type").toString(),u"header"_s);
                QCOMPARE(header.value(u"cavityCount"),p.value(u"cavityCount"));
                QCOMPARE(header.value(u"compatibleMates").toArray().at(0).toObject().value(u"partNumber").toString(),housing);
                QVERIFY(!header.contains(u"cavities")&&!header.contains(u"physicalFaces"));
            }
            QVERIFY(!p.contains(u"cavities")&&!p.contains(u"physicalFaces"));
        }
        const auto disputed=record(updated,u"6473423-1"_s);
        QCOMPARE(disputed.value(u"verification").toString(),u"conflict"_s);
        QVERIFY(!disputed.contains(u"keyCode"));
        const auto repeated=cat::previewPack(data,updated);
        QVERIFY2(repeated.error.isEmpty(),qPrintable(repeated.error));
        for(const auto &row:repeated.rows)QVERIFY(row.change==cat::Change::Duplicate);
        const auto csv=cat::exportCsv(updated);
        const auto restored=cat::apply({},cat::previewCsv(csv,{}));
        QCOMPARE(cat::exportCsv(restored),csv);
        QVERIFY(restored.catalogParts==updated.catalogParts);
        auto locked=baseline;
        for(auto &p:locked.catalogParts)if(p.value(u"partNumber").toString()==b){p[u"locked"]=true;p[u"notes"]=u"User-specific retained notes"_s;}
        auto lockedPreview=cat::previewPack(data,locked);
        QVERIFY2(lockedPreview.error.isEmpty(),qPrintable(lockedPreview.error));
        for(const auto &row:lockedPreview.rows)if(row.incoming.value(u"partNumber").toString()==b)QVERIFY(row.change==cat::Change::Locked);
        QCOMPARE(record(cat::apply(locked,lockedPreview,replace),b),record(locked,b));
    }

    void pro8AbcCumulativeTerminationPack()
    {
        // Data-only regression: the normal Qt test build must exercise the
        // actual importer, not just the standalone JSON/schema validator.
        Library baseline;
        for (const auto &path : {
                 QFINDTESTDATA("../../resources/catalog/nomex-2026-12.json"),
                 QFINDTESTDATA("../../resources/catalog/te-components-2026-12.json"),
                 QFINDTESTDATA("../../resources/catalog/te-connectors-2026-12.json"),
                 QFINDTESTDATA("../../resources/catalog/tesa-tape-2026-12.json"),
                 QFINDTESTDATA("../../resources/catalog/hardware-2026-12.json"),
                 QFINDTESTDATA("../../resources/catalog/reviewed-starter-2026-12.json")}) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadOnly));
            const auto preview = cat::previewPack(file.readAll(), baseline);
            QVERIFY2(preview.error.isEmpty(), qPrintable(preview.error));
            for (const auto &row : preview.rows) QVERIFY(row.change == cat::Change::Add);
            baseline = cat::apply(baseline, preview);
        }
        QCOMPARE(baseline.catalogParts.size(), size_t(151));
        QFile oldPack(QFINDTESTDATA("../../resources/catalog/updates/te-pro8-bc-mates-2026-12.json"));
        QFile newPack(QFINDTESTDATA("../../resources/catalog/updates/te-pro8-abc-termination-2026-12.json"));
        QVERIFY(oldPack.open(QIODevice::ReadOnly));
        QVERIFY(newPack.open(QIODevice::ReadOnly));
        const auto oldPreview = cat::previewPack(oldPack.readAll(), baseline);
        QVERIFY2(oldPreview.error.isEmpty(), qPrintable(oldPreview.error));
        QList<int> oldConflicts;
        for (const auto &row : oldPreview.rows)
            if (row.change == cat::Change::Conflict) oldConflicts.append(row.line);
        QCOMPARE(oldConflicts.size(), qsizetype(2));
        const auto enriched = cat::apply(baseline, oldPreview, oldConflicts);
        QCOMPARE(enriched.catalogParts.size(), size_t(156));
        const QByteArray data = newPack.readAll();
        const auto freshPreview = cat::previewPack(data, baseline);
        const auto sequentialPreview = cat::previewPack(data, enriched);
        const auto conflicts = [](const cat::Preview &preview) {
            QList<int> lines;
            for (const auto &row : preview.rows)
                if (row.change == cat::Change::Conflict) lines.append(row.line);
            return lines;
        };
        for (const auto *preview : {&freshPreview, &sequentialPreview}) {
            QVERIFY2(preview->error.isEmpty(), qPrintable(preview->error));
            QCOMPARE(preview->rows.size(), size_t(12));
            QCOMPARE(preview->packVersion, u"te-pro8-abc-termination-2026-12.1"_s);
            for (const auto &row : preview->rows) {
                QVERIFY2(cat::recordError(row.incoming).isEmpty(), qPrintable(cat::recordError(row.incoming)));
                QVERIFY(row.change == cat::Change::Conflict || row.change == cat::Change::Add);
            }
        }
        QCOMPARE(conflicts(freshPreview).size(), qsizetype(3));
        QCOMPARE(conflicts(sequentialPreview).size(), qsizetype(8)); // includes 5 unchanged headers with new packVersion
        auto fresh = cat::apply(baseline, freshPreview, conflicts(freshPreview));
        auto sequential = cat::apply(enriched, sequentialPreview, conflicts(sequentialPreview));
        QCOMPARE(fresh.catalogParts.size(), size_t(160));
        QCOMPARE(sequential.catalogParts.size(), size_t(160));
        const auto record = [](const Library &lib, const QString &pn) {
            for (const auto &p : lib.catalogParts)
                if (p.value(u"manufacturer").toString() == u"TE Connectivity"
                    && p.value(u"partNumber").toString() == pn) return p;
            return QJsonObject{};
        };
        for (const auto &part : fresh.catalogParts) {
            const auto *peer = catalogPartByReference(sequential, catalogReference(part));
            QVERIFY(peer);
            QCOMPARE(*peer, part);
        }
        const QStringList housings{u"4-1437290-1"_s, u"1473416-1"_s, u"4-1437290-0"_s};
        const QStringList contacts{u"3-1447221-3"_s, u"3-1447221-4"_s, u"3-1447221-5"_s};
        const auto plug = u"4-1437284-3"_s;
        addCatalogSelectorParts(sequential);
        for (const auto &pn : housings) {
            const auto before = record(enriched, pn);
            const auto after = record(sequential, pn);
            QCOMPARE(after.value(u"compatibleMates"), before.value(u"compatibleMates"));
            QCOMPARE(after.value(u"applicationAliases"), before.value(u"applicationAliases"));
            const auto beforeSources = before.value(u"sources").toArray();
            const auto afterSources = after.value(u"sources").toArray();
            QVERIFY(afterSources.size() > beforeSources.size());
            for (qsizetype i = 0; i < beforeSources.size(); ++i) QCOMPARE(afterSources.at(i), beforeSources.at(i));
            const auto *housing = sequential.connectorPart(pn);
            QVERIFY(housing);
            QCOMPARE(housing->terminals, contacts);
            QCOMPARE(housing->plugs, QStringList{plug});
            QVERIFY(housing->seals.isEmpty());
            QCOMPARE(compatibleConnectorAccessories(sequential, after, u"contact").size(), size_t(3));
            QCOMPARE(compatibleConnectorAccessories(sequential, after, u"cavity-plug").size(), size_t(1));
        }
        for (const auto &pn : contacts) {
            const auto *contact = sequential.pinPart(PinPartKind::Terminal, pn);
            QVERIFY(contact);
            // Never project a false unconditional fit envelope from the bands.
            QVERIFY(!contact->wireMin && !contact->wireMax && !contact->insulationMinMm && !contact->insulationMaxMm);
            for (double area : {0.3, 0.35, 0.5, 0.75, 1.25})
                QCOMPARE(calc::wireSizeFit(*contact, Gauge{area, GaugeSystem::Mm2}), calc::Fit::Unknown);
            for (double od : {1.4, 1.6, 1.9, 2.2})
                QCOMPARE(calc::insulationFit(*contact, od), calc::Fit::Unknown);
        }
        QVERIFY(sequential.pinPart(PinPartKind::Plug, plug));
        const auto dispute = record(sequential, u"6473423-1"_s);
        QCOMPARE(dispute.value(u"verification").toString(), u"conflict"_s);
        QVERIFY(!dispute.contains(u"keyCode"));
        const auto keep = cat::apply(enriched, sequentialPreview);
        for (const auto &pn : housings) QCOMPARE(record(keep, pn), record(enriched, pn));
        auto locked = enriched;
        const QJsonObject custom{{u"schemaVersion"_s, 1}, {u"category"_s, u"contacts-seals-plugs"_s},
            {u"type"_s, u"contact"_s}, {u"manufacturer"_s, u"Test-only custom"_s},
            {u"partNumber"_s, u"CUSTOM-KEEP"_s}, {u"description"_s, u"Custom retained"_s}};
        locked.catalogParts.push_back(custom);
        for (auto &part : locked.catalogParts)
            if (part.value(u"partNumber").toString() == housings.at(1)) {
                part[u"locked"] = true;
                part[u"notes"] = u"User-specific notes"_s;
            }
        const auto lockedPreview = cat::previewPack(data, locked);
        QVERIFY2(lockedPreview.error.isEmpty(), qPrintable(lockedPreview.error));
        for (const auto &row : lockedPreview.rows)
            if (row.incoming.value(u"partNumber").toString() == housings.at(1)) QVERIFY(row.change == cat::Change::Locked);
        const auto retained = cat::apply(locked, lockedPreview, conflicts(sequentialPreview));
        QCOMPARE(record(retained, housings.at(1)),
                 record(locked, housings.at(1)));
        const auto *keptCustom = catalogPartByReference(retained, catalogReference(custom));
        QVERIFY(keptCustom);
        QCOMPARE(*keptCustom, custom);
        for (const auto &row : sequentialPreview.rows) {
            if (row.incoming.value(u"type").toString() != u"header") continue;
            auto earlier = row.existing;
            auto current = row.incoming;
            QCOMPARE(row.change, cat::Change::Conflict);
            QVERIFY(earlier.value(u"packVersion") != current.value(u"packVersion"));
            earlier.remove(u"packVersion"); current.remove(u"packVersion");
            QCOMPARE(earlier, current);
        }
        const auto csv = cat::exportCsv(fresh);
        const auto csvPreview = cat::previewCsv(csv, {});
        QVERIFY2(csvPreview.error.isEmpty(), qPrintable(csvPreview.error));
        const auto restored = cat::apply({}, csvPreview);
        QVERIFY(restored.catalogParts == fresh.catalogParts);
        QCOMPARE(cat::exportCsv(restored), csv);
        const auto repeat = cat::previewPack(data, fresh);
        QVERIFY2(repeat.error.isEmpty(), qPrintable(repeat.error));
        for (const auto &row : repeat.rows) QVERIFY(row.change == cat::Change::Duplicate);

        // A deliberately tiny temporary harness, not the user's Pro8 project.
        // A wire between two logical pins consumes two contacts; one explicitly
        // plugged unused cavity consumes one plug, not the bag of 50,000.
        Harness sample;
        Connector housing;
        housing.id = u"test-housing"_s; housing.label = u"Test A"_s;
        housing.manufacturer = u"TE Connectivity"_s; housing.partNumber = housings.front();
        const auto housingRecord = record(fresh, housing.partNumber);
        housing.extra[u"catalogRef"] = catalogReference(housingRecord);
        housing.gender = Gender::Female;
        for (int i = 1; i <= 34; ++i) {
            Pin pin;
            pin.id = u"p%1"_s.arg(i); pin.label = QString::number(i);
            housing.pins.push_back(pin);
        }
        housing.pins[0].terminalPartNumber = contacts.at(0);
        housing.pins[1].terminalPartNumber = contacts.at(2);
        housing.pins[2].isCavityPlug = true;
        housing.pins[2].plugPartNumber = plug;
        sample.connectors = {housing};
        Wire wire;
        wire.id = u"test-wire"_s; wire.name = u"Test wire"_s;
        wire.endA = PinRef{housing.id, housing.pins[0].id}; wire.endB = PinRef{housing.id, housing.pins[1].id};
        wire.gauge = Gauge{0.3, GaugeSystem::Mm2}; wire.baseColor = u"Red"_s; wire.lengthOverrideMm = 100;
        sample.wires = {wire};
        sample.library = usedLibraryEntries(sample, sequential);
        for (const auto &pn : {housing.partNumber, contacts.at(0), contacts.at(2), plug}) {
            QVERIFY(!record(sample.library, pn).isEmpty());
            QCOMPARE(record(sample.library, pn), record(sequential, pn));
        }
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath(u"pro8-validation.tbh"_s);
        QString error;
        QVERIFY2(writeTbhFile(path, sample, &error), qPrintable(error));
        const auto reopened = readTbhFile(path, &error);
        QVERIFY2(reopened, qPrintable(error));
        QCOMPARE(reopened->connectors, sample.connectors);
        QCOMPARE(reopened->wires, sample.wires);
        QVERIFY(reopened->library.catalogParts == sample.library.catalogParts);
        HarnessModel model;
        model.reset(*reopened);
        const auto result = bom::buildBom(model.harness(), model.library());
        int plugs = 0, terminals = 0, seals = 0;
        for (const auto &part : result.parts) {
            if (part.category == bom::PartCategory::CavityPlug) {
                QCOMPARE(part.partNumber, plug); plugs += part.quantity;
            }
            if (part.category == bom::PartCategory::Terminal) {
                QVERIFY(part.partNumber == contacts.at(0) || part.partNumber == contacts.at(2));
                terminals += part.quantity;
            }
            if (part.category == bom::PartCategory::Seal) seals += part.quantity;
        }
        QCOMPARE(plugs, 1); QCOMPARE(terminals, 2); QCOMPARE(seals, 0);
        QCOMPARE(calc::wireSizeFit(*model.library().pinPart(PinPartKind::Terminal, contacts.at(2)), wire.gauge), calc::Fit::Unknown);
        QCOMPARE(record(reopened->library, contacts.at(2)).value(u"details"), record(fresh, contacts.at(2)).value(u"details"));
    }

    void selectorRecordsUseSourceIdentityAndKeepEvidence();
};

#ifndef Q_MOC_RUN
void TestCatalogCsv::selectorRecordsUseSourceIdentityAndKeepEvidence()
{
    const auto raw = deserializeLibrary(R"({
        "catalogParts":[
            {"schemaVersion":1,"category":"sleeving","type":"self-wrap-sleeve",
             "manufacturer":"Fixture","partNumber":"0001","family":"Sleeve",
             "applicationMinMm":4,"applicationMaxMm":8,"productUrl":"https://example.com/sleeve"},
            {"schemaVersion":1,"category":"heat-shrink","type":"shrink-tubing",
             "manufacturer":"Fixture","partNumber":"0002","expandedMm":10},
            {"schemaVersion":1,"category":"connectors","type":"connector",
             "manufacturer":"Fixture","partNumber":"0003","cavities":["A","B"],"terminals":["0004"]},
            {"schemaVersion":1,"category":"contacts-seals-plugs","type":"contact",
             "manufacturer":"Fixture","partNumber":"0004","wireFrom":"22 AWG"},
            {"schemaVersion":1,"category":"wires-cables","type":"wire",
             "manufacturer":"Fixture","partNumber":"0005","details":{"gauge":"22 AWG","insulatedOdMm":1.7}},
            {"schemaVersion":1,"category":"wires-cables","type":"cable",
             "manufacturer":"Fixture","partNumber":"0006","jacketMm":5.5,"conductorCount":2},
            {"schemaVersion":1,"category":"wires-cables","type":"cable",
             "manufacturer":"Fixture","partNumber":"0007","jacketMm":4.8}
        ]})", nullptr);
    QVERIFY(raw);
    HarnessModel model;
    model.setUserLibrary(*raw);
    QVERIFY(model.userLibrary().sleevings.empty());
    const QString id = catalogReference(raw->catalogParts.front());
    const Library &resolved = model.library();
    QCOMPARE(resolved.sleevings.size(), size_t(2));
    const Sleeving *wrap = resolved.sleeving(id);
    QVERIFY(wrap);
    QVERIFY(!wrap->recoveredDiameterMm);
    QCOMPARE(wrap->innerDiameterMm, 0.0);
    QCOMPARE(calc::checkSleeving(*wrap, 3, 10), calc::SleevingFit::BelowApplicationRange);
    QCOMPARE(calc::checkSleeving(*wrap, 8, 10), calc::SleevingFit::Fits);
    QCOMPARE(calc::checkSleeving(*wrap, 9, 10), calc::SleevingFit::TooSmall);
    QVERIFY(!calc::recommendSleeving(resolved, wrap->family, 3, 10).sleeving);
    const Sleeving *shrink = resolved.sleeving(catalogReference(raw->catalogParts[1]));
    QVERIFY(shrink);
    QCOMPARE(calc::checkSleeving(*shrink, 5, 10), calc::SleevingFit::Unknown);
    QCOMPARE(resolved.connectorPart(u"0003"_s)->cavityLabels, QStringList({u"A"_s, u"B"_s}));
    QVERIFY(resolved.pinPart(PinPartKind::Terminal, u"0004"_s));
    QCOMPARE(resolved.wireTypes.front().outerDiameters.front().odMm, 1.7);
    QCOMPARE(catalogCables(resolved, 2).size(), size_t(1));
    QVERIFY(catalogCables(resolved, 3).empty());
    QVERIFY(catalogCables(resolved, 0).empty());

    Harness harness;
    harness.layoutNodes = {{u"a"_s, LayoutNodeType::Branch, {}, {0, 0}, {}, {}},
                           {u"b"_s, LayoutNodeType::Branch, {}, {10, 0}, {}, {}}};
    LayoutSegment segment;
    segment.id = u"seg"_s;
    segment.nodeA = u"a"_s;
    segment.nodeB = u"b"_s;
    segment.lengthMm = 400;
    segment.sleevingId = id;
    harness.layoutSegments = {segment};
    const auto result = bom::buildBom(harness, model.library());
    QCOMPARE(result.sleeving.size(), size_t(1));
    QCOMPARE(result.sleeving.front().sizeLabel, u"0001"_s);
    QCOMPARE(result.sleeving.front().lengthMm, 400.0);
    harness.library = usedLibraryEntries(harness, model.library());
    QCOMPARE(harness.library.catalogParts.size(), size_t(1));
    const auto stored = deserializeHarness(serializeHarness(harness), nullptr);
    QVERIFY(stored);
    HarnessModel withoutUserCatalog;
    withoutUserCatalog.reset(*stored);
    QVERIFY(withoutUserCatalog.library().sleeving(id));
    QVERIFY(withoutUserCatalog.library().catalogParts == harness.library.catalogParts);

    Library successor = *raw;
    successor.catalogParts[0][u"applicationMaxMm"] = 25.0;
    withoutUserCatalog.setUserLibrary(successor);
    QCOMPARE(calc::checkSleeving(*withoutUserCatalog.library().sleeving(id), 9, 10), calc::SleevingFit::TooSmall);
    QCOMPARE(withoutUserCatalog.userLibrary().catalogParts.front().value(u"applicationMaxMm").toDouble(), 25.0);

    harness.library = {};
    model.reset(std::move(harness));
    model.setUserLibrary({});
    QVERIFY(model.library().sleeving(id));
    QCOMPARE(model.harness().library.catalogParts.size(), size_t(1));
}
#endif

QTEST_GUILESS_MAIN(TestCatalogCsv)
#include "tst_catalogcsv.moc"
