// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

namespace tbh {

// Published diagnostic identifiers. Keep the numbers stable; the corresponding
// descriptions are bundled in the Help registry. Assign a new code at the point
// where its condition is known, before localization or interpolation.
enum class DiagnosticCode {
#define TBH_DIAGNOSTIC(name, value) name = value,
#include "model/DiagnosticCodes.inc"
#undef TBH_DIAGNOSTIC
};

inline constexpr DiagnosticCode registeredDiagnosticCodes[]{
#define TBH_DIAGNOSTIC(name, value) DiagnosticCode::name,
#include "model/DiagnosticCodes.inc"
#undef TBH_DIAGNOSTIC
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
