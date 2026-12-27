// SPDX-License-Identifier: GPL-3.0-or-later
#include "calc/LabelFit.h"
#include "model/Library.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QSet>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>

namespace tbh::calc {
namespace {
class Tr { Q_DECLARE_TR_FUNCTIONS(tbh::calc::LabelFit) };
std::optional<double> value(const QJsonObject &o, QStringView key, bool zero = false)
{
    const auto v = o.value(key);
    const double n = v.toDouble();
    return v.isDouble() && std::isfinite(n) && (zero ? n >= 0 : n > 0) ? std::optional(n) : std::nullopt;
}
bool documented(const QJsonObject &r)
{
    const auto v=r.value(u"verification").toString();
    return v==u"source-backed"||v==u"reviewed";
}
LabelFitCheck limit(std::optional<double> required, std::optional<double> available,
                    bool estimated, bool upperBoundOnly = false)
{
    LabelFitCheck c{LabelFitState::Unknown,required,available};
    if (!required || !available) return c;
    if (*required > *available)
        c.state=estimated?LabelFitState::Estimated:LabelFitState::Fails;
    else if (!upperBoundOnly)
        c.state=estimated?LabelFitState::Estimated:LabelFitState::Fits;
    return c;
}
std::optional<double> routePrefix(const Harness &h, const LayoutSegment &s, const LabelAnchor &a)
{
    if(!std::isfinite(a.datumOffsetMm) || a.datumOffsetMm<0) return {};
    const auto n=std::find_if(h.layoutNodes.begin(),h.layoutNodes.end(),[&](const auto &x){
        return x.id==a.nodeId&&x.type==LayoutNodeType::Connector&&x.refId==a.connectorId;
    });
    if(n==h.layoutNodes.end())return {};
    QString node=n->id;
    QSet<QString> used{node};
    double length=a.datumOffsetMm;
    for(const auto &id:a.route){
        const auto edge=std::find_if(h.layoutSegments.begin(),h.layoutSegments.end(),[&](const auto &x){return x.id==id;});
        if(edge==h.layoutSegments.end()||edge->id==s.id||edge->lengthMm<=0)return {};
        if(edge->nodeA==node)node=edge->nodeB;
        else if(edge->nodeB==node)node=edge->nodeA;
        else return {};
        if(used.contains(node))return {};
        used.insert(node);
        length+=edge->lengthMm;
    }
    if(node!=(a.fromNodeB?s.nodeB:s.nodeA))return {};
    return length;
}
}

LabelGeometry labelGeometry(const LayoutAccessory &label,const ProtectionStack &stack,double ll,double upper)
{
    LabelGeometry g;
    auto info=label.extra.value(u"labelSizing").toObject();
    if(!constructionMeasurementsCurrent(info,stack))
        for(const auto key:{u"measuredSubstrateOdMm",u"measuredPerimeterMm",u"radialBuildMm",u"measuredCoveredOdMm",u"localProtrusionOdMm",
             u"clearanceMm",u"measuredMinimumOdMm",u"measuredEndAOdMm",u"measuredEndBOdMm",u"installedReservedPerimeterMm"})info.remove(key);
    const double center=label.offsetMm, l=center-ll/2, r=center+ll/2;
    g.substrate=localProtectionDiameter(stack,l,r);
    // The bundle/stack is a model, not a measured geometry. New label callers
    // request estimate-aware sections (including local anchor radial build).
    if(auto od=value(info,u"measuredSubstrateOdMm"))
        g.substrate={od,od,false};
    if(auto p=value(info,u"measuredPerimeterMm"))g.usablePerimeterMm=p;
    else if(g.substrate.minimumMm){
        g.usablePerimeterMm=std::numbers::pi * *g.substrate.minimumMm;
        g.perimeterEstimated=g.substrate.estimated;
        if(auto reserve=value(info,u"installedReservedPerimeterMm",true))
            g.usablePerimeterMm=std::max(0.0,*g.usablePerimeterMm-*reserve);
        else g.perimeterUpperBound=true; // full circumference is only the upper bound on usable area
    }
    if(auto wall=value(info,u"radialBuildMm",true);wall&&g.substrate.maximumMm){
        g.overMarkerMaximumMm=*g.substrate.maximumMm+2 * *wall;
        g.envelopeEstimated=g.substrate.estimated;
    }
    if(auto measured=value(info,u"measuredCoveredOdMm")){
        g.overMarkerMaximumMm=measured;
        g.envelopeEstimated=false;
    }
    // A knot/other nonuniform protrusion is a separate measured pass-over
    // envelope, not extra uniform circumference. It never improves perimeter.
    if(auto protrusion=value(info,u"localProtrusionOdMm");protrusion&&g.overMarkerMaximumMm)
        g.overMarkerMaximumMm=std::max(*g.overMarkerMaximumMm,*protrusion);
    const auto coverSurface=localProtectionDiameter(stack,center-upper/2,center+upper/2);
    if(auto pass=value(info,u"clearanceMm");pass&&g.overMarkerMaximumMm)
        g.installationMaximumMm=std::max(*pass,*g.overMarkerMaximumMm);
    else if(info.value(u"installationPath").toString()==u"local-only"&&g.overMarkerMaximumMm&&coverSurface.maximumMm) {
        g.installationMaximumMm=std::max(*g.overMarkerMaximumMm,*coverSurface.maximumMm);
        g.envelopeEstimated |= coverSurface.estimated;
    }
    // Contact zones use the two end intervals of the minimum/upper coverage.
    // A measured completed diameter of both zones (legacy field) replaces the model.
    if(upper>ll){
        const double a=center-upper/2,b=center+upper/2;
        const auto ea=localProtectionDiameter(stack,a,l);
        const auto eb=localProtectionDiameter(stack,r,b);
        g.endAContactMm=ea.minimumMm;g.endBContactMm=eb.minimumMm;
        g.envelopeEstimated |= ea.estimated||eb.estimated;
        if(auto both=value(info,u"measuredMinimumOdMm")){
            g.endAContactMm=both;g.endBContactMm=both;
        }
        if(auto aMeasured=value(info,u"measuredEndAOdMm"))g.endAContactMm=aMeasured;
        if(auto bMeasured=value(info,u"measuredEndBOdMm"))g.endBContactMm=bMeasured;
        if((value(info,u"measuredMinimumOdMm")||(value(info,u"measuredEndAOdMm")&&value(info,u"measuredEndBOdMm")))
            &&value(info,u"measuredCoveredOdMm")&&value(info,u"clearanceMm"))g.envelopeEstimated=false;
    }
    return g;
}

LabelTextDimensions labelTextDimensions(const QJsonObject &info)
{
    LabelTextDimensions t;
    t.printWidthMm=value(info,u"printWidthMm");
    if(!t.printWidthMm&&info.value(u"labelFitVersion").toInt()!=1)t.printWidthMm=value(info,u"legendMm");
    const bool measuredBasis=info.value(u"measurementBasisReviewed").toBool(true);
    if(measuredBasis)t.printHeightMm=value(info,u"measuredPrintHeightMm");
    if(!t.printHeightMm)t.printHeightMm=value(info,u"suggestedHeightMm");
    t.printWidthEstimated=info.value(u"printedSource").toString()!=u"measured";
    t.printHeightEstimated=!measuredBasis||!value(info,u"measuredPrintHeightMm");
    if(measuredBasis){
        t.installedWidthMm=value(info,u"installedTextWidthMm");
        t.installedHeightMm=value(info,u"installedTextHeightMm");
    }
    // No transformation from print dimensions or nominal shrink ratio.
    return t;
}

LabelFitCheck labelCircumferenceCheck(const LabelTextDimensions &text,const LabelGeometry &g)
{
    return limit(text.installedHeightMm,g.usablePerimeterMm,g.perimeterEstimated,g.perimeterUpperBound);
}
LabelFitCheck markerPrintHeightCheck(const QJsonObject &r,const LabelTextDimensions &t)
{
    if(!documented(r))return {};
    auto height=value(r,u"printableWidthMm");
    if(height)return limit(t.printHeightMm,height,t.printHeightEstimated);
    // Only records explicitly qualifying width as a print-state upper bound.
    if(r.value(u"details").toObject().value(u"nominalStockWidthMm").isDouble())
        return limit(t.printHeightMm,value(r,u"widthMm"),t.printHeightEstimated,true);
    return {};
}
LabelFitCheck markerPrintWidthCheck(const QJsonObject &r,const LabelTextDimensions &t)
{
    if(!documented(r))return {};
    if(auto width=value(r,u"printableLengthMm"))return limit(t.printWidthMm,width,t.printWidthEstimated);
    // A stock piece cannot contain a wider print than its overall length,
    // but an envelope pass does not establish printable capacity.
    return limit(t.printWidthMm,value(r,u"lengthMm"),t.printWidthEstimated,true);
}
LabelFitCheck markerDiameterCheck(const QJsonObject &r,const LabelGeometry &g)
{
    if(!documented(r))return {};
    const auto min=value(r,u"applicationMinMm"),max=value(r,u"applicationMaxMm");
    if (max&&g.substrate.maximumMm&&*g.substrate.maximumMm>*max)
        return {g.substrate.estimated?LabelFitState::Estimated:LabelFitState::Fails,g.substrate.maximumMm,max};
    if (min&&g.substrate.minimumMm&&*g.substrate.minimumMm<*min)
        return {g.substrate.estimated?LabelFitState::Estimated:LabelFitState::Fails,min,g.substrate.minimumMm};
    if(min&&max&&g.substrate.minimumMm&&g.substrate.maximumMm)
        return {g.substrate.estimated?LabelFitState::Estimated:LabelFitState::Fits,{},{}};
    return {};
}
LabelCoverLengths labelCoverLengths(const QJsonObject &r,double target,const QJsonObject &info)
{
    LabelCoverLengths out;out.targetMm=target;
    if(!(target>0))return out;
    const double tolerance=value(info,u"coverCutToleranceMm",true).value_or(0);
    const auto change=r.value(u"axialChange");
    const bool hasBound=change.isDouble()&&change.toDouble()>-100&&change.toDouble()<=0;
    const double ratio=hasBound?1+change.toDouble()/100:1;
    const QString basis=info.value(u"coverRecoveryBasis").toString();
    out.minimumCutMm=value(info,u"coverCutOverrideMm").value_or(target/ratio+tolerance);
    if(basis==u"trimmed"){
        out.installedMinimumMm=target;out.installedMaximumMm=target;
        out.insufficientCut=out.minimumCutMm-tolerance<target;
    }else if(hasBound){
        out.installedMinimumMm=(out.minimumCutMm-tolerance)*ratio;
        out.installedMaximumMm=out.minimumCutMm+tolerance;
        out.conditional=basis!=u"full-recovery";
        out.insufficientCut=*out.installedMinimumMm+1e-8<target;
    }
    if(auto stock=value(r,u"lengthMm");stock&&out.minimumCutMm+tolerance>*stock)
        out.stockTooShort=true;
    return out;
}
QString labelClearCoverFit(const QJsonObject &r,const LabelGeometry &g,const QJsonObject &info,bool planningOnly)
{
    if(r.value(u"optical").toString()!=u"clear"||!documented(r))return Tr::tr("Unknown: exact clear tubing evidence missing");
    const auto e=value(r,u"expandedMm"),rec=value(r,u"recoveredMm");
    const auto c=value(info,u"diametricalSlideAllowanceMm"),grip=value(info,u"diametricalGripAllowanceMm");
    const auto temp=info.value(u"temperatureC");
    if(const auto actual=value(info,u"measuredActualExpandedIdMm");actual&&g.installationMaximumMm&&!g.envelopeEstimated&&*actual<*g.installationMaximumMm)
        return Tr::tr("CLEAR COVER DOES NOT FIT THE ASSEMBLY.");
    if(temp.isDouble()&&((r.value(u"serviceMinC").isDouble()&&temp.toDouble()<r.value(u"serviceMinC").toDouble())||
        (r.value(u"serviceMaxC").isDouble()&&temp.toDouble()>r.value(u"serviceMaxC").toDouble())))
        return Tr::tr("Outside documented service temperature range");
    if((e&&g.installationMaximumMm&&(*e<=*g.installationMaximumMm||*e<*g.installationMaximumMm+c.value_or(0)))||
        (rec&&((g.endAContactMm&&(*rec>=*g.endAContactMm||*rec>*g.endAContactMm-grip.value_or(0)))||
               (g.endBContactMm&&(*rec>=*g.endBContactMm||*rec>*g.endBContactMm-grip.value_or(0))))))
        return Tr::tr("Outside guaranteed sizing window / measurement needed");
    QStringList missing;
    if(!e||!rec)missing<<Tr::tr("expanded/recovered bounds");
    if(!g.overMarkerMaximumMm)missing<<Tr::tr("Measured maximum OD over label or Maximum radial label build including overlap");
    if(!g.installationMaximumMm)missing<<Tr::tr("Maximum OD tube must pass (including required connector/boot if applicable)");
    if(!g.endAContactMm)missing<<Tr::tr("Measured minimum OD at cover end A");
    if(!g.endBContactMm)missing<<Tr::tr("Measured minimum OD at cover end B");
    const auto applicationMin=value(r,u"applicationMinMm"),applicationMax=value(r,u"applicationMaxMm");
    if((applicationMin&&((g.endAContactMm&&*g.endAContactMm<*applicationMin)||(g.endBContactMm&&*g.endBContactMm<*applicationMin)))
        ||(applicationMax&&g.overMarkerMaximumMm&&*g.overMarkerMaximumMm>*applicationMax))
        return Tr::tr("Outside documented application diameter range");
    if(planningOnly)return missing.isEmpty()?QString():Tr::tr("Unknown:\n\u2022 %1").arg(missing.join(QStringLiteral("\n\u2022 ")));
    if(!c)missing<<Tr::tr("Documented diametrical slide allowance");
    if(!grip)missing<<Tr::tr("Documented diametrical grip allowance");
    if(!temp.isDouble()||!r.value(u"serviceMinC").isDouble()||!r.value(u"serviceMaxC").isDouble())missing<<Tr::tr("Expected service temperature and documented range");
    if(!info.value(u"installationProcessReviewed").toBool())missing<<Tr::tr("Installation process reviewed for this exact material and assembly");
    if(!missing.isEmpty())return Tr::tr("Unknown:\n\u2022 %1").arg(missing.join(QStringLiteral("\n\u2022 ")));
    return {};
}
const QJsonObject *recommendedMarker(const Library &library,const LabelGeometry &g,const LabelTextDimensions &t,const QString &color)
{
    const QJsonObject *best=nullptr;
    double bestMax=0;
    for(const auto &r:library.catalogParts){
        if(r.value(u"category").toString()!=u"labels-markers"||(!color.isEmpty()&&r.value(u"color").toString().compare(color,Qt::CaseInsensitive)!=0))continue;
        const auto diameter=markerDiameterCheck(r,g);
        if(diameter.state!=LabelFitState::Fits&&!(diameter.state==LabelFitState::Estimated&&!diameter.requiredMm))continue;
        const auto wh=markerPrintHeightCheck(r,t),ww=markerPrintWidthCheck(r,t),wrap=labelCircumferenceCheck(t,g);
        const auto exceeds=[](const LabelFitCheck &a){return a.requiredMm&&a.availableMm&&*a.requiredMm>*a.availableMm;};
        if(exceeds(wh)||exceeds(ww)||exceeds(wrap))continue;
        const double max=r.value(u"applicationMaxMm").toDouble();
        if(!best||max<bestMax){best=&r;bestMax=max;}
    }
    return best;
}

namespace {
// Apply a documented largest-snug rule only within its explicit product scope.
// Across otherwise eligible product scopes, the generic smallest size wins.
const QJsonObject *preferredCover(const Library &library, const std::vector<const QJsonObject *> &candidates)
{
    struct Choice { QString scope; const QJsonObject *record; const Sleeving *sleeving; };
    std::vector<Choice> winners;
    for (const auto *record:candidates) {
        const auto *sleeving=library.sleeving(catalogReference(*record));
        if (!sleeving) continue;
        auto policy=sleevingSizingPolicy(*sleeving);
        const auto scope=policy==SleevingSizingPolicy::LargestSnugRecovery
            ? sleeving->extra.value(u"sizingPolicy").toObject().value(u"scope").toString() : QString();
        if (scope.isEmpty()) policy=SleevingSizingPolicy::SmallestSuitable;
        const auto at=std::find_if(winners.begin(),winners.end(),[&](const Choice &c){return c.scope==scope;});
        if(at==winners.end()) winners.push_back({scope,record,sleeving});
        else if(preferSleeving(*sleeving,*at->sleeving,policy)) *at={scope,record,sleeving};
    }
    const auto winner=std::min_element(winners.begin(),winners.end(),[](const Choice &a,const Choice &b){
        return sleevingSizeOrder(*a.sleeving)<sleevingSizeOrder(*b.sleeving);
    });
    return winner==winners.end()?nullptr:winner->record;
}
} // namespace

const QJsonObject *recommendedClearCover(const Library &library,const LabelGeometry &g,const QJsonObject &info,double target)
{
    std::vector<const QJsonObject *> candidates;
    for(const auto &r:library.catalogParts){
        if(r.value(u"type").toString()!=u"shrink-tubing"||!library.sleeving(catalogReference(r))||!labelClearCoverFit(r,g,info).isEmpty())continue;
        const auto lengths=labelCoverLengths(r,target,info);
        if(lengths.stockTooShort||lengths.insufficientCut||!lengths.installedMaximumMm)continue;
        candidates.push_back(&r);
    }
    return preferredCover(library,candidates);
}

const QJsonObject *recommendedClearCover(const Library &library,const LayoutAccessory &label,
                                        const ProtectionStack &stack,double ll,double target,double branchLength,bool planningOnly)
{
    if(!(ll>0)||target+1e-8<ll)return nullptr;
    const auto info=label.extra.value(u"labelSizing").toObject();
    std::vector<const QJsonObject *> candidates;
    for(const auto &r:library.catalogParts){
        if(r.value(u"type").toString()!=u"shrink-tubing"||!library.sleeving(catalogReference(r)))continue;
        const auto lengths=labelCoverLengths(r,target,info);
        if(lengths.stockTooShort||lengths.insufficientCut||!lengths.installedMaximumMm)continue;
        LabelSizingLengths extent;extent.labelMm=ll;extent.coverMm=*lengths.installedMaximumMm;
        if(!labelSizingFitsBranch(extent,label.offsetMm,branchLength,true))continue;
        auto candidateLabel=label;
        auto candidateInfo=info;
        // Local dimensional planning only when the real insertion path is
        // unreported; a measured path, if supplied, always takes precedence.
        if(planningOnly&&!value(info,u"clearanceMm"))candidateInfo[u"installationPath"]=QStringLiteral("local-only");
        candidateLabel.extra[u"labelSizing"]=candidateInfo;
        const auto g=labelGeometry(candidateLabel,stack,ll,*lengths.installedMaximumMm);
        if(catalogReference(r)!=label.coverSleevingId)candidateInfo.remove(u"measuredActualExpandedIdMm");
        if(!labelClearCoverFit(r,g,candidateInfo,planningOnly).isEmpty())continue;
        const auto anchor=storedLabelAnchor(label);
        if(anchor&&anchor->gapMm-(*lengths.installedMaximumMm-ll)/2<info.value(u"datumKeepoutMm").toDouble())continue;
        candidates.push_back(&r);
    }
    return preferredCover(library,candidates);
}

std::vector<LabelAnchor> labelAnchors(const Harness &h,const LayoutSegment &s)
{
    std::vector<LabelAnchor> result;
    for(const auto &n:h.layoutNodes){
        if(n.type!=LayoutNodeType::Connector||n.refId.isEmpty())continue;
        for(const bool b:{false,true}){
            const QString target=b?s.nodeB:s.nodeA;
            std::vector<QString> path,found;
            QSet<QString> visited{n.id};
            int alternatives=0,steps=0;
            std::function<void(const QString &)> walk=[&](const QString &node){
                if(alternatives>1||++steps>10000)return;
                if(node==target){++alternatives;found=path;return;}
                for(const auto &edge:h.layoutSegments){
                    if(edge.id==s.id||edge.lengthMm<=0)continue;
                    QString next;
                    if(edge.nodeA==node)next=edge.nodeB;
                    else if(edge.nodeB==node)next=edge.nodeA;
                    if(next.isEmpty()||visited.contains(next))continue;
                    visited.insert(next);path.push_back(edge.id);walk(next);path.pop_back();visited.remove(next);
                }
            };
            walk(n.id);
            if(alternatives==1&&steps<=10000)result.push_back({n.refId,n.id,found,b,0,0});
        }
    }
    return result;
}
std::optional<LabelAnchor> storedLabelAnchor(const LayoutAccessory &label)
{
    const auto o=label.extra.value(u"labelAnchor").toObject();
    if(o.value(u"mode").toString()!=u"connector-edge")return {};
    LabelAnchor a;
    a.connectorId=o.value(u"connectorId").toString();a.nodeId=o.value(u"nodeId").toString();
    a.fromNodeB=o.value(u"fromNodeB").toBool();a.gapMm=o.value(u"gapMm").toDouble();
    a.datumOffsetMm=o.value(u"datumOffsetMm").toDouble();
    for(const auto &v:o.value(u"route").toArray())a.route.push_back(v.toString());
    return a;
}
void storeLabelAnchor(LayoutAccessory &label,const std::optional<LabelAnchor> &a)
{
    if(!a){label.extra.remove(u"labelAnchor");return;}
    QJsonArray route;for(const auto &id:a->route)route.append(id);
    label.extra[u"labelAnchor"]=QJsonObject{{QStringLiteral("mode"),QStringLiteral("connector-edge")},
       {QStringLiteral("connectorId"),a->connectorId},{QStringLiteral("nodeId"),a->nodeId},
       {QStringLiteral("datum"),a->datumOffsetMm!=0?QStringLiteral("measured-wire-exit-offset"):QStringLiteral("layout-endpoint")},{QStringLiteral("datumOffsetMm"),a->datumOffsetMm},
       {QStringLiteral("fromNodeB"),a->fromNodeB},{QStringLiteral("gapMm"),a->gapMm},{QStringLiteral("route"),route}};
}
std::optional<double> labelAnchorCenter(const Harness &h,const LayoutSegment &s,const LabelAnchor &a,double ll)
{
    const auto p=routePrefix(h,s,a);
    if(!p||!std::isfinite(a.gapMm)||a.gapMm<0||!(ll>0))return {};
    const double from=a.gapMm-*p+ll/2;
    return a.fromNodeB?s.lengthMm-from:from;
}
std::optional<double> labelAnchorGap(const Harness &h,const LayoutSegment &s,const LabelAnchor &a,double center,double ll)
{
    const auto p=routePrefix(h,s,a);
    if(!p||!(ll>0)||!std::isfinite(center))return {};
    return *p+(a.fromNodeB?s.lengthMm-center:center)-ll/2;
}
}
