// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "model/Harness.h"
#include <QHash>
#include <QPointF>
#include <QStringList>
#include <functional>
#include <stop_token>

namespace tbh::calc {

enum class ConstructionMode { Smallest, Smoothest };
enum class ConstructionIssueKind { MissingDiameter, SplitCable, LengthMismatch, Route, CableGeometry, Separation, Other };
enum class ConstructionSubject { Wire, Cable, Segment, General };
struct ConstructionIssue {
    ConstructionIssueKind kind = ConstructionIssueKind::Other;
    ConstructionSubject subject = ConstructionSubject::General;
    QString id, message;
};

struct FillerStock {
    QString material;
    QString partNumber;
    double odMm = 0;
    double trimMm = 0; // each end
    std::optional<double> costPerMetre;
    std::optional<double> availableMm;
    QJsonObject article; // catalog identity and original finished OD evidence
    std::optional<double> remainingMm; // calculation-only inventory budget
};
// Catalog candidates are derived from the existing effective wire library.
std::vector<FillerStock> catalogFillerStock(const Library &library);
QJsonObject fillerStockJson(const FillerStock &stock);
FillerStock readFillerStock(const QJsonObject &object);
QString fillerStockKey(const FillerStock &stock);

struct LayerLock {
    int layer = 0;
    int slot = 0;
    bool operator==(const LayerLock &) const = default;
};
struct ConstructionOptions {
    ConstructionMode mode = ConstructionMode::Smallest;
    double layMultiplier = 10;
    QString layOverrideSource; // documented construction-specific pitch basis
    double gapFraction = 0.10;
    double minimumRoundness = 0.95;
    std::vector<FillerStock> fillerStock; // explicitly approved stock only
    bool allowMixedFiller = true;
    QString lockedFillerKey;
    std::vector<FillerStock> widerFillerStock; // exploratory candidates only
    std::function<bool(double)> protectionFits; // snapshot-local installed sleeve screen
    QHash<QString, int> preferredLayers; // adjoining run layer continuity
    QHash<QString, LayerLock> locks; // run id + '/' + element id
    QString selectedSegmentId; // Empty calculates every connected component.
    // Node IDs identify the selected trunk. A continuation names an outgoing
    // segment at a fork. Both affect the build sequence only.
    QString trunkStartId, trunkEndId;
    QHash<QString, QString> continuations;
    QHash<QString, QJsonObject> transitionLimits; // measured clearance and travel by junction ID
    QHash<QString, double> distanceToExitMm; // per physical element, for the current run
};
struct ConstructionElement {
    QString id, name, partNumber, color, stripe, group, endpoints;
    QStringList wireIds;
    double odMm = 0;
    double minimumBendRadiusMm = 0;
    bool filler = false;
    QString purpose;
    double trimMm = 0;
    std::optional<double> costPerMetre;
    std::optional<double> availableMm;
    QJsonObject article;
};
struct ConstructionSlot {
    ConstructionElement element;
    QPointF centerMm;
    int layer = 0, slot = 0;
    bool leftHand = false;
    double pitchMm = 0, turns = 0, axialMm = 0, helicalMm = 0, cutMm = 0;
    QString exitNode, destination;
    double distanceToExitMm = 0;
    QPointF endCenterMm() const;
};
struct ConstructionLayer {
    int number = 0;
    double diameterMm = 0, pitchMm = 0;
    bool leftHand = false;
    std::vector<ConstructionSlot> positions;
};
struct ConstructionRun {
    QString id, label, startNode, stopNode;
    QString startId, stopId, continuation, branchId, componentDigest;
    double stationMm = 0;
    QStringList segmentIds, wireIds;
    double axialMm = 0, bareOdMm = 0;
    std::optional<double> finishedOdMm;
    double maximumGapMm = 0, roundness = 0, fillerLengthMm = 0, materialLengthMm = 0;
    std::optional<double> fillerCost;
    int fillerCount = 0;
    double shortageMm = 0;
    int fillerTrials = 0;
    QStringList fillerComparisons;
    QString sleeve, bootTail;
    QStringList issues, transitions;
    std::vector<ConstructionIssue> reviewIssues;
    std::vector<ConstructionLayer> layers;
    bool eligible() const { return issues.isEmpty() && !layers.empty(); }
};
struct FillerMaterialLine {
    ConstructionElement element;
    int layer = 0, quantity = 0;
    double cutMm = 0, totalMm = 0;
    QStringList locations;
};
std::vector<FillerMaterialLine> fillerMaterials(const ConstructionRun &run);

struct ConstructionPlan {
    ConstructionMode mode = ConstructionMode::Smallest;
    QString fingerprint;
    QString reviewRevision;
    QString trunkStartId, trunkEndId;
    QHash<QString,QString> continuations;
    QHash<QString,QJsonObject> transitionLimits;
    QHash<QString,LayerLock> locks;
    int approvedStockCount = 0;
    bool mixedStockAllowed = true;
    double layMultiplier = 10;
    QString layOverrideSource;
    QStringList issues;
    std::vector<ConstructionIssue> reviewIssues;
    std::vector<ConstructionRun> runs;
    bool cancelled = false;
    bool completeLayout = true;
};

// Display names are derived from project references. They never modify stored IDs or labels.
QHash<QString, QString> constructionNodeNames(const Harness &harness);
QString constructionSegmentName(const LayoutSegment &segment, const QHash<QString, QString> &nodes);
QString constructionRunName(const Harness &harness, const QStringList &segmentIds);
using ConstructionProgress = std::function<void(int, int)>;
QString constructionFingerprint(const Harness &harness, const Library &library);
ConstructionPlan planConstruction(const Harness &harness, const Library &library, const ConstructionOptions &options,
                                  std::stop_token stop = {}, ConstructionProgress progress = {});
ConstructionRun packConstruction(QString id, QString label, std::vector<ConstructionElement> elements,
                                 double axialMm, const ConstructionOptions &options, std::stop_token stop = {});
bool collisionFree(const ConstructionRun &run);
QJsonObject acceptedConstructionJson(const ConstructionPlan &plan, const QStringList &selectedRuns);
QJsonObject currentAcceptedConstruction(const Harness &harness, const Library &library);
ConstructionPlan readAcceptedConstruction(const QJsonObject &accepted);
// An accepted plan must satisfy the assigned materials on its modeled underlay.
QStringList constructionProtectionIssues(const Harness &harness, const Library &library, const ConstructionRun &run);
QString constructionRevisionLabel(const ConstructionPlan &plan);
QString constructionRunState(const Harness &harness, const Library &library, const ConstructionPlan &plan,
                             const ConstructionRun &run);
QString constructionSleeveReview(const LayoutSegment &segment, const Library &library, double bareMm,
                                 int wireCount, double marginPercent, Units units);
QString constructionTextInUnits(QString text, Units units);
QString constructionReport(const ConstructionPlan &plan, Units units = Units::Millimeters);

} // namespace tbh::calc

