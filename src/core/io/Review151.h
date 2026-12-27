// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/Harness.h"
#include <QJsonArray>

namespace tbh::io::review {

// Immutable, private reference data. The orderable catalog and project snapshots
// retain their existing schema and identities.
const QJsonObject &index();
QJsonObject mechanical(const QJsonObject &part);
QJsonArray bootEvidence(const QJsonObject &boot);
std::vector<QStringList> componentPairs(const QJsonObject &housing);
QJsonObject sensor(QStringView id);
QJsonObject rating(const DeviceMembership &device, QStringView label, QStringView function);
QString ratingText(const QJsonObject &rating);
QStringList sensorSearch(QStringView input);
bool retired(QStringView id, QStringView maker, QStringView order);
bool retiredOrder(QStringView maker,QStringView order);
void migrateSensorRecords(Library &library);
QStringList sensorConflicts(const Library &library);
struct SensorConflict {
    int row;
    QJsonObject saved, reference;
    QString reason;
};
enum class SensorDecision { KeepReference, KeepLocal, KeepBoth };
std::vector<SensorConflict> conflicts(const Library &library);
bool resolveSensor(Library &library, const SensorConflict &conflict, SensorDecision decision);
bool saveCustomSensor(Library &library, const QJsonObject &record, const QJsonObject &expected = {});
QJsonObject sensor(const Library &library, QStringView id);
QStringList sensorSearch(const Library &library, QStringView input);

struct EvidenceField {
    QString section, identity, field, part, source;
    QJsonValue incoming, existing;
    QString fingerprint;
    bool locked = false;
};
std::vector<EvidenceField> evidenceFields(const Library &library, QStringView section, QStringView identity);
bool acceptEvidence(Library &library,const std::vector<EvidenceField> &fields);
QJsonObject acceptedEvidence(const Library &library, QStringView section, QStringView identity);

} // namespace tbh::io::review
