// SPDX-License-Identifier: GPL-3.0-or-later
#include "calc/Protection.h"
#include "calc/Construction.h"
#include "model/Library.h"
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
        BootAssembly a{u"A-E007"_s, u"A-E007"_s, 90, 90, true, false, true, true, true, true, {},
            {{u"H"_s, 20, 12, 16, 15, 0.5, 0}, {u"J"_s, 12, 6, 9, 9, 0.5, 0}}};
        auto &h = a.openings[0];
        auto &j = a.openings[1];
        switch (id) {
        case 2: a.documented = false; break;
        case 3: h.seat = 13; break;
        case 4: j.seat = 6.999; break;
        case 5: j.seat = 8; break;
        case 6: h.obstruction = 19.5; break;
        case 7: h.obstruction = 19.499; break;
        case 8: h.obstruction = 19; h.entryLoss = 0.5; break;
        case 9: h.entryLoss.reset(); break;
        case 10: j.seat.reset(); break;
        case 11: a.orientation = 45; break;
        case 12: a.housing = u"A-E008"_s; break;
        case 13: a.retention = false; break;
        case 14: a.retention.reset(); break;
        case 15: a.latchClearance = false; break;
        case 16: a.verifiedProcess.reset(); break;
        case 17: a.conflict = true; break;
        case 18: a.circular = false; break;
        case 19: a.circular = false; a.corners = false; break;
        case 20: a.orientation = a.selectedOrientation = 70; break;
        case 21: h.seat = std::numeric_limits<double>::quiet_NaN(); break;
        case 22: h.seat = 13.001; j.seat = 8.001; break;
        case 23: h.seat = 14; j.seat = 7.999; break;
        case 24: j.obstruction = 12; j.margin = 0; break;
        }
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
