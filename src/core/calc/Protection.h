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
    std::optional<double> minimumOuterDiameterMm; // independently modeled; absent is unknown, never the peak
    bool sleeveAssigned = false;
    bool sleeveTooSmall = false;
    bool sleeveIncompatible = false;
};

struct ProtectionStack {
    std::vector<ProtectionLayerFit> layers;
    std::vector<ProtectionSection> sections;
    std::optional<double> primaryMinimumUnderlayMm,primaryMaximumUnderlayMm;
    SleevingFit primaryFit = SleevingFit::Unknown;
    QString constructionBasis;
};

bool isInstalledLacing(const ProtectionLayer &layer);
bool belowPrimarySleeve(const ProtectionLayer &layer);
QString sleeveChoiceSignature(const LayoutSegment &segment);

struct ProtectionRequirements {
    bool tapeRequired = false;
    bool lacingRequired = false;
    bool tapeWaived = false;
    bool lacingWaived = false;
};
ProtectionRequirements protectionRequirements(const LayoutSegment &segment);
void setProtectionRequirements(LayoutSegment &segment, const ProtectionRequirements &requirements);
QString sleeveRecommendationIssue(const ProtectionStack &stack,double fromMm,double toMm);
bool constructionMeasurementsCurrent(const QJsonObject &info,const ProtectionStack &stack);
ProtectionStack evaluateProtection(const LayoutSegment &segment, const Library &library,
                                   const BundleDiameter &bundle, double marginPercent, bool localLabelModel = false);

// A single review of the primary sleeve on a specified underlay. The stack
// excludes the sleeve's own wall and materials above it from its underlay.
struct PrimarySleeveReview {
    ProtectionStack stack;
    const Sleeving *assigned = nullptr;
    SleevingRecommendation candidate;
    std::optional<double> requiredIdMm;
    std::optional<double> marginShortfallMm;
    double passOverMm = 0;
    QString assemblySequence;
};
PrimarySleeveReview reviewPrimarySleeve(const LayoutSegment &segment, const Library &library,
    const BundleDiameter &bundle, double marginPercent, QStringView family = {},
    SleevingSizingPolicy ranking = SleevingSizingPolicy::SmallestSuitable);
QString primarySleeveFitDescription(const PrimarySleeveReview &review);

// Inclusive endpoints, conservative min/max across every intersecting interval.
struct LocalDiameter {
    std::optional<double> minimumMm;
    std::optional<double> maximumMm;
    bool estimated = false;
};
LocalDiameter localProtectionDiameter(const ProtectionStack &stack, double fromMm, double toMm);
double labelCoverCutLength(const LayoutAccessory &accessory, const Library &library);
LocalDiameter labelUnderlay(const LayoutAccessory &accessory, const ProtectionStack &stack);
struct LabelSizingFactors {
    double label = 1.25;
    double cover = 1.25;
    bool operator==(const LabelSizingFactors &) const = default;
};
struct LabelSizingState {
    std::optional<double> printedMm;
    std::optional<double> labelMm, coverMm; // saved values; used as overrides in manual mode
    std::optional<double> labelFactor, coverFactor; // absent = follow project default
    bool labelAutomatic = true, coverAutomatic = true;
    bool legacyLabel = false, legacyCover = false;
};
enum class LabelSizingFailure { None, InvalidInput, TextExceedsLabel };
struct LabelSizingLengths {
    double labelMm = 0, coverMm = 0, labelEndMm = 0, coverEndMm = 0;
};
LabelSizingFactors labelSizingDefaults(const Settings &settings);
Settings withLabelSizingDefaults(Settings settings, LabelSizingFactors factors);
LabelSizingState labelSizingState(const LayoutAccessory &accessory);
std::optional<LabelSizingLengths> calculateLabelSizing(const LabelSizingState &state, LabelSizingFactors defaults,
                                                       QString *error = nullptr,
                                                       LabelSizingFailure *failure = nullptr, bool coverSelected = true);
bool labelSizingFitsBranch(const LabelSizingLengths &lengths, double centerMm, double branchLengthMm, bool coverSelected = true);
void storeLabelSizing(LayoutAccessory &accessory, const LabelSizingState &state, const LabelSizingLengths &lengths);
// Clear tubing selection requires explicit exact-part dimensions, service range and clearance.
QString clearCoverFit(const QJsonObject &record, const LocalDiameter &underlay, std::optional<double> clearanceMm,
                      std::optional<double> temperatureC, double marginPercent);
SleevingFit applicationDiameterFit(const QJsonObject &record, const LocalDiameter &underlay);
SleevingFit clampDiameterFit(const QJsonObject &record, const LocalDiameter &underlay, QStringView bundleClass);
QString hardwareScreen(const QJsonObject &accessory, const QJsonObject &target, const LocalDiameter &bundle = {});
SleevingFit bootBundleOpeningFit(const QJsonObject &record, const LocalDiameter &underlay, double marginPercent);

struct BootOutlet {
    QString branchId;
    QString opening;
    LocalDiameter diameter;
    QString incompleteReason;
};

enum class InstalledBootStatus { Fits, Conditional, DoesNotFit, Unknown, NotApplicable };
struct InstalledBootFit {
    InstalledBootStatus status;
    QString condition;
    QString drawingUrl;
};
enum class ConnectorBootCandidateState { Recommended, DocumentedApplication, DimensionalCandidate,
    AdditionalInformation, Incompatible, Held };
enum class RecoveryMargin { Missing, Outside, Warning, Normal };
RecoveryMargin bootRecoveryMargin(double minimumSeatMm, double maximumRecoveredMm);

enum class BootScreen { Documented, Dimensional, Warning, Invalid, Hold, Review, WrongAngle, WrongHousing,
    Retention, Latch, Contour, Passage, Grip };
struct BootOpening {
    QString label;
    std::optional<double> supplied, recovered, obstruction, seat, margin, entryLoss;
};
struct BootAssembly {
    QString housing, selectedHousing;
    std::optional<double> orientation, selectedOrientation;
    bool documented = false, conflict = false, circular = true;
    std::optional<bool> retention, latchClearance, verifiedProcess, corners;
    std::vector<BootOpening> openings;
};
struct BootAssessment {
    BootScreen result;
    QString opening;
    std::optional<double> recoveryMargin;
};
BootAssessment screenBootAssembly(const BootAssembly &assembly);
std::optional<double> wrappedDiameter(double bare, double thickness, int leftPlies, int rightPlies);
// A published recoverable opening is sufficient to display a measurement-needed comparison.
bool hasRecoverableBootOpening(const QJsonObject &boot);
struct ConnectorBootCandidateFit {
    ConnectorBootCandidateState state;
    InstalledBootFit fit;
    std::optional<double> minimumRecoveryMarginMm = std::nullopt;
    bool estimatedFailure = false;
    bool supplierLead = false;
    QString summary;
    QString routeEvidence;
};
ConnectorBootCandidateFit classifyConnectorBoot(const QJsonObject &housing, const QJsonObject *adapter,
    const QJsonObject &boot, const std::vector<BootOutlet> &outlets, double marginPercent,
    bool documentedApplication);

struct RoundedBootContour {
    double perimeterMm;
    double equivalentDiameterMm;
    double rigidClearanceDiameterMm;
};
std::optional<RoundedBootContour> roundedBootContour(double widthMm, double heightMm, double cornerRadiusMm);

QByteArray bootRouteFingerprint(const Harness &harness, const Library &library, const Connector &connector);
QJsonObject connectorBootHousing(const QJsonObject &record, const Connector &connector,
                                 const Harness &harness, const Library &library);
std::vector<BootOutlet> connectorBootOutlets(const Harness &harness, const Library &library, const Connector &connector);
InstalledBootFit evaluateBreakoutBoot(const Harness &harness, const Library &library, const LayoutNode &node,
                                    const QJsonObject &boot);
InstalledBootFit evaluateInstalledBoot(const QJsonObject &housing, const QJsonObject *adapter,
                                       const QJsonObject &boot, const std::vector<BootOutlet> &outlets, double marginPercent);

// Screening for a housing whose installation has no approved assembly record.
InstalledBootFit screenBootGeometry(const QJsonObject &housing, const QJsonObject &boot, double marginPercent);

} // namespace tbh::calc
