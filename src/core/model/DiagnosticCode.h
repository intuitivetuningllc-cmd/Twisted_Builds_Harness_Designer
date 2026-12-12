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
    DeviceReferenceOrientation = 595,
    BundledCatalogValidation = 596,
    ExportBuildPackageFailed = 594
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
