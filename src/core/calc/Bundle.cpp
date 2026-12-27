// SPDX-License-Identifier: GPL-3.0-or-later
#include "calc/Bundle.h"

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
    if (const WireType *type = library.wireType(wire.wireTypeId)) {
        if (const auto od = type->outerDiameterMm(wire.gauge))
            return {*od, type->extra.value(u"familyOdEstimate").toBool()};
    }
    return {estimatedOuterDiameterMm(wire.gauge), true};
}

BundleDiameter bundleDiameter(const Harness &harness, const Library &library, const std::vector<QString> &wireIds)
{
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

SleevingFit checkSleeving(const Sleeving &sleeving, double bundleMm, double marginPercent)
{
    const bool catalog = sleeving.extra.contains(u"catalogRef");
    if (catalog && bundleMm <= 0)
        return SleevingFit::Unknown;
    if (catalog && sleeving.kind != SleevingKind::HeatShrink) {
        const auto low = sleeving.extra.value(u"applicationMinMm");
        const auto high = sleeving.extra.value(u"applicationMaxMm");
        if (high.isDouble() && bundleMm > high.toDouble())
            return SleevingFit::TooSmall;
        if (low.isDouble() && bundleMm < low.toDouble())
            return SleevingFit::BelowApplicationRange;
        return low.isDouble() && high.isDouble() ? SleevingFit::Fits : SleevingFit::Unknown;
    }
    const double required = bundleMm * (1.0 + marginPercent / 100.0);
    if (sleeving.innerDiameterMm < required)
        return SleevingFit::TooSmall;
    if (sleeving.kind == SleevingKind::HeatShrink && sleeving.recoveredDiameterMm
        && *sleeving.recoveredDiameterMm > bundleMm)
        return SleevingFit::ShrinkTooLoose;
    if (catalog && sleeving.kind == SleevingKind::HeatShrink && !sleeving.recoveredDiameterMm)
        return SleevingFit::Unknown;
    return SleevingFit::Fits;
}

SleevingRecommendation recommendSleeving(const Library &library, const QString &family, double bundleMm,
                                         double marginPercent, std::optional<double> minimumUnderlayMm)
{
    SleevingRecommendation result;
    result.requiredInnerDiameterMm = bundleMm * (1.0 + marginPercent / 100.0);
    auto size = [](const Sleeving &s) {
        return s.extra.value(u"applicationMaxMm").toDouble(s.innerDiameterMm);
    };
    for (const Sleeving &s : library.sleevings) {
        if (s.family != family)
            continue;
        if (s.extra.contains(u"catalogRef") ? (checkSleeving(s, bundleMm, marginPercent) != SleevingFit::Fits || (minimumUnderlayMm && checkSleeving(s,*minimumUnderlayMm,marginPercent)!=SleevingFit::Fits))
                                           : s.innerDiameterMm < result.requiredInnerDiameterMm)
            continue;
        // DR-25 documented guidance is largest candidate that still
        // recovers snugly; use drawing IDs and the project margin, not
        // the instruction's separate as-supplied OUTSIDE-diameter range.
        const bool dr25=s.family.endsWith(u"RAYCHEM DR-25") && s.extra.value(u"verification").toString()==u"source-backed";
        if (!result.sleeving || (dr25?size(s)>size(*result.sleeving):size(s)<size(*result.sleeving)))
            result.sleeving = &s;
    }
    if (result.sleeving)
        result.fit = checkSleeving(*result.sleeving, bundleMm, marginPercent);
    else {
        result.fit = SleevingFit::TooSmall;
        for(const auto &s:library.sleevings)if(s.family==family && checkSleeving(s,bundleMm,marginPercent)==SleevingFit::Unknown)result.fit=SleevingFit::Unknown;
    }
    return result;
}

} // namespace tbh::calc
