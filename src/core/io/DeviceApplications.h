// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "io/DeviceDefinition.h"
#include "model/Harness.h"
#include <QHash>

namespace tbh::io {

struct DeviceApplication {
    const DeviceDefinition *device = nullptr;
    const DeviceConnectorDefinition *port = nullptr;
    bool mate = false;
    QString side;
};

bool isRotaryKeypad(const DeviceDefinition &definition);
QString deviceConfigurationKey(const DeviceDefinition &definition);
QString deviceApplicationName(const DeviceDefinition &definition);
QString deviceVariantName(const DeviceDefinition &definition);
QString devicePortName(const DeviceDefinition &definition,const DeviceConnectorDefinition &port);
QString devicePortIdentity(const DeviceConnectorDefinition &port);
QString deviceApplicationText(const DeviceApplication &application);
std::optional<int> deviceSearchRelevance(const DeviceDefinition &definition,
    const DeviceConnectorDefinition *port, const QString &query);
std::optional<int> applicationSearchRelevance(const DeviceApplication &application,const QString &query);
std::vector<DeviceApplication> connectorApplications(const QJsonObject &record,const Library &library);
bool isDevicePortSearch(const QString &query);
std::optional<int> connectorSearchRelevance(const QJsonObject &record,const std::vector<DeviceApplication> &applications,
    const QString &query,bool requirePortApplication=false);
const DeviceApplication *bestApplication(const std::vector<DeviceApplication> &applications,const QString &query);
}
