// SPDX-License-Identifier: GPL-3.0-or-later
#include "calc/Protection.h"
#include "../BootAssemblyFixtures.h"
#include "../ConcentricFixture.h"
#include "calc/WireLength.h"
#include "io/HarnessJson.h"
#include "bom/Bom.h"
#include "calc/Construction.h"
#include "model/Library.h"
#include <QLineF>
#include <QTest>
#include <limits>

using namespace tbh;
using namespace tbh::calc;
using namespace Qt::StringLiterals;

class Review150 : public QObject
{
    Q_OBJECT
private slots:
    void boot_data()
    {
        QTest::addColumn<int>("id");
        QTest::addColumn<int>("expected");
        using S = BootScreen;
        const S results[] = {
            S::Documented, S::Dimensional, S::Warning, S::Grip, S::Documented, S::Passage,
            S::Documented, S::Passage, S::Review, S::Review, S::WrongAngle, S::WrongHousing,
            S::Retention, S::Review, S::Latch, S::Review, S::Hold, S::Review, S::Contour,
            S::Documented, S::Invalid, S::Warning, S::Warning, S::Passage
        };
        int id = 0;
        for (const auto state : results) {
            ++id;
            QTest::newRow(qPrintable(QStringLiteral("BOOT-%1").arg(id, 2, 10, QLatin1Char('0')))) << id << int(state);
        }
    }

    void boot()
    {
        QFETCH(int, id);
        QFETCH(int, expected);
        const auto a = testing::bootAssemblyFixture(id);
        QCOMPARE(int(screenBootAssembly(a).result), expected);
    }

    void rings_data()
    {
        QTest::addColumn<int>("count");
        QTest::addColumn<double>("od");
        QTest::addColumn<double>("expected");
        QTest::newRow("TB150-M1191") << 1 << 1.3208 << 1.3208;
        QTest::newRow("TB150-M1192") << 7 << 1.3208 << 3.9624;
        QTest::newRow("TB150-M1193") << 19 << 1.3208 << 6.604;
        QTest::newRow("TB150-M1194") << 37 << 1.3208 << 9.2456;
        QTest::newRow("TB150-M1206") << 37 << 0.05 * 25.4 << 8.89;
    }

    void rings()
    {
        QFETCH(int, count);
        QFETCH(double, od);
        QFETCH(double, expected);
        std::vector<ConstructionElement> wires;
        for (int i = 0; i < count; ++i) {
            ConstructionElement wire;
            wire.id = QString::number(i);
            wire.odMm = od;
            wires.push_back(wire);
        }
        const auto run = packConstruction(u"run"_s, u"Run"_s, wires, 500, {});
        QVERIFY(collisionFree(run));
        QCOMPARE(run.bareOdMm, expected);
        if (od == 0.05 * 25.4) QCOMPARE(run.bareOdMm / 25.4, 0.35);
    }

    void interferenceBetweenStations()
    {
        ConstructionRun run;
        run.axialMm = 100;
        run.layers.resize(2);
        ConstructionSlot outer, inner;
        inner.element.odMm = outer.element.odMm = 1;
        inner.centerMm = {2, 0};
        outer.centerMm = {-2.5, 0};
        inner.turns = outer.turns = 0.5;
        inner.pitchMm = outer.pitchMm = 200;
        outer.leftHand = true;
        run.layers[0].positions.push_back(inner);
        run.layers[1].positions.push_back(outer);
        QVERIFY(QLineF(inner.endCenterMm(), outer.endCenterMm()).length() > 1);
        QVERIFY(!collisionFree(run));
        run.layers[1].positions[0].leftHand = false;
        QVERIFY(collisionFree(run));
        run.layers[1].positions[0].leftHand = true;
        run.layers[1].positions[0].centerMm = {-3, 0};
        QVERIFY(collisionFree(run));
    }

    void repeatCancellation()
    {
        const auto h = testing::concentricFixture();
        const auto before = io::serializeHarness(h);
        const auto options = testing::concentricOptions();
        for (int i=0; i<3; ++i) {
            std::stop_source stop;
            const auto cancelled = planConstruction(h, h.library, options, stop.get_token(),
                [&](int current, int total) { if (current > 0 && current < total) stop.request_stop(); });
            QVERIFY(cancelled.cancelled);
            QVERIFY(before == io::serializeHarness(h));
            const auto next = planConstruction(h, h.library, options);
            QVERIFY(next.issues.empty());
            QCOMPARE(next.runs.front().wireIds.size(), 61);
        }
    }

    void continuousTrunk()
    {
        const auto h=testing::concentricFixture();
        auto options=testing::concentricOptions();
        const auto plan=planConstruction(h,h.library,options);
        QVERIFY2(plan.issues.empty(),qPrintable(plan.issues.join(u'\n')));
        const int counts[]={61,37,19,7};
        const double stations[]={0,200,500,800};
        QHash<QString,ConstructionSlot> before;
        int step=0;
        for (const auto &run:plan.runs) {
            if (run.branchId!=u"main1") continue;
            QVERIFY2(run.eligible(),qPrintable(run.issues.join(u'\n')));
            QVERIFY(step<4);
            QCOMPARE(run.wireIds.size(),counts[step]);
            QCOMPARE(run.stationMm,stations[step]);
            QVERIFY(collisionFree(run));
            for (const auto &layer:run.layers) for(const auto &slot:layer.positions) {
                if (step>0) {
                    const auto old=before.value(slot.element.id);
                    QCOMPARE(slot.layer,old.layer);
                    QCOMPARE(slot.slot,old.slot);
                    QCOMPARE(slot.pitchMm,old.pitchMm);
                    QCOMPARE(slot.leftHand,old.leftHand);
                    QVERIFY(QLineF(slot.centerMm,old.endCenterMm()).length()<1e-8);
                }
                if (slot.exitNode==run.stopId && step<3) QCOMPARE(slot.layer,4-step);
                before[slot.element.id]=slot;
            }
            ++step;
        }
        QCOMPARE(step,4);
        // A deliberate inversion puts the first departing conductor below
        // the retained rings. The same lock must remain visible and blocked.
        const auto &first=plan.runs.front();
        options.locks[first.id+u"/W38"_s]={0,0};
        const auto bad=planConstruction(h,h.library,options);
        QVERIFY(!bad.runs.front().eligible());
        QVERIFY(bad.runs.front().issues.join(u'\n').contains(u"T200"));
        QVERIFY(bad.runs.front().issues.join(u'\n').contains(u"W38"));
    }

    void trunkRepresentation()
    {
        auto h=testing::concentricFixture(true);
        const auto options=testing::concentricOptions();
        const auto plan=planConstruction(h,h.library,options);
        QCOMPARE(plan.runs.front().continuation,u"main2"_s);
        QCOMPARE(plan.runs.front().layers.back().positions.front().exitNode,u"T200"_s);
        const auto child=std::find_if(plan.runs.begin(),plan.runs.end(),[](const auto &r){
            return r.segmentIds.contains(u"side1"_s);
        });
        QVERIFY(child!=plan.runs.end());
        QCOMPARE(child->continuation,u"side2"_s);
        QCOMPARE(child->layers.front().positions.front().exitNode,u"A"_s);
        auto segment=h.layoutSegments.front();
        segment.id=u"split"_s;
        segment.nodeA=u"bend"_s;
        segment.lengthMm=120;
        h.layoutSegments.front().nodeB=u"bend"_s;
        h.layoutSegments.front().lengthMm=80;
        h.layoutNodes.push_back({u"bend"_s,LayoutNodeType::Branch,{},QPointF(80,0)});
        h.layoutSegments.push_back(segment);
        for (auto &s:h.layoutSegments) std::swap(s.nodeA,s.nodeB);
        std::reverse(h.wires.begin(),h.wires.end());
        std::reverse(h.layoutSegments.begin(),h.layoutSegments.end());
        h.info.units=Units::Inches;
        const auto changed=planConstruction(h,h.library,options);
        QCOMPARE(changed.runs.size(),plan.runs.size());
        for (size_t i=0;i<plan.runs.size();++i) {
            const auto &old=plan.runs[i],&now=changed.runs[i];
            QCOMPARE(now.stationMm,old.stationMm);
            QCOMPARE(now.axialMm,old.axialMm);
            QCOMPARE(now.wireIds,old.wireIds);
            QCOMPARE(now.layers.size(),old.layers.size());
            for (size_t j=0;j<old.layers.size();++j) {
                const auto &a=old.layers[j].positions,&b=now.layers[j].positions;
                QCOMPARE(a.size(),b.size());
                for (size_t k=0;k<a.size();++k) {
                    QCOMPARE(a[k].element.id,b[k].element.id);
                    QCOMPARE(a[k].centerMm,b[k].centerMm);
                    QCOMPARE(a[k].endCenterMm(),b[k].endCenterMm());
                }
            }
        }
        QStringList ids;
        for (const auto &run:changed.runs) if(run.eligible()) ids<<run.id;
        h.settings.extra[u"acceptedConstructionPlan"]=acceptedConstructionJson(changed,ids);
        QString error;
        const auto loaded=io::deserializeHarness(io::serializeHarness(h),&error);
        QVERIFY2(loaded,qPrintable(error));
        const auto restored=readAcceptedConstruction(currentAcceptedConstruction(*loaded,h.library));
        QCOMPARE(restored.trunkStartId,options.trunkStartId);
        QCOMPARE(restored.runs.size(),size_t(ids.size()));
        const auto before=bom::buildBom(h,h.library),after=bom::buildBom(*loaded,h.library);
        QCOMPARE(before.cutList.size(),after.cutList.size());
        for (size_t i=0;i<before.cutList.size();++i) QCOMPARE(before.cutList[i].cutMm,after.cutList[i].cutMm);
        h.wires.front().extra[u"measuredOdMm"]=1.1;
        QVERIFY(currentAcceptedConstruction(h,h.library).isEmpty());
        std::stop_source source;
        source.request_stop();
        QVERIFY(planConstruction(h,h.library,options,source.get_token()).cancelled);
    }

    void TB150_M1195()
    {
        const auto diameter = definedBundleDiameter(DefinedPacking::ThreeTangent, {2.2, 2.2, 2.2});
        QVERIFY(diameter && std::abs(*diameter - 4.740341) < 0.000001);
    }

    void TB150_M1196()
    {
        Library library;
        const QJsonObject tape{{u"schemaVersion"_s,1},{u"manufacturer"_s,u"Fixture"_s},{u"category"_s,u"tape-wrap"_s},
            {u"type"_s,u"tape"_s},{u"partNumber"_s,u"TAPE"_s},{u"verification"_s,u"source-backed"_s},
            {u"tapeWidthMm"_s,10},{u"tapeThicknessMm"_s,0.26}};
        library.catalogParts.push_back(tape);
        LayoutSegment segment;
        segment.lengthMm = 100;
        ProtectionLayer layer;
        layer.id = u"tape"_s;
        layer.sleevingId = catalogReference(tape);
        layer.tapeOverlapPercent = 50;
        segment.protectionLayers = {layer};
        const auto stack = evaluateProtection(segment, library, {6.604,19,{}}, 0, true);
        const auto result = localProtectionDiameter(stack, 20, 30);
        QVERIFY(result.maximumMm);
        QCOMPARE(*result.maximumMm, 7.644);
    }

    void TB150_M1197()
    {
        QCOMPARE(wrappedDiameter(11.3, 0.26, 3, 2).value(), 12.6);
    }

    void TB150_M1198()
    {
        QCOMPARE(definedBundleDiameter(DefinedPacking::SideBySide, {3.8862, 1.3208, 1.3208}).value(), 6.5278);
    }

    void shrink_data()
    {
        QTest::addColumn<double>("pass");
        QTest::addColumn<double>("seat");
        QTest::addColumn<int>("expected");
        QTest::newRow("TB150-M1199") << 16.72 << 11.0 << int(SleevingFit::Fits);
        QTest::newRow("TB150-M1200") << 19.1 << 11.0 << int(SleevingFit::TooSmall);
        QTest::newRow("TB150-M1201") << 16.72 << 9.4 << int(SleevingFit::ShrinkTooLoose);
        QTest::newRow("TB150-M1202") << 19.0 << 11.0 << int(SleevingFit::TooSmall);
        QTest::newRow("TB150-M1203") << 16.72 << -1.0 << int(SleevingFit::Unknown);
    }

    void shrink()
    {
        QFETCH(double, pass);
        QFETCH(double, seat);
        QFETCH(int, expected);
        Sleeving sleeve;
        sleeve.kind = SleevingKind::HeatShrink;
        sleeve.innerDiameterMm = 19;
        sleeve.recoveredDiameterMm = 9.52;
        const auto lower = seat > 0 ? std::optional(seat) : std::nullopt;
        QCOMPARE(int(checkSleevingInstallation(sleeve, lower, 12, 0, pass)), expected);
    }

    void TB150_M1204()
    {
        BootAssembly a{u"A"_s, u"A"_s, 0, 0, true, false, true, true, true, true, {},
            {{u"H"_s,13.2,5.8,11,8,0,0}, {u"J"_s,13.2,5.8,10,8,0,0}, {u"K"_s,6.6,3,7,4.2,0,0}}};
        const auto result = screenBootAssembly(a);
        QCOMPARE(result.result, BootScreen::Passage);
        QCOMPARE(result.opening, u"K"_s);
    }

    void TB150_M1205()
    {
        QVERIFY(!definedBundleDiameter(DefinedPacking::SideBySide, {5.25, 5.5, std::nullopt, 2.1}));
    }

    void TB150_M1207()
    {
        QVERIFY(!definedBundleDiameter(DefinedPacking::ThreeTangent, {2.2, 2.2, std::nullopt}));
    }
};

QTEST_GUILESS_MAIN(Review150)
#include "tst_review150.moc"
