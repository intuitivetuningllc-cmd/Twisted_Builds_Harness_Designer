// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "calc/Bundle.h"

namespace tbh::calc {

struct ProtectionInterval {
    double startMm = 0.0;
    double endMm = 0.0;
    double lengthMm() const { return endMm - startMm; }
};

ProtectionInterval protectionCoverage(const ProtectionLayer &layer, double branchLengthMm);
bool protectionCoverageFits(const ProtectionLayer &layer, double branchLengthMm);
double protectionCutLength(const Sleeving *sleeving, double finishedLengthMm);
double assignedProtectionCutLength(const ProtectionLayer &layer, const Sleeving *sleeving, double finishedLengthMm);
const QJsonObject *tapeRecord(const Library &library, const QString &id);
// Ideal, unstretched helical wrap on a cylindrical underlay (no rounding of turns).
std::optional<double> helicalWrapLength(double diameterMm, double widthMm, double overlapPercent, double coverageMm);

struct ProtectionLayerFit {
    ProtectionInterval interval;
    std::optional<double> minimumUnderlayMm;
    std::optional<double> maximumUnderlayMm;
    std::optional<double> maximumInstalledMm;
    SleevingFit fit = SleevingFit::Unknown;
    QString suggestedSleevingId;
    QString sizingGuidance;
    double calculatedCutLengthMm = 0.0;
    double cutLengthMm = 0.0;
    bool coverageFits = true;
    bool lockChanged = false;
    bool installationConflict = false;
    bool installationUnconfirmed = false;
    bool estimatedUnderlay = false;
    bool unverifiedPart = false;
    bool tapeQuantityUnknown = false;
};

struct ProtectionSection {
    ProtectionInterval interval;
    std::optional<double> outerDiameterMm;
    std::vector<QString> layerIds;
    bool estimated = false;
};

struct ProtectionStack {
    std::vector<ProtectionLayerFit> layers;
    std::vector<ProtectionSection> sections;
};

ProtectionStack evaluateProtection(const LayoutSegment &segment, const Library &library,
                                   const BundleDiameter &bundle, double marginPercent);

// Inclusive endpoints, conservative min/max across every intersecting interval.
struct LocalDiameter {
    std::optional<double> minimumMm;
    std::optional<double> maximumMm;
    bool estimated = false;
};
LocalDiameter localProtectionDiameter(const ProtectionStack &stack, double fromMm, double toMm);
double labelCoverCutLength(const LayoutAccessory &accessory, const Library &library);
LocalDiameter labelUnderlay(const LayoutAccessory &accessory, const ProtectionStack &stack);
// Clear tubing selection requires explicit exact-part dimensions, service range and clearance.
QString clearCoverFit(const QJsonObject &record, const LocalDiameter &underlay, std::optional<double> clearanceMm,
                      std::optional<double> temperatureC, double marginPercent);
SleevingFit applicationDiameterFit(const QJsonObject &record, const LocalDiameter &underlay);
SleevingFit bootBundleOpeningFit(const QJsonObject &record, const LocalDiameter &underlay, double marginPercent);

} // namespace tbh::calc
