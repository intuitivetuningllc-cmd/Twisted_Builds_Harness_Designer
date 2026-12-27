// SPDX-License-Identifier: GPL-3.0-or-later
#include "calc/Qualification.h"
#include "calc/Protection.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QSet>
#include <cmath>

namespace tbh::calc {
namespace {
using namespace Qt::StringLiterals;
class Tr { Q_DECLARE_TR_FUNCTIONS(tbh::calc::Qualification) };

std::optional<double> value(const QJsonObject &record, QStringView key)
{
    const auto n = record.value(key);
    if (!n.isDouble() || !std::isfinite(n.toDouble())) return {};
    return n.toDouble();
}

std::optional<bool> flag(const QJsonObject &record, QStringView key)
{
    const auto v = record.value(key);
    return v.isBool() ? std::optional(v.toBool()) : std::nullopt;
}

void bounds(Qualification &result, const QString &label, std::optional<double> low, std::optional<double> high,
            std::optional<double> allowedLow, std::optional<double> allowedHigh)
{
    const bool valid = !(low && high && *low>*high) && !(allowedLow && allowedHigh && *allowedLow>*allowedHigh)
        && !(low && allowedLow && *low<*allowedLow) && !(high && allowedHigh && *high>*allowedHigh);
    if (!valid) result.check(label,false);
    else if (!low || !high || !allowedLow || !allowedHigh) result.check(label,{});
}

void passage(Qualification &result, const QString &label, std::optional<double> supplied, std::optional<double> loss,
             std::optional<double> passOver, double allowance)
{
    if ((supplied && *supplied<=0) || (passOver && *passOver<=0) || (loss && *loss<0)
        || !std::isfinite(allowance) || allowance<0) {
        result.check(label,false);
        return;
    }
    if (!supplied || !loss || !passOver) {
        result.check(label,{});
        return;
    }
    // Use the same micrometre subdivision on both sides, with no display rounding.
    const auto dimension = [](double mm) { return std::round(mm * 1e6); };
    result.check(label,dimension(*supplied)-dimension(*loss)>dimension(*passOver*(1+allowance/100)));
}

void grip(Qualification &result, const QString &label, std::optional<double> seat, std::optional<double> recovery)
{
    if (!seat || !recovery) {
        result.check(label,{});
        return;
    }
    const auto margin = bootRecoveryMargin(*seat,*recovery);
    result.check(label,margin!=RecoveryMargin::Outside && margin!=RecoveryMargin::Missing);
    if (margin==RecoveryMargin::Warning) result.warnings << label;
}
}

void Qualification::check(const QString &name, std::optional<bool> condition)
{
    if (!condition) pending << name;
    else if (!*condition) failed << name;
}

CheckState Qualification::state() const
{
    if (!failed.isEmpty()) return CheckState::Fail;
    if (!pending.isEmpty()) return CheckState::Unknown;
    if (!warnings.isEmpty()) return CheckState::Warning;
    return CheckState::Pass;
}

QString Qualification::description() const
{
    QStringList details;
    if (!failed.isEmpty()) details << Tr::tr("Outside limits · %1").arg(failed.join(u", "_s));
    if (!pending.isEmpty()) details << Tr::tr("Verify · %1").arg(pending.join(u", "_s));
    if (!warnings.isEmpty()) details << Tr::tr("Recovery warning · %1").arg(warnings.join(u", "_s));
    if (details.isEmpty()) return Tr::tr("All applicable checks passed.");
    return details.join(u" · "_s);
}

Qualification qualifyInstallation(const QJsonObject &boot, const QJsonObject &drawing,
                                  const std::vector<BootOutlet> &outlets, double marginPercent)
{
    Qualification result;
    const auto details = boot.value(u"details").toObject();
    const auto profile = drawing.value(u"profile").toString();
    const bool rectangular = profile.startsWith(u"rectangular-");
    const bool shrink = profile.endsWith(u"-shrink");
    const bool coated = details.value(u"coating").toString().contains(u"precoat",Qt::CaseInsensitive);
    const auto suppliedKey = coated ? QStringView(u"coatedSuppliedMinMm") : QStringView(u"suppliedMinMm");
    const auto angle = boot.value(u"bootKind").toString();
    const QHash<QString,int> orientations{{u"straight"_s,0},{u"45-degree"_s,45},{u"70-degree"_s,70},{u"90-degree"_s,90}};
    const auto orientation = value(drawing,u"orientationDeg");
    result.check(Tr::tr("orientation"),orientation && orientations.contains(angle)
                 ? std::optional(*orientation==orientations.value(angle)) : std::nullopt);
    result.check(Tr::tr("profile"),profile==u"round-shrink" || profile==u"round-molded"
                 || profile==u"rectangular-shrink" || profile==u"rectangular-molded");
    result.check(Tr::tr("assembly sequence"),!drawing.value(u"assemblySequence").toString().trimmed().isEmpty()
                 ? std::optional(true) : std::nullopt);
    result.check(Tr::tr("retention"),flag(drawing,u"retentionVerified"));
    result.check(Tr::tr("latch travel"),flag(drawing,u"clearanceVerified"));
    result.check(Tr::tr("clocking"),flag(drawing,u"clockingVerified"));
    result.check(Tr::tr("process"),flag(drawing,u"processVerified"));
    result.check(Tr::tr("process conditions"),!drawing.value(u"processConditions").toString().trimmed().isEmpty()
                 ? std::optional(true) : std::nullopt);
    if (details.value(u"lipped").toBool()) result.check(Tr::tr("lip engagement"),flag(drawing,u"lipVerified"));
    if (rectangular) result.check(Tr::tr("corner clearance"),flag(drawing,u"cornersVerified"));
    if (shrink || coated) result.check(Tr::tr("adhesive and cure"),flag(drawing,u"adhesiveVerified"));
    else result.check(Tr::tr("trim and retention"),flag(drawing,u"trimVerified"));
    const auto bend = value(drawing,u"bendRadiusMm"), requiredBend = value(drawing,u"minimumBendRadiusMm");
    result.check(Tr::tr("bend radius"),bend && requiredBend ? std::optional(*requiredBend>0 && *bend>=*requiredBend) : std::nullopt);
    const auto length = value(drawing,u"engagementMinMm"), needed = value(drawing,u"requiredEngagementMm");
    result.check(Tr::tr("retained length"),length && needed ? std::optional(*needed>0 && *length>=*needed) : std::nullopt);
    bounds(result,Tr::tr("service temperature"),value(drawing,u"operatingMinC"),value(drawing,u"operatingMaxC"),
           value(boot,u"serviceMinC"),value(boot,u"serviceMaxC"));
    if (shrink) {
        const auto processTemp = value(drawing,u"installationTemperatureC");
        bounds(result,Tr::tr("installation temperature"),processTemp,processTemp,
               value(drawing,u"installationMinC"),value(drawing,u"installationMaxC"));
    }
    const auto axes = rectangular ? drawing.value(u"mountingAxes").toObject()
                                  : QJsonObject{{u"diameter"_s,drawing}};
    const auto labels = rectangular ? QStringList{u"width"_s,u"height"_s} : QStringList{u"diameter"_s};
    const auto openings = boot.value(u"openings").toArray();
    const auto findOpening = [&](QStringView name,QStringView axis) {
        QJsonObject found;
        for (const auto &entry : openings) {
            const auto hole = entry.toObject();
            if (hole.value(u"label").toString()!=name || hole.value(u"axis").toString()!=axis) continue;
            if (!found.isEmpty()) result.check(Tr::tr("ambiguous opening %1").arg(name),false);
            found = hole;
        }
        return found;
    };
    for (const auto &axis : labels) {
        const auto a = axes.value(axis).toObject();
        const auto name = u"H "_s+axis;
        const auto hole = findOpening(u"H",axis);
        const auto seat = value(a,u"seatMinMm");
        bounds(result,name+Tr::tr(" seat"),seat,value(a,u"seatMaxMm"),value(a,u"allowedSeatMinMm"),value(a,u"allowedSeatMaxMm"));
        auto supplied = value(a,suppliedKey);
        const auto opening = value(hole,coated ? QStringView(u"coatedSuppliedMinMm") : QStringView(u"expandedIdMm"));
        if (supplied && opening) supplied = std::min(*supplied,*opening);
        else if (shrink) result.check(name+Tr::tr(" supplied opening"),{});
        passage(result,name+Tr::tr(" passage"),supplied,value(a,u"entryLossMm"),value(a,u"passOverMaxMm"),marginPercent);
        if (shrink) grip(result,name+Tr::tr(" grip"),seat,value(hole,u"recoveredIdMm"));
    }
    const auto limits = drawing.value(u"outlets").toArray();
    const auto routes = drawing.value(u"outletRoutes").toObject();
    QSet<QString> assigned;
    for (const auto &outlet : outlets) {
        const auto label = outlet.opening.isEmpty() && limits.size()==1
            ? limits.first().toObject().value(u"label").toString() : outlet.opening;
        if (label.isEmpty() || assigned.contains(label)) {
            result.check(Tr::tr("individual outlet mapping"),{});
            continue;
        }
        assigned.insert(label);
        QJsonObject limit;
        for (const auto &entry : limits) {
            if (entry.toObject().value(u"label").toString()!=label) continue;
            if (!limit.isEmpty()) result.check(Tr::tr("ambiguous outlet %1").arg(label),false);
            limit=entry.toObject();
        }
        const auto route = routes.value(label).toObject();
        const auto hole = findOpening(label,u"diameter");
        const auto &od = outlet.diameter;
        if (od.estimated) result.check(label+Tr::tr(" measured finished OD"),{});
        bounds(result,label+Tr::tr(" substrate"),od.minimumMm,od.maximumMm,
               value(limit,u"substrateMinMm"),value(limit,u"substrateMaxMm"));
        const auto obstruction = value(route,u"passOverMaxMm");
        if (obstruction && od.maximumMm && *obstruction<*od.maximumMm)
            result.check(label+Tr::tr(" route envelope"),false);
        passage(result,label+Tr::tr(" passage"),value(hole,coated ? QStringView(u"coatedSuppliedMinMm") : QStringView(u"expandedIdMm")),
                value(route,u"entryLossMm"),obstruction,marginPercent);
        if (shrink) grip(result,label+Tr::tr(" grip"),od.minimumMm,value(hole,u"recoveredIdMm"));
    }
    if (outlets.empty() || qsizetype(assigned.size())!=limits.size()) result.check(Tr::tr("all outlet branches"),{});
    for (const auto &v : openings) {
        const auto label = v.toObject().value(u"label").toString();
        if (label!=u"H" && !assigned.contains(label)) result.check(label+Tr::tr(" untied opening"),{});
    }
    return result;
}

} // namespace tbh::calc
