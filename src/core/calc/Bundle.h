// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Bundle diameter (PROJECT_PLAN.md 8.2) and sleeving recommendation (8.3).

#include "model/Harness.h"

namespace tbh::calc {

struct WireDiameter
{
    double odMm = 0.0;
    // True if the library has no OD for this wire type + gauge and odMm is a rough
    // estimate from the gauge alone (see estimatedOuterDiameterMm).
    bool estimated = false;
};

// Rough insulated OD from the gauge: stranded conductor (solid diameter x 1.15) plus a
// 0.5 mm wall. Only a fallback; it is always flagged as an estimate in the UI.
//   AWG n: solid diameter = 0.127 mm * 92^((36 - n) / 39)
//   mm2 A: solid diameter = sqrt(4A / pi)
double estimatedOuterDiameterMm(const Gauge &gauge);

WireDiameter wireOuterDiameter(const Library &library, const Wire &wire);

struct BundleDiameter
{
    double diameterMm = 0.0;
    int wireCount = 0; // wires counted, excluding shields
    std::vector<QString> estimatedWireIds; // wires whose OD was estimated
    bool acceptedConstruction = false;
};

// D = sqrt(sum(d_i^2) / k) with k = settings.packingFactor. A bought cable with a jacket
// diameter whose conductors all run in `wireIds` counts as one item of that diameter (its
// conductors and shield are inside; wireCount still counts the conductors). The shield
// wire of a built cable is a braid over its wires and is not counted.
BundleDiameter bundleDiameter(const Harness &harness, const Library &library,
                              const std::vector<QString> &wireIds);

// Only for explicitly specified circular arrangements with known maximum component diameters.
enum class DefinedPacking { ThreeTangent, SideBySide };
std::optional<double> definedBundleDiameter(DefinedPacking arrangement, const std::vector<std::optional<double>> &maximumOds);

// Uses the current accepted layered geometry, when available, for assigned protection.
BundleDiameter protectionBundleDiameter(const Harness &harness, const Library &library,
                                        const LayoutSegment &segment, const std::vector<QString> &wireIds);

enum class SleevingFit {
    Fits,
    TooSmall,       // inner diameter < D * (1 + margin)
    ShrinkTooLoose, // heat shrink fits over, but its recovered diameter is larger than D
    BelowApplicationRange,
    Unknown,
};

SleevingFit checkSleeving(const Sleeving &sleeving, double bundleMm, double marginPercent);
SleevingFit checkSleevingRange(const Sleeving &sleeving, std::optional<double> minimumMm,
                               std::optional<double> maximumMm, double marginPercent);
QString sleevingFamilyName(const Sleeving &sleeving);
SleevingFit checkSleevingInstallation(const Sleeving &sleeving, std::optional<double> minimumMm,
    std::optional<double> maximumMm, double marginPercent, double passOverMm = 0);
double sleevingSizeOrder(const Sleeving &sleeving);
enum class SleevingSizingPolicy { SmallestSuitable, LargestSnugRecovery };
SleevingSizingPolicy sleevingSizingPolicy(const Sleeving &sleeving);
bool preferSleeving(const Sleeving &candidate, const Sleeving &current, SleevingSizingPolicy policy);

struct SleevingRecommendation
{
    const Sleeving *sleeving = nullptr; // null: nothing in the family is big enough
    double requiredInnerDiameterMm = 0.0;
    SleevingFit fit = SleevingFit::Fits;
};

// Smallest entry of the family that satisfies both installation diameter and recovery.
SleevingRecommendation recommendSleeving(const Library &library, const QString &family, double bundleMm,
                                         double marginPercent, std::optional<double> minimumUnderlayMm = {},
                                         std::optional<SleevingSizingPolicy> ranking = {}, double passOverMm = 0);

} // namespace tbh::calc
