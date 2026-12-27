// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/Harness.h"
#include "calc/Qualification.h"
#include <QStringList>

namespace tbh::calc {

struct Divider {
    double currentMa, nodeV, sensorMw;
};
std::optional<Divider> divider(double biasV, double pullupOhm, double resistanceOhm);

struct Bias {
    double voltage = 0, maximumVoltage = 0, pullup = 0, minimumPullup = 0;
    bool confirmed = false, isolated = false, shared = false, parallel = false;
    bool cherry = false, externalPullup = false, separateBias = false;
    double externalVoltage = 0, externalMaximumVoltage = 0;
};
struct TemperatureSample {
    double celsius, dwellSeconds;
};
struct SensorCurrent {
    std::optional<double> operatingMa, averageMa, highestSampleMa, toleranceMa, pullupMa;
    std::optional<double> startupMa, powerMw, worstPowerMw;
    std::vector<double> samples, dwellSeconds;
    QStringList notes;
    bool blocked = false, excitationExceeded = false;
};
SensorCurrent sensorCurrent(const QJsonObject &sensor, const Bias &bias,
                            const std::vector<TemperatureSample> &samples = {}, bool equalWeight = false);
std::optional<double> coincidentMaximum(const std::vector<SensorCurrent> &channels);
std::optional<double> independentMaximum(const std::vector<SensorCurrent> &channels);
SensorCurrent tpsCurrent(double voltage, double maximumVoltage, double trackOhm, double minimumOhm,
                         bool active, bool unloadedWiper, bool isolated);

struct TpsTrack {
    double voltage = 0, maximumVoltage = 0, resistance = 0, minimumResistance = 0;
    double startPercent = 0, endPercent = 100;
    bool active = false, unloaded = false, independent = false;
};

struct TpsReading {
    std::optional<double> startV, endV;
    SensorCurrent current;
};
TpsReading tpsReading(const TpsTrack &track);

struct RailLoad {
    QString instance, name, role, pin, wireId, origin;
    std::optional<double> runningMa, averageMa, startupMa, durationS;
    int quantity = 1;
};

struct Rail {
    QString key;
    std::vector<PinRef> terminals;
    std::vector<RailLoad> loads;
    QHash<QString, double> branchMa;
    QString instance, group, source, name, condition, sourceUrl, limitingConstraint;
    std::optional<double> effectiveLimitMa;
    double reservePercent = 0;
    bool branchOverload = false;
    QStringList pins, wireIds, issues;
    std::optional<double> limitMa, peakMa, peakSeconds, voltage;
    double sustainedMa = 0, averageMa = 0, startupMa = 0;
    int unknownSustained = 0, unknownAverage = 0, unknownStartup = 0;
    bool overload = false, topologyConflict = false;
};
SensorCurrent deviceCurrent(const SensorDevice &sensor, const Library *library);
std::vector<Rail> traceRails(const Harness &harness, const Library *library = nullptr);
QString railSummary(const Rail &rail);
QByteArray railReport(const Harness &harness, const Library *library = nullptr);
QByteArray circuitFingerprint(const Harness &harness, const QString &connectorId);
QByteArray sensorPowerFingerprint(const Harness &harness, const QString &connectorId);
QJsonObject sensorProfile(const Connector &connector);
Qualification sensorInterface(const Harness &harness, const Library &library, const Connector &connector);
QString sensorRevision(const QJsonObject &record);
bool sensorConfigurationCurrent(const Harness &harness, const Connector &connector, const Library *library = nullptr);

} // namespace tbh::calc
