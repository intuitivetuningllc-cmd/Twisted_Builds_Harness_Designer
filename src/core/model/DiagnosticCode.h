// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

namespace tbh {

// Published diagnostic identifiers. Keep the numbers stable; the corresponding
// descriptions are bundled in the Help registry. Assign a new code at the point
// where its condition is known, before localization or interpolation.
enum class DiagnosticCode {
    WireEndOutsideLayout = 1,
    WireRouteMissing = 2,
    WireOverrideInvalid = 3,
    NoLayoutConnector = 4,
    DuplicateCircuit = 5,
    SegmentNeedsLength = 6,
    CableRoutesDiffer = 7,
    CableDiameterMissing = 8,
    OptionalTapeReview = 16,
    OptionalLacingReview = 17,
    ImportConflict = 107,
    ImportLocked = 108,
    LockedProtection = 373,
    ClearCoverAlreadyApplied = 481,
    ExportBuildPackageFailed = 594,
    DeviceReferenceOrientation = 595,
    BundledCatalogValidation = 596,
    DeviceJson = 597,
    DeviceSchema = 598,
    DeviceFields = 599,
    DeviceIdentity = 600,
    DeviceSourceFields = 601,
    DeviceSourceIdentity = 602,
    DeviceNoHousing = 603,
    DeviceHousingFields = 604,
    DeviceRepeatedRole = 605,
    DeviceHousingIdentity = 606,
    DevicePositionCount = 607,
    DevicePinFields = 608,
    DeviceRepeatedPin = 609,
    DeviceMissingPin = 610,
};

inline QString diagnosticNumber(DiagnosticCode code)
{
    return QStringLiteral("%1").arg(int(code), 3, 10, QLatin1Char('0'));
}

inline QString withDiagnostic(DiagnosticCode code, const QString &message)
{
    return QStringLiteral("[%1] %2").arg(diagnosticNumber(code), message);
}
} // namespace tbh
