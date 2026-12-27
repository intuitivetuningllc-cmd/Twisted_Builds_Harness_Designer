// SPDX-License-Identifier: GPL-3.0-or-later
#include "SampleHarness.h"
#include "calc/Bundle.h"
#include "calc/Protection.h"
#include "calc/LabelFit.h"
#include <tuple>
#include "calc/Highlight.h"
#include "io/HarnessJson.h"
#include "model/Library.h"

#include <QTest>
#include <QJsonArray>
#include <QTranslator>

using namespace tbh;
using namespace tbh::calc;
using namespace tbh::testing;

namespace {

Library library()
{
    Library lib;
    lib.wireTypes = {WireType{u"gxl"_s, u"GXL"_s,
                              {{Gauge{18, GaugeSystem::Awg}, 2.0}, {Gauge{20, GaugeSystem::Awg}, 1.5}}, false, {}}};
    auto sleeve = [](const QString &id, const QString &family, SleevingKind kind, double id_,
                     std::optional<double> recovered = std::nullopt) {
        return Sleeving{id, family, kind, id, id_, recovered, false, {}};
    };
    lib.sleevings = {sleeve(u"pet-6"_s, u"PET"_s, SleevingKind::Braided, 6.4),
                     sleeve(u"pet-3"_s, u"PET"_s, SleevingKind::Braided, 3.2),
                     sleeve(u"pet-9"_s, u"PET"_s, SleevingKind::Braided, 9.5),
                     sleeve(u"hs-5"_s, u"Shrink"_s, SleevingKind::HeatShrink, 4.8, 2.4),
                     sleeve(u"hs-6"_s, u"Shrink"_s, SleevingKind::HeatShrink, 6.4, 3.2)};
    return lib;
}

// sample(): w1 ecu1-sensor1, w2 ecu2-splice, w3 splice-flying lead, w4 ecu3-sensor2,
// w5 ecu4-lamp1 (unrouted). Give w1, w2, w4 GXL ODs 2.0, 2.0, 1.5.
Harness sampleWithTypes()
{
    Harness h = sample();
    for (const char *id : {"w1", "w2", "w4"}) {
        for (Wire &w : h.wires) {
            if (w.id == QLatin1StringView(id)) {
                w.wireTypeId = u"gxl"_s;
                w.gauge = Gauge{QLatin1StringView(id) == "w4" ? 20.0 : 18.0, GaugeSystem::Awg};
            }
        }
    }
    return h;
}

} // namespace

class TestBundle : public QObject
{
    Q_OBJECT

private slots:
    void roundedConnectorSeat()
    {
        // 10 x 6 mm with four 1 mm radii: straight perimeter = 24 mm,
        // arcs = 2*pi mm. Rigid clearance is sqrt(8^2+4^2)+2 mm.
        const auto contour = roundedBootContour(10, 6, 1);
        QVERIFY(contour);
        QVERIFY(std::abs(contour->perimeterMm - 30.283185307) < 1e-8);
        QVERIFY(std::abs(contour->equivalentDiameterMm - 9.639437268) < 1e-8);
        QVERIFY(std::abs(contour->rigidClearanceDiameterMm - 10.94427191) < 1e-8);
        QVERIFY(!roundedBootContour(10, 6, 4));
        const QJsonObject rear{{u"measurementSource"_s, u"Fixture measurement"_s},
            {u"seatPerimeterMinMm"_s, contour->perimeterMm}, {u"passOverDiameterMaxMm"_s, contour->rigidClearanceDiameterMm}};
        const QJsonObject housing{{u"type"_s, u"connector"_s}, {u"details"_s, QJsonObject{{u"rearBootGeometry"_s, rear}}}};
        const QJsonObject boot{{u"type"_s, u"connector-boot"_s}, {u"openings"_s, QJsonArray{QJsonObject{
            {u"label"_s, u"H"_s}, {u"axis"_s, u"diameter"_s}, {u"expandedIdMm"_s, 13}, {u"recoveredIdMm"_s, 8}}}}};
        // No installedFit correspondence exists. 13 mm supplied clears the
        // 10.944 mm maximum rigid envelope plus 10%, but retention and the
        // harness outlet still need evidence.
        QCOMPARE(evaluateInstalledBoot(housing, nullptr, boot, {}, 10).status, InstalledBootStatus::Conditional);
    }

    void installedBootRequiresBothInterfaceAndEveryOutlet()
    {
        using Status = InstalledBootStatus;
        QJsonObject housing{{u"manufacturer"_s, u"Fixture"_s}, {u"partNumber"_s, u"H-1"_s},
            {u"category"_s, u"connectors"_s}, {u"type"_s, u"connector"_s}};
        QJsonObject boot{{u"verification"_s, u"source-backed"_s}};
        QCOMPARE(evaluateInstalledBoot(housing, nullptr, boot, {}, 10).status, Status::Unknown);
        // 10 mm pass-over plus 10% is 11 mm. Equality alone fails. Seating [7,8] fits [7,9] and
        // engagement 4 mm equals the stated minimum. Outlet bounds are inclusive.
        QJsonObject evidence{{u"housingRef"_s, catalogReference(housing)}, {u"sourceIndex"_s, 0},
            {u"profile"_s, u"round-shrink"_s}, {u"assemblySequence"_s, u"over housing before junction"_s},
            {u"retentionVerified"_s, true}, {u"clearanceVerified"_s, true},
            {u"passOverMaxMm"_s, 10.0}, {u"suppliedMinMm"_s, 11.0}, {u"seatMinMm"_s, 7.0},
            {u"seatMaxMm"_s, 8.0}, {u"allowedSeatMinMm"_s, 7.0}, {u"allowedSeatMaxMm"_s, 9.0},
            {u"engagementMinMm"_s, 4.0}, {u"requiredEngagementMm"_s, 4.0},
            {u"outlets"_s, QJsonArray{QJsonObject{{u"label"_s, u"A"_s}, {u"substrateMinMm"_s, 4.0},
                {u"substrateMaxMm"_s, 6.0}}, QJsonObject{{u"label"_s, u"B"_s}, {u"substrateMinMm"_s, 2.0},
                {u"substrateMaxMm"_s, 3.0}}}}};
        boot[u"sources"] = QJsonArray{QJsonObject{{u"authority"_s, u"manufacturer"_s}, {u"kind"_s, u"drawing"_s},
            {u"url"_s, u"https://example.org/fixture.pdf"_s}, {u"locator"_s, u"Sheet 1"_s}}};
        const auto set = [&] { boot[u"details"] = QJsonObject{{u"installedFit"_s, QJsonArray{evidence}}}; };
        set();
        QCOMPARE(evaluateInstalledBoot(housing, nullptr, boot, {}, 10).status, Status::DoesNotFit);
        evidence[u"suppliedMinMm"] = 11.001;
        set();
        QCOMPARE(evaluateInstalledBoot(housing, nullptr, boot, {}, 10).status, Status::Conditional);
        std::vector<BootOutlet> exits{{u"N1"_s, u"A"_s, {4.0, 6.0, false}}, {u"N2"_s, u"B"_s, {2.0, 3.0, false}}};
        QCOMPARE(evaluateInstalledBoot(housing, nullptr, boot, exits, 10).status, Status::Fits);
        QCOMPARE(evaluateInstalledBoot(housing, nullptr, boot, exits, 10.1).status, Status::DoesNotFit);
        const QJsonObject wrongAdapter{{u"partNumber"_s, u"A-99"_s}};
        QCOMPARE(evaluateInstalledBoot(housing, &wrongAdapter, boot, exits, 10).status, Status::Unknown);
        exits[1].diameter.minimumMm = 1.99;
        QCOMPARE(evaluateInstalledBoot(housing, nullptr, boot, exits, 10).status, Status::DoesNotFit);
        exits[1].diameter.minimumMm = 2.0;
        exits[1].diameter.maximumMm = 3.01;
        QCOMPARE(evaluateInstalledBoot(housing, nullptr, boot, exits, 10).status, Status::DoesNotFit);
        exits[1].diameter.estimated = true;
        QCOMPARE(evaluateInstalledBoot(housing, nullptr, boot, exits, 10).status, Status::Conditional);
        exits[1].opening.clear();
        QCOMPARE(evaluateInstalledBoot(housing, nullptr, boot, exits, 10).status, Status::Unknown);
        exits[1].opening = u"B"_s;
        exits[1].diameter = {2.0, 3.0, false};
        const auto axis = evidence;
        evidence[u"profile"] = u"rectangular-molded"_s;
        evidence[u"mountingAxes"] = QJsonObject{{u"width"_s, axis}};
        set();
        QCOMPARE(evaluateInstalledBoot(housing, nullptr, boot, exits, 10).status, Status::Unknown);
        auto height = axis;
        height[u"suppliedMinMm"] = 10.0;
        evidence[u"mountingAxes"] = QJsonObject{{u"width"_s, axis}, {u"height"_s, height}};
        set();
        QCOMPARE(evaluateInstalledBoot(housing, nullptr, boot, exits, 10).status, Status::DoesNotFit);
        height[u"suppliedMinMm"] = 12.0;
        evidence[u"mountingAxes"] = QJsonObject{{u"width"_s, axis}, {u"height"_s, height}};
        set();
        QCOMPARE(evaluateInstalledBoot(housing, nullptr, boot, exits, 10).status, Status::Fits);
        auto coated = boot.value(u"details").toObject();
        coated[u"coating"] = u"Adhesive precoat"_s;
        boot[u"details"] = coated;
        QCOMPARE(evaluateInstalledBoot(housing, nullptr, boot, exits, 10).status, Status::Unknown);
        housing[u"type"] = u"header"_s;
        QCOMPARE(evaluateInstalledBoot(housing, nullptr, boot, exits, 10).status, Status::NotApplicable);
    }

    void labelSizingModesAndDefaults()
    {
        Settings settings;
        QCOMPARE(labelSizingDefaults(settings),LabelSizingFactors{});
        LayoutAccessory label;
        label.coverSleevingId=u"clear"_s;
        auto state=labelSizingState(label);
        QVERIFY(state.labelAutomatic&&state.coverAutomatic);
        QString error;
        QVERIFY(!calculateLabelSizing(state,{},&error));
        QVERIFY(!error.isEmpty());
        // 32 * 1.25 = 40; 40 * 1.25 = 50; margins (40-32)/2 and (50-40)/2.
        state.printedMm=32;
        auto lengths=calculateLabelSizing(state,{});
        QVERIFY(lengths);
        QCOMPARE(lengths->labelMm,40.0);QCOMPARE(lengths->coverMm,50.0);
        QCOMPARE(lengths->labelEndMm,4.0);QCOMPARE(lengths->coverEndMm,5.0);
        QVERIFY(labelSizingFitsBranch(*lengths,25,100));
        QVERIFY(!labelSizingFitsBranch(*lengths,24,100));
        // 40-mm finished label, 50-mm suggested cover: 24 mm from the
        // branch start is sufficient only when no cover is installed.
        QVERIFY(labelSizingFitsBranch(*lengths,24,100,false));
        storeLabelSizing(label,state,*lengths);
        QCOMPARE(label.coverLengthMm,50.0);
        state=labelSizingState(label);
        QVERIFY(state.labelAutomatic&&state.coverAutomatic);
        state.printedMm=40;
        lengths=calculateLabelSizing(state,{});
        QVERIFY(lengths);QCOMPARE(lengths->coverMm,62.5);
        state.labelAutomatic=false;state.labelMm=60;
        state.coverFactor=1.5;
        lengths=calculateLabelSizing(state,{});QVERIFY(lengths);QCOMPARE(lengths->coverMm,90.0);
        state.coverAutomatic=false;state.coverMm=95;
        lengths=calculateLabelSizing(state,{2,2});QVERIFY(lengths);QCOMPARE(lengths->coverMm,95.0);
        storeLabelSizing(label,state,*lengths);
        state=labelSizingState(label);QVERIFY(!state.labelAutomatic&&!state.coverAutomatic);
        QCOMPARE(state.labelMm,std::optional(60.0));QCOMPARE(state.coverMm,std::optional(95.0));
        state.coverMm=59;QVERIFY(!calculateLabelSizing(state,{}));
        const auto labelOnly=calculateLabelSizing(state,{},nullptr,nullptr,false);
        QVERIFY(labelOnly);QCOMPARE(labelOnly->labelMm,60.0);QCOMPARE(labelOnly->coverMm,59.0);
        state.coverMm=95;state.printedMm=61;QVERIFY(!calculateLabelSizing(state,{}));
        Settings updated=withLabelSizingDefaults(settings,{1.5,1.2});
        QCOMPARE(labelSizingDefaults(updated),(LabelSizingFactors{1.5,1.2}));
        auto legacy=label.extra.value(u"labelSizing").toObject();
        legacy.remove(u"labelMode");legacy.remove(u"coverMode");
        label.extra[u"labelSizing"]=legacy;
        state=labelSizingState(label);
        QVERIFY(state.legacyLabel&&state.legacyCover&&!state.labelAutomatic&&!state.coverAutomatic);
        // 2 inches -> 2.5 -> 3.125; cover overhang (3.125-2.5)/2 = 0.3125.
        state={};state.printedMm=2*25.4;
        lengths=calculateLabelSizing(state,{});
        QVERIFY(lengths);QVERIFY(std::abs(lengths->labelMm/25.4-2.5)<1e-10);
        QVERIFY(std::abs(lengths->coverMm/25.4-3.125)<1e-10);
        QVERIFY(std::abs(lengths->coverEndMm/25.4-0.3125)<1e-10);
        label.coverSleevingId.clear();
        storeLabelSizing(label,state,*lengths);
        QCOMPARE(label.coverLengthMm,0.0);
        QCOMPARE(labelSizingState(label).coverMm,std::optional(lengths->coverMm));
        // A detached pre-sizing legacy cover retains its fixed dimension.
        LayoutAccessory detached;
        detached.extra[u"detachedCoverLengthMm"]=42.123456789;
        const auto detachedState=labelSizingState(detached);
        QVERIFY(detachedState.labelAutomatic&&!detachedState.coverAutomatic&&detachedState.legacyCover);
        QCOMPARE(detachedState.coverMm,std::optional(42.123456789));
        // Screenshot-like difference 0.000033 in = 0.0008382 mm
        // is far above the existing 1e-8 mm numerical guard.
        state={};state.printedMm=0.497917*25.4;state.labelMm=0.497884114583*25.4;state.labelAutomatic=false;
        LabelSizingFailure failure;
        QVERIFY(!calculateLabelSizing(state,{},&error,&failure));
        QCOMPARE(failure,LabelSizingFailure::TextExceedsLabel);
        QVERIFY(error.contains(u"Choose Automatic"_s));
        state.labelAutomatic=true;
        lengths=calculateLabelSizing(state,{},&error,&failure);
        QVERIFY(lengths);QCOMPARE(failure,LabelSizingFailure::None);
        QCOMPARE(lengths->labelMm,*state.printedMm*1.25);
    }

    void labelDimensionalStatesAndConstruction()
    {
        ProtectionStack stack;
        stack.sections={{{0,100},6.35,{},false,6.35}};
        LayoutAccessory label;label.offsetMm=50;
        QJsonObject info{{u"measuredSubstrateOdMm"_s,6.35},{u"radialBuildMm"_s,0.35},
             {u"localProtrusionOdMm"_s,8.0},{u"measuredEndAOdMm"_s,6.35},{u"measuredEndBOdMm"_s,6.0},
             {u"clearanceMm"_s,8.5},{u"legendMm"_s,10},{u"suggestedHeightMm"_s,145.873724}};
        label.extra[u"labelSizing"]=info;
        auto g=labelGeometry(label,stack,20,30);
        // 0.25 in diameter -> pi*0.25 = 0.7853981634 in. Knot
        // affects the pass-over envelope, not the credited perimeter.
        QVERIFY(std::abs(*g.usablePerimeterMm/25.4-0.7853981633974483)<1e-10);
        QCOMPARE(g.overMarkerMaximumMm,std::optional(8.0));QCOMPARE(g.installationMaximumMm,std::optional(8.5));
        QCOMPARE(g.endAContactMm,std::optional(6.35));QCOMPARE(g.endBContactMm,std::optional(6.0));
        auto text=labelTextDimensions(info);
        QCOMPARE(labelCircumferenceCheck(text,g).state,LabelFitState::Unknown);
        QJsonObject marker{{u"verification"_s,u"source-backed"_s},{u"widthMm"_s,19},
            {u"details"_s,QJsonObject{{u"nominalStockWidthMm"_s,19}}},{u"applicationMinMm"_s,4.64},{u"applicationMaxMm"_s,8.70}};
        auto print=markerPrintHeightCheck(marker,text);
        QCOMPARE(print.state,LabelFitState::Estimated);QVERIFY(*print.requiredMm>*print.availableMm);
        info[u"installedTextHeightMm"]=5.74306*25.4;
        info[u"measuredPrintHeightMm"]=145.873724;
        text=labelTextDimensions(info);QCOMPARE(labelCircumferenceCheck(text,g).state,LabelFitState::Fails);
        QCOMPARE(markerPrintHeightCheck(marker,text).state,LabelFitState::Fails);
        info[u"measurementBasisReviewed"]=false;
        QCOMPARE(labelCircumferenceCheck(labelTextDimensions(info),g).state,LabelFitState::Unknown);
        info[u"measurementBasisReviewed"]=true;
        QCOMPARE(markerDiameterCheck(marker,g).state,LabelFitState::Fits);
        QJsonObject prescored{{u"verification"_s,u"source-backed"_s},{u"lengthMm"_s,12.7}};
        text.printWidthMm=32;text.printWidthEstimated=false;
        QCOMPARE(markerPrintWidthCheck(prescored,text).state,LabelFitState::Fails);
        // A measured circumference is not an inferred circular pass-over OD.
        info[u"measuredPerimeterMm"]=15;info.remove(u"measuredSubstrateOdMm");
        label.extra[u"labelSizing"]=info;g=labelGeometry(label,stack,20,30);
        QCOMPARE(g.usablePerimeterMm,std::optional(15.0));QCOMPARE(g.installationMaximumMm,std::optional(8.5));
        auto lib=library();lib.sleevings[0].extra[u"wallMm"]=0.5;
        QJsonObject tape{{u"schemaVersion"_s,1},{u"manufacturer"_s,u"Test"_s},{u"category"_s,u"tape-wrap"_s},{u"type"_s,u"tape"_s},
            {u"partNumber"_s,u"TAPE"_s},{u"verification"_s,u"source-backed"_s},{u"tapeWidthMm"_s,10},{u"tapeThicknessMm"_s,0.2}};
        lib.catalogParts.push_back(tape);
        auto branch=segment(u"branch"_s,u"a"_s,u"b"_s,100);branch.sleevingId=lib.sleevings[0].id;
        ProtectionLayer layer;layer.id=u"tape"_s;layer.sleevingId=catalogReference(tape);layer.tapeOverlapPercent=50;layer.tapeStartTurns=1;
        branch.protectionLayers={layer};BundleDiameter bundle{6,3,{}};
        auto layers=evaluateProtection(branch,lib,bundle,0,true);
        // 6+2*.5 sleeve =7; 50% wrap has 2 plies; 1 anchor turn
        // adds one ply over first 10mm -> 8.2 versus 7.8 elsewhere.
        auto anchor=localProtectionDiameter(layers,2,8),mid=localProtectionDiameter(layers,20,30);
        QVERIFY(anchor.estimated&&mid.estimated);
        QVERIFY(std::abs(*anchor.maximumMm-8.2)<1e-10);QVERIFY(std::abs(*mid.maximumMm-7.8)<1e-10);
        QVERIFY(anchor.minimumMm&&std::abs(*anchor.minimumMm-8.2)<1e-10);
        QVERIFY(mid.minimumMm&&std::abs(*mid.minimumMm-7.8)<1e-10);
        lib.catalogParts[0].remove(u"tapeThicknessMm");layers=evaluateProtection(branch,lib,bundle,0,true);
        QVERIFY(!localProtectionDiameter(layers,20,30).maximumMm);
        label.offsetMm=25;label.extra[u"labelSizing"]=QJsonObject{{u"measuredSubstrateOdMm"_s,9},{u"constructionBasis"_s,layers.constructionBasis}};
        g=labelGeometry(label,layers,10,12);QCOMPARE(g.substrate.maximumMm,std::optional(9.0));QVERIFY(!g.overMarkerMaximumMm);
        // An explicitly unfinished protection layer cannot be treated as bare.
        branch.protectionLayers={ProtectionLayer{}};
        layers=evaluateProtection(branch,lib,bundle,0,true);
        QVERIFY(!localProtectionDiameter(layers,20,30).maximumMm);
        g=labelGeometry(label,layers,10,12);QVERIFY(!g.substrate.maximumMm); // stale override not used
        label.extra[u"labelSizing"]=QJsonObject{{u"measuredSubstrateOdMm"_s,9},{u"constructionBasis"_s,layers.constructionBasis}};
        g=labelGeometry(label,layers,10,12);QCOMPARE(g.substrate.maximumMm,std::optional(9.0));QVERIFY(!g.substrate.estimated);
        branch.protectionLayers.clear();layers=evaluateProtection(branch,lib,bundle,0,true);
        label.extra[u"labelSizing"]=QJsonObject{};
        g=labelGeometry(label,layers,10,12);QCOMPARE(g.substrate.maximumMm,std::optional(7.0));QVERIFY(g.substrate.estimated);

    }

    void tapePlyEnvelopesRespectCoverage()
    {
        auto lib=library();
        const QJsonObject tape{{u"schemaVersion"_s,1},{u"manufacturer"_s,u"Test"_s},{u"category"_s,u"tape-wrap"_s},{u"type"_s,u"tape"_s},
            {u"partNumber"_s,u"TAPE"_s},{u"verification"_s,u"source-backed"_s},{u"tapeWidthMm"_s,10},{u"tapeThicknessMm"_s,0.2}};
        lib.catalogParts.push_back(tape);
        auto branch=segment(u"wrap"_s,u"a"_s,u"b"_s,100);
        ProtectionLayer layer;layer.id=u"tape"_s;layer.sleevingId=catalogReference(tape);
        layer.extra[u"belowPrimarySleeve"]=true;branch.protectionLayers={layer};
        const BundleDiameter bundle{4.0,1,{}};
        const auto evaluate=[&]{return evaluateProtection(branch,lib,bundle,10,true);};
        const auto near=[](std::optional<double> actual,double expected){return actual&&std::abs(*actual-expected)<1e-9;};
        const auto rangeIs=[&](const ProtectionStack &stack,double a,double b,double lo,double hi){
            const auto od=localProtectionDiameter(stack,a,b);
            return od.estimated&&near(od.minimumMm,lo)&&near(od.maximumMm,hi);
        };
        // Integer ratios stay exact; a fractional ratio uses separate endpoints.
        for(const auto &[overlap,low,high]:{std::tuple{0.0,4.4,4.4},std::tuple{50.0,4.8,4.8},
                 std::tuple{80.0,6.0,6.0},std::tuple{20.0,4.4,4.8}}){
            branch.protectionLayers[0].tapeOverlapPercent=overlap;
            const auto stack=evaluate();
            QVERIFY(rangeIs(stack,20,30,low,high));
            QVERIFY(near(stack.primaryMinimumUnderlayMm,low));
            QVERIFY(near(stack.primaryMaximumUnderlayMm,high));
        }
        auto &wrap=branch.protectionLayers[0];
        wrap.offsetMm=20;wrap.lengthMm=60;wrap.fromNodeB=true;
        wrap.tapeStartTurns=1.5;wrap.tapeEndTurns=0.5;
        auto stack=evaluate();
        // Measured-from B reverses the end bands: 0.5 turns at A,
        // 1.5 at B. Fractional portions raise only the upper envelope.
        QVERIFY(rangeIs(stack,21,29,4.4,5.2));
        QVERIFY(rangeIs(stack,31,69,4.4,4.8));
        QVERIFY(rangeIs(stack,71,79,4.8,5.6));
        QVERIFY(rangeIs(stack,20,20,4.0,5.2)); // both sides of coverage boundary
        QVERIFY(rangeIs(stack,30,30,4.4,5.2)); // both sides of anchor boundary
        QVERIFY(rangeIs(stack,70,70,4.4,5.6));
        QVERIFY(rangeIs(stack,80,80,4.0,5.6));
        QVERIFY(near(stack.primaryMinimumUnderlayMm,4.0));
        QVERIFY(near(stack.primaryMaximumUnderlayMm,5.6));

        // Overlapping end bands (15 mm run, 10 mm bands). Independent
        // envelopes, no assumption that the partial turns share a phase.
        wrap.fromNodeB=false;wrap.lengthMm=15;
        stack=evaluate();
        QVERIFY(rangeIs(stack,21,24,4.8,5.6));
        QVERIFY(rangeIs(stack,26,29,4.8,6.0));
        QVERIFY(rangeIs(stack,31,34,4.4,5.2));
        // A sub-width run or invalid clipped coverage cannot credit a
        // steady-state minimum. Retain the available nominal upper estimate
        // without substituting it for the unknown lower.
        wrap.lengthMm=7;
        stack=evaluate();
        auto od=localProtectionDiameter(stack,21,26);
        QVERIFY(!od.minimumMm&&near(od.maximumMm,6.0)&&od.estimated);
        QVERIFY(!stack.primaryMinimumUnderlayMm&&near(stack.primaryMaximumUnderlayMm,6.0));
        branch.sleevingId=u"pet-3"_s;
        QCOMPARE(evaluate().primaryFit,SleevingFit::TooSmall); // known passage failure survives
        branch.sleevingId=u"pet-9"_s;
        QCOMPARE(evaluate().primaryFit,SleevingFit::Unknown);
        branch.sleevingId.clear();

        // A following sleeve cannot turn that unknown lower into its
        // underlay or label contact/perimeter minimum.
        lib.sleevings[2].extra[u"wallMm"]=0.5;
        ProtectionLayer outer;outer.id=u"outer"_s;outer.sleevingId=u"pet-9"_s;
        branch.protectionLayers.push_back(outer);
        stack=evaluate();
        QVERIFY(!stack.layers[1].minimumUnderlayMm&&near(stack.layers[1].maximumUnderlayMm,6.0));
        QCOMPARE(stack.layers[1].fit,SleevingFit::Unknown);
        QVERIFY(stack.layers[1].suggestedSleevingId.isEmpty());
        od=localProtectionDiameter(stack,21,26);
        QVERIFY(!od.minimumMm&&near(od.maximumMm,7.0));
        LayoutAccessory label;label.offsetMm=23.5;
        const auto geometry=labelGeometry(label,stack,3,5);
        QVERIFY(!geometry.usablePerimeterMm&&!geometry.endAContactMm&&!geometry.endBContactMm);

        branch.protectionLayers.pop_back();
        branch.protectionLayers[0].offsetMm=90;branch.protectionLayers[0].lengthMm=20;
        stack=evaluate();QVERIFY(!stack.layers[0].coverageFits);
        od=localProtectionDiameter(stack,92,98);
        QVERIFY(!od.minimumMm&&near(od.maximumMm,6.0));
    }

    void labelCoverConservativeBoundsAndAnchor()
    {
        Library lib;
        for(const auto &[pn,e,r]:{std::tuple{u"quarter"_s,6.35,3.17},std::tuple{u"three-eighth"_s,9.5,4.74},std::tuple{u"half"_s,12.7,6.35}}){
            lib.catalogParts.push_back(QJsonObject{{u"manufacturer"_s,u"Test only"_s},{u"partNumber"_s,pn},
                {u"category"_s,u"heat-shrink"_s},{u"type"_s,u"shrink-tubing"_s},{u"family"_s,u"RT-375"_s},
                {u"verification"_s,u"source-backed"_s},{u"optical"_s,u"clear"_s},{u"expandedMm"_s,e},{u"recoveredMm"_s,r},
                {u"serviceMinC"_s,-55},{u"serviceMaxC"_s,150},{u"axialChange"_s,-10}});
        }
        addCatalogSelectorParts(lib);
        LabelGeometry g;g.overMarkerMaximumMm=7;g.installationMaximumMm=8;g.endAContactMm=7;g.endBContactMm=6.35;
        QJsonObject info{{u"diametricalSlideAllowanceMm"_s,0.2},{u"diametricalGripAllowanceMm"_s,0.2},
            {u"temperatureC"_s,25},{u"installationProcessReviewed"_s,true},{u"coverRecoveryBasis"_s,u"full-recovery"_s}};
        auto *p=recommendedClearCover(lib,g,info,25.4);QVERIFY(p);QCOMPARE(p->value(u"partNumber").toString(),u"three-eighth"_s);
        g.endBContactMm=7;p=recommendedClearCover(lib,g,info,25.4);QVERIFY(p);QCOMPARE(p->value(u"partNumber").toString(),u"three-eighth"_s);
        const QJsonObject policy{{u"mode"_s,u"largest-snug-recovery"_s},{u"scope"_s,u"synthetic-clear-family"_s},
            {u"sourceUrl"_s,u"https://example.com/test-only"_s},{u"locator"_s,u"Synthetic instruction"_s}};
        for(auto &record:lib.catalogParts)record[u"details"]=QJsonObject{{u"sizingPolicy"_s,policy}};
        addCatalogSelectorParts(lib);
        p=recommendedClearCover(lib,g,info,25.4);QVERIFY(p);QCOMPARE(p->value(u"partNumber").toString(),u"half"_s);
        g.installationMaximumMm=15;QVERIFY(!recommendedClearCover(lib,g,info,25.4));g.installationMaximumMm=8;
        g.endBContactMm.reset();QVERIFY(!recommendedClearCover(lib,g,info,25.4));
        auto lengths=labelCoverLengths(lib.catalogParts.front(),25.4,info);
        QVERIFY(std::abs(lengths.minimumCutMm/25.4-1/0.9)<1e-12);
        QVERIFY(lengths.installedMinimumMm&&std::abs(*lengths.installedMinimumMm-25.4)<1e-10);QVERIFY(*lengths.installedMaximumMm>25.4);
        info[u"coverCutToleranceMm"]=0.25;lengths=labelCoverLengths(lib.catalogParts.front(),25.4,info);
        QVERIFY(std::abs(lengths.minimumCutMm-(25.4/0.9+0.25))<1e-10);
        QVERIFY(std::abs(*lengths.installedMaximumMm-(25.4/0.9+0.5))<1e-10);
        info[u"coverCutOverrideMm"]=25.4*1.1;
        QVERIFY(labelCoverLengths(lib.catalogParts.front(),25.4,info).insufficientCut);
        auto fixed=lib.catalogParts.front();fixed[u"lengthMm"]=20;QVERIFY(labelCoverLengths(fixed,25.4,info).stockTooShort);
        Harness h;h.connectors={connector(u"a"_s,1),connector(u"b"_s,1)};
        h.layoutNodes={node(u"na"_s,LayoutNodeType::Connector,u"a"_s),node(u"nb"_s,LayoutNodeType::Connector,u"b"_s)};
        h.layoutSegments={segment(u"segment"_s,u"na"_s,u"nb"_s,200)};
        const auto s=h.layoutSegments.front();auto anchors=labelAnchors(h,s);QCOMPARE(anchors.size(),size_t(2));
        for(auto &anchor:anchors){
            anchor.gapMm=25;
            QCOMPARE(labelAnchorCenter(h,s,anchor,40),std::optional(anchor.fromNodeB?155.0:45.0));
            QCOMPARE(labelAnchorCenter(h,s,anchor,50),std::optional(anchor.fromNodeB?150.0:50.0));
            QCOMPARE(labelAnchorGap(h,s,anchor,100,40),std::optional(80.0));
            LayoutAccessory label;label.offsetMm=100;QVERIFY(!storedLabelAnchor(label));storeLabelAnchor(label,anchor);
            auto saved=storedLabelAnchor(label);QVERIFY(saved);QCOMPARE(saved->gapMm,25.0);
            QCOMPARE(saved->connectorId,anchor.connectorId);
            // Invalid stored prefix cannot silently switch to another route.
            saved->route.push_back(u"missing"_s);QVERIFY(!labelAnchorCenter(h,s,*saved,40));
        }
        auto remote=sample();const auto s2=remote.layoutSegments[1];
        auto remoteAnchors=labelAnchors(remote,s2);
        const auto anchor=std::find_if(remoteAnchors.begin(),remoteAnchors.end(),[](const auto &a){return a.connectorId==u"ecu";});
        QVERIFY(anchor!=remoteAnchors.end());QCOMPARE(anchor->route,std::vector<QString>{u"seg1"_s});
        auto converted=*anchor;
        const auto gap=labelAnchorGap(remote,s2,converted,50,40);QVERIFY(gap);QCOMPARE(*gap,330.0);
        converted.gapMm=*gap;QCOMPARE(labelAnchorCenter(remote,s2,converted,40),std::optional(50.0));
        QCOMPARE(labelAnchorCenter(remote,s2,converted,50),std::optional(55.0));
        std::erase_if(remote.layoutSegments,[](const auto &x){return x.id==u"seg1";});
        QVERIFY(!labelAnchorCenter(remote,s2,converted,40));
    }

    void localLabelAndCoverFit()
    {
        ProtectionStack stack;
        stack.sections = {{{0, 50}, 8.0, {}, false, 8.0}, {{50, 100}, 10.0, {}, false, 10.0}};
        LayoutAccessory label;
        label.offsetMm = 50;
        label.coverLengthMm = 31.25; // 20 mm legend -> 25 mm label -> 31.25 mm cover
        label.extra[u"labelSizing"] = QJsonObject{{u"legendMm"_s, 20}, {u"labelMm"_s, 25}, {u"radialBuildMm"_s, 0.5}};
        const auto od = labelUnderlay(label, stack);
        QCOMPARE(*od.minimumMm, 8.0);
        QCOMPARE(*od.maximumMm, 11.0);
        QJsonObject record{{u"optical"_s, u"clear"_s}, {u"verification"_s, u"source-backed"_s},
            {u"expandedMm"_s, 14}, {u"recoveredMm"_s, 5}, {u"serviceMinC"_s, -40}, {u"serviceMaxC"_s, 100}};
        QVERIFY(clearCoverFit(record, od, 13, 85, 10).isEmpty());
        QVERIFY(!clearCoverFit(record, od, 15, 85, 10).isEmpty());
        QVERIFY(!clearCoverFit(record, od, 13, 110, 10).isEmpty());
        QVERIFY(!clearCoverFit(record, od, 13, std::nullopt, 10).isEmpty());
        record[u"recoveredMm"] = 8;
        QVERIFY(!clearCoverFit(record, od, 13, 85, 10).isEmpty());
        QJsonObject clamp{{u"verification"_s, u"source-backed"_s}, {u"applicationMinMm"_s, 7}, {u"applicationMaxMm"_s, 12}};
        QCOMPARE(applicationDiameterFit(clamp, od), SleevingFit::Fits);
        clamp[u"applicationMaxMm"] = 10;
        QCOMPARE(applicationDiameterFit(clamp, od), SleevingFit::TooSmall);
        clamp[u"verification"] = u"conflict"_s;
        QCOMPARE(applicationDiameterFit(clamp, od), SleevingFit::Unknown);
        QJsonObject boot{{u"verification"_s, u"source-backed"_s}, {u"details"_s, QJsonObject{{u"bundleOpeningLabel"_s, u"loom"_s}}},
            {u"openings"_s, QJsonArray{QJsonObject{{u"label"_s, u"loom"_s}, {u"expandedIdMm"_s, 15}, {u"recoveredIdMm"_s, 6}}}}};
        QCOMPARE(bootBundleOpeningFit(boot, od, 10), SleevingFit::Unknown);
        boot[u"applicationMinMm"] = 7;
        boot[u"applicationMaxMm"] = 12;
        QCOMPARE(bootBundleOpeningFit(boot, od, 10), SleevingFit::Fits);
        boot.remove(u"details");
        QCOMPARE(bootBundleOpeningFit(boot, od, 10), SleevingFit::Unknown);
        label.offsetMm = 5;
        QVERIFY(!labelUnderlay(label, stack).maximumMm);
        Library lib = library();
        lib.sleevings[0].extra[u"axialChange"] = -10;
        label.coverSleevingId = lib.sleevings[0].id;
        QCOMPARE(labelCoverCutLength(label, lib), 31.25 / 0.9);
        label.extra.remove(u"labelSizing");
        QCOMPARE(labelCoverCutLength(label, lib), 31.25);
    }

    void protectionSizingUsesLocalIntervals()
    {
        Library lib = library();
        lib.sleevings[0].extra[u"wallMm"] = 1.0;
        LayoutSegment branch;
        branch.lengthMm = 100;
        ProtectionLayer inner;
        inner.id = u"inner"_s;
        inner.sleevingId = u"pet-6"_s;
        inner.lengthMm = 50;
        ProtectionLayer outer;
        outer.id = u"outer"_s;
        outer.sleevingId = u"pet-3"_s;
        outer.fromNodeB = true;
        outer.lengthMm = 75;
        branch.protectionLayers = {inner, outer};
        const BundleDiameter bare{3.0, 2, {}};
        const auto result = evaluateProtection(branch, lib, bare, 0.0);
        QCOMPARE(result.sections.size(), size_t(3));
        QCOMPARE(result.sections[1].interval.startMm, 25.0);
        QCOMPARE(result.sections[1].layerIds, (std::vector<QString>{inner.id, outer.id}));
        QCOMPARE(result.layers[1].minimumUnderlayMm, std::optional(3.0));
        QCOMPARE(result.layers[1].maximumUnderlayMm, std::optional(5.0));
        QCOMPARE(result.layers[1].fit, SleevingFit::TooSmall);
        QCOMPARE(result.layers[1].suggestedSleevingId, u"pet-6"_s);
        QCOMPARE(branch.protectionLayers[1].sleevingId, u"pet-3"_s);

        lib.sleevings[0].extra.remove(u"wallMm");
        QVERIFY(!evaluateProtection(branch, lib, bare, 0.0).layers[1].maximumUnderlayMm);
        branch.protectionLayers[1].measuredUnderlayMm = 3.0;
        branch.protectionLayers[1].visible = false;
        branch.protectionLayers[1].sizing = ProtectionSizing::Locked;
        branch.protectionLayers[1].hasLockBaseline = true;
        branch.protectionLayers[1].lockedUnderlayMm = 2.9;
        const auto measured = evaluateProtection(branch, lib, bare, 0.0);
        QCOMPARE(measured.layers[1].fit, SleevingFit::Fits);
        QVERIFY(measured.layers[1].lockChanged);
        QVERIFY(!measured.layers[1].maximumInstalledMm);
        QCOMPARE(measured.layers[1].cutLengthMm, 75.0);
    }

    void protectionRoundTripAndEmbedding()
    {
        Harness h = sample();
        Library lib = library();
        h.connectors.front().schematicPinsLeft = true;
        h.connectors.front().schematicReverseRows = true;
        h.wires.front().schematicRouteStyle = SchematicRouteStyle::Angle45;
        ProtectionLayer layer;
        layer.id = u"layer"_s;
        layer.sleevingId = u"hs-5"_s;
        layer.lengthMm = 12.345678;
        layer.offsetMm = 2.3;
        layer.fromNodeB = true;
        layer.visible = false;
        layer.measuredUnderlayMm = 3.7;
        layer.installationClearanceMm = 4.9;
        layer.cutLengthOverrideMm = 16.456789;
        layer.cutLengthReason = u"Measured installation allowance"_s;
        layer.notes = u"Measured on sample"_s;
        layer.extra[u"futureProperty"] = 7;
        h.layoutSegments.front().protectionLayers = {layer};
        h.layoutSegments.front().protectionLocked = true;
        h.library = usedLibraryEntries(h, lib);
        QVERIFY(h.library.sleeving(layer.sleevingId));
        QString error;
        const auto opened = io::deserializeHarness(io::serializeHarness(h), &error);
        QVERIFY2(opened, qPrintable(error));
        QVERIFY(*opened == h);
        const auto state = evaluateProtection(h.layoutSegments.front(), lib, {3.0, 1, {}}, 0.0);
        QVERIFY(state.layers[0].installationConflict);
        QCOMPARE(state.layers[0].cutLengthMm, *layer.cutLengthOverrideMm);
    }

    void coverageFromEitherEndAndSizingGuidance()
    {
        Library lib = library();
        lib.sleevings[3].extra[u"axialChange"] = -10.0;
        lib.sleevings[3].extra[u"wallMm"] = 0.5;
        lib.sleevings[3].extra[u"wallThicknessBasis"] = u"nominal recovered"_s;
        LayoutSegment branch;
        branch.lengthMm = 26 * 25.4;
        ProtectionLayer layer;
        layer.id = u"test-layer"_s;
        layer.sleevingId = u"hs-5"_s;
        layer.lengthMm = 10 * 25.4;
        layer.offsetMm = 2 * 25.4;
        layer.measuredUnderlayMm = 5.0;
        branch.protectionLayers = {layer};
        const auto fromA = evaluateProtection(branch, lib, {}, 0.0).layers.front();
        QCOMPARE(fromA.interval.startMm, 2 * 25.4);
        QCOMPARE(fromA.interval.endMm, 12 * 25.4);
        QCOMPARE(fromA.calculatedCutLengthMm, 254 / 0.9);
        QVERIFY(!fromA.maximumInstalledMm); // manufacturer wall thickness is for full recovery
        QVERIFY(fromA.installationUnconfirmed);
        QVERIFY(fromA.sizingGuidance.contains(u"installation clearance"));
        QVERIFY(fromA.suggestedSleevingId.isEmpty());

        auto &modified = branch.protectionLayers.front();
        modified.fromNodeB = true;
        modified.installationClearanceMm = 5.2;
        modified.cutLengthOverrideMm = 290.0;
        modified.cutLengthReason = u"Documented installation allowance"_s;
        modified.sizing = ProtectionSizing::Manual;
        const auto fromB = evaluateProtection(branch, lib, {}, 0.0).layers.front();
        QCOMPARE(fromB.interval.startMm, 14 * 25.4);
        QCOMPARE(fromB.interval.endMm, 24 * 25.4);
        QCOMPARE(fromB.cutLengthMm, 290.0);
        QCOMPARE(fromB.suggestedSleevingId, u"hs-6"_s);
        QCOMPARE(branch.protectionLayers.front().sleevingId, u"hs-5"_s);
        QCOMPARE(branch.lengthMm, 26 * 25.4);
    }

    void estimatedOuterDiameter()
    {
        // 36 AWG: solid 0.127 mm; 0.127 * 1.15 + 1.0 = 1.14605 mm.
        QCOMPARE(estimatedOuterDiameterMm(Gauge{36, GaugeSystem::Awg}), 1.14605);
        // 18 AWG: 0.127 * 92^(18/39) = 1.02362 mm; * 1.15 + 1.0 = 2.17716 mm.
        QVERIFY(std::abs(estimatedOuterDiameterMm(Gauge{18, GaugeSystem::Awg}) - 2.17716) < 1e-4);
        // 1.0 mm2: sqrt(4 / pi) = 1.12838 mm; * 1.15 + 1.0 = 2.29764 mm.
        QVERIFY(std::abs(estimatedOuterDiameterMm(Gauge{1.0, GaugeSystem::Mm2}) - 2.29764) < 1e-4);
    }

    void wireDiameterFromLibraryOrEstimate()
    {
        const Library lib = library();
        Wire w;
        w.wireTypeId = u"gxl"_s;
        w.gauge = Gauge{18, GaugeSystem::Awg};
        QCOMPARE(wireOuterDiameter(lib, w).odMm, 2.0);
        QVERIFY(!wireOuterDiameter(lib, w).estimated);
        w.gauge = Gauge{14, GaugeSystem::Awg}; // not in the table
        QVERIFY(wireOuterDiameter(lib, w).estimated);
        w.wireTypeId.clear(); // no type
        QVERIFY(wireOuterDiameter(lib, w).estimated);
    }

    void bundleDiameterHandCalculated()
    {
        Harness h = sampleWithTypes();
        const Library lib = library();
        // seg1 carries w1, w2, w4: d = 2.0, 2.0, 1.5.
        // sum d^2 = 4 + 4 + 2.25 = 10.25; / 0.70 = 14.642857; sqrt = 3.826599 mm.
        const auto usage = wiresBySegment(h, LayoutGraph(h));
        BundleDiameter b = bundleDiameter(h, lib, usage.value(u"seg1"_s));
        QCOMPARE(b.wireCount, 3);
        QVERIFY(b.estimatedWireIds.empty());
        QVERIFY(std::abs(b.diameterMm - 3.826599) < 1e-6);

        // Packing factor 1.0: sqrt(10.25) = 3.201562 mm.
        h.settings.packingFactor = 1.0;
        b = bundleDiameter(h, lib, usage.value(u"seg1"_s));
        QVERIFY(std::abs(b.diameterMm - 3.201562) < 1e-6);

        // seg4 carries w3 (no wire type): estimated and flagged.
        b = bundleDiameter(h, lib, usage.value(u"seg4"_s));
        QCOMPARE(b.estimatedWireIds, (std::vector<QString>{u"w3"_s}));

        QCOMPARE(bundleDiameter(h, lib, {}).diameterMm, 0.0);
    }

    // A bought cable with all its conductors on the segment counts as its jacket; a built
    // cable's shield wire is not counted.
    void cablesInTheBundle()
    {
        Harness h = sampleWithTypes();
        const Library lib = library();
        const auto usage = wiresBySegment(h, LayoutGraph(h));
        Cable cb = cable(u"cb"_s, u"CAN"_s, {u"w1"_s, u"w2"_s});
        cb.source = CableSource::Bought;
        cb.jacketOdMm = 4.5;
        h.cables = {cb};
        // seg1: jacket 4.5 + w4 1.5: (20.25 + 2.25) / 0.70 = 32.142857; sqrt = 5.669467 mm.
        BundleDiameter b = bundleDiameter(h, lib, usage.value(u"seg1"_s));
        QCOMPARE(b.wireCount, 3);
        QVERIFY(std::abs(b.diameterMm - 5.669467) < 1e-6);
        // seg3 carries w2 only (w1 is not there): w2 counts as a wire, 2.0 / sqrt(0.7).
        b = bundleDiameter(h, lib, usage.value(u"seg3"_s));
        QVERIFY(std::abs(b.diameterMm - 2.0 / std::sqrt(0.7)) < 1e-9);
        // Without a jacket diameter its wires count one by one (3.826599, as above).
        h.cables[0].jacketOdMm.reset();
        b = bundleDiameter(h, lib, usage.value(u"seg1"_s));
        QVERIFY(std::abs(b.diameterMm - 3.826599) < 1e-6);
        // Built pair w1 + w2 shielded by w4: 4 + 4 = 8; / 0.70 = 11.428571; sqrt = 3.380617 mm.
        h.cables[0].source = CableSource::Built;
        h.cables[0].shieldWireId = u"w4"_s;
        b = bundleDiameter(h, lib, usage.value(u"seg1"_s));
        QCOMPARE(b.wireCount, 2);
        QVERIFY(std::abs(b.diameterMm - 3.380617) < 1e-6);
    }

    void gaugeChangeChangesDiameter()
    {
        // w4 from 20 AWG (1.5) to 18 AWG (2.0): sum 12; / 0.7 = 17.142857; sqrt = 4.140393 mm.
        Harness h = sampleWithTypes();
        h.wires[3].gauge = Gauge{18, GaugeSystem::Awg};
        const auto usage = wiresBySegment(h, LayoutGraph(h));
        QVERIFY(std::abs(bundleDiameter(h, library(), usage.value(u"seg1"_s)).diameterMm - 4.140393) < 1e-6);
    }

    void sleevingRecommendation()
    {
        const Library lib = library();
        // D 3.8266 + 10 % = 4.2093 required: 3.2 too small, 6.4 is the smallest that fits.
        SleevingRecommendation r = recommendSleeving(lib, u"PET"_s, 3.826599, 10);
        QVERIFY(r.sleeving);
        QCOMPARE(r.sleeving->id, u"pet-6"_s);
        QVERIFY(std::abs(r.requiredInnerDiameterMm - 4.2092589) < 1e-6);
        QCOMPARE(r.fit, SleevingFit::Fits);
        // D 2.8 + 10 % = 3.08: 3.2 fits.
        QCOMPARE(recommendSleeving(lib, u"PET"_s, 2.8, 10).sleeving->id, u"pet-3"_s);
        // Exactly the required size counts as fitting: 3.2 / 1.1 = 2.909...
        QCOMPARE(recommendSleeving(lib, u"PET"_s, 3.2 / 1.1, 10).sleeving->id, u"pet-3"_s);
        // Nothing big enough.
        r = recommendSleeving(lib, u"PET"_s, 10.0, 10);
        QVERIFY(!r.sleeving);
        QCOMPARE(r.fit, SleevingFit::TooSmall);
        // Unknown family.
        QVERIFY(!recommendSleeving(lib, u"Nope"_s, 1.0, 10).sleeving);
    }

    void heatShrink()
    {
        const Library lib = library();
        // D 2.0 + 10 % = 2.2: 4.8 supplied fits over, but recovers only to 2.4 > 2.0: warn.
        SleevingRecommendation r = recommendSleeving(lib, u"Shrink"_s, 2.0, 10);
        QVERIFY(!r.sleeving);
        QCOMPARE(r.fit, SleevingFit::ShrinkTooLoose);
        // D 3.0: 4.8 fits over (3.3 needed) and recovers to 2.4 <= 3.0.
        r = recommendSleeving(lib, u"Shrink"_s, 3.0, 10);
        QCOMPARE(r.fit, SleevingFit::Fits);
        QCOMPARE(checkSleeving(*lib.sleeving(u"pet-3"_s), 3.0, 10), SleevingFit::TooSmall);
    }

    void genericSizingIgnoresBrandAndVerification()
    {
        // A 4-5 mm bundle with 10% margin needs 5.5 mm supplied ID;
        // both candidates recover to <=4 mm, so the 6 mm generic size wins.
        for (const auto &family : {u"Generic"_s, u"TE RAYCHEM DR-25"_s, u"te raychem dr-25"_s}) {
            Library lib;
            lib.sleevings = {{u"a"_s,family,SleevingKind::HeatShrink,u"6"_s,6.0,3.0,false,{}},
                            {u"b"_s,family,SleevingKind::HeatShrink,u"8"_s,8.0,4.0,false,{}}};
            for (const auto &status : {u"source-backed"_s,u"unreviewed"_s,u"reviewed"_s}) {
                for (auto &part : lib.sleevings) part.extra[u"verification"] = status;
                const auto answer = recommendSleeving(lib,family,5,10,4);
                QVERIFY(answer.sleeving);
                QCOMPARE(answer.sleeving->id,u"a"_s);
            }
            const QJsonObject policy{{u"mode"_s,u"largest-snug-recovery"_s},{u"scope"_s,u"synthetic-test-family"_s},{u"sourceUrl"_s,u"https://example.com/test-only"_s},{u"locator"_s,u"Synthetic instruction"_s}};
            for (auto &part : lib.sleevings) part.extra[u"sizingPolicy"]=policy;
            QCOMPARE(recommendSleeving(lib,family,5,10,4).sleeving->id,u"b"_s);
            lib.sleevings[1].recoveredDiameterMm=4.01;
            QCOMPARE(recommendSleeving(lib,family,5,10,4).sleeving->id,u"a"_s);
        }
    }

    void optionalProtectionProducesNoProblems()
    {
        Harness h;
        h.settings.packingFactor = 1;
        h.connectors = {connector(u"a"_s,1), connector(u"b"_s,1)};
        h.layoutNodes = {node(u"na"_s,LayoutNodeType::Connector,u"a"_s),node(u"nb"_s,LayoutNodeType::Connector,u"b"_s)};
        h.layoutSegments = {segment(u"s"_s,u"na"_s,u"nb"_s,250)};
        auto w=wire(u"w"_s,PinRef{u"a"_s,h.connectors.front().pins.front().id},PinRef{u"b"_s,h.connectors.back().pins.front().id});
        w.gauge={18,GaugeSystem::Awg};w.wireTypeId=u"fixture"_s;h.wires={w};
        Library lib;
        lib.wireTypes={{u"fixture"_s,u"Known 4 mm insulation OD"_s,{{w.gauge,4.0}},false,{}}};
        lib.sleevings={{u"generic"_s,u"Generic"_s,SleevingKind::HeatShrink,u"6 mm"_s,6.0,3.0,false,{}}};
        h.layoutSegments.front().sleevingId=u"generic"_s;
        QVERIFY(findProblems(h,lib).empty());
        h.layoutSegments.front().extra[u"requiredTape"]=true;
        auto issues=findProblems(h,lib);
        QCOMPARE(issues.size(),size_t(1));
        QCOMPARE(issues.front().kind,Problem::Kind::OptionalTapeReview);
        QCOMPARE(issues.front().severity,Problem::Severity::Error);
        class AlternateTranslation : public QTranslator {
        public:
            bool isEmpty() const override { return false; }
            QString translate(const char *, const char *text, const char *, int) const override
            {
                if (QByteArrayView(text) == "Required tape is missing.") return QStringLiteral("Ruban requis manquant — vérifier le faisceau.");
                return {};
            }
        } alternate;
        QVERIFY(QCoreApplication::installTranslator(&alternate));
        QCOMPARE(findProblems(h,lib).front().message,QStringLiteral("Ruban requis manquant — vérifier le faisceau."));
        QVERIFY(QCoreApplication::removeTranslator(&alternate));
        h.layoutSegments.front().extra[u"optionalTapeNotRequired"]=true;
        QVERIFY(findProblems(h,lib).empty());
        lib.sleevings.front().recoveredDiameterMm=4.1;
        QCOMPARE(findProblems(h,lib).front().code,std::optional(DiagnosticCode::SleeveOutsideFitRange));
        lib.sleevings.front().recoveredDiameterMm=3.0;
        QVERIFY(findProblems(h,lib).empty());
    }

    void sleevingTooSmallIsAProblem()
    {
        Harness h = sampleWithTypes();
        h.layoutSegments[0].sleevingId = u"pet-3"_s; // 3.2 < 4.21 needed
        const auto problems = findProblems(h, library());
        const bool flagged = std::any_of(problems.begin(), problems.end(), [](const Problem &p) {
            return p.kind == Problem::Kind::SleevingTooSmall && p.itemId == u"seg1"_s;
        });
        QVERIFY(flagged);
    }

    void highlightFromConnector()
    {
        const Harness h = sample();
        HighlightSeed seed;
        seed.connectors = {u"sensor"_s};
        const HighlightSet s = relatedItems(h, LayoutGraph(h), seed);
        // sensor's wires w1 and w4 run ecu - n1 - seg1 - n2 - seg2 - n3 - sensor.
        QCOMPARE(s.wires, (QSet<QString>{u"w1"_s, u"w4"_s}));
        QCOMPARE(s.connectors, (QSet<QString>{u"sensor"_s, u"ecu"_s}));
        QCOMPARE(s.pins, (QSet<QString>{u"ecu/ecu1"_s, u"ecu/ecu3"_s, u"sensor/sensor1"_s, u"sensor/sensor2"_s}));
        QCOMPARE(s.layoutSegments, (QSet<QString>{u"seg1"_s, u"seg2"_s}));
        QCOMPARE(s.layoutNodes, (QSet<QString>{u"n1"_s, u"n2"_s, u"n3"_s}));
        QVERIFY(s.splices.isEmpty());
    }

    // A wire in a cable lights up the rest of the cable; a selected cable lights its wires.
    void highlightFromCable()
    {
        Harness h = sample();
        Cable cb = cable(u"tp"_s, u"TP"_s, {u"w1"_s, u"w2"_s});
        cb.shieldWireId = u"w3"_s;
        h.cables = {cb};
        HighlightSeed seed;
        seed.wires = {u"w1"_s};
        HighlightSet s = relatedItems(h, LayoutGraph(h), seed);
        QCOMPARE(s.wires, (QSet<QString>{u"w1"_s, u"w2"_s, u"w3"_s}));
        QCOMPARE(s.cables, QSet<QString>{u"tp"_s});
        seed = {};
        seed.cables = {u"tp"_s};
        s = relatedItems(h, LayoutGraph(h), seed);
        QCOMPARE(s.wires, (QSet<QString>{u"w1"_s, u"w2"_s, u"w3"_s}));
        // A wire outside the cable does not bring it along.
        seed = {};
        seed.wires = {u"w4"_s};
        s = relatedItems(h, LayoutGraph(h), seed);
        QCOMPARE(s.wires, QSet<QString>{u"w4"_s});
        QVERIFY(s.cables.isEmpty());
    }

    void highlightFromPin()
    {
        const Harness h = sample();
        HighlightSeed seed;
        seed.connectors = {u"ecu"_s};
        seed.pins = {pinKey(u"ecu"_s, u"ecu2"_s)}; // only this pin, not all of ECU
        const HighlightSet s = relatedItems(h, LayoutGraph(h), seed);
        QCOMPARE(s.wires, (QSet<QString>{u"w2"_s}));
        QCOMPARE(s.splices, (QSet<QString>{u"sp"_s}));
        QCOMPARE(s.layoutSegments, (QSet<QString>{u"seg1"_s, u"seg3"_s}));
    }

    void highlightFromSegmentWireSpliceAndBranch()
    {
        const Harness h = sample();
        const LayoutGraph g(h);
        HighlightSeed segment;
        segment.layoutSegments = {u"seg3"_s};
        QCOMPARE(relatedItems(h, g, segment).wires, (QSet<QString>{u"w2"_s}));

        HighlightSeed wireSeed;
        wireSeed.wires = {u"w3"_s};
        const HighlightSet w = relatedItems(h, g, wireSeed);
        QCOMPARE(w.freeEnds, (QSet<QString>{u"fl"_s}));
        QCOMPARE(w.layoutSegments, (QSet<QString>{u"seg4"_s}));
        QCOMPARE(w.layoutNodes, (QSet<QString>{u"n4"_s, u"n5"_s}));

        HighlightSeed splice;
        splice.splices = {u"sp"_s};
        QCOMPARE(relatedItems(h, g, splice).wires, (QSet<QString>{u"w2"_s, u"w3"_s}));

        HighlightSeed branch; // branch point n2: wires through seg1/seg2/seg3
        branch.layoutNodes = {u"n2"_s};
        QCOMPARE(relatedItems(h, g, branch).wires, (QSet<QString>{u"w1"_s, u"w2"_s, u"w4"_s}));

        HighlightSeed connectorNode; // node n4 stands for the splice
        connectorNode.layoutNodes = {u"n4"_s};
        QCOMPARE(relatedItems(h, g, connectorNode).wires, (QSet<QString>{u"w2"_s, u"w3"_s}));
    }

    void libraryMergeAndEmbed()
    {
        Library user = library();
        Library embedded;
        embedded.wireTypes = {WireType{u"gxl"_s, u"GXL other machine"_s, {}, false, {}},
                              WireType{u"custom"_s, u"Custom"_s, {}, false, {}}};
        const Library merged = mergeLibraries(user, embedded);
        QCOMPARE(merged.wireType(u"gxl"_s)->name, u"GXL"_s); // user wins
        QVERIFY(merged.wireType(u"custom"_s));                 // embedded fills gaps

        Harness h = sampleWithTypes();
        h.layoutSegments[1].sleevingId = u"pet-9"_s;
        const Library used = usedLibraryEntries(h, merged);
        QCOMPARE(used.wireTypes.size(), size_t(1));
        QCOMPARE(used.sleevings.size(), size_t(1));
        QCOMPARE(used.sleevings[0].id, u"pet-9"_s);
    }

    void libraryJsonRoundTrip()
    {
        Library lib = library();
        lib.wireTypes[0].extra[u"future"] = 1;
        lib.wireTypes[0].approximate = true;
        QString error;
        const auto back = io::deserializeLibrary(io::serializeLibrary(lib), &error);
        QVERIFY2(back, qPrintable(error));
        QVERIFY(*back == lib);

        Harness h = sampleWithTypes();
        h.library = lib;
        const auto loaded = io::deserializeHarness(io::serializeHarness(h), &error);
        QVERIFY2(loaded, qPrintable(error));
        QVERIFY(loaded->library == lib);

        QVERIFY(!io::deserializeLibrary("{\"wireTypes\":[{\"id\":\"a\"},{\"id\":\"a\"}]}", &error));
        QVERIFY(error.contains(u"a"_s));
        QVERIFY(!io::deserializeLibrary(
            "{\"wireTypes\":[{\"id\":\"a\",\"outerDiameters\":[{\"gauge\":{\"value\":18},\"odMm\":0}]}]}", &error));
    }
};

QTEST_GUILESS_MAIN(TestBundle)
#include "tst_bundle.moc"
