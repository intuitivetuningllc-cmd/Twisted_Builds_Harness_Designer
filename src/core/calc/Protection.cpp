// SPDX-License-Identifier: GPL-3.0-or-later
#include "diagnostics/LocalDiagnostics.h"
#include "calc/Protection.h"
#include "calc/Qualification.h"
#include "calc/WireLength.h"
#include "calc/LabelFit.h"
#include "model/Library.h"
#include "model/Queries.h"
#include "io/Review151.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QCryptographicHash>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <limits>
#include <cmath>
#include <numeric>
#include <numbers>

namespace tbh::calc {
using namespace Qt::StringLiterals;
ProtectionRequirements protectionRequirements(const LayoutSegment &segment)
{
    return {segment.extra.value(u"requiredTape").toBool(), segment.extra.value(u"requiredLacing").toBool(),
            segment.extra.value(u"optionalTapeNotRequired").toBool(), segment.extra.value(u"optionalLaceNotRequired").toBool()};
}

void setProtectionRequirements(LayoutSegment &segment, const ProtectionRequirements &requirements)
{
    segment.extra[u"requiredTape"] = requirements.tapeRequired;
    segment.extra[u"requiredLacing"] = requirements.lacingRequired;
    segment.extra[u"optionalTapeNotRequired"] = requirements.tapeWaived;
    segment.extra[u"optionalLaceNotRequired"] = requirements.lacingWaived;
}

namespace {

class Tr {
    Q_DECLARE_TR_FUNCTIONS(tbh::calc::Protection)
};

bool closedTube(const Sleeving &sleeving)
{
    const QString construction = sleeving.extra.value(u"catalogConstruction").toString();
    return sleeving.kind == SleevingKind::HeatShrink
           || construction == u"tubular-sleeve" || construction == u"expandable-sleeve"
           || sleeving.extra.value(u"construction").toString().contains(u"closed", Qt::CaseInsensitive);
}

bool hasInstallationConflict(const Sleeving &sleeving, const ProtectionLayer &layer)
{
    return closedTube(sleeving) && layer.installationClearanceMm
           && (sleeving.innerDiameterMm <= 0 || sleeving.innerDiameterMm < *layer.installationClearanceMm);
}

SleevingFit intervalFit(const Sleeving &sleeving, std::optional<double> low, std::optional<double> high, double margin)
{
    return checkSleevingRange(sleeving, low, high, margin);
}

std::optional<double> addWall(std::optional<double> underlay, const Sleeving *sleeving)
{
    if (!underlay || !sleeving)
        return std::nullopt;
    const double wall = sleeving->extra.value(u"wallMm").toDouble();
    if (wall <= 0)
        return std::nullopt;
    if(sleeving->kind==SleevingKind::HeatShrink && sleeving->extra.value(u"planningModel").toString()==u"annular-area-nominal-v1"
       && sleeving->recoveredDiameterMm && *underlay>=*sleeving->recoveredDiameterMm && *underlay<sleeving->innerDiameterMm){
        // Nominal annulus conservation at restricted recovery. Assumes
        // circular snug substrate and constant cross-sectional area (no
        // axial-change prediction). Planning estimate, not installed spec.
        const double r=*sleeving->recoveredDiameterMm;
        return std::sqrt(*underlay * *underlay + 4*wall*(r+wall));
    }
    if (sleeving->kind == SleevingKind::HeatShrink
        && sleeving->extra.value(u"wallThicknessBasis").toString().contains(u"recovered", Qt::CaseInsensitive)
        && (!sleeving->recoveredDiameterMm || *underlay > *sleeving->recoveredDiameterMm + 1e-7))
        return std::nullopt;
    return *underlay + 2 * wall;
}

} // namespace

ProtectionInterval protectionCoverage(const ProtectionLayer &layer, double branchLengthMm)
{
    branchLengthMm = std::max(0.0, branchLengthMm);
    if (!layer.lengthMm)
        return {0, branchLengthMm};
    const double first = layer.fromNodeB ? branchLengthMm - layer.offsetMm - *layer.lengthMm : layer.offsetMm;
    return {std::clamp(first, 0.0, branchLengthMm), std::clamp(first + *layer.lengthMm, 0.0, branchLengthMm)};
}

bool protectionCoverageFits(const ProtectionLayer &layer, double branchLengthMm)
{
    return branchLengthMm > 0 && (!layer.lengthMm || layer.offsetMm + *layer.lengthMm <= branchLengthMm + 1e-8);
}

double protectionCutLength(const Sleeving *sleeving, double finishedLengthMm)
{
    const double change = sleeving ? sleeving->extra.value(u"axialChange").toDouble() : 0;
    return std::isfinite(change) && change > -100 ? finishedLengthMm / (1 + change / 100) : finishedLengthMm;
}

double assignedProtectionCutLength(const ProtectionLayer &layer, const Sleeving *sleeving, double finishedLengthMm)
{
    return finishedLengthMm > 0 ? layer.cutLengthOverrideMm.value_or(protectionCutLength(sleeving, finishedLengthMm)) : 0.0;
}

const QJsonObject *tapeRecord(const Library &library, const QString &id)
{
    if (!id.startsWith(u"catalog:")) return nullptr;
    for (const auto &record : library.catalogParts) {
        if (record.value(u"category").toString() == u"tape-wrap" && catalogReference(record) == id)
            return &record;
    }
    return nullptr;
}

std::optional<double> helicalWrapLength(double diameterMm, double widthMm, double overlapPercent, double coverageMm)
{
    if (!std::isfinite(diameterMm) || !std::isfinite(widthMm) || !std::isfinite(overlapPercent)
        || !std::isfinite(coverageMm) || diameterMm <= 0 || widthMm <= 0 || overlapPercent < 0
        || overlapPercent >= 100 || coverageMm < 0)
        return {};
    const double pitch = widthMm * (1 - overlapPercent / 100);
    const double length = coverageMm / pitch * std::hypot(std::numbers::pi * diameterMm, pitch);
    return std::isfinite(length) ? std::optional(length) : std::nullopt;
}

bool isInstalledLacing(const ProtectionLayer &layer)
{
    return layer.extra.value(u"installedLacingMaterial").isString()&&!layer.extra.value(u"installedLacingMaterial").toString().trimmed().isEmpty();
}
bool belowPrimarySleeve(const ProtectionLayer &layer){return layer.extra.value(u"belowPrimarySleeve").toBool();}
QString sleeveChoiceSignature(const LayoutSegment &segment)
{
    QStringList ids;
    if(!segment.sleevingId.isEmpty())ids<<segment.sleevingId;
    for(const auto &layer:segment.protectionLayers)
        if(!layer.sleevingId.isEmpty()&&!layer.tapeOverlapPercent&&!isInstalledLacing(layer))ids<<layer.sleevingId;
    std::sort(ids.begin(),ids.end());
    return ids.join(u'\n');
}
QString sleeveRecommendationIssue(const ProtectionStack &stack,double from,double to)
{
    bool any=false,missing=false,small=false,incompatible=false;
    for(const auto &section:stack.sections){
        if(section.interval.endMm<=from||section.interval.startMm>=to)continue;
        any|=section.sleeveAssigned;missing|=!section.sleeveAssigned;
        small|=section.sleeveTooSmall;incompatible|=section.sleeveIncompatible;
    }
    if(!any)return Tr::tr("Add sleeving first.");
    if(small)return Tr::tr("Assigned sleeve size is too small.");
    if(incompatible)return Tr::tr("Assigned sleeve is outside its usable range.");
    if(missing)return Tr::tr("Sleeve does not cover the label interval.");
    return {};
}
bool constructionMeasurementsCurrent(const QJsonObject &info,const ProtectionStack &stack)
{
    if(!info.value(u"constructionBasisReviewed").toBool(true))return false;
    const auto prior=info.value(u"constructionBasis").toString();
    if(stack.constructionBasis.isEmpty())return true;
    if(!prior.isEmpty())return prior==stack.constructionBasis;
    // Legacy data remains saved, but absent construction provenance needs
    // review before acting as a completed-construction override.
    for(const auto key:{u"measuredSubstrateOdMm",u"measuredPerimeterMm",u"radialBuildMm",u"measuredCoveredOdMm",
        u"localProtrusionOdMm",u"clearanceMm",u"measuredMinimumOdMm",u"measuredEndAOdMm",u"measuredEndBOdMm",u"installedReservedPerimeterMm"})
        if(info.contains(key))return false;
    return true;
}

ProtectionStack evaluateProtection(const LayoutSegment &segment, const Library &library,
                                   const BundleDiameter &bundle, double marginPercent, bool localLabelModel)
{
    diagnostics::Span operation(u"protection.evaluate", true);
    ProtectionStack result;
    const double length = std::max(0.0, segment.lengthMm);
    std::vector<double> bounds{0, length};
    std::vector<const Sleeving *> parts;
    std::vector<const QJsonObject *> tapes;
    for (const auto &layer : segment.protectionLayers) {
        auto &fit = result.layers.emplace_back();
        fit.interval = protectionCoverage(layer, length);
        fit.coverageFits = protectionCoverageFits(layer, length);
        const Sleeving *part = library.sleeving(layer.sleevingId);
        parts.push_back(part);
        const auto *tape = layer.tapeOverlapPercent ? tapeRecord(library, layer.sleevingId) : nullptr;
        tapes.push_back(tape);
        fit.calculatedCutLengthMm = protectionCutLength(part, fit.interval.lengthMm());
        fit.cutLengthMm = assignedProtectionCutLength(layer, part, fit.interval.lengthMm());
        if (layer.tapeOverlapPercent) {
            fit.calculatedCutLengthMm = 0;
            fit.cutLengthMm = 0;
            fit.tapeQuantityUnknown = !tape;
            if (tape) {
                const auto verification = tape->value(u"verification").toString();
                fit.unverifiedPart = verification != u"reviewed" && verification != u"source-backed";
            }
        }
        if (part) {
            fit.installationConflict = hasInstallationConflict(*part, layer);
            fit.installationUnconfirmed = closedTube(*part) && !layer.installationClearanceMm;
            fit.unverifiedPart = part->approximate && part->extra.value(u"verification").toString() != u"source-backed";
        }
        bounds.insert(bounds.end(), {fit.interval.startMm, fit.interval.endMm});
        // Anchor turns are modeled as additional local plies over one tape
        // width at the respective ends, an explicit conservative estimate.
        if (localLabelModel && tape && tape->value(u"tapeWidthMm").toDouble()>0) {
            const double width=std::min(fit.interval.lengthMm(),tape->value(u"tapeWidthMm").toDouble());
            if ((layer.fromNodeB?layer.tapeEndTurns:layer.tapeStartTurns)>0)
                bounds.push_back(fit.interval.startMm+width);
            if ((layer.fromNodeB?layer.tapeStartTurns:layer.tapeEndTurns)>0)
                bounds.push_back(fit.interval.endMm-width);
        }
    }
    std::sort(bounds.begin(), bounds.end());
    bounds.erase(std::unique(bounds.begin(), bounds.end()), bounds.end());
    std::vector<bool> unknownMinimumUnderlay(result.layers.size(), false);
    std::vector<bool> unknownMaximumUnderlay(result.layers.size(), false);
    std::vector<bool> unknownOuter(result.layers.size(), false);
    std::optional<double> bare = bundle.diameterMm > 0 ? std::optional(bundle.diameterMm) : std::nullopt;
    std::vector<size_t> order(segment.protectionLayers.size());
    std::iota(order.begin(),order.end(),size_t(0));
    std::stable_partition(order.begin(),order.end(),[&](size_t n){return belowPrimarySleeve(segment.protectionLayers[n]);});
    bool primaryMinimumUnknown=false, primaryMaximumUnknown=false;
    const auto *primary=library.sleeving(segment.sleevingId);
    for (size_t j = 1; j < bounds.size(); ++j) {
        ProtectionSection section{{bounds[j - 1], bounds[j]}, bare, {}};
        section.minimumOuterDiameterMm=bare;
        bool estimated = localLabelModel || !bundle.estimatedWireIds.empty();
        bool primaryApplied=false;
        const auto sleeveStatus=[&](const Sleeving *part){
            if(!part)return;
            const auto status=intervalFit(*part,section.minimumOuterDiameterMm,section.outerDiameterMm,marginPercent);
            section.sleeveTooSmall|=status==SleevingFit::TooSmall;
            section.sleeveIncompatible|=status==SleevingFit::ShrinkTooLoose||status==SleevingFit::BelowApplicationRange;
        };
        const auto applyPrimary=[&]{
            if(primaryApplied)return;
            primaryApplied=true;
            if(const auto low=section.minimumOuterDiameterMm)
                result.primaryMinimumUnderlayMm=std::min(result.primaryMinimumUnderlayMm.value_or(*low),*low);
            else primaryMinimumUnknown=true;
            if(const auto high=section.outerDiameterMm)
                result.primaryMaximumUnderlayMm=std::max(result.primaryMaximumUnderlayMm.value_or(*high),*high);
            else primaryMaximumUnknown=true;
            if(segment.sleevingId.isEmpty())return;
            section.sleeveAssigned=true;sleeveStatus(primary);
            section.outerDiameterMm=addWall(section.outerDiameterMm,primary);
            section.minimumOuterDiameterMm=addWall(section.minimumOuterDiameterMm,primary);
            if(localLabelModel||(primary&&primary->extra.contains(u"planningModel")))estimated=true;
        };
        const double middle = std::midpoint(bounds[j - 1], bounds[j]);
        for (size_t i : order) {
            if(!belowPrimarySleeve(segment.protectionLayers[i]))applyPrimary();
            auto &fit = result.layers[i];
            const auto &layer = segment.protectionLayers[i];
            if (middle < fit.interval.startMm || middle >= fit.interval.endMm)
                continue;
            section.layerIds.push_back(layer.id);
            if (layer.measuredUnderlayMm) {
                section.outerDiameterMm = layer.measuredUnderlayMm;
                section.minimumOuterDiameterMm=layer.measuredUnderlayMm;
                estimated = false;
            }
            fit.estimatedUnderlay |= estimated;
            if (const auto low = section.minimumOuterDiameterMm)
                fit.minimumUnderlayMm = std::min(fit.minimumUnderlayMm.value_or(*low), *low);
            else
                unknownMinimumUnderlay[i] = true;
            if (const auto high = section.outerDiameterMm)
                fit.maximumUnderlayMm = std::max(fit.maximumUnderlayMm.value_or(*high), *high);
            else
                unknownMaximumUnderlay[i] = true;
            if(isInstalledLacing(layer)){
                const double build=layer.extra.value(u"installedLacingPeakBuildMm").toDouble(-1);
                // Entered diametrical peak addition, not inferred cord wall.
                // Do not increase minimum circular perimeter for a local knot.
                if(section.outerDiameterMm&&build>=0)section.outerDiameterMm=*section.outerDiameterMm+build;
                else section.outerDiameterMm.reset();
                estimated=true;
                fit.calculatedCutLengthMm=fit.cutLengthMm=0;
            } else if (layer.tapeOverlapPercent) {
                const auto *tape = tapes[i];
                const double width = tape ? tape->value(u"tapeWidthMm").toDouble() : 0;
                const double thickness = tape ? tape->value(u"tapeThicknessMm").toDouble() : 0;
                const auto d = section.outerDiameterMm;
                const auto wrapped = d ? helicalWrapLength(*d, width, *layer.tapeOverlapPercent, section.interval.lengthMm()) : std::nullopt;
                if (!wrapped)
                    fit.tapeQuantityUnknown = true;
                else {
                    fit.calculatedCutLengthMm += *wrapped;
                    if (section.interval.startMm == fit.interval.startMm)
                        fit.calculatedCutLengthMm += std::numbers::pi * *d * (layer.fromNodeB ? layer.tapeEndTurns : layer.tapeStartTurns);
                    if (section.interval.endMm == fit.interval.endMm)
                        fit.calculatedCutLengthMm += std::numbers::pi * *d * (layer.fromNodeB ? layer.tapeStartTurns : layer.tapeEndTurns);
                }
                // Ideal nominal wrap only: a fractional pitch ratio produces
                // different local ply counts. Credit only whole plies to the
                // lower estimate; the upper allows another partially present
                // ply. These are not guaranteed installed/compressed ODs.
                const double turnsA = layer.fromNodeB ? layer.tapeEndTurns : layer.tapeStartTurns;
                const double turnsB = layer.fromNodeB ? layer.tapeStartTurns : layer.tapeEndTurns;
                if (d && wrapped && std::isfinite(thickness) && thickness > 0
                    && std::isfinite(turnsA) && turnsA >= 0 && std::isfinite(turnsB) && turnsB >= 0) {
                    const double ratio = 100.0 / (100.0 - *layer.tapeOverlapPercent);
                    double lowerPlies = std::floor(ratio);
                    double upperPlies = std::ceil(ratio);
                    if (localLabelModel) {
                        // The existing local model assigns extra turns to the
                        // end bands (one tape width, clipped to the interval).
                        // A partial turn can raise a peak, not a whole band
                        // minimum. Sum independent envelopes if bands overlap;
                        // do not assume fractional-turn phases coincide.
                        const double band = std::min(fit.interval.lengthMm(), width);
                        const auto addTurns = [&](double turns) {
                            lowerPlies += std::floor(turns);
                            upperPlies += std::ceil(turns);
                        };
                        if (middle < fit.interval.startMm + band)
                            addTurns(turnsA);
                        if (middle >= fit.interval.endMm - band)
                            addTurns(turnsB);
                    }
                    if (upperPlies > std::numeric_limits<int>::max()) {
                        section.outerDiameterMm.reset();
                        section.minimumOuterDiameterMm.reset();
                        estimated = true;
                        continue;
                    }
                    section.outerDiameterMm = wrappedDiameter(*d, thickness, int(upperPlies), int(upperPlies));
                    // The steady wrap model needs a supported covered span.
                    // Clipped or sub-width runs cannot establish that minimum.
                    if (!fit.coverageFits || fit.interval.lengthMm() < width)
                        section.minimumOuterDiameterMm.reset();
                    else if (section.minimumOuterDiameterMm)
                        *section.minimumOuterDiameterMm += 2 * thickness * lowerPlies;
                    estimated = true;
                } else {
                    section.outerDiameterMm.reset();section.minimumOuterDiameterMm.reset();
                }
            } else if (!layer.sleevingId.isEmpty() || localLabelModel) {
                // An explicit unfinished layer is not evidence of bare geometry.
                if(!layer.sleevingId.isEmpty()){section.sleeveAssigned=true;sleeveStatus(parts[i]);}
                section.outerDiameterMm = addWall(section.outerDiameterMm, parts[i]);
                section.minimumOuterDiameterMm=addWall(section.minimumOuterDiameterMm,parts[i]);
                if(localLabelModel||(parts[i]&&parts[i]->extra.contains(u"planningModel")))estimated=true;
            }
            if (section.outerDiameterMm)
                fit.maximumInstalledMm = std::max(fit.maximumInstalledMm.value_or(0), *section.outerDiameterMm);
            else
                unknownOuter[i] = true;
        }
        applyPrimary();
        section.estimated = estimated;
        result.sections.push_back(std::move(section));
    }
    if(primaryMinimumUnknown)result.primaryMinimumUnderlayMm.reset();
    if(primaryMaximumUnknown)result.primaryMaximumUnderlayMm.reset();
    if(primary)
        result.primaryFit=checkSleevingInstallation(*primary,result.primaryMinimumUnderlayMm,result.primaryMaximumUnderlayMm,marginPercent,
            segment.extra.value(u"primaryPassOverMm").toDouble());
    for (size_t i = 0; i < result.layers.size(); ++i) {
        auto &fit = result.layers[i];
        const auto &layer = segment.protectionLayers[i];
        const Sleeving *part = parts[i];
        if (unknownMinimumUnderlay[i])
            fit.minimumUnderlayMm.reset();
        if (unknownMaximumUnderlay[i])
            fit.maximumUnderlayMm.reset();
        if (unknownOuter[i])
            fit.maximumInstalledMm.reset();
        if (layer.tapeOverlapPercent) {
            if (fit.tapeQuantityUnknown)
                fit.calculatedCutLengthMm = 0;
            fit.cutLengthMm = layer.cutLengthOverrideMm.value_or(fit.calculatedCutLengthMm);
            fit.sizingGuidance = !fit.coverageFits ? Tr::tr("Check the installed coverage.")
                : fit.tapeQuantityUnknown ? Tr::tr("Tape quantity unavailable: verify the exact tape width and enter a measured underlay OD or document inner layers.")
                : Tr::tr("Ideal helical wrap estimate before waste. Check actual stretch, overlap and anchor turns before purchasing.");
        }
        if (part)
            fit.fit = intervalFit(*part, fit.minimumUnderlayMm, fit.maximumUnderlayMm, marginPercent);
        if ((segment.protectionLocked || layer.sizing == ProtectionSizing::Locked) && layer.hasLockBaseline) {
            fit.lockChanged = (layer.lockedFit >= 0 && layer.lockedFit != int(fit.fit))
                || layer.lockedUnderlayMm.has_value() != fit.maximumUnderlayMm.has_value()
                || (layer.lockedUnderlayMm && fit.maximumUnderlayMm
                    && std::abs(*layer.lockedUnderlayMm - *fit.maximumUnderlayMm) > 1e-7)
                || (layer.lockedMinimumUnderlayMm && (!fit.minimumUnderlayMm
                    || std::abs(*layer.lockedMinimumUnderlayMm - *fit.minimumUnderlayMm) > 1e-7));
        }
        if(isInstalledLacing(layer)){
            fit.sizingGuidance=fit.maximumInstalledMm?Tr::tr("Installed lacing peak build estimate. Review local knot and coverage."):Tr::tr("Missing lacing peak build or underlay data.");
            continue;
        }
        if (layer.tapeOverlapPercent)
            continue;
        if (!fit.coverageFits)
            fit.sizingGuidance = Tr::tr("Set the branch length or edit the installed coverage.");
        else if (!part)
            fit.sizingGuidance = Tr::tr("Choose an available library part for this layer.");
        else if (!fit.maximumUnderlayMm || !fit.minimumUnderlayMm)
            fit.sizingGuidance = Tr::tr("Enter a measured underlying OD or document the wall thickness of the inner layers.");
        else if (fit.estimatedUnderlay && !(localLabelModel && part->extra.contains(u"catalogRef")))
            fit.sizingGuidance = Tr::tr("Enter a measured underlying OD or add documented wire and cable diameters.");
        else if (fit.installationUnconfirmed && !(localLabelModel && part->extra.contains(u"catalogRef")))
            fit.sizingGuidance = Tr::tr("Measure the largest OD the sleeve must pass and enter it as installation clearance.");
        else if (fit.fit == SleevingFit::Fits && !fit.installationConflict)
            fit.sizingGuidance = fit.unverifiedPart ? Tr::tr("Verify the assigned part dimensions against its documentation.")
                : (fit.estimatedUnderlay||fit.installationUnconfirmed)?Tr::tr("Estimated dimensional fit. Review installation clearance."):Tr::tr("The assigned part fits the evaluated diameter range.");
        if (!fit.sizingGuidance.isEmpty())
            continue;
        const Sleeving *candidate = nullptr;
        const auto policy = sleevingSizingPolicy(*part);
        for (const Sleeving &entry : library.sleevings) {
            if (entry.id == part->id || entry.kind != part->kind || entry.family != part->family
                || entry.extra.value(u"catalogConstruction") != part->extra.value(u"catalogConstruction")
                || entry.extra.value(u"material") != part->extra.value(u"material")
                || entry.extra.value(u"adhesive") != part->extra.value(u"adhesive")
                || sleevingSizingPolicy(entry) != policy
                || (closedTube(entry) && !layer.installationClearanceMm && !(localLabelModel&&entry.extra.contains(u"catalogRef"))) || hasInstallationConflict(entry, layer)
                || intervalFit(entry, *fit.minimumUnderlayMm, *fit.maximumUnderlayMm, marginPercent) != SleevingFit::Fits)
                continue;
            if (!candidate || preferSleeving(entry, *candidate, policy))
                candidate = &entry;
        }
        if (candidate) {
            fit.suggestedSleevingId = candidate->id;
            fit.sizingGuidance = (fit.estimatedUnderlay||fit.installationUnconfirmed)?Tr::tr("Estimated dimensional recommendation. Review installation."):Tr::tr("Review the same-family size and confirm installation and material requirements.");
        } else {
            fit.sizingGuidance = Tr::tr("No documented same-family size fits the local range and clearance. "
                                       "Review the part data or select a compatible product manually.");
        }
    }
    QJsonArray basis;
    basis.append(segment.sleevingId);basis.append(segment.lengthMm);basis.append(bundle.diameterMm);
    for(size_t i:order){
        const auto &layer=segment.protectionLayers[i];
        QJsonObject obj{{QStringLiteral("part"),layer.sleevingId},{QStringLiteral("id"),layer.id},
            {QStringLiteral("below"),belowPrimarySleeve(layer)},{QStringLiteral("start"),result.layers[i].interval.startMm},
            {QStringLiteral("end"),result.layers[i].interval.endMm}};
        if(layer.measuredUnderlayMm)obj[u"underlay"]=*layer.measuredUnderlayMm;
        if(layer.tapeOverlapPercent)obj[u"overlap"]=*layer.tapeOverlapPercent;
        obj[u"turnsA"]=layer.tapeStartTurns;obj[u"turnsB"]=layer.tapeEndTurns;
        if(isInstalledLacing(layer)){obj[u"lace"]=layer.extra.value(u"installedLacingMaterial");obj[u"peak"]=layer.extra.value(u"installedLacingPeakBuildMm");}
        basis.append(obj);
    }
    for(const auto &sec:result.sections){
        QJsonArray geometry{sec.interval.startMm,sec.interval.endMm};
        geometry.append(sec.outerDiameterMm?QJsonValue(*sec.outerDiameterMm):QJsonValue());
        geometry.append(sec.minimumOuterDiameterMm?QJsonValue(*sec.minimumOuterDiameterMm):QJsonValue());
        basis.append(geometry);
    }
    result.constructionBasis=QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(basis).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex());
    return result;
}

PrimarySleeveReview reviewPrimarySleeve(const LayoutSegment &segment, const Library &library,
    const BundleDiameter &bundle, double marginPercent, QStringView family, SleevingSizingPolicy ranking)
{
    PrimarySleeveReview review;
    review.stack = evaluateProtection(segment, library, bundle, marginPercent, true);
    review.assigned = library.sleeving(segment.sleevingId);
    review.passOverMm = segment.extra.value(u"primaryPassOverMm").toDouble();
    review.assemblySequence = segment.extra.value(u"primaryAssemblySequence").toString().trimmed();
    if (review.stack.primaryMaximumUnderlayMm) {
        review.requiredIdMm = *review.stack.primaryMaximumUnderlayMm * (1 + marginPercent / 100);
        if (review.assigned && review.assigned->kind == SleevingKind::HeatShrink && review.assigned->innerDiameterMm > 0) {
            const auto shortfall = *review.requiredIdMm - review.assigned->innerDiameterMm;
            if (shortfall > 1e-7) review.marginShortfallMm = shortfall;
        }
        const auto selectedFamily = family.isEmpty() && review.assigned ? sleevingFamilyName(*review.assigned) : family.toString();
        if (!selectedFamily.isEmpty() && review.stack.primaryMinimumUnderlayMm)
            review.candidate = recommendSleeving(library, selectedFamily, *review.stack.primaryMaximumUnderlayMm,
                marginPercent, review.stack.primaryMinimumUnderlayMm, ranking, review.passOverMm);
    }
    return review;
}

QString primarySleeveFitDescription(const PrimarySleeveReview &review)
{
    if (!review.assigned) return Tr::tr("Assigned primary sleeve record missing.");
    if (review.marginShortfallMm)
        return Tr::tr("Assigned expanded ID is %1 mm short of the margin requirement. Physical fit unverified.")
            .arg(*review.marginShortfallMm, 0, 'f', 3);
    switch (review.stack.primaryFit) {
    case SleevingFit::Fits:
        if (review.assigned->kind == SleevingKind::HeatShrink && review.passOverMm <= 0)
            return Tr::tr("Dimensional fit for modeled underlay only. Physical fit unverified; pass-over unmeasured.");
        return Tr::tr("Dimensional fit for modeled underlay and recorded constraints only. Verify physical fit.");
    case SleevingFit::TooSmall: return Tr::tr("Assigned opening fails modeled clearance or recorded pass-over. Physical fit unverified.");
    case SleevingFit::ShrinkTooLoose: return Tr::tr("Assigned recovered diameter is too large for modeled underlay.");
    case SleevingFit::BelowApplicationRange: return Tr::tr("Modeled underlay below assigned application range.");
    case SleevingFit::Unknown: return Tr::tr("Assigned dimensional fit unknown. Physical fit unverified.");
    }
    return {};
}

LocalDiameter localProtectionDiameter(const ProtectionStack &stack, double fromMm, double toMm)
{
    LocalDiameter result;
    if (fromMm > toMm || stack.sections.empty() || fromMm < stack.sections.front().interval.startMm
        || toMm > stack.sections.back().interval.endMm)
        return result;
    bool minimumUnknown = false, maximumUnknown = false;
    for (const auto &section : stack.sections) {
        // Include both neighboring sections at a coverage/anchor boundary.
        // Neither an uncovered minimum nor a raised peak may be ignored.
        if (section.interval.endMm < fromMm || section.interval.startMm > toMm) continue;
        if (const auto low = section.minimumOuterDiameterMm)
            result.minimumMm = std::min(result.minimumMm.value_or(*low), *low);
        else
            minimumUnknown = true;
        if (const auto high = section.outerDiameterMm)
            result.maximumMm = std::max(result.maximumMm.value_or(*high), *high);
        else
            maximumUnknown = true;
        result.estimated |= section.estimated;
    }
    if (minimumUnknown) result.minimumMm.reset();
    if (maximumUnknown) result.maximumMm.reset();
    return result;
}

double labelCoverCutLength(const LayoutAccessory &accessory, const Library &library)
{
    const auto info = accessory.extra.value(u"labelSizing").toObject();
    if (info.value(u"labelFitVersion").toInt() == 1 && !accessory.coverSleevingId.isEmpty()) {
        if (const auto *record = catalogPartByReference(library, accessory.coverSleevingId))
            return labelCoverLengths(*record, accessory.coverLengthMm, info).minimumCutMm;
    }
    // Older projects used assigned cover length directly in BOM; opt-in only.
    return accessory.extra.value(u"labelSizing").isObject()
        ? protectionCutLength(library.sleeving(accessory.coverSleevingId), accessory.coverLengthMm)
        : accessory.coverLengthMm;
}

namespace {
std::optional<double> positiveValue(const QJsonObject &object,QStringView key)
{
    const auto value=object.value(key);
    const double n=value.toDouble();
    return value.isDouble() && std::isfinite(n) && n>0?std::optional(n):std::nullopt;
}
std::optional<double> factorValue(const QJsonObject &object,QStringView key)
{
    const auto factor=positiveValue(object,key);
    return factor && *factor>=1?factor:std::nullopt;
}
}

LabelSizingFactors labelSizingDefaults(const Settings &settings)
{
    const auto info=settings.extra.value(u"labelSizingDefaults").toObject();
    return {factorValue(info,u"labelMultiplier").value_or(1.25),factorValue(info,u"coverMultiplier").value_or(1.25)};
}

Settings withLabelSizingDefaults(Settings settings,LabelSizingFactors factors)
{
    auto info=settings.extra.value(u"labelSizingDefaults").toObject();
    info[u"labelMultiplier"]=factors.label;
    info[u"coverMultiplier"]=factors.cover;
    settings.extra[u"labelSizingDefaults"]=info;
    return settings;
}

LabelSizingState labelSizingState(const LayoutAccessory &accessory)
{
    const auto info=accessory.extra.value(u"labelSizing").toObject();
    LabelSizingState state;
    state.printedMm=positiveValue(info,u"legendMm");
    state.labelMm=positiveValue(info,u"labelMm");
    // Actual installed length takes precedence over old/desired metadata.
    state.coverMm=accessory.coverLengthMm>0 && std::isfinite(accessory.coverLengthMm)
        ?std::optional(accessory.coverLengthMm):positiveValue(info,u"coverMm");
    // A legacy cover explicitly detached in Properties still has a fixed
    // length to preserve. It is not a new unsized label.
    if(!state.coverMm)state.coverMm=positiveValue(accessory.extra,u"detachedCoverLengthMm");
    state.labelFactor=factorValue(info,u"labelMultiplier");
    state.coverFactor=factorValue(info,u"coverMultiplier");
    const auto lm=info.value(u"labelMode").toString(), cm=info.value(u"coverMode").toString();
    state.legacyLabel=lm!=u"automatic" && lm!=u"manual" && state.labelMm.has_value();
    state.legacyCover=cm!=u"automatic" && cm!=u"manual" && state.coverMm.has_value();
    state.labelAutomatic=lm==u"automatic" || (lm!=u"manual" && !state.legacyLabel);
    state.coverAutomatic=cm==u"automatic" || (cm!=u"manual" && !state.legacyCover);
    return state;
}

std::optional<LabelSizingLengths> calculateLabelSizing(const LabelSizingState &state,LabelSizingFactors defaults,QString *error,
                                                       LabelSizingFailure *failure,bool coverSelected)
{
    if(error)error->clear();
    if(failure)*failure=LabelSizingFailure::None;
    const auto fail=[&](const QString &message,LabelSizingFailure code=LabelSizingFailure::InvalidInput)->std::optional<LabelSizingLengths>{
        if(error)*error=message;
        if(failure)*failure=code;
        return {};
    };
    const auto valid=[](double n){return std::isfinite(n)&&n>0;};
    if(!state.printedMm||!valid(*state.printedMm))return fail(Tr::tr("Enter a positive physical printed text length."));
    const double lf=state.labelFactor.value_or(defaults.label), cf=state.coverFactor.value_or(defaults.cover);
    if(!std::isfinite(lf)||lf<1||!std::isfinite(cf)||cf<1)
        return fail(Tr::tr("Multipliers must be finite and at least 1.0."));
    const double label=state.labelAutomatic?*state.printedMm*lf:state.labelMm.value_or(0);
    if(!valid(label))return fail(Tr::tr("Enter a positive manual finished label length."));
    if(label+1e-8<*state.printedMm)return fail(
        Tr::tr("The text is longer than the fixed label length. Choose Automatic, increase the label length, or reduce the font size."),
        LabelSizingFailure::TextExceedsLabel);
    double cover=state.coverAutomatic?label*cf:state.coverMm.value_or(0);
    if(coverSelected){
        if(!valid(cover))return fail(Tr::tr("Enter a positive manual finished cover length."));
        if(cover+1e-8<label)return fail(Tr::tr("Finished cover is shorter than the finished label. Increase the manual cover or choose Automatic."));
    }else if(!valid(cover))cover=0; // an unattached override is not an installed requirement
    return LabelSizingLengths{label,cover,std::max(0.0,(label-*state.printedMm)/2),std::max(0.0,(cover-label)/2)};
}

bool labelSizingFitsBranch(const LabelSizingLengths &lengths,double centerMm,double branchLengthMm,bool coverSelected)
{
    const double occupied = coverSelected ? std::max(lengths.labelMm,lengths.coverMm) : lengths.labelMm;
    return std::isfinite(centerMm)&&std::isfinite(branchLengthMm)&&std::isfinite(occupied)&&occupied>0
        &&centerMm-occupied/2>=-1e-8 && centerMm+occupied/2<=branchLengthMm+1e-8;
}

void storeLabelSizing(LayoutAccessory &accessory,const LabelSizingState &state,const LabelSizingLengths &lengths)
{
    auto info=accessory.extra.value(u"labelSizing").toObject();
    info[u"legendMm"]=*state.printedMm;
    info[u"labelMm"]=lengths.labelMm;
    info[u"coverMm"]=lengths.coverMm;
    info[u"labelMode"]=state.labelAutomatic?QStringLiteral("automatic"):QStringLiteral("manual");
    info[u"coverMode"]=state.coverAutomatic?QStringLiteral("automatic"):QStringLiteral("manual");
    if(state.labelFactor)info[u"labelMultiplier"]=*state.labelFactor; else info.remove(u"labelMultiplier");
    if(state.coverFactor)info[u"coverMultiplier"]=*state.coverFactor; else info.remove(u"coverMultiplier");
    accessory.extra[u"labelSizing"]=info;
    accessory.coverLengthMm=accessory.coverSleevingId.isEmpty()?0:lengths.coverMm;
}

LocalDiameter labelUnderlay(const LayoutAccessory &accessory, const ProtectionStack &stack)
{
    const auto info = accessory.extra.value(u"labelSizing").toObject();
    const double from = accessory.offsetMm - accessory.coverLengthMm / 2;
    const double to = accessory.offsetMm + accessory.coverLengthMm / 2;
    if (stack.sections.empty() || from < stack.sections.front().interval.startMm || to > stack.sections.back().interval.endMm)
        return {};
    auto result = localProtectionDiameter(stack, from, to);
    if (const double measured = info.value(u"measuredCoveredOdMm").toDouble(); measured > 0) {
        const double minimum = info.value(u"measuredMinimumOdMm").toDouble();
        if (minimum > 0 && minimum <= measured) {
            // A newly calculated wider range after design edits is not masked by
            // the older measurement. Discrepancies require review.
            const double possibleLow = std::min(minimum, result.minimumMm.value_or(minimum));
            const double possibleHigh = std::max(measured, result.maximumMm.value_or(measured));
            return {possibleLow, possibleHigh, possibleLow < minimum || possibleHigh > measured};
        }
        result.maximumMm = std::max(result.maximumMm.value_or(measured), measured);
        // A measured maximum over the label does not establish the minimum OD
        // at the ends of the longer tube. Retain the base interval minimum.
        return result;
    }
    // User supplies maximum radial label build-up, including any overlap.
    const auto thickness = info.value(u"radialBuildMm");
    if (!thickness.isDouble() || thickness.toDouble() < 0) return {};
    if (result.maximumMm) *result.maximumMm += 2 * thickness.toDouble();
    return result;
}

QString clearCoverFit(const QJsonObject &record, const LocalDiameter &underlay, std::optional<double> clearanceMm,
                      std::optional<double> temperatureC, double marginPercent)
{
    if (record.value(u"optical").toString() != u"clear") return Tr::tr("Not documented as clear tubing");
    const auto verification = record.value(u"verification").toString();
    const auto expanded = record.value(u"expandedMm");
    const auto recovered = record.value(u"recoveredMm");
    if (expanded.toDouble() > 0 && ((underlay.maximumMm && expanded.toDouble() < *underlay.maximumMm * (1 + marginPercent / 100))
        || (clearanceMm && expanded.toDouble() < *clearanceMm))) return Tr::tr("Expanded ID too small");
    if (recovered.toDouble() > 0 && underlay.minimumMm && recovered.toDouble() >= *underlay.minimumMm)
        return Tr::tr("Recovered ID too large for reliable grip");
    if ((record.value(u"applicationMinMm").isDouble() && underlay.minimumMm && *underlay.minimumMm < record.value(u"applicationMinMm").toDouble())
        || (record.value(u"applicationMaxMm").isDouble() && underlay.maximumMm && *underlay.maximumMm > record.value(u"applicationMaxMm").toDouble()))
        return Tr::tr("Outside documented application diameter range");
    if (temperatureC && ((record.value(u"serviceMinC").isDouble() && *temperatureC < record.value(u"serviceMinC").toDouble())
        || (record.value(u"serviceMaxC").isDouble() && *temperatureC > record.value(u"serviceMaxC").toDouble())))
        return Tr::tr("Outside documented temperature range");
    QStringList missing;
    if(verification!=u"source-backed"&&verification!=u"reviewed")missing<<Tr::tr("source verification missing or unresolved");
    if(expanded.toDouble()<=0)missing<<Tr::tr("expanded ID missing");
    if(recovered.toDouble()<=0)missing<<Tr::tr("recovered ID missing");
    if(!underlay.minimumMm||!underlay.maximumMm)missing<<Tr::tr("local OD range unknown");
    else if(underlay.estimated)missing<<Tr::tr("local OD range estimated or discrepant");
    if(!clearanceMm)missing<<Tr::tr("installation clearance not entered");
    if(!temperatureC)missing<<Tr::tr("expected service temperature not entered");
    if(!record.value(u"serviceMinC").isDouble()||!record.value(u"serviceMaxC").isDouble())missing<<Tr::tr("documented service temperature range incomplete");
    if(!missing.isEmpty())return Tr::tr("Unknown: %1").arg(missing.join(QStringLiteral("; ")));
    return {}; // documented inputs pass these checks, not installation approval
}

SleevingFit applicationDiameterFit(const QJsonObject &record, const LocalDiameter &underlay)
{
    const auto status = record.value(u"verification").toString();
    const double low = record.value(u"applicationMinMm").toDouble();
    const double high = record.value(u"applicationMaxMm").toDouble();
    if (status != u"source-backed" && status != u"reviewed") return SleevingFit::Unknown;
    if (underlay.maximumMm && high > 0 && *underlay.maximumMm > high) return SleevingFit::TooSmall;
    if (underlay.minimumMm && low > 0 && *underlay.minimumMm < low) return SleevingFit::BelowApplicationRange;
    if (!underlay.minimumMm || !underlay.maximumMm || underlay.estimated || low <= 0 || high < low) return SleevingFit::Unknown;
    return SleevingFit::Fits;
}

SleevingFit clampDiameterFit(const QJsonObject &record, const LocalDiameter &underlay, QStringView bundleClass)
{
    const auto ranges = record.value(u"details").toObject().value(u"bundleDiameterRanges").toObject();
    if (ranges.isEmpty())
        return applicationDiameterFit(record, underlay);
    const auto range = ranges.value(bundleClass).toObject();
    if (range.isEmpty())
        return SleevingFit::Unknown;
    auto qualified = record;
    qualified[u"applicationMinMm"] = range.value(u"minimumMm");
    qualified[u"applicationMaxMm"] = range.value(u"maximumMm");
    return applicationDiameterFit(qualified, underlay);
}

QString hardwareScreen(const QJsonObject &accessory, const QJsonObject &target, const LocalDiameter &bundle)
{
    const auto order = accessory.value(u"partNumber").toString();
    const auto mate = target.value(u"partNumber").toString();
    if (accessory.value(u"manufacturer").toString() != u"HellermannTyton") return {};
    const auto facts = [](const QJsonObject &part) {
        for (const auto &item : part.value(u"details").toObject().value(u"review150").toArray()) {
            const auto review = item.toObject();
            if (review.value(u"field").toString() == u"hardware identity and dimensional reference")
                return review.value(u"facts").toObject();
        }
        return QJsonObject{};
    };
    if (order == u"151-01530" && (mate == u"151-01643" || mate == u"151-01439")
        && target.value(u"manufacturer").toString() == u"HellermannTyton") {
        const auto data = facts(accessory);
        const double low = data.value(u"bundle_min_mm").toString().toDouble();
        const double high = data.value(u"bundle_max_mm").toString().toDouble();
        if (low <= 0 || high < low) return Tr::tr("Lined clamp range missing.");
        if ((bundle.minimumMm && *bundle.minimumMm < low) || (bundle.maximumMm && *bundle.maximumMm > high))
            return Tr::tr("Bundle outside lined range %1–%2 mm.").arg(low).arg(high);
        return Tr::tr("Lined range %1–%2 mm. Check the measured bundle, temperature and loading.").arg(low).arg(high);
    }
    if ((order != u"151-03098" && order != u"151-00554") || target.value(u"manufacturer").toString() != u"Panduit"
        || mate != u"PLT4H-TL76") return {};
    const auto width = facts(target).value(u"strap_width_mm").toString().toDouble();
    const double aperture = order == u"151-03098" ? 5.4 : 8.3;
    if (width <= 0) return Tr::tr("Strap width missing.");
    if (width > aperture) return Tr::tr("Strap width %1 mm exceeds the %2 mm aperture.").arg(width).arg(aperture);
    return Tr::tr("Width only: %1 mm within %2 mm. Verify the 2.4 mm thickness limit and head clearance.").arg(width).arg(aperture);
}

SleevingFit bootBundleOpeningFit(const QJsonObject &record, const LocalDiameter &underlay, double marginPercent)
{
    const auto status = record.value(u"verification").toString();
    const auto details = record.value(u"details").toObject();
    const auto label = details.value(u"bundleOpeningLabel").toString();
    const bool coated = details.value(u"coating").toString().contains(u"precoat", Qt::CaseInsensitive);
    if (label.isEmpty() || !std::isfinite(marginPercent) || marginPercent < 0
        || (status != u"source-backed" && status != u"reviewed"))
        return SleevingFit::Unknown;
    for (const auto &v : record.value(u"openings").toArray()) {
        const auto opening = v.toObject();
        if (opening.value(u"label").toString() != label) continue;
        const double expanded = opening.value(coated ? u"coatedSuppliedMinMm" : u"expandedIdMm").toDouble();
        const double recovered = opening.value(u"recoveredIdMm").toDouble();
        if (underlay.maximumMm && expanded > 0 && expanded <= *underlay.maximumMm * (1 + marginPercent / 100)) return SleevingFit::TooSmall;
        if (underlay.minimumMm && recovered > 0 && bootRecoveryMargin(*underlay.minimumMm, recovered) == RecoveryMargin::Outside)
            return SleevingFit::ShrinkTooLoose;
        // Free recovery and uncoated supply limits do not define the permitted substrate range.
        if (expanded > 0 && recovered > 0)
            return applicationDiameterFit(record, underlay);
    }
    return SleevingFit::Unknown;
}

std::vector<BootOutlet> bootOutletsAtNode(const Harness &harness, const Library &library, const LayoutNode &node)
{
    const auto usage = wiresBySegment(harness, LayoutGraph(harness));
    const auto mapping = node.extra.value(u"breakoutOpenings").toObject();
    const auto measured = node.extra.value(u"breakoutMeasuredOdMm").toObject();
    std::vector<BootOutlet> outlets;
    for (const auto &segment : harness.layoutSegments) {
        if (segment.nodeA != node.id && segment.nodeB != node.id)
            continue;
        const auto bundle = protectionBundleDiameter(harness, library, segment, usage.value(segment.id));
        const double end = segment.nodeA == node.id ? 0 : segment.lengthMm;
        const auto stack = evaluateProtection(segment, library, bundle, harness.settings.sleevingDiameterMarginPercent,true);
        auto diameter = localProtectionDiameter(stack, end, end);
        diameter.estimated = true;
        const auto measurements = node.type == LayoutNodeType::Branch ? measured
            : node.extra.value(u"bootMeasuredOdMm").toObject();
        {
            const auto measurement = measurements.value(segment.id).toObject();
            const auto low = measurement.value(u"minimum").toDouble();
            const auto high = measurement.value(u"maximum").toDouble();
            if (low > 0 && high >= low) diameter = {low, high, false};
        }
        const auto label = node.type == LayoutNodeType::Branch ? mapping.value(segment.id).toString()
            : segment.extra.value(u"bootOpeningLabel").toString();
        outlets.push_back({segment.id, label, diameter});
    }
    return outlets;
}

QByteArray bootRouteFingerprint(const Harness &harness, const Library &library, const Connector &connector)
{
    QJsonArray data;
    data.append(connector.partNumber);
    data.append(connector.manufacturer);
    data.append(connector.backshellPartNumber);
    data.append(connector.extra.value(u"backshellCatalogRef"));
    data.append(harness.settings.sleevingDiameterMarginPercent);
    if (connector.extra.contains(u"backshellPair151"))
        data.append(connector.extra.value(u"backshellPair151"));
    // A seal or plug can change the assembled exit or obstruct the seat.
    // Preserve legacy fingerprints for connectors with no such components.
    QJsonArray terminations;
    for (const auto &pin : connector.pins) {
        if (pin.sealPartNumber.isEmpty() && !pin.isCavityPlug) continue;
        terminations.append(QJsonArray{pin.id,pin.sealPartNumber,pin.isCavityPlug,pin.plugPartNumber});
    }
    if (!terminations.isEmpty()) data.append(terminations);
    const auto usage = wiresBySegment(harness, LayoutGraph(harness));
    for (const auto &node : harness.layoutNodes) {
        if (node.type != LayoutNodeType::Connector || node.refId != connector.id) continue;
        for (const auto &segment : harness.layoutSegments) {
            if (segment.nodeA != node.id && segment.nodeB != node.id) continue;
            const auto wires = usage.value(segment.id);
            const auto bundle = protectionBundleDiameter(harness, library, segment, wires);
            const auto stack = evaluateProtection(segment, library, bundle, harness.settings.sleevingDiameterMarginPercent, true);
            const auto position = segment.nodeA == node.id ? 0 : segment.lengthMm;
            const auto od = localProtectionDiameter(stack, position, position);
            QJsonArray wireIds;
            for (const auto &id : wires) wireIds.append(id);
            data.append(QJsonObject{{u"id"_s,segment.id},{u"wires"_s,wireIds},{u"length"_s,segment.lengthMm},
                {u"sleeving"_s,segment.sleevingId},{u"layers"_s,sleeveChoiceSignature(segment)},
                {u"opening"_s,segment.extra.value(u"bootOpeningLabel")},{u"min"_s,od.minimumMm.value_or(-1)},
                {u"max"_s,od.maximumMm.value_or(-1)}});
        }
    }
    return QCryptographicHash::hash(QJsonDocument(data).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex();
}

QJsonObject connectorBootHousing(const QJsonObject &record, const Connector &connector,
                                 const Harness &harness, const Library &library)
{
    auto result = record;
    const auto measurement = connector.extra.value(u"bootRearMeasurement").toObject();
    if (measurement.contains(u"routeFingerprint")
        && measurement.value(u"routeFingerprint").toString().toLatin1() != bootRouteFingerprint(harness,library,connector))
        return result;
    if (!measurement.isEmpty() && measurement.value(u"housingPartNumber").toString() == connector.partNumber
        && measurement.value(u"housingManufacturer").toString() == connector.manufacturer
        && measurement.value(u"backshellPartNumber").toString() == connector.backshellPartNumber
        && !measurement.value(u"measurementSource").toString().isEmpty()) {
        auto details = result.value(u"details").toObject();
        details[u"rearBootGeometry"] = measurement;
        result[u"details"] = details;
    }
    return result;
}

std::vector<BootOutlet> connectorBootOutlets(const Harness &harness, const Library &library, const Connector &connector)
{
    const auto node = std::find_if(harness.layoutNodes.begin(), harness.layoutNodes.end(), [&](const auto &item) {
        return item.type == LayoutNodeType::Connector && item.refId == connector.id;
    });
    auto outlets = node == harness.layoutNodes.end() ? std::vector<BootOutlet>{} : bootOutletsAtNode(harness, library, *node);
    QStringList missing;
    const LayoutGraph graph(harness);
    for (const auto &wire : harness.wires) {
        if (wireEndItemId(wire.endA) != connector.id && wireEndItemId(wire.endB) != connector.id) continue;
        const auto route = graph.route(wire);
        if (route.status != RouteStatus::Ok) missing << routeStatusReason(harness, wire, route.status);
    }
    missing.removeDuplicates();
    const auto measured = connector.extra.value(u"bootRearMeasurement").toObject();
    const double finished = measured.value(u"finishedOdMm").toDouble();
    const double low = measured.value(u"finishedMinimumMm").toDouble(finished);
    const double high = measured.value(u"finishedMaximumMm").toDouble(finished);
    const bool stale = measured.contains(u"routeFingerprint") &&
        measured.value(u"routeFingerprint").toString().toLatin1() != bootRouteFingerprint(harness, library, connector);
    if (stale) missing << Tr::tr("Installation changed. Recheck the measured seat and finished outlet.");
    const bool override = !stale && low > 0 && high >= low && std::isfinite(low) && std::isfinite(high) &&
        measured.value(u"housingPartNumber").toString() == connector.partNumber &&
        measured.value(u"housingManufacturer").toString() == connector.manufacturer &&
        measured.value(u"backshellPartNumber").toString() == connector.backshellPartNumber &&
        !measured.value(u"measurementSource").toString().isEmpty() && outlets.size() <= 1;
    if (!missing.isEmpty() || override) {
        if (outlets.empty()) outlets.push_back({{}, {}, {}, {}});
        for (auto &outlet : outlets) {
            if (override) {
                outlet.diameter = {low, high, false};
                outlet.incompleteReason = Tr::tr("Measured finished OD %1–%2 mm (%3).").arg(low).arg(high)
                    .arg(measured.value(u"measurementSource").toString());
            } else {
                if (!stale) outlet.diameter = {};
                outlet.incompleteReason = Tr::tr("Harness diameter incomplete: %1.").arg(missing.join(QStringLiteral("; ")));
            }
        }
    }
    return outlets;
}

InstalledBootFit evaluateBreakoutBoot(const Harness &harness, const Library &library, const LayoutNode &node,
                                    const QJsonObject &boot)
{
    using Status = InstalledBootStatus;
    if (!breakoutAssignmentMatches(harness, node, boot))
        return {Status::Unknown, Tr::tr("Assign each drawing opening to one current branch."), {}};
    QStringList obstructions, recovery;
    const auto margin = harness.settings.sleevingDiameterMarginPercent;
    const auto openings = boot.value(u"openings").toArray();
    for (const auto &outlet : bootOutletsAtNode(harness, library, node)) {
        for (const auto &entry : openings) {
            const auto opening = entry.toObject();
            if (opening.value(u"label").toString() != outlet.opening)
                continue;
            const auto supplied = opening.value(u"expandedIdMm").toDouble();
            const auto recovered = opening.value(u"recoveredIdMm").toDouble();
            if (supplied > 0 && outlet.diameter.maximumMm && supplied <= *outlet.diameter.maximumMm * (1 + margin / 100))
                obstructions << outlet.opening;
            if (recovered > 0 && outlet.diameter.minimumMm && bootRecoveryMargin(*outlet.diameter.minimumMm, recovered) == RecoveryMargin::Outside)
                recovery << outlet.opening;
        }
    }
    if (!obstructions.isEmpty())
        return {Status::Conditional, Tr::tr("The branch OD and margin exceed the minimum uncoated supply opening at %1. Check worst-case pass-over, coating and assembly path.")
            .arg(obstructions.join(QStringLiteral(", "))), {}};
    if (!recovery.isEmpty())
        return {Status::Conditional, Tr::tr("Free recovery does not demonstrate retention at %1. Confirm the allowed substrate range and sealing length.")
            .arg(recovery.join(QStringLiteral(", "))), {}};
    return {Status::Unknown, Tr::tr("Confirm installation clearance, coating, permitted substrate ranges, sealing length and each finished branch OD."), {}};
}

InstalledBootFit evaluateInstalledBoot(const QJsonObject &housing, const QJsonObject *adapter,
                                       const QJsonObject &boot, const std::vector<BootOutlet> &outlets, double marginPercent)
{
    using Status = InstalledBootStatus;
    if (housing.value(u"type").toString() == u"header" || housing.value(u"details").toObject().value(u"integralContact").toBool())
        return {Status::NotApplicable, Tr::tr("No cable-side boot interface."), {}};
    const auto evidence = boot.value(u"details").toObject().value(u"installedFit").toArray();
    const auto housingRef = catalogReference(housing);
    const auto adapterRef = adapter ? catalogReference(*adapter) : QString();
    QJsonObject fit;
    for (const auto &entry : evidence) {
        const auto item = entry.toObject();
        if (item.value(u"housingRef").toString() != housingRef || item.value(u"adapterRef").toString() != adapterRef) continue;
        if (!fit.isEmpty()) return {Status::Unknown, Tr::tr("Multiple dimensional records for this interface require review."), {}};
        fit = item;
    }
    if (fit.isEmpty()) {
        // An independently documented geometric screen can be useful even when
        // the pair has no installed-fit record. It never certifies retention.
        auto interface = adapter ? *adapter : housing;
        const auto measured = housing.value(u"details").toObject().value(u"rearBootGeometry").toObject();
        if (adapter && !measured.value(u"measurementSource").toString().isEmpty()
            && measured.value(u"backshellPartNumber").toString() == adapter->value(u"partNumber").toString()) {
            auto details = interface.value(u"details").toObject();
            details[u"rearBootGeometry"] = measured;
            interface[u"details"] = details;
        }
        auto screen = screenBootGeometry(interface, boot, marginPercent);
        QStringList measurements;
        for (const auto &entry : boot.value(u"openings").toArray()) {
            const auto opening = entry.toObject();
            const auto label = opening.value(u"label").toString();
            if (label != u"H" && label != u"J") continue;
            const auto supply = opening.value(u"expandedIdMm"), recovery = opening.value(u"recoveredIdMm");
            if (supply.isDouble() && recovery.isDouble())
                measurements << Tr::tr("%1 supplied/recovered %2/%3 mm").arg(label).arg(supply.toDouble()).arg(recovery.toDouble());
        }
        for (const auto &outlet : outlets) {
            if (!outlet.incompleteReason.isEmpty()) measurements << outlet.incompleteReason;
            if (!outlet.diameter.minimumMm || !outlet.diameter.maximumMm) continue;
            measurements << Tr::tr("Branch %1 finished outlet OD %2–%3 mm (%4)").arg(outlet.branchId)
                .arg(*outlet.diameter.minimumMm).arg(*outlet.diameter.maximumMm)
                .arg(outlet.diameter.estimated ? Tr::tr("estimated") : Tr::tr("measured"));
            const auto openingFit = bootBundleOpeningFit(boot, outlet.diameter, marginPercent);
            if (!outlet.diameter.estimated && (openingFit == SleevingFit::TooSmall || openingFit == SleevingFit::ShrinkTooLoose)) {
                screen.status = Status::DoesNotFit;
                measurements << (openingFit == SleevingFit::TooSmall
                    ? Tr::tr("The supplied harness opening cannot guarantee clearance over the measured finished OD.")
                    : Tr::tr("The recovered harness opening is too large for the measured finished OD."));
            }
        }
        if (outlets.empty()) measurements << Tr::tr("Finished harness outlet diameter is unavailable; place and route the wires in Layout or enter a measured OD.");
        if (boot.value(u"details").toObject().value(u"lipped").toBool())
            measurements << Tr::tr("Confirm a matching retention groove and lip engagement.");
        if (!measurements.isEmpty()) screen.condition += QStringLiteral(" ") + measurements.join(QStringLiteral(" · "));
        return screen;
    }
    const auto sources = boot.value(u"sources").toArray();
    const int index = fit.value(u"sourceIndex").toInt(-1);
    const auto source = index >= 0 && index < sources.size() ? sources.at(index).toObject() : QJsonObject{};
    const auto drawing = source.value(u"url").toString();
    const auto verification = boot.value(u"verification").toString();
    if ((verification != u"source-backed" && verification != u"reviewed") || source.value(u"authority").toString() != u"manufacturer"
        || source.value(u"kind").toString() != u"drawing" || !source.value(u"status").toString().isEmpty()
        || !drawing.startsWith(u"https://") || source.value(u"locator").toString().isEmpty())
        return {Status::Unknown, Tr::tr("Exact housing seat, pass-over and outlet limits need a manufacturer drawing."), {}};
    const auto profile = fit.value(u"profile").toString();
    const bool rectangular = profile == u"rectangular-molded" || profile == u"rectangular-shrink";
    if ((!rectangular && profile != u"round-shrink" && profile != u"round-molded")
        || !fit.value(u"retentionVerified").toBool()
        || !fit.value(u"clearanceVerified").toBool() || fit.value(u"assemblySequence").toString().isEmpty())
        return {Status::Unknown, Tr::tr("Confirm the retention profile, assembly path, clocking and bend clearance."), drawing};
    const auto measure = [](const QJsonObject &item, QStringView key) { return item.value(key).toDouble(-1); };
    const double engagement = measure(fit, u"engagementMinMm"), minimum = measure(fit, u"requiredEngagementMm");
    if (engagement <= 0 || minimum <= 0 || !std::isfinite(marginPercent) || marginPercent < 0)
        return {Status::Unknown, Tr::tr("Worst-case seat, installation envelope or retained length is missing."), drawing};
    const auto axes = rectangular ? fit.value(u"mountingAxes").toObject() : QJsonObject{{QStringLiteral("diameter"), fit}};
    const QStringList requiredAxes = rectangular ? QStringList{QStringLiteral("width"), QStringLiteral("height")}
                                                 : QStringList{QStringLiteral("diameter")};
    const auto coating = boot.value(u"details").toObject().value(u"coating").toString();
    const bool coated = coating.contains(u"precoat", Qt::CaseInsensitive);
    double clearance = std::numeric_limits<double>::infinity();
    for (const auto &name : requiredAxes) {
        const auto axis = axes.value(name).toObject();
        const auto passOver = measure(axis, u"passOverMaxMm");
        const auto supplied = measure(axis, coated ? u"coatedSuppliedMinMm" : u"suppliedMinMm");
        const auto seatMin = measure(axis, u"seatMinMm"), seatMax = measure(axis, u"seatMaxMm");
        const auto allowedMin = measure(axis, u"allowedSeatMinMm"), allowedMax = measure(axis, u"allowedSeatMaxMm");
        if (supplied <= 0 && coated)
            return {Status::Unknown, Tr::tr("Controlled minimum coated opening is missing."), drawing};
        if (passOver <= 0 || supplied <= 0 || seatMin <= 0 || seatMax < seatMin || allowedMin <= 0 || allowedMax < allowedMin)
            return {Status::Unknown, Tr::tr("Worst-case seat and pass-over dimensions are missing for %1.").arg(name), drawing};
        clearance = std::min(clearance, supplied - passOver * (1 + marginPercent / 100));
        if (clearance <= 0)
            return {Status::DoesNotFit, Tr::tr("Pass-over clearance for %1 is short by %2 mm after margin.").arg(name).arg(-clearance), drawing};
        if (seatMin < allowedMin || seatMax > allowedMax)
            return {Status::DoesNotFit, Tr::tr("The seat %1 interval %2–%3 mm is outside the allowed interval %4–%5 mm.")
                .arg(name).arg(seatMin).arg(seatMax).arg(allowedMin).arg(allowedMax), drawing};
    }
    if (engagement < minimum)
        return {Status::DoesNotFit, Tr::tr("Available engagement is %1 mm. The drawing requires %2 mm.").arg(engagement).arg(minimum), drawing};
    const auto limits = fit.value(u"outlets").toArray();
    if (limits.isEmpty()) return {Status::Unknown, Tr::tr("Approved outlet substrate ranges are missing."), drawing};
    if (outlets.empty()) return {Status::Conditional, Tr::tr("Housing checks pass. Cable outlets are pending."), drawing};
    if (outlets.size() != size_t(limits.size()))
        return {Status::Unknown, Tr::tr("Match every branch to its documented boot opening."), drawing};
    QSet<QString> matched;
    bool modeled = false;
    for (const auto &outlet : outlets) {
        auto label = outlet.opening;
        if (label.isEmpty() && limits.size() == 1) label = limits.first().toObject().value(u"label").toString();
        QJsonObject limit;
        for (const auto &entry : limits) {
            const auto item = entry.toObject();
            if (item.value(u"label").toString() == label) limit = item;
        }
        const double low = measure(limit, u"substrateMinMm"), high = measure(limit, u"substrateMaxMm");
        const auto &od = outlet.diameter;
        if (label.isEmpty() || matched.contains(label) || low <= 0 || high < low || !od.minimumMm || !od.maximumMm
            || !std::isfinite(*od.minimumMm) || !std::isfinite(*od.maximumMm) || *od.minimumMm <= 0 || *od.maximumMm < *od.minimumMm)
            return {Status::Unknown, Tr::tr("Outlet mapping, supported range or local OD is missing."), drawing};
        matched.insert(label);
        if (!od.estimated && (*od.minimumMm < low || *od.maximumMm > high))
            return {Status::DoesNotFit, Tr::tr("Outlet %1 on branch %2 measures %3–%4 mm. The drawing permits %5–%6 mm.")
                .arg(label, outlet.branchId).arg(*od.minimumMm).arg(*od.maximumMm).arg(low).arg(high), drawing};
        modeled |= od.estimated;
    }
    if (modeled) return {Status::Conditional, Tr::tr("Housing checks pass. Confirm the finished OD range at every outlet."), drawing};
    return {Status::Fits, Tr::tr("Seat, retention and all measured outlets meet the documented ranges. Pass-over margin %1 mm.").arg(clearance), drawing};
}

RecoveryMargin bootRecoveryMargin(double minimumSeatMm, double maximumRecoveredMm)
{
    if (!std::isfinite(minimumSeatMm) || !std::isfinite(maximumRecoveredMm)
        || minimumSeatMm <= 0 || maximumRecoveredMm <= 0)
        return RecoveryMargin::Missing;
    // Compare decimal dimensions at nanometre resolution, before formatting.
    constexpr double scale = 1e6;
    if (minimumSeatMm > 1e6 || maximumRecoveredMm > 1e6) return RecoveryMargin::Missing;
    const auto margin = std::llround(minimumSeatMm * scale) - std::llround(maximumRecoveredMm * scale);
    if (margin < 1000000) return RecoveryMargin::Outside;
    if (margin < 2000000) return RecoveryMargin::Warning;
    return RecoveryMargin::Normal;
}

BootAssessment screenBootAssembly(const BootAssembly &assembly)
{
    using State = BootScreen;
    if (assembly.conflict) return {State::Hold, {}, {}};
    if (!assembly.housing.isEmpty() && !assembly.selectedHousing.isEmpty() && assembly.housing != assembly.selectedHousing)
        return {State::WrongHousing, {}, {}};
    if ((assembly.orientation && !std::isfinite(*assembly.orientation)) ||
        (assembly.selectedOrientation && !std::isfinite(*assembly.selectedOrientation)))
        return {State::Invalid, {}, {}};
    if (assembly.orientation && assembly.selectedOrientation && assembly.orientation != assembly.selectedOrientation)
        return {State::WrongAngle, {}, {}};
    if (assembly.retention == false) return {State::Retention, {}, {}};
    if (assembly.latchClearance == false) return {State::Latch, {}, {}};
    if (!assembly.circular && assembly.corners == false) return {State::Contour, {}, {}};
    bool missing = assembly.housing.isEmpty() || assembly.selectedHousing.isEmpty() || !assembly.orientation
        || !assembly.selectedOrientation || assembly.openings.empty() || !assembly.retention || !assembly.latchClearance
        || assembly.verifiedProcess != true
        || (!assembly.circular && !assembly.corners);
    QSet<QString> labels;
    std::optional<double> smallest;
    for (const auto &hole : assembly.openings) {
        if (hole.label.isEmpty() || labels.contains(hole.label)) return {State::Invalid, hole.label, {}};
        labels.insert(hole.label);
        for (const auto value : {hole.supplied, hole.recovered, hole.obstruction, hole.seat, hole.margin, hole.entryLoss})
            if (value && (!std::isfinite(*value) || *value < 0)) return {State::Invalid, hole.label, {}};
        if (hole.supplied == 0 || hole.recovered == 0 || hole.seat == 0 || hole.obstruction == 0)
            return {State::Invalid, hole.label, {}};
        if (hole.supplied && hole.obstruction && hole.margin && hole.entryLoss) {
            if (std::round(*hole.supplied*1e6) - std::round(*hole.entryLoss*1e6)
                <= std::round(*hole.obstruction*1e6) + std::round(*hole.margin*1e6))
                return {State::Passage, hole.label, {}};
        } else missing = true;
        if (hole.seat && hole.recovered) {
            const auto margin = *hole.seat - *hole.recovered;
            if (bootRecoveryMargin(*hole.seat, *hole.recovered) == RecoveryMargin::Outside)
                return {State::Grip, hole.label, margin};
            if (!smallest || margin < *smallest) smallest = margin;
        } else missing = true;
    }
    if (missing) return {State::Review, {}, smallest};
    if (!assembly.documented) return {State::Dimensional, {}, smallest};
    return {*smallest < 2 ? State::Warning : State::Documented, {}, smallest};
}

std::optional<double> wrappedDiameter(double bare, double thickness, int leftPlies, int rightPlies)
{
    if (!std::isfinite(bare) || !std::isfinite(thickness) || bare <= 0 || thickness <= 0
        || leftPlies < 0 || rightPlies < 0) return {};
    const double result = bare + (double(leftPlies) + rightPlies) * thickness;
    return std::isfinite(result) ? std::optional(result) : std::nullopt;
}

bool hasRecoverableBootOpening(const QJsonObject &boot)
{
    const auto openings = boot.value(u"openings").toArray();
    return std::any_of(openings.begin(), openings.end(), [](const auto &entry) {
        const auto hole = entry.toObject();
        return hole.value(u"expandedIdMm").toDouble() > 0 && hole.value(u"recoveredIdMm").toDouble() > 0;
    });
}

ConnectorBootCandidateFit classifyConnectorBoot(const QJsonObject &housing, const QJsonObject *adapter,
    const QJsonObject &boot, const std::vector<BootOutlet> &outlets, double marginPercent,
    bool documentedApplication)
{
    using State = ConnectorBootCandidateState;
    using Status = InstalledBootStatus;
    auto fit = evaluateInstalledBoot(housing, adapter, boot, outlets, marginPercent);
    const auto details = boot.value(u"details").toObject();
    const auto review = io::review::mechanical(housing);
    const auto evidence = io::review::bootEvidence(boot);
    const auto exactOrder = boot.value(u"partNumber").toString();
    const auto requiredAdapter = adapter ? adapter->value(u"partNumber").toString() : QString();
    const auto supplier = io::review::index().value(u"supplier").toObject();
    QString routeNote;
    bool supplierLead = false, restricted = false, exactRoute = false;
    for (const auto &item : review.value(u"Routes").toArray()) {
        const auto route = item.toObject();
        const auto source = supplier.value(route.value(u"pw").toString()).toObject();
        if (source.value(u"boot_order").toString() != exactOrder) continue;
        const auto via = route.value(u"via").toString();
        const auto status = route.value(u"review").toString();
        const bool matches = via == requiredAdapter;
        if (exactRoute && !matches) continue;
        if (exactRoute && matches) {
            restricted = true;
            supplierLead = false;
            routeNote += Tr::tr(" Multiple references for the same adapter require review.");
            continue;
        }
        exactRoute = matches;
        restricted = !matches || status.startsWith(u"HOLD") || status.contains(u"unavailable") || status == u"gap";
        supplierLead = matches && !restricted;
        routeNote = Tr::tr("%1 · %2 · %3 · %4").arg(route.value(u"pw").toString(),status,
            via.isEmpty() ? Tr::tr("Direct application under review") : Tr::tr("Required adapter %1").arg(via),
            source.value(u"source").toString());
        if (exactOrder.startsWith(u"RBT-")) routeNote += Tr::tr(" Friction fit. Confirm retention and trim.");
        if (via == u"34POS-BS") routeNote += Tr::tr(" Check date code 20416 for possible rework.");
        if (via == u"SSB-34BS-PA66") routeNote += Tr::tr(" Verify retention and lever sweep.");
        if (via == u"26POS-BS") routeNote += Tr::tr(" Check cavity count and adapter orientation.");
        if (via == u"34POS-BS" || via == u"26POS-BS") routeNote += Tr::tr(" Confirm both matching halves and exact suffix.");
    }
    if (!routeNote.isEmpty()) fit.condition += u' ' + routeNote;
    for (const auto &item : review.value(u"Accessories").toArray()) {
        const auto application = item.toObject();
        if (application.value(u"accessory").toString() != exactOrder) continue;
        if (application.value(u"evidence").toString() == u"uncapped drawing" && !adapter) {
            documentedApplication = true;
            fit.condition += u' ' + application.value(u"restriction").toString();
        }
    }
    QString summary;
    bool estimatedFailure = false;
    if (!evidence.isEmpty() && !review.isEmpty()) {
        const auto open = review.value(u"Open").toArray();
        if (!open.isEmpty()) fit.condition += u' ' + open.first().toObject().value(u"next_check").toString();
        const auto model = review.value(u"index").toObject().value(u"step_model").toString();
        if (!model.isEmpty()) fit.condition += Tr::tr(" STEP %1 is planning evidence. Confirm the rigid seat station, uninterrupted length and installation route.").arg(model);
    }
    const auto bridge = housing.value(u"details").toObject().value(u"mechanicalLockBridge");
    if (bridge.isBool()) {
        const auto order = housing.value(u"partNumber").toString();
        for (const auto &value : review.value(u"Supplement").toArray()) {
            const auto sample = value.toObject();
            if (sample.value(u"part").toString()!=order || sample.value(u"pass_thru").toString().isEmpty()) continue;
            fit.condition += Tr::tr(" %1 · Lock bridge %2. Pass-through reference %3 mm (%4 × %5 mm). "
                "Confirm obstruction and usable rear seat independently.")
                .arg(order,bridge.toBool() ? Tr::tr("present") : Tr::tr("absent"),
                     sample.value(u"pass_thru").toString(),sample.value(u"x").toString(),sample.value(u"y").toString());
        }
    }
    const auto ordering = details.value(u"orderingDesignation").toString();
    const auto partNumber = boot.value(u"partNumber").toString();
    for (const auto &entry : housing.value(u"details").toObject().value(u"bootPairHolds").toArray()) {
        const auto hold = entry.toObject();
        const auto article = hold.value(u"article").toString();
        const auto designation = hold.value(u"designation").toString();
        const auto family = hold.value(u"chartFamily").toString();
        const bool match = (!article.isEmpty() && partNumber == article)
            || (!designation.isEmpty() && ordering == designation)
            || (article.isEmpty() && !family.isEmpty() && (ordering == family || ordering.startsWith(family + u'-')
                || partNumber == family));
        if (match)
            return {State::Held, {Status::Unknown,
                Tr::tr("Pair-specific review hold: %1 · %2").arg(hold.value(u"reason").toString(), hold.value(u"conditions").toString()),
                hold.value(u"source").toString()}};
    }
    auto holes = boot.value(u"openings").toArray();
    const bool coated = details.value(u"coating").toString().contains(u"precoat", Qt::CaseInsensitive);
    if (exactOrder == u"878798-000" && boot.value(u"manufacturer").toString() == u"TE Connectivity") {
        // The revised uncoated dimensions are comparison data. The original
        // installed-fit hold remains until the exact assembly is verified.
        for (const auto &value : evidence) {
            const auto limit = value.toObject();
            if (limit.value(u"id").toString() != u"TB150-B0032") continue;
            holes = {};
            for (const auto &label : {QStringLiteral("H"),QStringLiteral("J")})
                holes.append(QJsonObject{{u"label"_s,label},{u"axis"_s,u"diameter"_s},
                    {u"expandedIdMm"_s,limit.value(label + u"_entry_table"_s).toString().toDouble()},
                    {u"recoveredIdMm"_s,limit.value(label + u"_free"_s).toString().toDouble()}});
            fit.condition += Tr::tr(" Uncoated reference J supplied 10 mm and P 55 mm. Confirm H, lip engagement, retention and process.");
        }
    }
    std::optional<double> minimumRecovery;
    const auto includeMargin = [&](double margin) {
        if (std::isfinite(margin) && (!minimumRecovery || margin < *minimumRecovery)) minimumRecovery = margin;
    };
    bool missingRecoverableOutlet = outlets.empty() && hasRecoverableBootOpening(boot);
    for (const auto &outlet : outlets) {
        const QString label = outlet.opening.isEmpty() && outlets.size() == 1
            ? details.value(u"bundleOpeningLabel").toString(QStringLiteral("J")) : outlet.opening;
        if (label.isEmpty()) {
            missingRecoverableOutlet |= hasRecoverableBootOpening(boot);
            continue;
        }
        bool matchedRecoverable = false;
        for (const auto &entry : holes) {
            const auto hole = entry.toObject();
            if (hole.value(u"label").toString() != label || hole.value(u"axis").toString() != u"diameter") continue;
            const double recovery = hole.value(u"recoveredIdMm").toDouble();
            if (recovery <= 0 || hole.value(u"expandedIdMm").toDouble() <= 0) continue; // molded/trim-to-fit
            matchedRecoverable = true;
            const double supply = hole.value(coated ? u"coatedSuppliedMinMm" : u"expandedIdMm").toDouble();
            if (supply <= 0) {
                fit.condition += Tr::tr(" Harness end %1: controlled minimum coated opening is missing.").arg(label);
                missingRecoverableOutlet = true;
                continue;
            }
            if (outlet.diameter.minimumMm && *outlet.diameter.minimumMm > 0) {
                const double grip = *outlet.diameter.minimumMm - recovery;
                const auto result = bootRecoveryMargin(*outlet.diameter.minimumMm, recovery);
                const auto band = result == RecoveryMargin::Outside ? Tr::tr("failure") :
                    result == RecoveryMargin::Warning ? Tr::tr("warning") : Tr::tr("margin clear");
                const auto delta = (grip >= 0 ? u"+"_s : QString()) + QString::number(grip, 'f', 5);
                summary = Tr::tr("%1 %2 %3 mm").arg(label,band,delta);
                if (outlet.diameter.estimated) summary.prepend(Tr::tr("Estimated "));
                if (result == RecoveryMargin::Outside) {
                    if (outlet.diameter.estimated) estimatedFailure = true;
                    else fit.status = Status::DoesNotFit;
                }
                fit.condition += u' ' + summary;
            }
            if (outlet.diameter.maximumMm && supply <= *outlet.diameter.maximumMm * (1 + marginPercent / 100)) {
                fit.condition += Tr::tr(" %1 passage fails strict clearance.").arg(label);
                if (outlet.diameter.estimated) estimatedFailure = true;
                else fit.status = Status::DoesNotFit;
            }
            if (!outlet.diameter.minimumMm || !outlet.diameter.maximumMm) {
                fit.condition += Tr::tr(" Harness end %1: measure the minimum and maximum finished OD.").arg(label);
                missingRecoverableOutlet = true;
                continue;
            }
            const double margin = *outlet.diameter.minimumMm - recovery;
            const auto state = bootRecoveryMargin(*outlet.diameter.minimumMm, recovery);
            const double clearance = supply - *outlet.diameter.maximumMm * (1 + marginPercent / 100);
            const bool measured = !outlet.diameter.estimated;
            if (measured) includeMargin(margin);
            fit.condition += Tr::tr(" Harness end %1: %2 mm recovery margin, %3 mm supplied clearance (%4).")
                .arg(label).arg(margin).arg(clearance).arg(measured ? Tr::tr("measured") : Tr::tr("estimated"));
            if (state == RecoveryMargin::Warning)
                fit.condition += Tr::tr(" Warning: harness-end recovery margin is below 2 mm.");
            if (state == RecoveryMargin::Outside || clearance <= 0) {
                fit.condition += Tr::tr(" Outside requested harness-end margin or supplied opening.");
                if (measured) fit.status = Status::DoesNotFit;
                else if (fit.status != Status::DoesNotFit) fit.status = Status::Unknown;
            }
        }
        if (!matchedRecoverable && hasRecoverableBootOpening(boot)) missingRecoverableOutlet = true;
        // A chart entry may have a documented J recovery without a usable
        // native opening pair. Show the comparison and keep the fit on hold.
        if (!matchedRecoverable && label==u"J" && outlet.diameter.minimumMm && evidence.size()==1) {
            const auto limit = evidence.first().toObject();
            bool ok = false;
            const double recovery = limit.value(u"J_free").toString().toDouble(&ok);
            if (limit.value(u"article").toString()!=exactOrder || !ok || !std::isfinite(recovery) || recovery<=0) continue;
            const double grip = *outlet.diameter.minimumMm - recovery;
            const auto state = bootRecoveryMargin(*outlet.diameter.minimumMm,recovery);
            if (state==RecoveryMargin::Missing) continue;
            const auto band = state==RecoveryMargin::Outside ? Tr::tr("failure") :
                state==RecoveryMargin::Warning ? Tr::tr("warning") : Tr::tr("margin clear");
            const auto delta = (grip>=0 ? u"+"_s : QString()) + QString::number(grip,'f',5);
            summary = Tr::tr("J %1 %2 mm").arg(band,delta);
            if (outlet.diameter.estimated) summary.prepend(Tr::tr("Estimated "));
            fit.condition += u' ' + summary + Tr::tr(" Chart recovery only. Confirm the exact supplied opening, coating and installation path before selection.");
            missingRecoverableOutlet = true;
            if (state==RecoveryMargin::Outside && outlet.diameter.estimated) estimatedFailure = true;
            if (fit.status==Status::Fits) fit.status=Status::Conditional;
        }
    }
    if (outlets.empty() && !holes.isEmpty()) fit.condition += Tr::tr(" J: finished bundle OD and route obstruction unknown.");
    if (restricted) return {State::Held, fit, minimumRecovery, estimatedFailure, false, summary, routeNote};
    const auto hold = details.value(u"applicationHold").toString();
    if (boot.value(u"verification").toString() == u"conflict" || !hold.isEmpty() || details.contains(u"technicalDispute")) {
        fit.condition += Tr::tr(" Selection held: %1").arg(hold.isEmpty() ? Tr::tr("Conflicting technical evidence requires disposition.") : hold);
        return {State::Held, fit, minimumRecovery, estimatedFailure, supplierLead, summary, routeNote};
    }
    // Keep existing exact application references available for manual planning.
    // Supplier-only leads stay pending, regardless of dimensional estimates.
    if (supplierLead && !documentedApplication && fit.status != Status::DoesNotFit)
        return {State::AdditionalInformation, fit, minimumRecovery, estimatedFailure, true, summary, routeNote};
    const auto material = boot.value(u"material").toString().toCaseFolded();
    const auto openings = boot.value(u"openings").toArray();
    const bool shrink = std::any_of(openings.begin(), openings.end(), [](const QJsonValue &v) {
        return v.toObject().value(u"expandedIdMm").toDouble() > 0 && v.toObject().value(u"recoveredIdMm").toDouble() > 0;
    });
    const bool molded = details.value(u"fixedHousingApplication").toBool() || (!shrink && (material.contains(u"pvc") || material.contains(u"rubber")));
    if (molded && !documentedApplication &&
        (!boot.value(u"compatibleConnectors").toArray().isEmpty() || !details.value(u"bootApplications").toArray().isEmpty())) {
        fit.condition = Tr::tr("The documented molded or rubber boot application is for a different housing or mounting interface.");
        return {State::Incompatible, fit};
    }
    if (fit.status == Status::DoesNotFit || fit.status == Status::NotApplicable)
        return {State::Incompatible, fit, minimumRecovery, false, false, summary};
    if (estimatedFailure) return {State::AdditionalInformation, fit, minimumRecovery, true, false, summary};
    if (!details.value(u"installedFit").toArray().isEmpty()) {
        const auto interface = catalogReference(housing);
        const auto adapterRef = adapter ? catalogReference(*adapter) : QString();
        for (const auto &value : details.value(u"installedFit").toArray()) {
            const auto record = value.toObject();
            if (record.value(u"housingRef").toString()!=interface || record.value(u"adapterRef").toString()!=adapterRef) continue;
            const auto qualification = qualifyInstallation(boot,record,outlets,marginPercent);
            fit.condition += u' ' + qualification.description();
            if (qualification.state()==CheckState::Fail && !fit.drawingUrl.isEmpty() && !estimatedFailure)
                return {State::Incompatible,{Status::DoesNotFit,fit.condition,fit.drawingUrl},minimumRecovery};
            if (qualification.state()==CheckState::Unknown && fit.status==Status::Fits)
                fit.status=Status::Conditional;
            if (qualification.state()==CheckState::Pass) {
                if (fit.status==Status::Fits && !missingRecoverableOutlet && documentedApplication)
                    return {State::Recommended,fit,minimumRecovery};
            }
        }
    }
    if (fit.status == Status::Fits) {
        fit.status = Status::Conditional;
        fit.condition += Tr::tr(" Confirm the exact installation process, adhesive, materials and operating conditions.");
    }
    if (documentedApplication) {
        if (molded) fit.condition = Tr::tr("Confirm mounting restrictions and the molded boot tail trim. ") + fit.condition;
        return {State::DocumentedApplication, fit, minimumRecovery, false, false, summary};
    }
    if (fit.status == Status::Conditional && !missingRecoverableOutlet) return {State::DimensionalCandidate, fit, minimumRecovery, false, false, summary};
    if (missingRecoverableOutlet) fit.status = Status::Unknown;
    return {State::AdditionalInformation, fit, minimumRecovery, false, false, summary};
}

std::optional<RoundedBootContour> roundedBootContour(double width, double height, double radius)
{
    if (!std::isfinite(width) || !std::isfinite(height) || !std::isfinite(radius)
        || width <= 0 || height <= 0 || radius < 0 || radius > std::min(width, height) / 2) return std::nullopt;
    const double perimeter = 2 * (width + height - 4 * radius) + 2 * std::numbers::pi * radius;
    return RoundedBootContour{perimeter, perimeter / std::numbers::pi,
        std::hypot(width - 2 * radius, height - 2 * radius) + 2 * radius};
}

InstalledBootFit screenBootGeometry(const QJsonObject &housing, const QJsonObject &boot, double marginPercent)
{
    using Status = InstalledBootStatus;
    const auto details = housing.value(u"details").toObject();
    if (housing.value(u"type").toString() == u"header" || details.value(u"integralContact").toBool())
        return {Status::NotApplicable, Tr::tr("No cable-side boot interface."), {}};
    const auto rear = details.value(u"rearBootGeometry").toObject();
    const auto opening = boot.value(u"details").toObject().value(u"housingOpeningGeometry").toObject();
    const auto profile = rear.value(u"profile").toString();
    if (rear.isEmpty()) {
        QString reason = Tr::tr("H: minimum effective seat, usable length and maximum route obstruction unknown. Verify latch, retention, clocking, coating and installation process.");
        const auto cad = details.value(u"cadComparison").toObject();
        const auto spans = cad.value(u"vertexSpanMm").toArray();
        if (spans.size() == 3)
            reason += Tr::tr(" Nominal CAD vertex spans %1 x %2 x %3 mm provide a comparison envelope only.")
                .arg(spans[0].toDouble()).arg(spans[1].toDouble()).arg(spans[2].toDouble());
        return {Status::Unknown, reason, cad.value(u"sourceUrl").toString()};
    }
    // The rigid pass-over envelope is evaluated separately from seat perimeter.
    // Equivalent diameter is useful for review only, since non-round retention
    // needs the actual contour and installation evidence.
    if ((!rear.value(u"drawingUrl").toString().isEmpty() || !rear.value(u"measurementSource").toString().isEmpty())
        && std::isfinite(marginPercent) && marginPercent >= 0) {
        const auto seat = roundedBootContour(rear.value(u"seatWidthMinMm").toDouble(),
            rear.value(u"seatHeightMinMm").toDouble(), rear.value(u"seatRadiusMaxMm").toDouble(-1));
        const auto span = roundedBootContour(rear.value(u"passOverWidthMaxMm").toDouble(),
            rear.value(u"passOverHeightMaxMm").toDouble(), rear.value(u"passOverRadiusMinMm").toDouble(-1));
        const double perimeter = rear.value(u"seatPerimeterMinMm").toDouble(seat ? seat->perimeterMm : 0);
        const double passOver = rear.value(u"passOverDiameterMaxMm").toDouble(span ? span->rigidClearanceDiameterMm : 0);
        const bool coated = boot.value(u"details").toObject().value(u"coating").toString().contains(u"precoat", Qt::CaseInsensitive);
        for (const auto &entry : boot.value(u"openings").toArray()) {
            const auto hole = entry.toObject();
            if (hole.value(u"label").toString() != u"H" || hole.value(u"axis").toString() != u"diameter") continue;
            const double supply = hole.value(coated ? u"coatedSuppliedMinMm" : u"expandedIdMm").toDouble();
            const double recovery = hole.value(u"recoveredIdMm").toDouble();
            if (coated && supply <= 0)
                return {Status::Unknown, Tr::tr("Connector end: controlled minimum coated opening is missing."), rear.value(u"drawingUrl").toString()};
            if (passOver > 0 && supply > 0 && std::round(supply*1e6)<=std::round(passOver*(1+marginPercent/100)*1e6))
                return {Status::DoesNotFit,Tr::tr("H passage fails the measured clearance requirement."),rear.value(u"drawingUrl").toString()};
            if (profile==u"round" && perimeter>0 && recovery>0
                && bootRecoveryMargin(perimeter/std::numbers::pi,recovery)==RecoveryMargin::Outside)
                return {Status::DoesNotFit,Tr::tr("H recovery margin is below 1 mm."),rear.value(u"drawingUrl").toString()};
            if (perimeter <= 0 || passOver <= 0 || supply <= 0 || recovery <= 0) break;
            const double deq = perimeter / std::numbers::pi;
            const double clearance = supply - passOver * (1 + marginPercent / 100);
            // Supplied minimum is a guaranteed clear opening, not a maximum stretch limit.
            // These checks therefore remain conditional pending the installation drawing.
            const double recoveryMargin = deq - recovery;
            const auto recoveryState = bootRecoveryMargin(deq, recovery);
            if (clearance <= 0 || (profile == u"round" && recoveryState == RecoveryMargin::Outside))
                return {Status::DoesNotFit, Tr::tr("Connector end outside requirements. Supplied clearance %1 mm; seat equivalent diameter %2 mm; recovered opening %3 mm; recovery margin %4 mm (minimum 1 mm).")
                    .arg(clearance).arg(deq).arg(recovery).arg(recoveryMargin), rear.value(u"drawingUrl").toString()};
            QString condition = Tr::tr("Seat perimeter %1 mm (equivalent diameter %2 mm), rigid clearance diameter %3 mm, H supplied/recovered %4/%5 mm, clearance margin %6 mm. Connector-end recovery margin %7 mm. Confirm retention, usable seating length, stretch, coating, latch clearance and harness outlet fit.")
                .arg(perimeter).arg(deq).arg(passOver).arg(supply).arg(recovery).arg(clearance).arg(recoveryMargin);
            if (recoveryState == RecoveryMargin::Warning)
                condition += Tr::tr(" Warning: connector-end recovery margin is below 2 mm.");
            return {Status::Conditional, condition, rear.value(u"drawingUrl").toString()};
        }
    }
    if (profile.isEmpty() || opening.value(u"profile").toString() != profile || !std::isfinite(marginPercent)
        || marginPercent < 0 || rear.value(u"drawingUrl").toString().isEmpty()
        || opening.value(u"drawingUrl").toString().isEmpty())
        return {Status::Unknown, Tr::tr("Exact rear profile and matching supply-opening geometry are required."), {}};
    const QStringList axes = profile == u"round" ? QStringList{QStringLiteral("diameter")}
        : profile == u"rectangular" ? QStringList{QStringLiteral("width"), QStringLiteral("height")} : QStringList{};
    if (axes.isEmpty())
        return {Status::Unknown, Tr::tr("A controlled installation profile is required."), {}};
    double clearance = std::numeric_limits<double>::infinity();
    for (const QString &axis : axes) {
        const double supply = opening.value(axis).toDouble();
        const double passOver = rear.value(axis).toDouble();
        if (supply <= 0 || passOver <= 0)
            return {Status::Unknown, Tr::tr("Worst-case pass-over or supply size is missing for %1.").arg(axis), {}};
        clearance = std::min(clearance, supply - passOver * (1 + marginPercent / 100));
    }
    const auto url = opening.value(u"drawingUrl").toString();
    if (clearance <= 0)
        return {Status::DoesNotFit, Tr::tr("The documented orientation and path are short by %1 mm.").arg(-clearance), url};
    return {Status::Conditional, Tr::tr("Pass-over clearance %1 mm. Confirm seat, retention, latch access, assembly and outlets.")
        .arg(clearance), url};
}

} // namespace tbh::calc
