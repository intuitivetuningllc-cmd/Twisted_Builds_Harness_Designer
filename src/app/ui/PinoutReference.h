// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QJsonArray>
#include <QJsonObject>

namespace tbh::app {

// The three supplementary views never supply pin assignments, key geometry or
// boot compatibility to the core model. All coordinates are identification only.
enum class PinoutKind { Unverified, Physical, Insert, Pole, Labels };

struct PinoutReference {
    PinoutKind kind = PinoutKind::Unverified;
    QJsonArray views;
    QJsonObject source;
    QJsonArray labels;
    QString termination;
};

PinoutReference pinoutReference(const QJsonObject &part);
QString pinoutFilterLabel(PinoutKind kind);
QString pinoutActionLabel(PinoutKind kind);
QString poleTerminationLabel(const QString &termination);
} // namespace tbh::app
