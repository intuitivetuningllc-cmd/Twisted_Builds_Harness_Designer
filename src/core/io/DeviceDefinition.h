// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QDate>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <optional>
#include <vector>

namespace tbh::io {

inline constexpr int deviceDefinitionSchemaVersion = 2;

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
    QString label; // Explicit device identifier. Empty for schema 1 role/number labels.
    QStringList alternativeFunctions;
    QString wireColor;
    // Review-only reference data is never copied into a project pin.
    QString referenceStatus;
    QString referenceText;
    QString direction;
    QString pairedOutput;
};

struct DeviceConnectorDefinition {
    QString role;
    QString housingManufacturer;
    QString housingPartNumber;
    int functionPage = 0;
    std::vector<DevicePinDefinition> pins; // Complete, in numeric position order.
    bool batteryStud = false;
    QJsonObject deviceFace; // Source-documented device-side reference geometry.
    QString matePartNumber;
    QString wedgePartNumber;
    QString mateWedgePartNumber;
    bool providedWithDevice = false;
    QString housingSide; // Explicit source-defined side; empty for legacy records.
    QString mateManufacturer;
    QString orderingDesignation; // Device-vendor ordering code, distinct from component MPN.
    int unlabelledPositions = 0; // Accounting only, never a generated cavity label.
    QString referenceNote;
};

struct DeviceDefinition {
    QString id;
    int definitionVersion = 0;
    QString manufacturer;
    QString name;
    DeviceDefinitionSource source;
    std::vector<DeviceConnectorDefinition> connectors;
    QStringList aliases;
    QString installationWarning;
    QString orientationNote;
    QStringList documentation;
    QString coverageNote;
    bool legacyOnly = false;
    bool reviewOnly = false; // Visible for inspection, unavailable for project placement.
};

inline bool devicePlacementAllowed(const DeviceDefinition &definition)
{
    return !definition.legacyOnly && !definition.reviewOnly && !definition.connectors.empty();
}

// Standalone library asset reader. Validates structure, not the accuracy of a
// manufacturer transcription. No project/catalog modification or network I/O.
std::optional<DeviceDefinition> readDeviceDefinition(const QByteArray &json, QString *error = nullptr);
const std::vector<DeviceDefinition> &deviceDefinitions();

} // namespace tbh::io
