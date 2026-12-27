// SPDX-License-Identifier: GPL-3.0-or-later
#include <QtTest>
#include "calc/CurrentReview.h"
#include "io/DeviceDefinition.h"

using namespace tbh;
using namespace tbh::calc;
using namespace Qt::StringLiterals;

class CurrentReviewTest : public QObject
{
    Q_OBJECT
private slots:
    void referenceScreens()
    {
        QCOMPARE(screenOperatingCurrent(30, 25, 2, true, {}), CurrentScreen::ReviewPair);
        QCOMPARE(screenOperatingCurrent(30, 25, 2, false, {}), CurrentScreen::ReviewSeparateDriver);
        QCOMPARE(screenOperatingCurrent(30, 25, 1, true, {}), CurrentScreen::ReviewSeparateDriver);
        QCOMPARE(screenOperatingCurrent(30, {}, 2, true, {}), CurrentScreen::Unknown);
        QCOMPARE(screenOperatingCurrent(25, 25, 1, false, {}), CurrentScreen::CheckStarting);
        QCOMPARE(screenOperatingCurrent(24, 23, 1, false, {}), CurrentScreen::ReviewSeparateDriver);
        // 20 + 20 = 40 A, 2 A beyond the adjacent-contact 38 A reference.
        QCOMPARE(screenOperatingCurrent(40, 38, 0, false, {}), CurrentScreen::ReviewSeparateDriver);
        QCOMPARE(screenOperatingCurrent(151, 150, 0, false, {}), CurrentScreen::ReviewSeparateDriver);
    }

    void pmuExactStation()
    {
        Harness harness;
        const auto &definitions = io::deviceDefinitions();
        const auto definition = std::find_if(definitions.begin(), definitions.end(), [](const auto &d) { return d.id == u"ecumaster.pmu-24-dl"; });
        QVERIFY(definition != definitions.end());
        Connector connector;
        connector.id = u"pmu"_s;
        connector.label = u"PMU"_s;
        connector.deviceMember = DeviceMembership{u"device"_s, definition->id, definition->definitionVersion,
            u"Main"_s, u"1.4"_s, definition->source.url.toString(), 4, {}};
        for (const auto &source : definition->connectors.front().pins) {
            Pin pin;
            pin.id = source.label;
            pin.label = source.label;
            pin.baseFunction = source.baseFunction;
            connector.pins.push_back(pin);
        }
        QCOMPARE(connector.pins.size(), size_t(39));
        QCOMPARE(connector.pins[37].baseFunction, u"Output O1"_s);
        QCOMPARE(connector.pins[38].baseFunction, u"Output O2"_s);
        QCOMPARE(connector.pins[26].baseFunction, u"Output O15"_s);
        harness.connectors.push_back(connector);
        Wire wire;
        wire.id = u"fan"_s;
        wire.endA = PinRef{connector.id, u"38"_s};
        wire.endB = FreeEndRef{u"fan-end"_s};
        wire.extra[u"electricalLoad"] = QJsonObject{{u"runningA"_s, 30.0}};
        harness.wires.push_back(wire);
        auto findings = reviewOperatingCurrent(harness);
        QVERIFY(std::any_of(findings.begin(), findings.end(), [](const auto &finding) {
            return finding.wireId == u"fan" && finding.overload && finding.message.contains(u"5 A") && finding.message.contains(u"two free");
        }));
        const auto has = [&](QStringView text) {
            const auto result = reviewOperatingCurrent(harness);
            return std::any_of(result.begin(), result.end(), [&](const auto &f) { return f.message.contains(text); });
        };
        QVERIFY(has(u"Starting or stall"));
        for (int position : {1,2,12,13,14,26,27,28}) {
            auto busy = wire;
            busy.id = QString::number(position);
            busy.endA = PinRef{connector.id,busy.id};
            busy.extra[u"electricalLoad"] = QJsonObject{{u"runningA"_s,20.0}};
            harness.wires.push_back(busy);
        }
        // Only one free 25 A output. Unoccupied 15 A channels cannot make up the pair.
        QVERIFY(!has(u"two free"));
        QVERIFY(has(u"separate driver"));
        QVERIFY(has(u"170 A aggregate"));
        harness.wires.resize(1);
        auto other = wire;
        other.id = u"other"_s;
        other.endA = PinRef{connector.id, u"39"_s};
        QJsonObject load{{u"runningA"_s,20.0},{u"ambientC"_s,23},{u"confirmedContactWidthMm"_s,2.8},
                         {u"contactConditionSource"_s,u"Fixture"_s},{u"adjacentPairId"_s,u"pair"_s}};
        other.extra[u"electricalLoad"] = load;
        harness.wires.front().extra[u"electricalLoad"] = load;
        harness.wires.push_back(other);
        findings = reviewOperatingCurrent(harness);
        QCOMPARE(std::count_if(findings.begin(),findings.end(),[](const auto &f) {return f.message.contains(u"38 A reference");}), 2);
        load[u"ambientC"] = 40;
        load[u"runningA"] = 24.0;
        harness.wires.front().extra[u"electricalLoad"] = load;
        QVERIFY(has(u"23 A at 40"));
        harness.wires.resize(1);
        harness.wires.front().endA = PinRef{connector.id, u"15"_s};
        QVERIFY(has(u"0.5 A sensor"));
        QVERIFY(!has(u"aggregate"));
        harness.wires.front() = wire;
        harness.wires.front().endA = PinRef{connector.id, u"6"_s};
        findings = reviewOperatingCurrent(harness);
        QVERIFY(std::none_of(findings.begin(), findings.end(), [](const auto &finding) { return finding.overload; }));
        harness.connectors.front().pins[5].extra[u"selectedFunction"] = u"Output O17"_s;
        findings = reviewOperatingCurrent(harness);
        QVERIFY(std::any_of(findings.begin(), findings.end(), [](const auto &finding) { return finding.overload && finding.message.contains(u"7 A"); }));
    }
};

QTEST_GUILESS_MAIN(CurrentReviewTest)
#include "tst_currentreview.moc"
