// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/HarnessModel.h"
#include <QUndoCommand>
#include <memory>

namespace tbh::app {
struct SensorPlan {
    SensorDevice device;
    std::optional<Connector> plug;
    QString sheet;
    QPointF position;
};

// Build a single reversible change from a reviewed draft. A preview can run
// the same command against a disposable model without touching the document.
std::unique_ptr<QUndoCommand> sensorCommand(HarnessModel *model, SensorPlan plan, QString &error);
std::unique_ptr<QUndoCommand> removeSensor(HarnessModel *model, const QString &id);
QString sensorDesignator(const Harness &h, const QString &prefix);
}
