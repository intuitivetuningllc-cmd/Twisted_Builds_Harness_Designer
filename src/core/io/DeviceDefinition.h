// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QDate>
#include <QString>
#include <QUrl>
#include <optional>
#include <vector>

namespace tbh::io {

inline constexpr int deviceDefinitionSchemaVersion = 1;

struct DeviceDefinitionSource {
    QString title;
    QUrl url;
    QString revision;
    QDate revisionDate;
    QString sha256;
    int housingPage = 0;
    int revisionPage = 0;
};

struct DevicePinDefinition {
    int position = 0; // One-based device reference; not a molded cavity coordinate.
    QString baseFunction; // Manufacturer function, not editable circuit text or a connection.
};

struct DeviceConnectorDefinition {
    QString role;
    QString housingManufacturer;
    QString housingPartNumber;
    int functionPage = 0;
    std::vector<DevicePinDefinition> pins; // Complete, in numeric position order.
};

struct DeviceDefinition {
    QString id;
    int definitionVersion = 0;
    QString manufacturer;
    QString name;
    DeviceDefinitionSource source;
    std::vector<DeviceConnectorDefinition> connectors;
};

// Standalone library asset reader. Validates structure, not the accuracy of a
// manufacturer transcription. No project/catalog modification or network I/O.
std::optional<DeviceDefinition> readDeviceDefinition(const QByteArray &json, QString *error = nullptr);

} // namespace tbh::io
