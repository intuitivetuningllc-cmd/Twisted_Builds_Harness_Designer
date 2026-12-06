// SPDX-License-Identifier: GPL-3.0-or-later
#include "calc/Protection.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace tbh::calc {
namespace {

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

SleevingFit intervalFit(const Sleeving &sleeving, double low, double high, double margin)
{
    const auto maximumFit = checkSleeving(sleeving, high, margin);
    if (maximumFit != SleevingFit::Fits)
        return maximumFit;
    return checkSleeving(sleeving, low, margin);
}

std::optional<double> addWall(std::optional<double> underlay, const Sleeving *sleeving)
{
    if (!underlay || !sleeving)
        return std::nullopt;
    const double wall = sleeving->extra.value(u"wallMm").toDouble();
    if (wall <= 0)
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

ProtectionStack evaluateProtection(const LayoutSegment &segment, const Library &library,
                                   const BundleDiameter &bundle, double marginPercent)
{
    ProtectionStack result;
    const double length = std::max(0.0, segment.lengthMm);
    std::vector<double> bounds{0, length};
    std::vector<const Sleeving *> parts;
    for (const auto &layer : segment.protectionLayers) {
        auto &fit = result.layers.emplace_back();
        fit.interval = protectionCoverage(layer, length);
        fit.coverageFits = protectionCoverageFits(layer, length);
        const Sleeving *part = library.sleeving(layer.sleevingId);
        parts.push_back(part);
        fit.cutLengthMm = protectionCutLength(part, fit.interval.lengthMm());
        if (part)
            fit.installationConflict = hasInstallationConflict(*part, layer);
        bounds.insert(bounds.end(), {fit.interval.startMm, fit.interval.endMm});
    }
    std::sort(bounds.begin(), bounds.end());
    bounds.erase(std::unique(bounds.begin(), bounds.end()), bounds.end());
    std::vector<bool> unknownUnderlay(result.layers.size(), false);
    std::vector<bool> unknownOuter(result.layers.size(), false);
    std::optional<double> bare = bundle.diameterMm > 0 ? std::optional(bundle.diameterMm) : std::nullopt;
    if (!segment.sleevingId.isEmpty())
        bare = addWall(bare, library.sleeving(segment.sleevingId));
    for (size_t j = 1; j < bounds.size(); ++j) {
        ProtectionSection section{{bounds[j - 1], bounds[j]}, bare, {}};
        const double middle = std::midpoint(bounds[j - 1], bounds[j]);
        for (size_t i = 0; i < result.layers.size(); ++i) {
            auto &fit = result.layers[i];
            const auto &layer = segment.protectionLayers[i];
            if (middle < fit.interval.startMm || middle >= fit.interval.endMm)
                continue;
            section.layerIds.push_back(layer.id);
            if (layer.measuredUnderlayMm)
                section.outerDiameterMm = layer.measuredUnderlayMm;
            if (const auto underlay = section.outerDiameterMm) {
                fit.minimumUnderlayMm = std::min(fit.minimumUnderlayMm.value_or(*underlay), *underlay);
                fit.maximumUnderlayMm = std::max(fit.maximumUnderlayMm.value_or(*underlay), *underlay);
            } else {
                unknownUnderlay[i] = true;
            }
            if (!layer.sleevingId.isEmpty())
                section.outerDiameterMm = addWall(section.outerDiameterMm, parts[i]);
            if (section.outerDiameterMm)
                fit.maximumInstalledMm = std::max(fit.maximumInstalledMm.value_or(0), *section.outerDiameterMm);
            else
                unknownOuter[i] = true;
        }
        result.sections.push_back(std::move(section));
    }
    for (size_t i = 0; i < result.layers.size(); ++i) {
        auto &fit = result.layers[i];
        const auto &layer = segment.protectionLayers[i];
        const Sleeving *part = parts[i];
        if (unknownUnderlay[i]) {
            fit.minimumUnderlayMm.reset();
            fit.maximumUnderlayMm.reset();
        }
        if (unknownOuter[i])
            fit.maximumInstalledMm.reset();
        if (part && fit.maximumUnderlayMm)
            fit.fit = intervalFit(*part, *fit.minimumUnderlayMm, *fit.maximumUnderlayMm, marginPercent);
        if ((segment.protectionLocked || layer.sizing == ProtectionSizing::Locked) && layer.hasLockBaseline) {
            fit.lockChanged = (layer.lockedFit >= 0 && layer.lockedFit != int(fit.fit))
                || layer.lockedUnderlayMm.has_value() != fit.maximumUnderlayMm.has_value()
                || (layer.lockedUnderlayMm && fit.maximumUnderlayMm
                    && std::abs(*layer.lockedUnderlayMm - *fit.maximumUnderlayMm) > 1e-7);
        }
        if (!part || !fit.maximumUnderlayMm || !fit.coverageFits
            || (fit.fit == SleevingFit::Fits && !fit.installationConflict)
            || (!layer.measuredUnderlayMm && !bundle.estimatedWireIds.empty()))
            continue;
        const Sleeving *candidate = nullptr;
        for (const Sleeving &entry : library.sleevings) {
            if (entry.id == part->id || entry.kind != part->kind || entry.family != part->family
                || entry.extra.value(u"catalogConstruction") != part->extra.value(u"catalogConstruction")
                || entry.approximate || hasInstallationConflict(entry, layer)
                || intervalFit(entry, *fit.minimumUnderlayMm, *fit.maximumUnderlayMm, marginPercent) != SleevingFit::Fits)
                continue;
            const auto size = [](const Sleeving &p) { return p.extra.value(u"applicationMaxMm").toDouble(p.innerDiameterMm); };
            if (!candidate || size(entry) < size(*candidate))
                candidate = &entry;
        }
        if (candidate)
            fit.suggestedSleevingId = candidate->id;
    }
    return result;
}

} // namespace tbh::calc
