// SPDX-License-Identifier: GPL-3.0-or-later
#include "SampleHarness.h"
#include "bom/Bom.h"
#include "calc/WireLength.h"
#include "bom/BomCsv.h"
#include "calc/Protection.h"
#include "model/ConnectorCatalog.h"
#include "model/Library.h"
#include "io/HarnessJson.h"

#include <QJsonArray>
#include <QTest>

#include <algorithm>
#include <cmath>
#include <numbers>

using namespace tbh;
using namespace tbh::bom;
using namespace tbh::testing;

namespace {

const PartLine *findPart(const Bom &bom, PartCategory category, const QString &pn)
{
    for (const PartLine &p : bom.parts) {
        if (p.category == category && p.partNumber == pn)
            return &p;
    }
    return nullptr;
}

} // namespace

class TestBom : public QObject
{
    Q_OBJECT

private slots:
    void bootRequiresExactSelectedBackshell()
    {
        const auto evidence = [](const QString &field, const QStringList &variants) {
            return QJsonObject{{u"authority"_s, u"manufacturer"_s}, {u"url"_s, u"https://example.org/drawing"_s},
                {u"fields"_s, QJsonArray{field}}, {u"applicableVariants"_s, QJsonArray::fromStringList(variants)}};
        };
        const auto record = [](const QString &category, const QString &type, const QString &number) {
            return QJsonObject{{u"category"_s, category}, {u"type"_s, type}, {u"partNumber"_s, number},
                {u"manufacturer"_s, u"Maker"_s}, {u"verification"_s, u"source-backed"_s}};
        };
        const auto housing = record(u"connectors"_s, u"connector"_s, u"H70-A"_s);
        auto backshell = record(u"boots-backshells"_s, u"backshell"_s, u"A70"_s);
        backshell[u"compatibleConnectors"] = QJsonArray{u"H70-A"_s};
        backshell[u"sources"] = QJsonArray{evidence(u"compatibleConnectors"_s, {u"H70-A"_s})};
        auto boot = record(u"boots-backshells"_s, u"connector-boot"_s, u"B70"_s);
        boot[u"bootKind"] = u"70-degree"_s;
        boot[u"compatibleConnectors"] = QJsonArray{u"H70-A"_s};
        boot[u"details"] = QJsonObject{{u"requiredBackshells"_s, QJsonArray{catalogReference(backshell)}}};
        boot[u"sources"] = QJsonArray{evidence(u"compatibleConnectors"_s, {u"H70-A"_s}),
            evidence(u"details.requiredBackshells"_s, {u"A70"_s})};
        Library library;
        library.catalogParts = {housing, backshell, boot};
        const ConnectorBootIndex boots(library);
        QCOMPARE(boots.status(housing), ConnectorBootStatus::ViaAdapter);
        QVERIFY(boots.exact(housing).empty());
        QCOMPARE(boots.adapted(housing).size(), size_t(1));
        Harness h;
        h.connectors = {connector(u"c"_s, 2)};
        auto &c = h.connectors.front();
        c.partNumber = u"H70-A"_s;
        c.manufacturer = u"Maker"_s;
        c.extra[u"catalogRef"] = catalogReference(housing);
        c.extra[u"bootPartNumber"] = u"B70"_s;
        c.extra[u"bootCatalogRef"] = catalogReference(boot);
        QVERIFY(boots.assignable(housing, c).empty());
        QVERIFY(!findPart(buildBom(h, library), PartCategory::Boot, u"B70"_s));
        c.backshellPartNumber = u"A70"_s;
        QVERIFY(boots.assignable(housing, c).empty());
        c.extra[u"backshellCatalogRef"] = catalogReference(backshell);
        QCOMPARE(boots.assignable(housing, c).size(), size_t(1));
        const auto ordered = buildBom(h, library);
        const auto *bootLine = findPart(ordered, PartCategory::Boot, u"B70"_s);
        const auto *backshellLine = findPart(ordered, PartCategory::Backshell, u"A70"_s);
        QVERIFY(bootLine && backshellLine);
        QCOMPARE(bootLine->quantity, 1);
        QCOMPARE(backshellLine->quantity, 1);
        c.backshellPartNumber = u"A70-OTHER"_s;
        QVERIFY(boots.assignable(housing, c).empty());
        auto ambiguous = library;
        ambiguous.catalogParts.push_back(backshell);
        QCOMPARE(ConnectorBootIndex(ambiguous).status(housing), ConnectorBootStatus::Unverified);
    }

    void singlePoleIntegralContact()
    {
        // One wire, two one-piece connectors and zero loose terminals.
        Library lib;
        lib.catalogParts = {QJsonObject{
            {u"schemaVersion"_s, 1}, {u"category"_s, u"connectors"_s}, {u"type"_s, u"connector"_s},
            {u"manufacturer"_s, u"Maker"_s}, {u"partNumber"_s, u"FIXED-1"_s},
            {u"verification"_s, u"source-backed"_s}, {u"cavityCount"_s, 1},
            {u"details"_s, QJsonObject{{u"integralContact"_s, true}}},
            {u"sources"_s, QJsonArray{QJsonObject{{u"authority"_s, u"manufacturer"_s},
                                                   {u"url"_s, u"https://example.org/fixed"_s}}}}}};
        auto &part = lib.catalogParts.front();
        Harness h;
        h.connectors = {connector(u"a"_s, 1), connector(u"b"_s, 1)};
        for (auto &c : h.connectors) {
            c.manufacturer = u"Maker"_s;
            c.partNumber = u"FIXED-1"_s;
            c.extra[u"catalogRef"] = catalogReference(part);
        }
        h.wires = {wire(u"w"_s, PinRef{u"a"_s, u"a1"_s}, PinRef{u"b"_s, u"b1"_s})};
        const auto terminals = [&] {
            int result = 0;
            for (const auto &line : buildBom(h, lib).parts)
                if (line.category == PartCategory::Terminal) result += line.quantity;
            return result;
        };
        QCOMPARE(terminals(), 0);
        auto &a = h.connectors.front();
        a.factory = true;
        QCOMPARE(terminals(), 0);
        a.pins.front().terminalPartNumber = u"EXPLICIT"_s;
        auto bom = buildBom(h, lib);
        QVERIFY(findPart(bom, PartCategory::Terminal, u"EXPLICIT"_s));
        QCOMPARE(terminals(), 1);
        a.pins.front().terminalPartNumber.clear();
        a.extra.remove(u"catalogRef");
        QCOMPARE(terminals(), 1); // Manual identity keeps the normal warning.
        part[u"verification"] = u"conflict"_s;
        QCOMPARE(terminals(), 2);
        part[u"verification"] = u"source-backed"_s;
        part[u"terminals"] = QJsonArray{u"LOOSE"_s};
        QCOMPARE(terminals(), 2);
        part.remove(u"terminals");
        part.remove(u"details");
        QCOMPARE(terminals(), 2);
    }

    void connectorBootIdentityAndPurchase()
    {
        // Synthetic supplier records. An adapter is part of the housing, never a boot.
        const QJsonArray evidence{QJsonObject{{u"url"_s, u"https://example.org/drawing"_s},
            {u"authority"_s, u"manufacturer"_s}}};
        const QJsonObject base{{u"schemaVersion"_s, 1}, {u"category"_s, u"connectors"_s},
            {u"type"_s, u"connector"_s}, {u"manufacturer"_s, u"Maker"_s}, {u"partNumber"_s, u"H4"_s},
            {u"verification"_s, u"source-backed"_s}, {u"cavityCount"_s, 4}, {u"sources"_s, evidence}};
        auto adapter = base;
        adapter[u"partNumber"] = u"H4-ADAPTER"_s;
        const QJsonObject boot{{u"schemaVersion"_s, 1}, {u"category"_s, u"boots-backshells"_s},
            {u"type"_s, u"connector-boot"_s}, {u"manufacturer"_s, u"Supplier"_s},
            {u"partNumber"_s, u"B4"_s}, {u"verification"_s, u"source-backed"_s},
            {u"bootKind"_s, u"straight"_s}, {u"description"_s, u"Test boot"_s}, {u"sources"_s, evidence},
            {u"compatibleConnectors"_s, QJsonArray{u"H4-ADAPTER"_s}},
            {u"details"_s, QJsonObject{{u"compatibleConnectorManufacturer"_s, u"Maker"_s}}}};
        Library library;
        library.catalogParts = {base, adapter, boot};
        QVERIFY(assignableConnectorBoots(library, base).empty());
        QCOMPARE(assignableConnectorBoots(library, adapter).size(), size_t(1));
        const auto selected = catalogSelection(library, boot);
        QCOMPARE(selected.path, CatalogSelectionPath::ConnectorBoot);
        QCOMPARE(selected.contexts, QStringList{u"Maker H4-ADAPTER"_s});
        auto &candidate = library.catalogParts.back();
        candidate.remove(u"details");
        QVERIFY(assignableConnectorBoots(library, adapter).empty());
        candidate[u"manufacturer"] = u"Maker"_s;
        QCOMPARE(assignableConnectorBoots(library, adapter).size(), size_t(1));
        candidate[u"verification"] = u"conflict"_s;
        QVERIFY(assignableConnectorBoots(library, adapter).empty());
        candidate = boot;
        candidate[u"compatibleConnectors"] = QJsonArray{u"H4-*"_s};
        QVERIFY(assignableConnectorBoots(library, adapter).empty());
        candidate = boot;
        candidate.remove(u"bootKind");
        QVERIFY(assignableConnectorBoots(library, adapter).empty());
        candidate = boot;
        for (const auto &key : {u"authority"_s, u"status"_s, u"fields"_s}) {
            auto source = evidence.first().toObject();
            if (key == u"authority") source[key] = u"distributor"_s;
            if (key == u"status") source[key] = u"superseded"_s;
            if (key == u"fields") source[key] = QJsonArray{u"color"_s};
            candidate[u"sources"] = QJsonArray{source};
            QVERIFY(assignableConnectorBoots(library, adapter).empty());
        }
        candidate = boot;
        candidate.remove(u"sources");
        QVERIFY(assignableConnectorBoots(library, adapter).empty());
        candidate = boot;
        library.catalogParts.push_back(boot);
        QVERIFY(assignableConnectorBoots(library, adapter).empty());
        library.catalogParts.pop_back();

        Harness h;
        for (const auto &id : {u"J1"_s, u"J2"_s, u"J3"_s}) {
            auto c = connector(id, 4);
            c.manufacturer = u"Maker"_s;
            c.partNumber = u"H4-ADAPTER"_s;
            c.extra[u"catalogRef"] = catalogReference(adapter);
            h.connectors.push_back(c);
        }
        h.connectors.back().factory = true;
        const Bom bare = buildBom(h, library);
        QCOMPARE(bare.parts.size(), size_t(1));
        QCOMPARE(bare.parts.front().partNumber, u"H4-ADAPTER"_s);
        QCOMPARE(bare.parts.front().quantity, 2);
        for (auto &c : h.connectors) {
            c.extra[u"bootPartNumber"] = u"B4"_s;
            c.extra[u"bootCatalogRef"] = catalogReference(boot);
        }
        h.connectors.front().backshellPartNumber = u"BACK"_s;
        h.library = usedLibraryEntries(h, library);
        QCOMPARE(h.library.catalogParts.size(), size_t(2));
        QString error;
        const auto saved = io::deserializeHarness(io::serializeHarness(h), &error);
        QVERIFY2(saved, qPrintable(error));
        QCOMPARE(saved->connectors, h.connectors);
        const Bom installed = buildBom(*saved, saved->library);
        const auto *line = findPart(installed, PartCategory::Boot, u"B4"_s);
        QVERIFY(line);
        QCOMPARE(line->quantity, 2);
        QCOMPARE(line->references, (QStringList{u"J1"_s, u"J2"_s}));
        QVERIFY(findPart(installed, PartCategory::Backshell, u"BACK"_s));
        QVERIFY(sectionToCsv(installed, CsvSection::Parts, Units::Millimeters).contains(u"Connector boot,B4,"));

        // A stale housing association stays recoverable, but cannot order a boot.
        h.connectors.resize(1);
        auto &changed = h.connectors.front();
        changed.partNumber = u"H4"_s;
        changed.extra[u"catalogRef"] = catalogReference(base);
        const auto stale = usedLibraryEntries(h, library);
        QVERIFY(catalogPartByReference(stale, catalogReference(boot)));
        const Bom review = buildBom(h, stale);
        QVERIFY(!findPart(review, PartCategory::Boot, u"B4"_s));
        const auto *warning = findPart(review, PartCategory::Boot, {});
        QVERIFY(warning && warning->description.contains(u"B4"));
        QCOMPARE(review.flaggedCount(), 1);
        changed.extra.remove(u"bootPartNumber");
        changed.extra.remove(u"bootCatalogRef");
        QCOMPARE(buildBom(h, library).flaggedCount(), 0);
    }

    void helicalTapeQuantityAndRoundTrip()
    {
        Harness h = bomSample();
        Library library = bomLibrary();
        // Synthetic test-only part, never distributed as a manufacturer record.
        const QJsonObject tape{{u"schemaVersion"_s, 1}, {u"category"_s, u"tape-wrap"_s}, {u"type"_s, u"tape"_s},
            {u"manufacturer"_s, u"Test only"_s}, {u"partNumber"_s, u"T-001"_s}, {u"family"_s, u"Test wrap"_s},
            {u"verification"_s, u"source-backed"_s}, {u"tapeWidthMm"_s, 19}, {u"tapeThicknessMm"_s, 0.25},
            {u"packageLengthMm"_s, 1000}};
        library.catalogParts.push_back(tape);
        ProtectionLayer layer;
        layer.id = u"wrap"_s;
        layer.sleevingId = catalogReference(tape);
        layer.measuredUnderlayMm = 12;
        layer.tapeOverlapPercent = 50;
        layer.tapeStartTurns = 1;
        layer.tapeEndTurns = 2;
        auto &branch = h.layoutSegments.front();
        branch.protectionLayers = {layer};
        const double expected = 300.0 / 9.5 * std::hypot(std::numbers::pi * 12, 9.5) + 3 * std::numbers::pi * 12;
        auto stack = calc::evaluateProtection(branch, library, {}, 0);
        QVERIFY(!stack.layers[0].tapeQuantityUnknown);
        QVERIFY(std::abs(stack.layers[0].cutLengthMm - expected) < 1e-8);
        QCOMPARE(*stack.sections[0].outerDiameterMm, 13.0);
        auto bom = buildBom(h, library);
        const auto row = [&](const Bom &b) -> const SleevingLine & {
            return *std::find_if(b.sleeving.begin(), b.sleeving.end(), [&](const auto &line) { return line.sleevingId == layer.sleevingId; });
        };
        QCOMPARE(row(bom).piecesWithoutLength, 0);
        QVERIFY(std::abs(row(bom).lengthWithWasteMm - expected * 1.05) < 1e-8);
        QCOMPARE(*row(bom).rolls, 2);
        library.catalogParts.front()[u"verification"]=u"unreviewed"_s;
        auto estimated=buildBom(h,library);
        QCOMPARE(*row(estimated).rolls,2);
        QVERIFY(row(estimated).rollsEstimated);
        library.catalogParts.front()[u"verification"]=u"source-backed"_s;
        branch.protectionLayers[0].tapeWastePercent = 12.0;
        branch.protectionLayers[0].tapeClockwise = false;
        bom = buildBom(h, library);
        QVERIFY(std::abs(row(bom).lengthWithWasteMm - expected * 1.12) < 1e-8);
        h.library = usedLibraryEntries(h, library);
        QCOMPARE(h.library.catalogParts.size(), size_t(1));
        QString error;
        const auto reopened = io::deserializeHarness(io::serializeHarness(h), &error);
        QVERIFY2(reopened, qPrintable(error));
        QVERIFY(*reopened == h);
        library.catalogParts[0].remove(u"tapeWidthMm");
        bom = buildBom(h, library);
        QCOMPARE(row(bom).piecesWithoutLength, 1);
        QVERIFY(!row(bom).rolls);
        branch.protectionLayers[0].cutLengthOverrideMm = 1500;
        branch.protectionLayers[0].cutLengthReason = u"Measured sample"_s;
        bom = buildBom(h, library);
        QCOMPARE(row(bom).lengthMm, 1500.0);
        QCOMPARE(row(bom).piecesWithoutLength, 0);
        QVERIFY(!calc::helicalWrapLength(12, 19, 100, 300));
    }

    void protectionCoverageAddsCutLengthsAndWasteOnce()
    {
        Harness h = bomSample();
        Library library = bomLibrary();
        library.sleevings.push_back(Sleeving{u"protection"_s, u"Test shrink"_s, SleevingKind::HeatShrink,
                                            u"TEST-001"_s, 15.0, 6.0, false, {{u"axialChange"_s, -10.0}}});
        ProtectionLayer layer;
        layer.id = u"partial"_s;
        layer.sleevingId = u"protection"_s;
        layer.lengthMm = 90.0;
        layer.fromNodeB = true;
        layer.offsetMm = 5;
        layer.visible = false;
        layer.cutLengthOverrideMm = 102.0;
        layer.cutLengthReason = u"Axial and trim allowance"_s;
        h.layoutSegments.front().protectionLayers.push_back(layer);
        ProtectionLayer full = layer;
        full.id = u"whole"_s;
        full.lengthMm.reset();
        full.cutLengthOverrideMm.reset();
        full.cutLengthReason.clear();
        h.layoutSegments.front().protectionLayers.push_back(full);
        const Bom bom = buildBom(h, library);
        const auto it = std::find_if(bom.sleeving.begin(), bom.sleeving.end(), [&](const SleevingLine &line) {
            return line.sleevingId == layer.sleevingId;
        });
        QVERIFY(it != bom.sleeving.end());
        QCOMPARE(it->pieces, 2);
        QCOMPARE(it->lengthMm, h.layoutSegments.front().lengthMm / 0.9 + 102.0);
        QCOMPARE(it->lengthWithWasteMm, it->lengthMm * (1 + h.settings.wasteFactorSleevingPercent / 100));
        QVERIFY(std::any_of(bom.sleeving.begin(), bom.sleeving.end(), [&](const SleevingLine &line) {
            return line.sleevingId == h.layoutSegments.front().sleevingId;
        }));
    }

    void wireTotals()
    {
        const Bom bom = buildBom(bomSample(), bomLibrary());
        QCOMPARE(bom.wires.size(), size_t(2));
        const WireLine &red = bom.wires[0];
        QCOMPARE(red.baseColor, u"RED"_s);
        QCOMPARE(red.pieces, 2);
        QCOMPARE(red.lengthMm, 1270.0);          // 810 + 460
        QCOMPARE(red.lengthWithWasteMm, 1333.5); // 1270 * 1.05
        QCOMPARE(red.piecesWithoutLength, 0);
        const WireLine &black = bom.wires[1];
        QCOMPARE(black.pieces, 3);
        QCOMPARE(black.lengthMm, 1105.0);           // 105 + 1000; w5 unrouted
        QCOMPARE(black.lengthWithWasteMm, 1160.25); // 1105 * 1.05
        QCOMPARE(black.piecesWithoutLength, 1);
    }

    void wasteFactorFromSettings()
    {
        Harness h = bomSample();
        h.settings.wasteFactorWirePercent = 10;
        h.settings.wasteFactorSleevingPercent = 0;
        const Bom bom = buildBom(h, bomLibrary());
        QCOMPARE(bom.wires[0].lengthWithWasteMm, 1397.0); // 1270 * 1.10
        QCOMPARE(bom.sleeving[0].lengthWithWasteMm, 750.0);
    }

    void cutList()
    {
        const Bom bom = buildBom(bomSample(), bomLibrary());
        QCOMPARE(bom.cutList.size(), size_t(5));
        QCOMPARE(bom.cutList[0].cutMm, std::optional<double>(810.0));
        QCOMPARE(bom.cutList[0].endA, u"ECU : 1"_s);
        QCOMPARE(bom.cutList[0].endB, u"SENSOR : 1"_s);
        QVERIFY(bom.cutList[3].overridden);
        QCOMPARE(bom.cutList[3].cutMm, std::optional<double>(1000.0));
        QVERIFY(!bom.cutList[4].cutMm); // w5 not routed
    }

    void sleevingTotals()
    {
        const Bom bom = buildBom(bomSample(), bomLibrary());
        QCOMPARE(bom.sleeving.size(), size_t(3));
        QCOMPARE(bom.sleeving[0].sizeLabel, u"1/4 in"_s);
        QCOMPARE(bom.sleeving[0].pieces, 2);
        QCOMPARE(bom.sleeving[0].lengthMm, 750.0);          // 300 + 450
        QCOMPARE(bom.sleeving[0].lengthWithWasteMm, 787.5); // 750 * 1.05
        QCOMPARE(bom.sleeving[1].lengthWithWasteMm, 126.0); // 120 * 1.05
        QVERIFY(!bom.sleeving[2].known);                    // id not in the library
        QCOMPARE(bom.sleeving[2].lengthMm, 80.0);
    }

    void parts()
    {
        const Bom bom = buildBom(bomSample(), bomLibrary());
        QCOMPARE(findPart(bom, PartCategory::Connector, u"ECU-PN"_s)->quantity, 1);
        QCOMPARE(findPart(bom, PartCategory::Connector, u"ECU-PN"_s)->description, u"ECU header"_s);
        const PartLine *noPn = findPart(bom, PartCategory::Connector, {});
        QCOMPARE(noPn->quantity, 2);
        QCOMPARE(noPn->references, (QStringList{u"SENSOR"_s, u"LAMP"_s}));
        // Terminals: T-1 on ecu1-3, T-2 on sensor1-2, ring RING-6 on w3; missing on ecu4, lamp1.
        QCOMPARE(findPart(bom, PartCategory::Terminal, u"T-1"_s)->quantity, 3);
        QCOMPARE(findPart(bom, PartCategory::Terminal, u"T-2"_s)->quantity, 2);
        QCOMPARE(findPart(bom, PartCategory::Terminal, u"RING-6"_s)->quantity, 1);
        QCOMPARE(findPart(bom, PartCategory::Terminal, {})->quantity, 2);
        QCOMPARE(findPart(bom, PartCategory::Terminal, {})->references, (QStringList{u"ECU : 4"_s, u"LAMP : 1"_s}));
        QCOMPARE(findPart(bom, PartCategory::Seal, u"S-1"_s)->quantity, 2);
        // ecu5 is a cavity plug (no seal): counted from its plug part number.
        QCOMPARE(findPart(bom, PartCategory::CavityPlug, u"PLUG-1"_s)->quantity, 1);
        QCOMPARE(findPart(bom, PartCategory::Splice, u"SPL-1"_s)->quantity, 1);
        // Order: category, then part number, "(no part number)" last.
        QCOMPARE(bom.parts.front().category, PartCategory::Connector);
        QCOMPARE(bom.parts.front().partNumber, u"ECU-PN"_s);
        QVERIFY(bom.parts[1].partNumber.isEmpty());
    }

    void factoryItemsAreNotCounted()
    {
        // An add-on to a factory harness: SENSOR is a factory connector; w1, w2 and w3 are
        // factory wires, so splice S1 and the ring terminal (only factory wires) exist too.
        // w4 (ECU 3 to SENSOR 2, override 1000 mm) and w5 (ECU 4 to LAMP, unrouted) are built.
        Harness h = bomSample();
        h.connectors[1].factory = true;
        for (Wire &w : h.wires)
            w.factory = w.id == u"w1"_s || w.id == u"w2"_s || w.id == u"w3"_s;
        h.freeEnds.push_back(FreeEnd{u"cut"_s, FreeEndKind::Cut, {}, u"X-1"_s, {}});
        const Bom bom = buildBom(h, bomLibrary());

        QCOMPARE(bom.cutList.size(), size_t(2));
        QCOMPARE(bom.cutList[0].wireId, u"w4"_s);
        QCOMPARE(bom.cutList[1].wireId, u"w5"_s);
        QCOMPARE(bom.wires.size(), size_t(1)); // the red group (w1, w2) is all factory
        QCOMPARE(bom.wires[0].pieces, 2);
        QCOMPARE(bom.wires[0].lengthMm, 1000.0); // w4's override; w5 unrouted
        QCOMPARE(bom.wires[0].piecesWithoutLength, 1);

        QCOMPARE(findPart(bom, PartCategory::Connector, u"ECU-PN"_s)->quantity, 1);
        QCOMPARE(findPart(bom, PartCategory::Connector, {})->references, (QStringList{u"LAMP"_s}));
        // Terminals only where a built wire lands: ecu3 (T-1), SENSOR pin 2 (T-2, in the
        // factory housing), and ecu4, lamp1 without a part number.
        QCOMPARE(findPart(bom, PartCategory::Terminal, u"T-1"_s)->quantity, 1);
        QCOMPARE(findPart(bom, PartCategory::Terminal, u"T-2"_s)->references, (QStringList{u"SENSOR : 2"_s}));
        QCOMPARE(findPart(bom, PartCategory::Terminal, {})->quantity, 2);
        QVERIFY(!findPart(bom, PartCategory::Terminal, u"RING-6"_s)); // only w3, a factory wire
        QVERIFY(!findPart(bom, PartCategory::Terminal, u"X-1"_s));    // cut ends never count
        QVERIFY(!findPart(bom, PartCategory::Seal, u"S-1"_s));        // ecu1, ecu2: factory wires
        QCOMPARE(findPart(bom, PartCategory::CavityPlug, u"PLUG-1"_s)->quantity, 1);
        QVERIFY(!findPart(bom, PartCategory::Splice, u"SPL-1"_s));
    }

    void factorySleevingOnlyWhenAddedByTheBuild()
    {
        // Factory wires w1, w2, w3 as in factoryItemsAreNotCounted. w4 (built) runs seg1 and
        // seg2, so those count. seg3 carries only w2 and w3, seg4 only w3: factory-only, so
        // their sleeving (seg3 "hs" 120, seg4 "missing" 80) is the factory harness's own.
        Harness h = bomSample();
        h.connectors[1].factory = true;
        for (Wire &w : h.wires)
            w.factory = w.id == u"w1"_s || w.id == u"w2"_s || w.id == u"w3"_s;
        LayoutAccessory tie;
        tie.id = u"t1"_s;
        tie.kind = AccessoryKind::Tie;
        tie.segmentId = u"seg3"_s;
        tie.partNumber = u"TIE-1"_s;
        h.accessories.push_back(tie);
        Bom bom = buildBom(h, bomLibrary());
        QCOMPARE(bom.sleeving.size(), size_t(1));
        QCOMPARE(bom.sleeving[0].sleevingId, u"pet-6"_s);
        QCOMPARE(bom.sleeving[0].lengthMm, 750.0); // seg1 300 + seg2 450
        // A tie the user placed on the factory loom always counts.
        QCOMPARE(findPart(bom, PartCategory::Tie, u"TIE-1"_s)->quantity, 1);

        // Sleeving added over the factory loom by this build: seg3's 120 mm shrink counts,
        // 120 * 1.05 = 126 with waste.
        h.layoutSegments[2].addOnSleeving = true;
        bom = buildBom(h, bomLibrary());
        QCOMPARE(bom.sleeving.size(), size_t(2));
        QCOMPARE(bom.sleeving[1].sleevingId, u"hs"_s);
        QCOMPARE(bom.sleeving[1].lengthMm, 120.0);
        QCOMPARE(bom.sleeving[1].lengthWithWasteMm, 126.0);
    }

    void labelsAndTies()
    {
        Harness h = bomSample();
        auto add = [&](const QString &id, AccessoryKind kind, const QString &segment, const QString &text,
                       const QString &partNumber, const QString &cover, double coverMm) {
            LayoutAccessory a;
            a.id = id;
            a.kind = kind;
            a.segmentId = segment;
            a.text = text;
            a.partNumber = partNumber;
            a.coverSleevingId = cover;
            a.coverLengthMm = coverMm;
            h.accessories.push_back(a);
        };
        add(u"a1"_s, AccessoryKind::Label, u"seg1"_s, u"ECU"_s, u"LBL-1"_s, u"hs"_s, 40);
        add(u"a2"_s, AccessoryKind::Label, u"seg2"_s, u"SENSOR"_s, u"LBL-1"_s, u"hs"_s, 40);
        add(u"a3"_s, AccessoryKind::Label, u"seg2"_s, u"LOGO"_s, u"LBL-2"_s, {}, 0); // no cover
        add(u"a4"_s, AccessoryKind::Tie, u"seg3"_s, {}, u"TIE-1"_s, u"pet-6"_s, 99); // ties have no cover
        const Bom bom = buildBom(h, bomLibrary());
        // Shrink "hs": seg3 120 + two covers 40 + 40 = 200 mm in 3 pieces; with waste 210.
        QCOMPARE(bom.sleeving[1].sleevingId, u"hs"_s);
        QCOMPARE(bom.sleeving[1].pieces, 3);
        QCOMPARE(bom.sleeving[1].lengthMm, 200.0);
        QCOMPARE(bom.sleeving[1].lengthWithWasteMm, 210.0);
        // PET is unchanged by the tie: 2 pieces, 750 mm.
        QCOMPARE(bom.sleeving[0].pieces, 2);
        QCOMPARE(bom.sleeving[0].lengthMm, 750.0);
        QCOMPARE(findPart(bom, PartCategory::Label, u"LBL-1"_s)->quantity, 2);
        QCOMPARE(findPart(bom, PartCategory::Label, u"LBL-1"_s)->references, (QStringList{u"ECU"_s, u"SENSOR"_s}));
        QCOMPARE(findPart(bom, PartCategory::Label, u"LBL-2"_s)->quantity, 1);
        QCOMPARE(findPart(bom, PartCategory::Tie, u"TIE-1"_s)->quantity, 1);
        // Labels and ties come after the other parts.
        QCOMPARE(bom.parts.back().category, PartCategory::Tie);

        // A backshell and its strain relief tie on the ECU; the tie joins the layout ties.
        h.connectors[0].backshellPartNumber = u"BS-1"_s;
        h.connectors[0].strainReliefPartNumber = u"TIE-1"_s;
        const Bom withBackshell = buildBom(h, bomLibrary());
        QCOMPARE(findPart(withBackshell, PartCategory::Backshell, u"BS-1"_s)->quantity, 1);
        QCOMPARE(findPart(withBackshell, PartCategory::Backshell, u"BS-1"_s)->references, QStringList{u"ECU"_s});
        QCOMPARE(findPart(withBackshell, PartCategory::Tie, u"TIE-1"_s)->quantity, 2);
        // Backshells right after the connectors.
        QCOMPARE(withBackshell.parts[2].category, PartCategory::Backshell);
    }

    // A bought cable: its conductors leave the wire lines (still in the cut list) and the
    // cable is one piece, the run its conductors share.
    void boughtCable()
    {
        Harness h = bomSample();
        Cable cb = cable(u"cb"_s, u"CAN"_s, {u"w1"_s, u"w2"_s});
        cb.source = CableSource::Bought;
        cb.partNumber = u"CBL-2"_s;
        h.cables = {cb};
        const Bom bom = buildBom(h, bomLibrary());
        // RED/WHT was w1 + w2 only: gone. BLK keeps w3 + w4 + w5.
        QCOMPARE(bom.wires.size(), size_t(1));
        QCOMPARE(bom.wires[0].baseColor, u"BLK"_s);
        QCOMPARE(bom.cutList.size(), size_t(5));
        QCOMPARE(bom.cutList[0].cables, QStringList{u"CAN"_s});
        QVERIFY(!bom.cutList[0].shield);
        // w1 (seg1, seg2) and w2 (seg1, seg3) share seg1: 300 mm (a multiple of 5);
        // with 5 % waste 315.
        QCOMPARE(bom.cables.size(), size_t(1));
        const CableLine &line = bom.cables[0];
        QCOMPARE(line.kind, CableLine::Kind::Cable);
        QCOMPARE(line.partNumber, u"CBL-2"_s);
        QCOMPARE(line.references, QStringList{u"CAN"_s});
        QCOMPARE(line.pieces, 1);
        QCOMPARE(line.lengthMm, 300.0);
        QCOMPARE(line.lengthWithWasteMm, 315.0);
        QCOMPARE(line.piecesWithoutLength, 0);

        // Already in the factory harness: not counted.
        for (Wire &w : h.wires)
            w.factory = w.id == u"w1"_s || w.id == u"w2"_s;
        QVERIFY(buildBom(h, bomLibrary()).cables.empty());
    }

    // A built twisted pair with a shield: conductors are wire (with the twist take-up), the
    // shield wire is braid, measured along the pair's run.
    void builtShieldedPair()
    {
        Harness h = bomSample();
        Cable cb = cable(u"cb"_s, u"TP"_s, {u"w1"_s, u"w4"_s});
        cb.shieldWireId = u"w2"_s;
        h.cables = {cb};
        const Bom bom = buildBom(h, bomLibrary());
        // RED/WHT: w1 only (w2 is the shield). w1 cut 850 with the take-up (tst_wirelength).
        QCOMPARE(bom.wires[0].pieces, 1);
        QCOMPARE(bom.wires[0].lengthMm, 850.0);
        // BLK unchanged: w3 105 + w4 1000 (override, no take-up); w5 unrouted.
        QCOMPARE(bom.wires[1].lengthMm, 1105.0);
        // Braid: run of w1 and w4, 750 mm; with 5 % waste 787.5. No part number: flagged.
        QCOMPARE(bom.cables.size(), size_t(1));
        QCOMPARE(bom.cables[0].kind, CableLine::Kind::ShieldBraid);
        QCOMPARE(bom.cables[0].lengthMm, 750.0);
        QCOMPARE(bom.cables[0].lengthWithWasteMm, 787.5);
        QCOMPARE(bom.flaggedCount(), buildBom(bomSample(), bomLibrary()).flaggedCount() + 1);
        const auto shield = std::find_if(bom.cutList.begin(), bom.cutList.end(),
                                         [](const CutLine &c) { return c.wireId == u"w2"_s; });
        QVERIFY(shield->shield);
        // Without a shield a built cable is only wire.
        h.cables[0].shieldWireId.clear();
        QVERIFY(buildBom(h, bomLibrary()).cables.empty());
    }

    void flagged()
    {
        // BLK group without length, connector and terminal lines without P/N, unknown sleeving.
        QCOMPARE(buildBom(bomSample(), bomLibrary()).flaggedCount(), 4);
    }

    void independentCutPurchaseBreakdown()
    {
        Harness h;
        h.connectors = {connector(u"a"_s,2),connector(u"b"_s,2)};
        h.layoutNodes = {node(u"left"_s, LayoutNodeType::Connector,u"a"_s),
                         node(u"right"_s, LayoutNodeType::Connector,u"b"_s)};
        h.layoutSegments = {segment(u"trunk"_s,u"left"_s,u"right"_s,1000)};
        h.wires = {wire(u"w1"_s,PinRef{u"a"_s,u"a1"_s},PinRef{u"b"_s,u"b1"_s})};
        h.settings.cutLengthAdderPercent = 20;
        h.settings.twistTakeUpPercent = 5;
        h.settings.wasteFactorWirePercent = 5;
        h.settings.calculatedLayTakeUp = false;
        auto bom = buildBom(h,{});
        // 1000 * 1.2 = 1200 cut; 1200 * 1.05 = 1260 purchase.
        QCOMPARE(bom.cutList.front().cutMm, std::optional(1200.0));
        QCOMPARE(bom.cutList.front().baseMm,1000.0);
        QCOMPARE(bom.cutList.front().cutAdderMm,200.0);
        QCOMPARE(bom.wires.front().lengthMm,1200.0);
        QCOMPARE(bom.wires.front().lengthWithWasteMm,1260.0);
        QVERIFY(sectionToCsv(bom,CsvSection::Wires,Units::Millimeters).contains(u",1200,1260,0,60"));
        QVERIFY(sectionToCsv(bom,CsvSection::CutList,Units::Millimeters).contains(u",1200,,1000,0,0,200,0,0"));
        h.wires.push_back(wire(u"w2"_s,PinRef{u"a"_s,u"a2"_s},PinRef{u"b"_s,u"b2"_s}));
        h.cables = {cable(u"twist"_s,u"TP"_s,{u"w1"_s,u"w2"_s})};
        h.settings.wasteFactorWirePercent = 0;
        bom = buildBom(h,{});
        // Independent 20% adder + 5% twist on the same 1000-mm axial base.
        QCOMPARE(bom.cutList.size(),size_t(2));
        for (const auto &cut : bom.cutList) {
            QCOMPARE(cut.cutMm,std::optional(1250.0));
            QCOMPARE(cut.cutAdderMm,200.0);
            QCOMPARE(cut.twistMm,50.0);
        }
        QVERIFY(sectionToCsv(bom,CsvSection::CutList,Units::Millimeters).contains(u",1250,,1000,0,0,200,50,0"));
        double cutTotal=0, purchaseTotal=0;
        for (const auto &wire : bom.wires) { cutTotal+=wire.lengthMm; purchaseTotal+=wire.lengthWithWasteMm; }
        QCOMPARE(cutTotal,2500.0); QCOMPARE(purchaseTotal,2500.0);
        h.settings.wasteFactorWirePercent=5;
        bom=buildBom(h,{});
        QCOMPARE(bom.wires.size(),size_t(1));
        QCOMPARE(bom.wires.front().lengthMm,2500.0);
        QCOMPARE(bom.wires.front().lengthWithWasteMm,2625.0);
        QVERIFY(sectionToCsv(bom,CsvSection::Wires,Units::Millimeters,CsvFormat::Original146)
            .contains(u"Length (mm),Length with waste (mm),Pieces without length\r\n"));
        QVERIFY(sectionToCsv(bom,CsvSection::Wires,Units::Millimeters,CsvFormat::Original146).contains(u",2500,2625,0\r\n"));
        QVERIFY(sectionToCsv(bom,CsvSection::Wires,Units::Millimeters).contains(u",2500,2625,0,125"));
        h.settings.cutLengthAdderPercent.reset();
        bom = buildBom(h,{});
        QCOMPARE(bom.cutList.front().cutMm,std::optional(1050.0));
    }

    void csvWires()
    {
        const Bom bom = buildBom(bomSample(), bomLibrary());
        QCOMPARE(sectionToCsv(bom, CsvSection::Wires, Units::Millimeters),
                 u"Color,Stripe,Gauge,Wire type,Pieces,Cut length (mm),Purchase length incl. waste (mm),Pieces without length,Purchase waste (mm)\r\n"
                 "RED,WHT,18 AWG,,2,1270,1333.5,0,63.5\r\n"
                 "BLK,,20 AWG,,3,1105,1160.3,1,55.3\r\n"_s); // mm to 0.1
        // 1270 mm = 50 in; 1333.5 mm = 52.5 in.
        QVERIFY(sectionToCsv(bom, CsvSection::Wires, Units::Inches).contains(u"RED,WHT,18 AWG,,2,50,52.5,0"_s));
    }

    void csvQuotingAndSections()
    {
        const Bom bom = buildBom(bomSample(), bomLibrary());
        const QString cut = sectionToCsv(bom, CsvSection::CutList, Units::Millimeters);
        QVERIFY(cut.contains(u"\"5V, \"\"REF\"\"\",ECU : 1,SENSOR : 1,RED,WHT,18 AWG,,,810,,"_s));
        QVERIFY(cut.contains(u",,not routed,,,,,,\r\n"_s));
        QVERIFY(sectionToCsv(bom, CsvSection::Extras, Units::Millimeters)
                    .contains(u"TAPE,\"Cloth tape, 19 mm\",2,roll,\r\n"_s));
        QVERIFY(sectionToCsv(bom, CsvSection::Parts, Units::Millimeters)
                    .contains(u"Terminal,(no part number),,2,ECU : 4; LAMP : 1\r\n"_s));
        const QString all = bomToCsv(bom, Units::Millimeters);
        QVERIFY(all.startsWith(u"Wire\r\n"_s));
        QVERIFY(all.contains(u"\r\n\r\nCut list\r\n"_s));
        QVERIFY(all.contains(u"\r\n\r\nOther items\r\n"_s));
        QVERIFY(all.contains(u"\r\n\r\nCables\r\n"_s));
    }

    void csvCables()
    {
        Harness h = bomSample();
        Cable cb = cable(u"cb"_s, u"TP"_s, {u"w1"_s, u"w4"_s});
        cb.shieldWireId = u"w2"_s;
        h.cables = {cb};
        const Bom bom = buildBom(h, bomLibrary());
        // Braid 750 mm, 787.5 with waste (builtShieldedPair).
        QCOMPARE(sectionToCsv(bom, CsvSection::Cables, Units::Millimeters),
                 u"Kind,Part number,Pieces,Cut length (mm),Purchase length incl. waste (mm),Pieces without length,Used at\r\n"
                 "Shield braid,(no part number),1,750,787.5,0,TP\r\n"_s);
        const QString cut = sectionToCsv(bom, CsvSection::CutList, Units::Millimeters);
        QVERIFY(cut.contains(u",TP,850,"_s));        // w1, with the twist take-up
        const auto *shield = &h.wires[1];
        const auto length = calc::wireLength(h, calc::LayoutGraph(h), *shield);
        QCOMPARE(length.baseMm, 750.0);
        QVERIFY(cut.contains(u",TP shield,"_s + QString::number(length.cutMm) + u","_s));
    }

    void emptyHarness()
    {
        const Bom bom = buildBom(Harness{}, Library{});
        QVERIFY(bom.wires.empty() && bom.parts.empty() && bom.sleeving.empty());
        QCOMPARE(bom.flaggedCount(), 0);
    }
};

QTEST_GUILESS_MAIN(TestBom)
#include "tst_bom.moc"
