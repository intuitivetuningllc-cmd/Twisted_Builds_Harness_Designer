// SPDX-License-Identifier: GPL-3.0-or-later
#include "diagnostics/LocalDiagnostics.h"
#include "calc/Bundle.h"
#include "calc/Construction.h"
#include <QJsonArray>

#include <QHash>
#include <QSet>

#include <algorithm>

#include <cmath>
#include <numbers>

namespace tbh::calc {

double estimatedOuterDiameterMm(const Gauge &gauge)
{
    double solid = 0.0;
    if (gauge.system == GaugeSystem::Awg)
        solid = 0.127 * std::pow(92.0, (36.0 - gauge.value) / 39.0);
    else
        solid = std::sqrt(4.0 * std::max(0.0, gauge.value) / std::numbers::pi);
    return solid * 1.15 + 2 * 0.5;
}

WireDiameter wireOuterDiameter(const Library &library, const Wire &wire)
{
    const double measured = wire.extra.value(u"measuredOdMm").toDouble();
    if (measured > 0 && std::isfinite(measured) && !wire.extra.value(u"odMeasurementSource").toString().trimmed().isEmpty())
        return {measured, false};
    if (const WireType *type = library.wireType(wire.wireTypeId)) {
        if (const auto od = type->outerDiameterMm(wire.gauge))
            return {*od, type->extra.value(u"familyOdEstimate").toBool()};
    }
    return {estimatedOuterDiameterMm(wire.gauge), true};
}

BundleDiameter bundleDiameter(const Harness &harness, const Library &library, const std::vector<QString> &wireIds)
{
    diagnostics::Span operation(u"bundle.diameter", true);
    QHash<QString, const Wire *> wires;
    for (const Wire &w : harness.wires)
        wires.insert(w.id, &w);
    const QSet<QString> here(wireIds.begin(), wireIds.end());
    BundleDiameter result;
    double sumOfSquares = 0.0;
    // A bought cable whose conductors all run here is one jacket; its wires (and its shield)
    // are inside it. A built cable's shield is a braid over its wires: not counted.
    QSet<QString> inside;
    for (const Cable &c : harness.cables) {
        if (c.source == CableSource::Built) {
            if (c.shielded())
                inside.insert(c.shieldWireId);
            continue;
        }
        const bool allHere = std::all_of(c.wireIds.begin(), c.wireIds.end(), [&](const QString &id) {
            return here.contains(id) && !inside.contains(id);
        });
        if (!c.jacketOdMm || !allHere)
            continue;
        for (const QString &id : c.wireIds)
            inside.insert(id);
        if (c.shielded())
            inside.insert(c.shieldWireId);
        sumOfSquares += *c.jacketOdMm * *c.jacketOdMm;
        result.wireCount += int(c.wireIds.size());
    }
    for (const QString &id : wireIds) {
        const Wire *w = wires.value(id);
        if (!w || inside.contains(id))
            continue;
        const WireDiameter d = wireOuterDiameter(library, *w);
        sumOfSquares += d.odMm * d.odMm;
        ++result.wireCount;
        if (d.estimated)
            result.estimatedWireIds.push_back(id);
    }
    const double k = harness.settings.packingFactor > 0 ? harness.settings.packingFactor : 1.0;
    result.diameterMm = std::sqrt(sumOfSquares / k);
    return result;
}

std::optional<double> definedBundleDiameter(DefinedPacking arrangement, const std::vector<std::optional<double>> &maximumOds)
{
    if (maximumOds.empty()) return {};
    double sum = 0;
    for (const auto od : maximumOds) {
        if (!od || !std::isfinite(*od) || *od <= 0) return {};
        sum += *od;
    }
    if (arrangement == DefinedPacking::SideBySide) return sum;
    if (maximumOds.size() != 3 || maximumOds[0] != maximumOds[1] || maximumOds[1] != maximumOds[2]) return {};
    return *maximumOds.front() * (1 + 2 / std::sqrt(3.0));
}

BundleDiameter protectionBundleDiameter(const Harness &harness, const Library &library,
                                        const LayoutSegment &segment, const std::vector<QString> &wireIds)
{
    auto result = bundleDiameter(harness, library, wireIds);
    const auto accepted = currentAcceptedConstruction(harness, library);
    for (const auto &entry : accepted.value(u"runs").toArray()) {
        const auto run = entry.toObject();
        if (!run.value(u"segments").toArray().contains(segment.id)) continue;
        const double bare = run.value(u"bareOdMm").toDouble();
        if (bare > 0 && std::isfinite(bare)) {
            result.diameterMm = bare;
            result.acceptedConstruction = true;
        }
        break;
    }
    return result;
}

SleevingFit checkSleeving(const Sleeving &sleeving, double bundleMm, double marginPercent)
{
    const bool catalog = sleeving.extra.contains(u"catalogRef");
    if (!std::isfinite(bundleMm) || bundleMm <= 0 || !std::isfinite(marginPercent) || marginPercent < 0)
        return SleevingFit::Unknown;
    const auto low = sleeving.extra.value(u"applicationMinMm");
    const auto high = sleeving.extra.value(u"applicationMaxMm");
    if (high.isDouble() && bundleMm > high.toDouble()) return SleevingFit::TooSmall;
    if (low.isDouble() && bundleMm < low.toDouble()) return SleevingFit::BelowApplicationRange;
    if ((catalog || low.isDouble() || high.isDouble()) && sleeving.kind != SleevingKind::HeatShrink) {
        return low.isDouble() && high.isDouble() ? SleevingFit::Fits : SleevingFit::Unknown;
    }
    if (!std::isfinite(sleeving.innerDiameterMm) || sleeving.innerDiameterMm <= 0) return SleevingFit::Unknown;
    const double required = bundleMm * (1.0 + marginPercent / 100.0);
    if (sleeving.innerDiameterMm < required)
        return SleevingFit::TooSmall;
    if (sleeving.kind == SleevingKind::HeatShrink && (!sleeving.recoveredDiameterMm
        || !std::isfinite(*sleeving.recoveredDiameterMm) || *sleeving.recoveredDiameterMm <= 0
        || *sleeving.recoveredDiameterMm > sleeving.innerDiameterMm))
        return SleevingFit::Unknown;
    if (sleeving.kind == SleevingKind::HeatShrink && *sleeving.recoveredDiameterMm > bundleMm)
        return SleevingFit::ShrinkTooLoose;
    return SleevingFit::Fits;
}

SleevingFit checkSleevingRange(const Sleeving &sleeving, std::optional<double> low,
                              std::optional<double> high, double margin)
{
    if (low && high && *low > *high) return SleevingFit::Unknown;
    const auto maximum = high ? checkSleeving(sleeving, *high, margin) : SleevingFit::Unknown;
    if (maximum != SleevingFit::Fits && maximum != SleevingFit::Unknown) return maximum;
    const auto minimum = low ? checkSleeving(sleeving, *low, margin) : SleevingFit::Unknown;
    if (minimum != SleevingFit::Fits && minimum != SleevingFit::Unknown) return minimum;
    return maximum == SleevingFit::Fits && minimum == SleevingFit::Fits ? SleevingFit::Fits : SleevingFit::Unknown;
}

QString sleevingFamilyName(const Sleeving &sleeving)
{
    const auto family = sleeving.family.toCaseFolded();
    const auto material = sleeving.extra.value(u"material").toString().toCaseFolded();
    if (family.contains(u"dr-25")) return QStringLiteral("DR-25");
    if (family.contains(u"rt-375")) return QStringLiteral("Clear RT-375");
    if (family.contains(u"atum")) return QStringLiteral("Adhesive ATUM");
    if (family.contains(u"rnf-100")) return QStringLiteral("RNF-100");
    if (family.contains(u"nomex") || material.contains(u"nomex") || family.contains(u"roundit 2000 nx") ||
        family.contains(u"expando htns")) return QStringLiteral("Nomex");
    if (family.contains(u"fiberglass") || family.contains(u"insultherm") || material.contains(u"glass"))
        return QStringLiteral("Fiberglass");
    if (sleeving.kind == SleevingKind::SplitLoom || family.contains(u"split loom")) return QStringLiteral("Split loom");
    if (family.contains(u"pet") || material == u"polyester" || family.contains(u"flexo f6")) return QStringLiteral("PET");
    return sleeving.family;
}

SleevingFit checkSleevingInstallation(const Sleeving &sleeving, std::optional<double> minimumMm,
    std::optional<double> maximumMm, double marginPercent, double passOverMm)
{
    const auto result = checkSleevingRange(sleeving, minimumMm, maximumMm, marginPercent);
    if (!std::isfinite(passOverMm) || passOverMm < 0) return SleevingFit::Unknown;
    if (result != SleevingFit::Fits || passOverMm == 0) return result;
    if (sleeving.kind == SleevingKind::HeatShrink && minimumMm && sleeving.recoveredDiameterMm
        && *minimumMm <= *sleeving.recoveredDiameterMm) return SleevingFit::ShrinkTooLoose;
    const auto construction = sleeving.extra.value(u"construction").toString().toCaseFolded();
    if (sleeving.kind == SleevingKind::SplitLoom || construction.contains(u"split") || construction.contains(u"wrap"))
        return result;
    const double opening = sleeving.kind == SleevingKind::HeatShrink ? sleeving.innerDiameterMm
        : sleeving.extra.value(u"applicationMaxMm").toDouble(sleeving.innerDiameterMm);
    if (opening <= 0 || !std::isfinite(passOverMm)) return SleevingFit::Unknown;
    return opening > passOverMm * (1 + marginPercent / 100) ? result : SleevingFit::TooSmall;
}

double sleevingSizeOrder(const Sleeving &sleeving)
{
    return sleeving.kind == SleevingKind::HeatShrink ? sleeving.innerDiameterMm
        : sleeving.extra.value(u"applicationMaxMm").toDouble(sleeving.innerDiameterMm);
}

SleevingSizingPolicy sleevingSizingPolicy(const Sleeving &sleeving)
{
    const auto policy = sleeving.extra.value(u"sizingPolicy").toObject();
    if (sleeving.kind == SleevingKind::HeatShrink && policy.value(u"mode").toString() == u"largest-snug-recovery"
        && !policy.value(u"scope").toString().isEmpty() && !policy.value(u"sourceUrl").toString().isEmpty()
        && !policy.value(u"locator").toString().isEmpty())
        return SleevingSizingPolicy::LargestSnugRecovery;
    return SleevingSizingPolicy::SmallestSuitable;
}

bool preferSleeving(const Sleeving &candidate, const Sleeving &current, SleevingSizingPolicy policy)
{
    const double a = sleevingSizeOrder(candidate), b = sleevingSizeOrder(current);
    return policy == SleevingSizingPolicy::LargestSnugRecovery ? a > b : a < b;
}

SleevingRecommendation recommendSleeving(const Library &library, const QString &family, double bundleMm,
                                         double marginPercent, std::optional<double> minimumUnderlayMm,
                                         std::optional<SleevingSizingPolicy> ranking, double passOverMm)
{
    SleevingRecommendation result;
    result.requiredInnerDiameterMm = std::max(bundleMm, passOverMm) * (1.0 + marginPercent / 100.0);
    result.fit = SleevingFit::TooSmall;
    const auto belongs = [&](const Sleeving &entry) {
        return entry.family == family || sleevingFamilyName(entry) == family;
    };
    const auto policy = ranking.value_or(std::all_of(library.sleevings.begin(), library.sleevings.end(), [&](const Sleeving &entry) {
        return !belongs(entry) || sleevingSizingPolicy(entry) == SleevingSizingPolicy::LargestSnugRecovery;
    }) ? SleevingSizingPolicy::LargestSnugRecovery : SleevingSizingPolicy::SmallestSuitable);
    const auto documented = [](const Sleeving &entry) {
        const auto status = entry.extra.value(u"verification").toString();
        return entry.extra.contains(u"catalogRef") && (status == u"source-backed" || status == u"reviewed");
    };
    for (const Sleeving &s : library.sleevings) {
        if (!belongs(s))
            continue;
        const auto fit = checkSleevingInstallation(s, minimumUnderlayMm.value_or(bundleMm), bundleMm, marginPercent, passOverMm);
        if (fit != SleevingFit::Fits) {
            if (fit != SleevingFit::TooSmall) result.fit = fit;
            continue;
        }
        if (!result.sleeving || (ranking && documented(s) && !documented(*result.sleeving))
            || ((!ranking || documented(s) == documented(*result.sleeving)) && preferSleeving(s, *result.sleeving, policy)))
            result.sleeving = &s;
    }
    if (result.sleeving)
        result.fit = checkSleevingInstallation(*result.sleeving, minimumUnderlayMm.value_or(bundleMm), bundleMm, marginPercent, passOverMm);
    return result;
}

} // namespace tbh::calc
