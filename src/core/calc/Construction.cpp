// SPDX-License-Identifier: GPL-3.0-or-later
#include "calc/Construction.h"
#include "calc/Bundle.h"
#include "calc/LayoutGeometry.h"
#include "calc/Protection.h"
#include "calc/WireLength.h"
#include "diagnostics/LocalDiagnostics.h"
#include "io/HarnessJson.h"
#include "model/Library.h"
#include "model/Queries.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QRegularExpression>
#include <QJsonDocument>
#include <QLineF>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <tuple>

namespace tbh::calc {
namespace {
class Tr { Q_DECLARE_TR_FUNCTIONS(Construction) };
using namespace Qt::StringLiterals;
constexpr double pi = std::numbers::pi;
constexpr double eps = 1e-7;

QStringList sortedIds(const std::vector<QString> &items)
{
    QStringList ids(items.begin(), items.end());
    ids.sort();
    return ids;
}

double distance(const ConstructionSlot &a, const ConstructionSlot &b)
{
    return QLineF(a.centerMm, b.centerMm).length();
}

std::vector<const ConstructionSlot *> allPositions(const ConstructionRun &run)
{
    std::vector<const ConstructionSlot *> result;
    for (const auto &layer : run.layers)
        for (const auto &slot : layer.positions) result.push_back(&slot);
    return result;
}

// With a constant pitch the relative phase is linear in axial distance. The
// minimum separation occurs at an endpoint or where the two radii align.
// This also covers opposite hands and more than one revolution per station.
std::optional<QString> interference(const ConstructionRun &run, bool throughRun)
{
    const auto positions = allPositions(run);
    for (size_t i = 0; i < positions.size(); ++i) {
        const auto &a = *positions[i];
        const auto radiusA = std::hypot(a.centerMm.x(), a.centerMm.y());
        for (size_t j = i + 1; j < positions.size(); ++j) {
            const auto &b = *positions[j];
            const double required = (a.element.odMm + b.element.odMm) / 2;
            const double radiusB = std::hypot(b.centerMm.x(), b.centerMm.y());
            if (std::abs(radiusA - radiusB) + eps >= required) continue;
            double gap = distance(a, b);
            if (throughRun && gap + eps >= required) {
                const double rotation = (a.leftHand ? -a.turns : a.turns)
                                      - (b.leftHand ? -b.turns : b.turns);
                if (rotation != 0) {
                    const double start = (std::atan2(a.centerMm.y(), a.centerMm.x())
                                        - std::atan2(b.centerMm.y(), b.centerMm.x())) / (2 * pi);
                    const double end = start + rotation;
                    if (std::ceil(std::min(start, end)) <= std::max(start, end))
                        gap = std::abs(radiusA - radiusB);
                    else
                        gap = std::min(gap, QLineF(a.endCenterMm(), b.endCenterMm()).length());
                }
            }
            if (!std::isfinite(gap) || gap + eps < required)
                return Tr::tr("%1 (layer %2) and %3 (layer %4)").arg(a.element.id).arg(a.layer)
                    .arg(b.element.id).arg(b.layer);
        }
    }
    return {};
}

// Pairwise circle tangency determines minimum angular separation. Distribute
// surplus angle across the whole ring instead of leaving one large seam.
std::vector<double> ringAngles(const std::vector<ConstructionElement> &elements, double radius)
{
    if (elements.empty() || radius <= 0) return {};
    std::vector<double> separations;
    double sum = 0;
    for (size_t i = 0; i < elements.size(); ++i) {
        const double ratio = (elements[i].odMm + elements[(i + 1) % elements.size()].odMm) / (4 * radius);
        if (ratio > 1 + eps) return {};
        const double gap = elements.size() == 1 ? 2*pi : 2 * std::asin(std::clamp(ratio, 0.0, 1.0));
        separations.push_back(gap);
        sum += gap;
    }
    if (sum > 2*pi + eps) return {};
    const double surplus = (2*pi - sum) / elements.size();
    std::vector<double> angles;
    double theta = 0;
    for (double gap : separations) {
        angles.push_back(theta);
        theta += gap + surplus;
    }
    return angles;
}

ConstructionLayer ring(const std::vector<ConstructionElement> &elements, double radius, int number)
{
    const auto angles = number ? ringAngles(elements, radius) : std::vector<double>{0};
    ConstructionLayer layer;
    layer.number = number;
    if (angles.size() != elements.size()) return layer;
    for (size_t i = 0; i < elements.size(); ++i) {
        ConstructionSlot slot;
        slot.element = elements[i];
        slot.centerMm = QPointF(radius * std::cos(angles[i]), radius * std::sin(angles[i]));
        slot.layer = number;
        slot.slot = int(i);
        layer.positions.push_back(slot);
        layer.diameterMm = std::max(layer.diameterMm, 2 * radius + elements[i].odMm);
    }
    return layer;
}

void measure(ConstructionRun &run, const ConstructionOptions &options, int retainedLayers = 0)
{
    run.bareOdMm = 0;
    for (const auto &layer : run.layers) run.bareOdMm = std::max(run.bareOdMm,layer.diameterMm);
    const auto &outer = run.layers.back().positions;
    run.maximumGapMm = 0;
    if (outer.size() > 1) for (size_t i=0; i<outer.size(); ++i) {
        const auto &a = outer[i], &b = outer[(i+1)%outer.size()];
        run.maximumGapMm = std::max(run.maximumGapMm, distance(a,b)-(a.element.odMm+b.element.odMm)/2);
    }
    double smallest = run.bareOdMm / 2;
    const auto positions=allPositions(run);
    // Support function of the actual circles (convex envelope), one-degree samples.
    for (int degree=0; degree<360; ++degree) {
        const QPointF direction(std::cos(degree*pi/180),std::sin(degree*pi/180));
        double support = 0;
        for (const auto *slot : positions)
            support = std::max(support, QPointF::dotProduct(slot->centerMm,direction)+slot->element.odMm/2);
        smallest = std::min(smallest,support);
    }
    run.roundness = run.bareOdMm > 0 ? 2*smallest/run.bareOdMm : 0;
    run.fillerCount = 0;
    run.fillerLengthMm = 0;
    run.materialLengthMm = 0;
    run.fillerCost = 0;
    bool knownCost = true;
    for (auto &layer : run.layers) {
        const bool retained = layer.number < retainedLayers;
        if (!retained) {
            layer.leftHand = (int(run.layers.size())-1-layer.number)%2 == 0;
            layer.pitchMm = layer.number == 0 ? 0 : options.layMultiplier * layer.diameterMm;
        }
        // Helix curvature radius = (r^2 + (P/2pi)^2)/r. Increase pitch
        // within the normal range if a documented bend limit requires it.
        if (layer.number) {
            for (const auto &slot : layer.positions) {
                const double r = QLineF(QPointF(),slot.centerMm).length();
                if (!retained && r > 0 && slot.element.minimumBendRadiusMm > r)
                    layer.pitchMm = std::max(layer.pitchMm,2*pi*std::sqrt((slot.element.minimumBendRadiusMm-r)*r));
            }
            const double maximumPitch = (options.layOverrideSource.isEmpty() ? 12 : options.layMultiplier) * layer.diameterMm;
            if (layer.pitchMm > maximumPitch + eps)
                run.issues << Tr::tr("Layer %1 needs a pitch beyond its permitted multiplier to meet its bend limit.").arg(layer.number);
        }
        for (auto &slot : layer.positions) {
            slot.leftHand = layer.leftHand;
            slot.pitchMm = layer.pitchMm;
            slot.axialMm = run.axialMm;
            const double radius = QLineF(QPointF(),slot.centerMm).length();
            slot.turns = layer.pitchMm > 0 ? run.axialMm/layer.pitchMm : 0;
            slot.helicalMm = layer.pitchMm > 0 ? idealHelicalLength(run.axialMm,radius,layer.pitchMm) : run.axialMm;
            slot.cutMm = slot.helicalMm+2*slot.element.trimMm;
            run.materialLengthMm += slot.cutMm;
            if (slot.element.filler) {
                ++run.fillerCount;
                run.fillerLengthMm += slot.cutMm;
                if (slot.element.costPerMetre) *run.fillerCost += slot.cutMm/1000 * *slot.element.costPerMetre;
                else knownCost = false;
            }
        }
    }
    if (!knownCost) run.fillerCost.reset();
}

bool lockedPositionsMatch(const ConstructionRun &run, const ConstructionOptions &options)
{
    const auto positions = allPositions(run);
    for (auto it=options.locks.cbegin(); it!=options.locks.cend(); ++it) {
        if (!it.key().startsWith(run.id + u'/')) continue;
        const QString id = it.key().mid(run.id.size()+1);
        const auto found = std::find_if(positions.begin(),positions.end(),[&](auto *slot) { return slot->element.id==id; });
        if (found==positions.end() || (*found)->layer!=it.value().layer || (*found)->slot!=it.value().slot) return false;
    }
    return true;
}

bool assignLockedPositions(ConstructionRun &run,const ConstructionOptions &options)
{
    for (auto it = options.locks.cbegin(); it != options.locks.cend(); ++it) {
        if (!it.key().startsWith(run.id + u'/')) continue;
        const QString id = it.key().mid(run.id.size()+1);
        ConstructionSlot *source = nullptr;
        for (auto &layer : run.layers)
            for (auto &slot : layer.positions)
                if (slot.element.id == id) source = &slot;
        const auto targetLayer = it.value().layer;
        const auto targetSlot = it.value().slot;
        if (!source || targetLayer < 0 || size_t(targetLayer) >= run.layers.size() || targetSlot < 0 ||
            size_t(targetSlot) >= run.layers[size_t(targetLayer)].positions.size()) return false;
        if (source->layer == targetLayer) continue;
        auto &target = run.layers[size_t(targetLayer)].positions[size_t(targetSlot)];
        const auto otherLock = options.locks.constFind(run.id+u'/'+target.element.id);
        if (otherLock != options.locks.cend() && otherLock->layer != source->layer) return false;
        std::swap(source->element,target.element);
    }
    for(auto &layer:run.layers) {
        // Place locked elements in their exact slots, then fill unassigned slots
        // using the original order. Reject changed geometry if radii collide.
        auto original=layer.positions;
        QSet<int> filled;
        QSet<QString> placed;
        for(const auto &slot:original) {
            const auto it=options.locks.constFind(run.id+u'/'+slot.element.id);
            if(it==options.locks.cend())continue;
            if(it->layer!=layer.number||it->slot<0||size_t(it->slot)>=layer.positions.size()||filled.contains(it->slot))return false;
            layer.positions[size_t(it->slot)].element=slot.element;
            placed.insert(slot.element.id);filled.insert(it->slot);
        }
        size_t next=0;
        for(const auto &slot:original)if(!placed.contains(slot.element.id)) {
            while(filled.contains(int(next)))++next;
            layer.positions[next++].element=slot.element;
        }
    }
    if (!lockedPositionsMatch(run,options) || interference(run, false)) return false;
    for (auto &layer : run.layers) {
        layer.diameterMm = 0;
        for (const auto &slot : layer.positions)
            layer.diameterMm = std::max(layer.diameterMm,2*QLineF(QPointF(),slot.centerMm).length()+slot.element.odMm);
    }
    return true;
}

ConstructionRun makePacking(const QString &id,const QString &label,std::vector<ConstructionElement> remaining,
                            double axial,const ConstructionOptions &options, std::vector<ConstructionLayer> retained = {})
{
    ConstructionRun run; run.id=id;run.label=label;run.axialMm=axial;
    run.layers=std::move(retained);
    const int retainedCount=int(run.layers.size());
    if (run.layers.empty()) {
        run.layers.push_back(ring({remaining.front()},0,0));
        remaining.erase(remaining.begin());
    }
    while(!remaining.empty()) {
        const double previous=run.layers.back().diameterMm;
        std::vector<ConstructionElement> next;
        double radius=previous/2;
        // Preliminary equal-size estimate followed by a geometric ring check.
        const int preliminary=std::max(1,int(std::round(3*previous/remaining.front().odMm+3)));
        next.reserve(std::min<size_t>(size_t(preliminary),remaining.size()));
        size_t consumed=0;
        while(consumed<remaining.size()) {
            // Keep a complete exit group together when a larger group needs
            // a new ring. A partial ring can accommodate several exits.
            if (consumed && !options.distanceToExitMm.isEmpty() &&
                options.distanceToExitMm.value(remaining.front().id) != options.distanceToExitMm.value(remaining[consumed].id)) {
                const auto nextDistance = options.distanceToExitMm.value(remaining[consumed].id);
                const auto groupSize = std::count_if(remaining.begin()+qsizetype(consumed),remaining.end(),
                    [&](const auto &element){return options.distanceToExitMm.value(element.id)==nextDistance;});
                if (groupSize > 1 && int(next.size()) + groupSize > preliminary) break;
            }
            auto trial=next;
            trial.push_back(remaining[consumed]);
            const double newRadius=std::max(radius,previous/2+remaining[consumed].odMm/2);
            auto candidate = ring(trial,newRadius,int(run.layers.size()));
            if(candidate.positions.empty()) break;
            run.layers.push_back(candidate);
            const bool valid = !interference(run, false);
            run.layers.pop_back();
            if(!valid) break;
            if(!next.empty() && remaining[consumed].odMm>next.front().odMm*1.5) break;
            next=std::move(trial);
            radius=newRadius;
            ++consumed;
        }
        if(next.empty()) {
            next.push_back(remaining.front());
            radius=previous/2+remaining.front().odMm/2;
            consumed=1;
        }
        run.layers.push_back(ring(next,radius,int(run.layers.size())));
        remaining.erase(remaining.begin(),remaining.begin()+qsizetype(consumed));
    }
    if (!(retainedCount ? lockedPositionsMatch(run,options) : assignLockedPositions(run,options)))
        run.issues << Tr::tr("A requested layer or slot lock is infeasible in this arrangement.");
    measure(run,options,retainedCount);
    if (retainedCount) {
        for (int i=retainedCount;i<int(run.layers.size());++i) {
            auto &layer=run.layers[size_t(i)];
            layer.leftHand=!run.layers[size_t(i-1)].leftHand;
            for (auto &slot:layer.positions) slot.leftHand=layer.leftHand;
        }
    }
    return run;
}

bool smoothEnough(const ConstructionRun &run,const ConstructionOptions &options)
{
    const auto &outer=run.layers.back().positions;
    const auto least=std::min_element(outer.begin(),outer.end(),[](const auto&a,const auto&b){return a.element.odMm<b.element.odMm;});
    return least!=outer.end() && run.maximumGapMm<=options.gapFraction*least->element.odMm+eps
        && run.roundness+eps>=options.minimumRoundness;
}

ConstructionRun smoothManual(ConstructionRun run,const ConstructionOptions &options,std::stop_token stop)
{
    if (!run.issues.isEmpty() || smoothEnough(run,options)) return run;
    ConstructionRun best;
    const auto &last=run.layers.back();
    if (!last.number || options.fillerStock.empty()) {
        run.issues << Tr::tr("Gap or roundness target is unmet; approve filler stock to compare additional positions.");
        return run;
    }
    std::vector<ConstructionElement> functional;
    for(const auto &slot:last.positions) functional.push_back(slot.element);
    const double previous=run.layers[run.layers.size()-2].diameterMm;
    for(const auto &stock:options.fillerStock) {
        if(stock.material.trimmed().isEmpty() || stock.odMm<=0 || !std::isfinite(stock.odMm)) continue;
        double radius=previous/2+stock.odMm/2;
        for(const auto &element:functional) radius=std::max(radius,previous/2+element.odMm/2);
        auto elements=functional;
        // Try the minimum number of identical approved fillers. Stop when
        // tangency makes another outer position geometrically impossible.
        for(int n=1;n<=1000&&!stop.stop_requested();++n) {
            ConstructionElement filler;
            filler.id=run.id+u"/F"_s+QString::number(n);
            filler.name=u"F"_s+QString::number(n);
            filler.group=stock.material;filler.partNumber=stock.partNumber;filler.color=u"#d0a03a"_s;
            filler.odMm=stock.odMm;filler.filler=true;filler.trimMm=stock.trimMm;
            filler.costPerMetre=stock.costPerMetre;
            filler.availableMm=stock.availableMm;filler.article=stock.article;
            filler.purpose=stock.odMm>=functional.front().odMm*0.8?Tr::tr("Full outer layer position"):Tr::tr("Smaller outer gap");
            elements.push_back(filler);
            auto trialLayer=ring(elements,radius,last.number);
            if(trialLayer.positions.empty()) break;
            auto trial=run;
            trial.layers.back()=std::move(trialLayer);
            if(!assignLockedPositions(trial,options)) continue;
            measure(trial,options);
            if(!smoothEnough(trial,options) || !trial.issues.isEmpty()) continue;
            if(best.layers.empty() || std::tie(trial.fillerCount,trial.fillerLengthMm,trial.bareOdMm)<
                std::tie(best.fillerCount,best.fillerLengthMm,best.bareOdMm)) best=std::move(trial);
            break;
        }
    }
    if(!best.layers.empty()) return best;
    run.issues << Tr::tr("No approved filler arrangement meets the gap and roundness targets.");
    return run;
}

ConstructionElement fillerElement(const FillerStock &stock,const QString &runId,int index)
{
    ConstructionElement e;
    e.id=runId+u"/F"_s+QString::number(index);
    e.name=u"F"_s+QString::number(index);
    e.filler=true;e.group=stock.material;e.partNumber=stock.partNumber;
    e.odMm=stock.odMm;e.trimMm=stock.trimMm;e.costPerMetre=stock.costPerMetre;
    e.availableMm=stock.availableMm;e.article=stock.article;
    e.color=stock.article.value(u"primaryColor").toString(u"#d0a03a"_s);
    e.stripe=stock.article.value(u"stripeColor").toString();
    e.purpose=Tr::tr("Outer layer gap");
    return e;
}

ConstructionRun smoothCatalog(ConstructionRun run,const ConstructionOptions &options,std::stop_token stop)
{
    if (!run.issues.isEmpty() || smoothEnough(run,options)) return run;
    const auto &last=run.layers.back();
    if (!last.number) return run;
    std::vector<FillerStock> stocks;
    for (const auto &stock:options.fillerStock) {
        if (!options.lockedFillerKey.isEmpty() && fillerStockKey(stock)!=options.lockedFillerKey) continue;
        if (stock.material.isEmpty() || !std::isfinite(stock.odMm) || stock.odMm<=0) continue;
        // Identical geometry with unknown inventory/cost is interchangeable.
        // Preserve separately budgeted or priced stock, including colors.
        if (!stock.availableMm && !stock.costPerMetre && std::any_of(stocks.begin(),stocks.end(),[&](const auto &other){
            return !other.availableMm && !other.costPerMetre && other.odMm==stock.odMm && other.trimMm==stock.trimMm;
        })) continue;
        stocks.push_back(stock);
    }
    if (stocks.empty()) {
        run.issues<<Tr::tr("Gap or roundness target is unmet; approve filler stock to compare additional positions.");
        return run;
    }
    std::vector<ConstructionElement> functional;
    double maximumFunctionalOd=0,minimumFunctionalOd=std::numeric_limits<double>::infinity(),functionalOdSum=0;
    for (const auto &slot:last.positions) {
        functional.push_back(slot.element);
        maximumFunctionalOd=std::max(maximumFunctionalOd,slot.element.odMm);
        minimumFunctionalOd=std::min(minimumFunctionalOd,slot.element.odMm);
        functionalOdSum+=slot.element.odMm;
    }
    const double inner=run.layers[run.layers.size()-2].diameterMm;
    ConstructionRun best;
    int evaluated=0;
    QStringList comparisons;
    const auto score=[&](const ConstructionRun &r) {
        return std::tuple{r.shortageMm>eps,options.protectionFits && !options.protectionFits(r.bareOdMm),std::max(0.0,r.bareOdMm-run.bareOdMm),r.fillerCount,
            r.fillerLengthMm,r.fillerCost.value_or(std::numeric_limits<double>::infinity()),r.maximumGapMm,-r.roundness};
    };
    // The existing ring solver and collision/lock checks remain the geometric
    // authority. Compare homogeneous rings and pairs of approved diameters,
    // both clustered and distributed among the preserved functional elements.
    for (size_t a=0;a<stocks.size() && !stop.stop_requested();++a) {
        for (size_t b=a;b<stocks.size() && !stop.stop_requested();++b) {
            const auto &first=stocks[a],&second=stocks[b];
            const auto firstGauge=first.article.value(u"gauge").toString(),secondGauge=second.article.value(u"gauge").toString();
            const bool differentGauge=firstGauge!=secondGauge ||
                (firstGauge.isEmpty()&&secondGauge.isEmpty()&&first.odMm!=second.odMm);
            if (a!=b && !options.allowMixedFiller && differentGauge) continue;
            const double radius=(inner+std::max({maximumFunctionalOd,first.odMm,second.odMm}))/2;
            const double minOd=std::min(first.odMm,second.odMm);
            const int limit=int(std::clamp(std::floor((2*pi*radius-functionalOdSum)/minOd+eps),0.0,1000.0));
            const double maximumGap=options.gapFraction*std::min(minimumFunctionalOd,minOd);
            const double ratio=std::min(1.0,(std::max({maximumFunctionalOd,first.odMm,second.odMm})+maximumGap)/(2*radius));
            const double angularFactor=ratio>0?std::asin(ratio)/ratio:1;
            ConstructionRun pairBest;
            for (int count=1;count<=limit && !stop.stop_requested();++count) {
                if (!pairBest.layers.empty() && pairBest.shortageMm<=eps && count>pairBest.fillerCount) break;
                const int firstMin=a==b?count:1,firstMax=a==b?count:count-1;
                for (int n=firstMin;n<=firstMax && !stop.stop_requested();++n) {
                    const double odSum=functionalOdSum+n*first.odMm+(count-n)*second.odMm;
                    if(odSum>2*pi*radius+eps)continue;
                    // asin(x)/x is monotonic. These circumference bounds reject
                    // counts that cannot close the ring within the gap target,
                    // independent of the ordering of its circles.
                    if(angularFactor*(odSum+maximumGap*(functional.size()+count))/radius<2*pi-eps)continue;
                    std::vector<ConstructionElement> fillers;
                    for (int i=0;i<count;++i)
                        fillers.push_back(fillerElement(i<n?first:second,run.id,i+1));
                    for (bool distributed:{false,true}) {
                        std::vector<ConstructionElement> elements;
                        if (!distributed) {
                            elements=functional;
                            elements.insert(elements.end(),fillers.begin(),fillers.end());
                        } else {
                            // Spread the filler positions around the outer ring.
                            for (size_t i=0;i<functional.size();++i) {
                                elements.push_back(functional[i]);
                                for (size_t j=i*fillers.size()/functional.size();j<(i+1)*fillers.size()/functional.size();++j)
                                    elements.push_back(fillers[j]);
                            }
                        }
                        ++evaluated;
                        auto layer=ring(elements,radius,last.number);
                        if (layer.positions.empty()) continue;
                        // Cheap angular gap screen before the full support-function
                        // measurement. Locks may change ordering, so skip for locks.
                        if (options.locks.isEmpty()) {
                            double gap=0,least=std::numeric_limits<double>::infinity();
                            for (size_t i=0;i<layer.positions.size();++i) {
                                const auto &x=layer.positions[i],&y=layer.positions[(i+1)%layer.positions.size()];
                                least=std::min(least,x.element.odMm);
                                gap=std::max(gap,distance(x,y)-(x.element.odMm+y.element.odMm)/2);
                            }
                            if (gap>options.gapFraction*least+eps) continue;
                        }
                        auto trial=run;
                        trial.layers.back()=std::move(layer);
                        if (!assignLockedPositions(trial,options)) continue;
                        measure(trial,options);
                        if (!trial.issues.isEmpty() || !smoothEnough(trial,options)) continue;
                        double firstLength=0,secondLength=0;
                        for (const auto &slot:trial.layers.back().positions) if (slot.element.filler) {
                            if (a==b || (slot.element.partNumber==first.partNumber &&
                                slot.element.article==first.article && slot.element.odMm==first.odMm)) firstLength+=slot.cutMm;
                            else secondLength+=slot.cutMm;
                        }
                        const auto shortage=[](const FillerStock &stock,double required) {
                            const auto available=stock.remainingMm?stock.remainingMm:stock.availableMm;
                            return available?std::max(0.0,required-*available):0.0;
                        };
                        trial.shortageMm=shortage(first,firstLength)+(a==b?0:shortage(second,secondLength));
                        if (pairBest.layers.empty() || score(trial)<score(pairBest)) pairBest=std::move(trial);
                    }
                }
            }
            if (!pairBest.layers.empty()) {
                comparisons<<Tr::tr("%1 / %2: %3 filler(s), %4 mm, OD %5 mm, roundness %6%, shortage %7 mm")
                    .arg(first.partNumber,second.partNumber).arg(pairBest.fillerCount).arg(pairBest.fillerLengthMm)
                    .arg(pairBest.bareOdMm).arg(pairBest.roundness*100).arg(pairBest.shortageMm);
                if (best.layers.empty() || score(pairBest)<score(best)) best=std::move(pairBest);
            } else comparisons<<Tr::tr("%1 / %2: no arrangement satisfied the targets in this conductor ordering.").arg(first.partNumber,second.partNumber);
        }
    }
    if (!best.layers.empty()) run=std::move(best);
    else run.issues<<Tr::tr("No approved filler arrangement meets the gap and roundness targets.");
    run.fillerTrials=evaluated;
    run.fillerComparisons=std::move(comparisons);
    return run;
}

ConstructionRun smooth(ConstructionRun run,const ConstructionOptions &options,std::stop_token stop)
{
    const bool catalog=std::any_of(options.fillerStock.begin(),options.fillerStock.end(),[](const auto &stock){
        return !stock.article.isEmpty() || stock.availableMm.has_value();
    });
    if (!catalog && options.lockedFillerKey.isEmpty() && options.widerFillerStock.empty())
        return smoothManual(std::move(run),options,stop);
    auto result=smoothCatalog(run,options,stop);
    if ((!result.issues.isEmpty() || result.shortageMm>eps) && !options.widerFillerStock.empty()
        && options.lockedFillerKey.isEmpty() && !stop.stop_requested()) {
        auto wider=options;
        wider.fillerStock.insert(wider.fillerStock.end(),options.widerFillerStock.begin(),options.widerFillerStock.end());
        auto exploratory=smoothCatalog(run,wider,stop);
        if (exploratory.issues.isEmpty()) {
            exploratory.issues<<Tr::tr("Wider catalog recommendation. Approve these exact materials and recalculate before acceptance.");
            return exploratory;
        }
    }
    return result;
}

QString refKey(const QStringList &segments)
{
    return QString::fromLatin1(QCryptographicHash::hash(segments.join(u'\n').toUtf8(),
        QCryptographicHash::Sha256).toHex().left(12));
}

const Wire *wireFor(const Harness &h,const QString &id)
{
    const auto it=std::find_if(h.wires.begin(),h.wires.end(),[&](const Wire&w){return w.id==id;});
    return it==h.wires.end()?nullptr:&*it;
}

double safeWireOd(const Library &library,const Wire &wire,bool &estimated)
{
    const auto d=wireOuterDiameter(library,wire);
    const auto *type=library.wireType(wire.wireTypeId);
    const bool measured=wire.extra.value(u"measuredOdMm").toDouble()>0
        && !wire.extra.value(u"odMeasurementSource").toString().isEmpty();
    estimated=d.estimated || (!measured && (!type || (type->approximate &&
        type->extra.value(u"verification").toString()!=u"source-backed")));
    const auto tolerance=wire.extra.value(u"odToleranceMm").toDouble();
    if (tolerance<0 || !std::isfinite(tolerance)) estimated=true;
    return d.odMm+std::max(0.0,tolerance);
}

std::vector<ConstructionElement> elementsFor(const Harness &h,const Library &library,const QStringList &members,
                                             QStringList &issues,std::vector<ConstructionIssue> &reviewIssues)
{
    const auto issue = [&](ConstructionIssueKind kind, ConstructionSubject subject, const QString &id, const QString &message) {
        issues << message; reviewIssues.push_back({kind,subject,id,message});
    };
    const QSet<QString> here(members.begin(),members.end());
    QSet<QString> consumed;
    std::vector<ConstructionElement> elements;
    std::vector<const Cable *> cables;
    for(const auto &c:h.cables) if(c.twisted||c.shielded()||c.source==CableSource::Bought) cables.push_back(&c);
    std::stable_sort(cables.begin(),cables.end(),[](auto*a,auto*b){
        return std::pair{a->source==CableSource::Bought,a->wireIds.size()}>
               std::pair{b->source==CableSource::Bought,b->wireIds.size()};
    });
    for(const auto *c:cables) {
        const bool intersects=std::any_of(c->wireIds.begin(),c->wireIds.end(),[&](const auto&id){return here.contains(id);});
        if(!intersects) continue;
        const bool complete=std::all_of(c->wireIds.begin(),c->wireIds.end(),[&](const auto&id){return here.contains(id);});
        if(!complete) {issue(ConstructionIssueKind::SplitCable,ConstructionSubject::Cable,c->id,Tr::tr("Cable %1 has split conductors on this branch. Review the breakout or routing.").arg(c->label));continue;}
        const auto used=std::count_if(c->wireIds.begin(),c->wireIds.end(),[&](const auto&id){return consumed.contains(id);});
        if(used==qsizetype(c->wireIds.size())) continue;
        if(used>0) {issue(ConstructionIssueKind::CableGeometry,ConstructionSubject::Cable,c->id,Tr::tr("Cable %1 overlaps a different indivisible group.").arg(c->label));continue;}
        ConstructionElement e;
        e.id=c->id;e.name=c->label;e.color=u"#6d879f"_s;e.group=c->source==CableSource::Bought?Tr::tr("Bought multicore"):
            c->shielded()?Tr::tr("Shielded group"):Tr::tr("Built twisted group");
        e.partNumber=c->partNumber;e.wireIds=sortedIds(c->wireIds);
        if(c->shielded()) consumed.insert(c->shieldWireId);
        double sum=0;
        for(const auto&id:c->wireIds) {
            consumed.insert(id);
            const auto *w=wireFor(h,id);
            if(!w) {issues<<Tr::tr("Missing cable conductor.");continue;}
            bool estimated=false;sum+=safeWireOd(library,*w,estimated);
            if(estimated&&c->source!=CableSource::Bought)
                issue(ConstructionIssueKind::MissingDiameter,ConstructionSubject::Wire,w->id,Tr::tr("Circuit %1 in cable %2 needs a documented or measured insulated OD.").arg(w->circuitId,c->label));
            e.endpoints+=describeWireEnd(h,w->endA)+u" - "_s+describeWireEnd(h,w->endB)+u"; "_s;
            e.minimumBendRadiusMm=std::max(e.minimumBendRadiusMm,w->extra.value(u"minimumBendRadiusMm").toDouble());
        }
        const double measured=c->extra.value(u"constructedOdMm").toDouble();
        if(c->source==CableSource::Bought) {
            e.odMm=c->jacketOdMm.value_or(0);
            if(e.odMm<=0) issue(ConstructionIssueKind::CableGeometry,ConstructionSubject::Cable,c->id,Tr::tr("Bought cable %1 lacks its actual jacket OD.").arg(c->label));
        } else if(measured>0&&!c->extra.value(u"odMeasurementSource").toString().isEmpty()) e.odMm=measured;
        else if(c->shielded()||c->wireIds.size()>2) {
            e.odMm=sum;
            issue(ConstructionIssueKind::CableGeometry,ConstructionSubject::Cable,c->id,Tr::tr("Measure finished group OD for %1, including its braid or jacket.").arg(c->label));
        } else e.odMm=sum; // conservative maximum transverse extent of a two-circle pair
        if(e.odMm>0) elements.push_back(e);
    }
    for(const auto &id:members) {
        if(consumed.contains(id)) continue;
        const auto *w=wireFor(h,id);
        if(!w) continue;
        if(w->extra.value(u"constructionSeparationRequired").toBool())
            issue(ConstructionIssueKind::Separation,ConstructionSubject::Wire,w->id,Tr::tr("Circuit %1 has an explicit separation requirement to review.").arg(w->circuitId));
        bool estimated=false;
        const double od=safeWireOd(library,*w,estimated);
        if(estimated) issue(ConstructionIssueKind::MissingDiameter,ConstructionSubject::Wire,w->id,Tr::tr("Circuit %1 needs a documented or measured insulated OD.").arg(w->circuitId));
        ConstructionElement e;
        e.id=id;e.name=w->name.isEmpty()?w->circuitId:w->circuitId+u" "_s+w->name;
        e.color=w->baseColor;e.stripe=w->stripeColor;e.odMm=od;e.wireIds={id};
        e.endpoints=describeWireEnd(h,w->endA)+u" - "_s+describeWireEnd(h,w->endB);
        e.group=QString::number(w->gauge.value)+(w->gauge.system==GaugeSystem::Awg?u" AWG"_s:u" mm2"_s);
        if(const auto *type=library.wireType(w->wireTypeId)) {
            e.group+=u" "_s+type->name;
            e.partNumber=type->extra.value(u"manufacturerPartNumber").toString();
        }
        e.minimumBendRadiusMm=w->extra.value(u"minimumBendRadiusMm").toDouble();
        if(e.odMm>0) elements.push_back(e);
    }
    issues.removeDuplicates();
    return elements;
}
}

QPointF ConstructionSlot::endCenterMm() const
{
    const double angle=(leftHand ? -1.0 : 1.0)*2*pi*turns;
    return {centerMm.x()*std::cos(angle)-centerMm.y()*std::sin(angle),
            centerMm.x()*std::sin(angle)+centerMm.y()*std::cos(angle)};
}

QString fillerStockKey(const FillerStock &stock)
{
    const auto ref = stock.article.value(u"catalogRef").toString();
    if (!ref.isEmpty()) return ref;
    return stock.partNumber.isEmpty() ? stock.material + u'/' + QString::number(stock.odMm,'g',16)
                                     : stock.partNumber.trimmed().toCaseFolded();
}

QJsonObject fillerStockJson(const FillerStock &stock)
{
    QJsonObject result{{u"material"_s,stock.material},{u"partNumber"_s,stock.partNumber},
        {u"odMm"_s,stock.odMm},{u"trimMm"_s,stock.trimMm},{u"article"_s,stock.article}};
    if (stock.availableMm) result[u"availableMm"_s] = *stock.availableMm;
    if (stock.costPerMetre) result[u"costPerMetre"_s] = *stock.costPerMetre;
    return result;
}

FillerStock readFillerStock(const QJsonObject &object)
{
    FillerStock stock;
    stock.material = object.value(u"material").toString();
    stock.partNumber = object.value(u"partNumber").toString();
    stock.odMm = object.value(u"odMm").toDouble();
    stock.trimMm = object.value(u"trimMm").toDouble();
    stock.article = object.value(u"article").toObject();
    if (object.value(u"availableMm").isDouble()) stock.availableMm = object.value(u"availableMm").toDouble();
    if (object.value(u"costPerMetre").isDouble()) stock.costPerMetre = object.value(u"costPerMetre").toDouble();
    return stock;
}

std::vector<FillerStock> catalogFillerStock(const Library &library)
{
    // Use the existing selector projection, including its suppression of
    // ambiguous identities. Raw article fields supply exact OD evidence.
    auto effective = library;
    addCatalogSelectorParts(effective);
    std::vector<FillerStock> result;
    QSet<QString> seen;
    for (const auto &type : effective.wireTypes) {
        const auto ref = type.extra.value(u"catalogRef").toString();
        if (ref.isEmpty() || seen.contains(ref)) continue;
        const auto *part = catalogPartByReference(effective,ref);
        if (!part || part->value(u"type").toString()!=u"wire") continue;
        const auto details = part->value(u"details").toObject();
        const double od = details.value(u"insulatedOdMm").toDouble();
        if (!std::isfinite(od) || od<=0) continue;
        FillerStock stock;
        stock.material = part->value(u"material").toString(type.name).trimmed();
        if(stock.material.isEmpty())stock.material=type.name;
        stock.partNumber = part->value(u"partNumber").toString();
        stock.odMm = od;
        stock.article = details;
        stock.article[u"catalogRef"_s] = ref;
        stock.article[u"manufacturer"_s] = part->value(u"manufacturer");
        stock.article[u"family"_s] = type.extra.value(u"wireFamily");
        stock.article[u"orderingDesignation"_s] = type.extra.value(u"orderingDesignation");
        stock.article[u"primaryColor"_s] = type.extra.value(u"primaryColor");
        stock.article[u"stripeColor"_s] = type.extra.value(u"stripeColor");
        stock.article[u"verification"_s] = part->value(u"verification");
        stock.article[u"aliases"_s] = part->value(u"applicationAliases");
        stock.article[u"sources"_s] = part->value(u"sources");
        result.push_back(std::move(stock));
        seen.insert(ref);
    }
    return result;
}

std::vector<FillerMaterialLine> fillerMaterials(const ConstructionRun &run)
{
    std::vector<FillerMaterialLine> result;
    for (const auto *slot : allPositions(run)) {
        const auto &e=slot->element;
        if (!e.filler) continue;
        auto found=std::find_if(result.begin(),result.end(),[&](const auto &line) {
            return line.element.partNumber==e.partNumber && line.element.article==e.article
                && line.element.group==e.group && line.element.odMm==e.odMm
                && line.layer==slot->layer && std::abs(line.cutMm-slot->cutMm)<eps;
        });
        if (found==result.end()) {
            result.push_back({e,slot->layer,0,slot->cutMm,0,{}});
            found=std::prev(result.end());
        }
        ++found->quantity;
        found->totalMm+=slot->cutMm;
        found->locations<<Tr::tr("%1 (slot %2)").arg(e.name.section(u'/',-1)).arg(slot->slot);
    }
    return result;
}

bool collisionFree(const ConstructionRun &run)
{
    return !interference(run, true);
}

ConstructionRun packConstruction(QString id,QString label,std::vector<ConstructionElement> elements,
                                 double axial,const ConstructionOptions &options,std::stop_token stop)
{
    ConstructionRun best;best.id=id;best.label=label;best.axialMm=axial;
    if(elements.empty()||!std::isfinite(axial)||axial<=0||!std::isfinite(options.layMultiplier)||options.layMultiplier<=0||
        (options.layOverrideSource.trimmed().isEmpty()&&(options.layMultiplier<8||options.layMultiplier>12))||
        std::any_of(elements.begin(),elements.end(),[](const auto&e){return !std::isfinite(e.odMm)||e.odMm<=0;})) {
        best.issues<<Tr::tr("No valid elements, run length or lay multiplier.");return best;
    }
    std::stable_sort(elements.begin(),elements.end(),[&](const auto&a,const auto&b){
        if (!options.distanceToExitMm.isEmpty()) {
            const auto left=options.distanceToExitMm.value(a.id),right=options.distanceToExitMm.value(b.id);
            return left==right ? a.id<b.id : left>right;
        }
        return std::tie(a.odMm,a.id)<std::tie(b.odMm,b.id);
    });
    // Alternate central elements and similar-size layer ordering. Equal-sized
    // elements need only one identical geometry trial, regardless of IDs.
    std::vector<size_t> cores{0,elements.size()/2,elements.size()-1};
    std::sort(cores.begin(),cores.end());cores.erase(std::unique(cores.begin(),cores.end()),cores.end());
    if(elements.back().odMm==elements.front().odMm&&options.locks.isEmpty())cores={0};
    int evaluated=0;
    QStringList comparisons;
    const bool catalogMode=options.mode==ConstructionMode::Smoothest && std::any_of(options.fillerStock.begin(),options.fillerStock.end(),[](const auto &stock){return !stock.article.isEmpty();});
    if (!options.distanceToExitMm.isEmpty()) cores={0};
    for(size_t core:cores)for(bool descending:{false,true}) {
        if (descending && !options.distanceToExitMm.isEmpty()) continue;
        if(catalogMode && descending && elements.back().odMm==elements.front().odMm && options.locks.isEmpty())continue;
        if(stop.stop_requested())return best;
        auto order=elements;
        auto center=order[core];order.erase(order.begin()+qsizetype(core));
        if(descending)std::reverse(order.begin(),order.end());
        order.insert(order.begin(),center);
        auto trial=makePacking(id,label,std::move(order),axial,options);
        if(!collisionFree(trial))trial.issues<<Tr::tr("Circle collision detected.");
        if(options.mode==ConstructionMode::Smoothest)trial=smooth(std::move(trial),options,stop);
        evaluated+=trial.fillerTrials;
        comparisons+=trial.fillerComparisons;
        const auto score=[&](const ConstructionRun&r){
            const bool smoothMode=options.mode==ConstructionMode::Smoothest;
            int changes = 0;
            for (auto *slot : allPositions(r)) {
                const auto preferred = options.preferredLayers.constFind(slot->element.id);
                if (preferred != options.preferredLayers.cend() && *preferred != slot->layer) ++changes;
            }
            return std::tuple{!r.issues.isEmpty(),r.shortageMm>eps,catalogMode && options.protectionFits && !options.protectionFits(r.bareOdMm),catalogMode?r.bareOdMm:0.0,smoothMode?r.fillerCount:0,
                smoothMode?r.fillerLengthMm:r.bareOdMm,smoothMode?r.bareOdMm:r.maximumGapMm,changes,
                catalogMode?r.fillerCost.value_or(std::numeric_limits<double>::infinity()):0.0,r.materialLengthMm};
        };
        if(best.layers.empty()||score(trial)<score(best))best=std::move(trial);
    }
    best.fillerTrials=evaluated;
    comparisons.removeDuplicates();best.fillerComparisons=std::move(comparisons);
    if (best.shortageMm>eps)
        best.issues<<Tr::tr("Approved filler stock shortage: %1 mm. Review available stock before acceptance.").arg(best.shortageMm);
    return best;
}

QString constructionFingerprint(const Harness &h,const Library &library)
{
    Harness snapshot=h;
    snapshot.info={};snapshot.createdAt={};snapshot.schematic={};snapshot.notes.clear();
    snapshot.bomExtras.clear();snapshot.otherEntries.clear();snapshot.extra={};
    snapshot.settings.extra.remove(u"acceptedConstructionPlan");
    snapshot.library=usedLibraryEntries(snapshot,library);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    for(const auto &[name,bytes]:io::serializeHarness(snapshot)){hash.addData(name.toUtf8());hash.addData(bytes);}
    return QString::fromLatin1(hash.result().toHex());
}

QHash<QString, QString> constructionNodeNames(const Harness &h)
{
    QHash<QString, QString> names;
    for (const auto &node : h.layoutNodes) {
        QString label = node.extra.value(u"label").toString().trimmed();
        if (label.isEmpty() && !node.refId.isEmpty()) label = layoutRefLabel(h,node.refId);
        if (!label.isEmpty()) names.insert(node.id,label);
    }
    QSet<QString> used;
    for (const auto &label:names) used.insert(label);
    int ordinal = 0;
    for (const auto &node : h.layoutNodes) {
        if (names.contains(node.id)) continue;
        ++ordinal;
        QStringList nearby;
        for (const auto &segment:h.layoutSegments) {
            const auto other=segment.nodeA==node.id?segment.nodeB:segment.nodeB==node.id?segment.nodeA:QString();
            if (!other.isEmpty()&&names.contains(other)) nearby<<names.value(other);
        }
        nearby.sort(Qt::CaseInsensitive);
        const auto matches=[&](const QRegularExpression &pattern) {
            return std::count_if(nearby.begin(),nearby.end(),[&](const auto &label){return pattern.match(label).hasMatch();});
        };
        const auto insensitive=QRegularExpression::CaseInsensitiveOption;
        QString stem;
        if (matches(QRegularExpression(u"^ECU\\b.*\\bConn\\b"_s,insensitive))>=2) stem=Tr::tr("ECU");
        else if (matches(QRegularExpression(u"\\bLSU\\b"_s,insensitive))>=2) stem=Tr::tr("LSU");
        else if (matches(QRegularExpression(u"^([A-Z][0-9]{3})[0-9]{2}$"_s,insensitive))>=2) {
            static const QRegularExpression family(u"^([A-Z][0-9]{3})[0-9]{2}$"_s,insensitive);
            for (const auto &label:nearby) if (const auto match=family.match(label);match.hasMatch()){stem=match.captured(1);break;}
        } else if (matches(QRegularExpression(u"\\b(12V|Fuse|Power|Battery)\\b"_s,insensitive))>0) stem=Tr::tr("Power");
        else if (!nearby.isEmpty()) stem=nearby.front();
        QString label=stem.isEmpty()?Tr::tr("Junction %1").arg(ordinal):Tr::tr("%1 Junction").arg(stem);
        if (used.contains(label)) label=Tr::tr("%1 (%2)").arg(label).arg(ordinal);
        used.insert(label); names.insert(node.id,label);
    }
    return names;
}

QString constructionSegmentName(const LayoutSegment &segment,const QHash<QString,QString> &names)
{
    if (!segment.label.trimmed().isEmpty()) return segment.label;
    return Tr::tr("%1 \u2192 %2").arg(names.value(segment.nodeA,Tr::tr("Unresolved endpoint")),names.value(segment.nodeB,Tr::tr("Unresolved endpoint")));
}

QString constructionRunName(const Harness &h,const QStringList &segmentIds)
{
    const auto names=constructionNodeNames(h);
    const LayoutSegment *first=nullptr;
    QHash<QString,int> degree;
    for (const auto &segment:h.layoutSegments) if(segmentIds.contains(segment.id)) {
        if (!first) first=&segment;
        ++degree[segment.nodeA];++degree[segment.nodeB];
    }
    if (!first) return Tr::tr("Unresolved construction branch");
    if (segmentIds.size()==1) return constructionSegmentName(*first,names);
    QStringList endpoints;
    for (auto it=degree.cbegin();it!=degree.cend();++it) if(it.value()==1) endpoints<<it.key();
    endpoints.sort();
    if (endpoints.size()==2) return Tr::tr("%1 \u2192 %2").arg(names.value(endpoints.front()),names.value(endpoints.back()));
    return Tr::tr("%1 (%2 connected segments)").arg(constructionSegmentName(*first,names)).arg(segmentIds.size());
}

namespace {

// The physical graph is directed for construction only. No wire routes are
// edited. A branch gets a local station origin at the point where it leaves
// its parent. The through edge inherits the parent's station and phase.
// A saved plan can survive harmless representation changes. Rebind its
// segments only where the physical, routed component is still identical.
// The legacy whole-model fingerprint remains authoritative for older files.
struct ComponentIdentity {
    QString digest;
    QHash<QString,QStringList> paths;
};

QHash<QString,ComponentIdentity> componentIdentities(const Harness &h,const Library &library)
{
    QHash<QString,ComponentIdentity> components;
    LayoutGraph graph(h);
    const auto usage=wiresBySegment(h,graph);
    QHash<QString,QStringList> adjacent;
    QHash<QString,const LayoutNode *> nodes;
    QHash<QString,const LayoutSegment *> segments;
    for (const auto &n:h.layoutNodes) nodes.insert(n.id,&n);
    for (const auto &s:h.layoutSegments) {
        if (usage.value(s.id).empty()) continue;
        segments[s.id]=&s;
        adjacent[s.nodeA]<<s.id;
        adjacent[s.nodeB]<<s.id;
    }
    const auto endpoint=[&](const QString &id) {
        const auto *node=nodes.value(id);
        if (!node || node->type!=LayoutNodeType::Branch || !node->extra.isEmpty()
            || adjacent.value(id).size()!=2) return true;
        const auto edges=adjacent.value(id);
        const auto *a=segments.value(edges[0]),*b=segments.value(edges[1]);
        return sortedIds(usage.value(a->id))!=sortedIds(usage.value(b->id))
            || !a->sleevingId.isEmpty() || !b->sleevingId.isEmpty() || !a->protectionLayers.empty()
            || !b->protectionLayers.empty() || !a->extra.isEmpty() || !b->extra.isEmpty();
    };
    auto ids=adjacent.keys();
    ids.sort();
    QSet<QString> used;
    for (const auto &root:ids) {
        if (!endpoint(root) || components.contains(root)) continue;
        QStringList queue{root};
        QSet<QString> seen{root},memberIds;
        QMap<QString,QJsonObject> paths;
        ComponentIdentity info;
        for (qsizetype i=0;i<queue.size();++i) {
            const auto from=queue[i];
            for (auto edge:adjacent.value(from)) {
                if (used.contains(edge)) continue;
                QStringList route;
                double length=0;
                auto current=from;
                do {
                    used.insert(edge);
                    route<<edge;
                    const auto *s=segments.value(edge);
                    length+=s->lengthMm;
                    current=s->nodeA==current ? s->nodeB : s->nodeA;
                    if (endpoint(current)) break;
                    const auto options=adjacent.value(current);
                    edge=options.front()==edge ? options.back() : options.front();
                } while (!used.contains(edge));
                if (!seen.contains(current)) {seen.insert(current);queue<<current;}
                auto members=sortedIds(usage.value(route.front()));
                for(const auto &wire:members) memberIds.insert(wire);
                const auto key=std::min(from,current)+u'\n'+std::max(from,current);
                const auto *s=segments.value(route.front());
                QJsonObject record{{u"length"_s,length},{u"members"_s,QJsonArray::fromStringList(members)}};
                if (!s->sleevingId.isEmpty() || !s->protectionLayers.empty() || !s->extra.isEmpty()) {
                    // Preserve the full authored protection basis when the span
                    // contains choices that cannot be collapsed.
                    Harness span;
                    span.layoutSegments={*s};
                    span.layoutSegments[0].nodeA=std::min(from,current);
                    span.layoutSegments[0].nodeB=std::max(from,current);
                    span.layoutSegments[0].bend.reset();
                    span.library=usedLibraryEntries(span,library);
                    QCryptographicHash hash(QCryptographicHash::Sha256);
                    for(const auto &[name,bytes]:io::serializeHarness(span)) hash.addData(bytes);
                    record[u"protection"]=QString::fromLatin1(hash.result().toHex());
                }
                paths.insert(key,record);
                info.paths.insert(from+u'\n'+current,route);
                std::reverse(route.begin(),route.end());
                info.paths.insert(current+u'\n'+from,route);
            }
        }
        QJsonObject physical;
        for (auto it=paths.cbegin();it!=paths.cend();++it) physical.insert(it.key(),it.value());
        for (const auto &id:seen) {
            const auto *node=nodes.value(id);
            if (node) physical.insert(u"node/"_s+id,QJsonArray{node->refId,node->extra});
        }
        for(const auto &wire:h.wires) if (memberIds.contains(wire.id)) {
            bool estimated=false;
            const auto od=safeWireOd(library,wire,estimated);
            physical.insert(u"wire/"_s+wire.id,QJsonArray{od,estimated,wire.extra,wire.circuitId,wire.baseColor,
                wire.stripeColor,wire.name,wire.wireTypeId,wire.gauge.value,int(wire.gauge.system),
                endKey(wire,false),endKey(wire,true)});
        }
        for(const auto &c:h.cables) if (std::any_of(c.wireIds.begin(),c.wireIds.end(),
                [&](const auto &id){return memberIds.contains(id);})) {
            physical.insert(u"cable/"_s+c.id,QJsonArray{QJsonArray::fromStringList(sortedIds(c.wireIds)),c.shieldWireId,
                c.twisted,c.layLengthMm.value_or(0),c.jacketOdMm.value_or(0),c.extra,int(c.source),c.partNumber});
        }
        physical.insert(u"margin",h.settings.sleevingDiameterMarginPercent);
        info.digest=QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(physical).toJson(QJsonDocument::Compact),
                                    QCryptographicHash::Sha256).toHex());
        for(const auto &id:seen) components.insert(id,info);
    }
    return components;
}


struct BuildOrder {
    QStringList segments;
    QHash<QString,QString> from, to, next, branch;
    QHash<QString,double> station;
    QSet<QString> joints;
};

BuildOrder buildOrder(const LayoutGraph &graph, const QHash<QString,QStringList> &membership,
                      const QSet<QString> &scope, ConstructionPlan &plan, std::stop_token stop)
{
    BuildOrder result;
    QHash<QString,QStringList> adjacent;
    for (auto it=membership.cbegin();it!=membership.cend();++it) {
        if (it.value().isEmpty() || (!scope.isEmpty() && !scope.contains(it.key()))) continue;
        const auto [a,b]=graph.segmentNodes(it.key());
        adjacent[a].append(it.key());
        adjacent[b].append(it.key());
    }
    auto nodes=adjacent.keys();
    nodes.sort();
    QSet<QString> visited;
    QSet<QString> matchedChoices;
    bool designated=false;
    for (const auto &seed:nodes) {
        if (stop.stop_requested()) return result;
        if (visited.contains(seed)) continue;
        QStringList component{seed};
        visited.insert(seed);
        int edges=0;
        for (qsizetype i=0;i<component.size();++i) {
            const auto node=component[i];
            edges+=int(adjacent.value(node).size());
            for (const auto &edge:adjacent.value(node)) {
                const auto [a,b]=graph.segmentNodes(edge);
                const auto other=a==node ? b : a;
                if (!visited.contains(other)) {
                    visited.insert(other);
                    component.append(other);
                }
            }
        }
        if (edges!=2*(component.size()-1)) {
            plan.issues << Tr::tr("Ambiguous physical loop at %1. Specify an unambiguous route before construction.").arg(seed);
            continue;
        }
        auto farthest=[&](const QString &origin) {
            const auto distance=graph.distancesFrom(origin);
            QString best=origin;
            for(const auto &node:component)
                if (distance.value(node)>distance.value(best) ||
                    (distance.value(node)==distance.value(best) && node<best)) best=node;
            return best;
        };
        const bool explicitRoot=!plan.trunkStartId.isEmpty() && component.contains(plan.trunkStartId);
        auto root=explicitRoot ? plan.trunkStartId : farthest(seed);
        auto tip=farthest(root);
        if (explicitRoot) {
            designated=true;
            if (!plan.trunkEndId.isEmpty()) {
                if (!component.contains(plan.trunkEndId) || root==plan.trunkEndId)
                    plan.issues << Tr::tr("The designated trunk endpoints are disconnected or identical.");
                else tip=plan.trunkEndId;
            }
        } else if (root>tip) std::swap(root,tip);
        if (component.size()>2) for (const auto &node:component)
            if (adjacent.value(node).size()>2) result.joints.insert(node);
        QHash<QString,QString> incoming;
        QHash<QString,QStringList> children;
        QStringList sequence{root};
        for (qsizetype i=0;i<sequence.size();++i) {
            const auto node=sequence[i];
            for (const auto &edge:adjacent.value(node)) {
                if (edge==incoming.value(node)) continue;
                const auto [a,b]=graph.segmentNodes(edge);
                const auto child=a==node?b:a;
                result.from.insert(edge,node);
                result.to.insert(edge,child);
                children[node].append(edge);
                incoming[child]=edge;
                sequence.append(child);
            }
        }
        QHash<QString,double> remaining;
        QSet<QString> trunkPath;
        for (auto node=tip;node!=root;node=result.from.value(incoming.value(node))) trunkPath.insert(incoming.value(node));
        for (auto it=sequence.crbegin();it!=sequence.crend();++it) {
            const auto node=*it;
            auto &out=children[node];
            if (out.isEmpty()) continue;
            const auto length=[&](const QString &edge){return graph.segmentLengthMm(edge)+remaining.value(result.to.value(edge));};
            std::sort(out.begin(),out.end(),[&](const auto &a,const auto &b) {
                if (length(a)!=length(b)) return length(a)>length(b);
                return result.to.value(a)<result.to.value(b);
            });
            remaining[node]=length(out.front());
            auto preferred=plan.continuations.value(node);
            if (!preferred.isEmpty()) {
                if (!out.contains(preferred)) plan.issues<<Tr::tr("Incompatible continuation %1 at junction %2.").arg(preferred,node);
                else matchedChoices.insert(node);
            } else {
                for (const auto &edge:out)
                    if (trunkPath.contains(edge)) preferred=edge;
            }
            if (out.contains(preferred)) out.move(out.indexOf(preferred),0);
            if (!incoming.value(node).isEmpty()) result.next[incoming.value(node)]=out.front();
        }
        QStringList pending{root};
        while (!pending.isEmpty()) {
            const auto node=pending.takeLast();
            const auto out=children.value(node);
            const auto parent=incoming.value(node);
            for (qsizetype i=0;i<out.size();++i) {
                const auto edge=out[i];
                const bool through=i==0 && !parent.isEmpty();
                result.branch[edge]=through?result.branch.value(parent):edge;
                result.station[edge]=through?result.station.value(parent)+graph.segmentLengthMm(parent):0;
                result.segments.append(edge);
            }
            for (auto it=out.crbegin();it!=out.crend();++it) pending.append(result.to.value(*it));
        }
    }
    if (!plan.trunkStartId.isEmpty() && !designated)
        plan.issues<<Tr::tr("The selected trunk start is no longer on a routed segment.");
    for (const auto &node:plan.continuations.keys())
        if (!matchedChoices.contains(node) && !adjacent.contains(node))
            plan.issues<<Tr::tr("The continuation at %1 is no longer available.").arg(node);
    return result;
}

struct Exit {
    QString node, destination;
    double distanceMm = 0;
};

Exit exitFor(const ConstructionElement &element, const QString &first, const BuildOrder &order,
             const LayoutGraph &graph, const QHash<QString,QStringList> &membership)
{
    Exit exit;
    const auto carries=[&](const QString &id) {
        const auto &members=membership.value(id);
        return !element.wireIds.isEmpty() && std::all_of(element.wireIds.begin(),element.wireIds.end(),
            [&](const auto &wire){return members.contains(wire);});
    };
    for (auto edge=first;!edge.isEmpty() && carries(edge);edge=order.next.value(edge)) {
        exit.distanceMm+=graph.segmentLengthMm(edge);
        exit.node=order.to.value(edge);
    }
    for (const auto &edge:order.segments) {
        if (order.from.value(edge)==exit.node && carries(edge)) {
            exit.destination=order.to.value(edge);
            break;
        }
    }
    return exit;
}

ConstructionRun continuePacking(const ConstructionRun &parent, const QString &id, const QString &label,
                                std::vector<ConstructionElement> elements, double length,
                                const ConstructionOptions &options, std::stop_token stop)
{
    std::vector<ConstructionLayer> retained;
    for (const auto &previous:parent.layers) {
        auto layer=previous;
        layer.positions.clear();
        for (const auto &old:previous.positions) {
            const auto it=std::find_if(elements.begin(),elements.end(),[&](const auto &e){return e.id==old.element.id;});
            if (it==elements.end()) continue;
            auto slot=old;
            slot.centerMm=old.endCenterMm();
            slot.element=*it;
            layer.positions.push_back(slot);
            elements.erase(it);
        }
        retained.push_back(std::move(layer));
    }
    while (!retained.empty() && retained.back().positions.empty()) retained.pop_back();
    if (retained.empty()) return packConstruction(id,label,std::move(elements),length,options,stop);
    std::sort(elements.begin(),elements.end(),[&](const auto &a,const auto &b) {
        const double left=options.distanceToExitMm.value(a.id),right=options.distanceToExitMm.value(b.id);
        return left==right ? a.id<b.id : left>right;
    });
    const auto preserved=retained.size();
    auto run=makePacking(id,label,std::move(elements),length,options,std::move(retained));
    if (options.mode==ConstructionMode::Smoothest && !smoothEnough(run,options)) {
        if (run.layers.size()==preserved)
            run.issues<<Tr::tr("The retained outer ring cannot be respaced for filler without a transition. Review the gap at this station.");
        else {
            const auto inherited=run.layers;
            run=smooth(std::move(run),options,stop);
            for (size_t i=0;i<preserved;++i) run.layers[i]=inherited[i];
            measure(run,options,int(preserved));
        }
    }
    return run;
}

void reviewExitPaths(ConstructionRun &run, const QJsonObject &limits)
{
    const auto positions=allPositions(run);
    const auto clearance=limits.value(u"constructionClearanceMm");
    const auto travel=limits.value(u"constructionTravelMm");
    const bool measured=clearance.isDouble() && clearance.toDouble()>=0 && travel.isDouble() && travel.toDouble()>0;
    for (const auto *leaving:positions) {
        if (leaving->element.filler || leaving->exitNode!=run.stopId) continue;
        const auto point=leaving->endCenterMm();
        const auto radius=std::hypot(point.x(),point.y());
        const auto angles=limits.value(u"exitAnglesDegrees").toObject();
        const auto angle=angles.value(leaving->destination);
        const auto radians=angle.toDouble()*pi/180;
        const auto direction=angle.isDouble() ? QPointF(std::cos(radians),std::sin(radians))
            : radius>eps ? point/radius : QPointF(1,0);
        double minimum=std::numeric_limits<double>::infinity();
        QString obstruction;
        for (const auto *other:positions) {
            if (other==leaving || (!other->element.filler && other->exitNode==run.stopId)) continue;
            const auto difference=other->endCenterMm()-point;
            const double along=std::max(0.0,QPointF::dotProduct(difference,direction));
            const double gap=QLineF(difference,along*direction).length()
                -(other->element.odMm+leaving->element.odMm)/2;
            if (gap<minimum) {minimum=gap; obstruction=other->element.id;}
            if (other->layer>leaving->layer || gap+eps<clearance.toDouble()) {
                const auto issue=Tr::tr("Junction %1 at %2 mm: %3 in layer %4 is trapped by %5 in layer %6. Move the exit outward or change the continuation.")
                    .arg(run.stopId).arg(run.stationMm+run.axialMm).arg(leaving->element.id).arg(leaving->layer)
                    .arg(other->element.id).arg(other->layer);
                run.issues<<issue;
                run.reviewIssues.push_back({ConstructionIssueKind::Route,ConstructionSubject::Wire,
                                            leaving->element.wireIds.value(0),issue});
                break;
            }
        }
        const double projection=QPointF::dotProduct(point,direction);
        const double boundary=run.bareOdMm/2+leaving->element.odMm/2+clearance.toDouble();
        const double outside=std::sqrt(std::max(0.0,boundary*boundary-radius*radius+projection*projection))-projection;
        if (measured && travel.toDouble()+eps<std::max(leaving->element.minimumBendRadiusMm,outside))
            run.issues<<Tr::tr("Junction %1: %2 layer %3 lacks transition length for its clearance or bend limit.")
                .arg(run.stopId,leaving->element.id).arg(leaving->layer);
        if (std::isfinite(minimum))
            run.transitions<<Tr::tr("Station %1 mm | %2 → %3 | radial exit %4° | clearance %5 mm to %6")
                .arg(run.stationMm+run.axialMm).arg(leaving->element.id,leaving->destination)
                .arg(std::atan2(direction.y(),direction.x())*180/pi,0,'f',3).arg(minimum,0,'f',4).arg(obstruction);
    }
    if (!measured && std::any_of(positions.begin(),positions.end(),[&](const auto *slot) {
            return !slot->element.filler && slot->exitNode==run.stopId;
        }))
        run.issues<<Tr::tr("Junction %1: physical exit clearance and travel are unverified. Supply transition measurements before acceptance.").arg(run.stopId);
}
}

ConstructionPlan planConstruction(const Harness &h,const Library &library,const ConstructionOptions &options,
                                  std::stop_token stop,ConstructionProgress progress)
{
    diagnostics::Span operation(u"construction.plan");
    ConstructionPlan plan;plan.mode=options.mode;plan.fingerprint=constructionFingerprint(h,library);
    plan.layMultiplier=options.layMultiplier;plan.layOverrideSource=options.layOverrideSource;
    plan.trunkStartId=options.trunkStartId;
    plan.trunkEndId=options.trunkEndId;
    plan.continuations=options.continuations;
    plan.locks=options.locks;
    plan.transitionLimits=options.transitionLimits;
    QJsonObject limits;
    for (auto it=options.transitionLimits.cbegin();it!=options.transitionLimits.cend();++it) limits.insert(it.key(),it.value());
    QJsonObject continuations;
    for (auto it=plan.continuations.cbegin();it!=plan.continuations.cend();++it)
        continuations.insert(it.key(),it.value());
    plan.approvedStockCount=int(options.fillerStock.size()); plan.mixedStockAllowed=options.allowMixedFiller;
    QJsonArray approved;
    for (const auto &entry : options.fillerStock) approved.append(fillerStockJson(entry));
    QJsonObject locks;
    for (auto it=options.locks.cbegin();it!=options.locks.cend();++it)
        locks[it.key()]=QJsonArray{it.value().layer,it.value().slot};
    const QJsonObject reviewInput{{u"model"_s,plan.fingerprint},{u"mode"_s,int(options.mode)},
        {u"lay"_s,options.layMultiplier},{u"laySource"_s,options.layOverrideSource},{u"gap"_s,options.gapFraction},
        {u"roundness"_s,options.minimumRoundness},{u"stock"_s,approved},{u"mixed"_s,options.allowMixedFiller},
        {u"trunkStart"_s,options.trunkStartId},{u"trunkEnd"_s,options.trunkEndId},{u"continuations"_s,continuations},
        {u"transitionLimits"_s,limits},
        {u"locked"_s,options.lockedFillerKey},{u"locks"_s,locks},{u"selected"_s,options.selectedSegmentId}};
    plan.reviewRevision=QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(reviewInput).toJson(QJsonDocument::Compact),
        QCryptographicHash::Sha256).toHex());
    const LayoutGraph graph(h);
    const auto usage=wiresBySegment(h,graph);
    QHash<QString,QStringList> membership;
    QHash<QString,const LayoutNode*> nodes;
    QHash<QString,const LayoutSegment*> segments;
    QMultiHash<QString,QString> adjacent;
    for(const auto &node:h.layoutNodes)nodes.insert(node.id,&node);
    const auto names=constructionNodeNames(h);
    for(const auto &w:h.wires)if(graph.route(w).status!=RouteStatus::Ok) {
        const auto message=Tr::tr("Circuit %1 has an unresolved route.").arg(w.circuitId);
        plan.issues<<message;plan.reviewIssues.push_back({ConstructionIssueKind::Route,ConstructionSubject::Wire,w.id,message});
    }
    for(const auto &s:h.layoutSegments) {
        segments[s.id]=&s;
        membership[s.id]=sortedIds(usage.value(s.id));
        adjacent.insert(s.nodeA,s.id);adjacent.insert(s.nodeB,s.id);
    }
    QSet<QString> scope;
    if(!options.selectedSegmentId.isEmpty()) {
        if(!segments.contains(options.selectedSegmentId)) {
            plan.completeLayout=false;
            plan.issues<<Tr::tr("The selected physical branch is no longer present.");
            return plan;
        }
        QStringList queue{options.selectedSegmentId};
        scope.insert(options.selectedSegmentId);
        while(!queue.isEmpty()) {
            if(stop.stop_requested()){plan.cancelled=true;return plan;}
            const auto *s=segments.value(queue.takeFirst());
            for(const auto &node:{s->nodeA,s->nodeB})
                for(const auto &other:adjacent.values(node))
                    if(!scope.contains(other)){scope.insert(other);queue<<other;}
        }
        plan.completeLayout=scope.size()==qsizetype(h.layoutSegments.size());
    }
    QSet<QString> visited;
    QHash<QString,double> allocatedFiller;
    const auto components=componentIdentities(h,library);
    const auto direction=buildOrder(graph,membership,scope,plan,stop);
    QHash<QString, int> previousRun;
    for(const auto &edge:direction.segments) {
        const auto &segment=*segments.value(edge);
        if(stop.stop_requested()){plan.cancelled=true;return plan;}
        if(!scope.isEmpty()&&!scope.contains(segment.id))continue;
        if(visited.contains(segment.id)||membership.value(segment.id).isEmpty())continue;
        const auto members=membership.value(segment.id);
        QStringList runIds;
        for (auto part=edge;!part.isEmpty() && membership.value(part)==members;part=direction.next.value(part)) {
            if (!runIds.empty() && direction.joints.contains(direction.from.value(part))) break;
            visited.insert(part);
            runIds.append(part);
        }
        auto stableIds=runIds;
        stableIds.sort();
        const QString id=refKey(stableIds);
        QStringList issues;
        std::vector<ConstructionIssue> reviewIssues;
        double length=0;
        for(const auto &segmentId:runIds) {
            const auto *s=segments.value(segmentId);
            if(s->lengthMm<=0){const auto message=Tr::tr("Missing specified length on %1.").arg(constructionSegmentName(*s,names));issues<<message;reviewIssues.push_back({ConstructionIssueKind::LengthMismatch,ConstructionSubject::Segment,s->id,message});continue;}
            length+=s->lengthMm;
            const auto *a=nodes.value(s->nodeA),*b=nodes.value(s->nodeB);
            if(!a||!b){issues<<Tr::tr("Disconnected segment.");continue;}
            const double measured=layoutLength(a->position,b->position,s->bend);
            if(std::abs(measured-s->lengthMm)>std::max(1.0,s->lengthMm*0.01)) {
                const auto message=Tr::tr("%1: specified %2 mm differs from drawn %3 mm; resolve before acceptance.")
                    .arg(constructionSegmentName(*s,names)).arg(s->lengthMm,0,'f',2).arg(measured,0,'f',2);
                issues<<message;reviewIssues.push_back({ConstructionIssueKind::LengthMismatch,ConstructionSubject::Segment,s->id,message});
            }
        }
        auto elements=elementsFor(h,library,members,issues,reviewIssues);
        ConstructionOptions runOptions = options;
        QHash<QString,Exit> exits;
        for (const auto &element:elements) {
            const auto exit=exitFor(element,edge,direction,graph,membership);
            exits.insert(element.id,exit);
            if (!direction.joints.isEmpty()) runOptions.distanceToExitMm.insert(element.id,exit.distanceMm);
        }
        // An isolated leg with one common exit has no breakout ranking.
        // Keep the existing material and diameter optimizer for that case.
        if (!runOptions.distanceToExitMm.isEmpty()) {
            const auto first=runOptions.distanceToExitMm.cbegin().value();
            if (std::all_of(runOptions.distanceToExitMm.cbegin(),runOptions.distanceToExitMm.cend(),
                            [&](double value){return std::abs(value-first)<eps;}))
                runOptions.distanceToExitMm.clear();
        }
        for(auto &stock:runOptions.fillerStock)
            if(stock.availableMm) stock.remainingMm=std::max(0.0,*stock.availableMm-allocatedFiller.value(fillerStockKey(stock)));
        const auto start=direction.from.value(edge);
        const auto end=direction.to.value(runIds.back());
        const auto next=direction.next.value(runIds.back());
        const auto parent=previousRun.value(edge,-1);
        QHash<double,bool> diameterFit;
        if(options.mode==ConstructionMode::Smoothest && (!options.widerFillerStock.empty() ||
            std::any_of(options.fillerStock.begin(),options.fillerStock.end(),[](const auto &stock){return !stock.article.isEmpty();}))) {
            runOptions.protectionFits=[&](double diameter){
                if(diameterFit.contains(diameter))return diameterFit.value(diameter);
                bool fit=true;
                for(const auto &sid:runIds) {
                    const auto stack=evaluateProtection(*segments.value(sid),library,{diameter,int(members.size()),{}},
                        h.settings.sleevingDiameterMarginPercent,true);
                    for(const auto &section:stack.sections)
                        if(section.sleeveTooSmall||section.sleeveIncompatible)fit=false;
                }
                diameterFit.insert(diameter,fit);return fit;
            };
        }
        const auto label=constructionRunName(h,runIds);
        auto run=parent<0 ? packConstruction(id,label,std::move(elements),length,runOptions,stop)
            : continuePacking(plan.runs[size_t(parent)],id,label,std::move(elements),length,runOptions,stop);
        run.componentDigest=components.value(start).digest;
        run.startId=start;
        run.stopId=end;
        run.stationMm=direction.station.value(edge);
        run.branchId=direction.branch.value(edge);
        run.continuation=next;
        run.startNode=names.value(start,start);
        run.stopNode=names.value(end,end);
        for(auto &layer:run.layers) for(auto &slot:layer.positions) {
            if (slot.element.filler) continue;
            const auto exit=exits.value(slot.element.id);
            slot.exitNode=exit.node;
            slot.destination=exit.destination;
            slot.distanceToExitMm=exit.distanceMm;
        }
        if (!next.isEmpty()) previousRun.insert(next,int(plan.runs.size()));
        if (const auto conflict = interference(run, true))
            run.issues << Tr::tr("Conductor collision between %1 and %2: %3. Review the lay or the locked positions.")
                .arg(start, end, *conflict);
        if(run.fillerCount && runOptions.protectionFits && !runOptions.protectionFits(run.bareOdMm))
            run.issues<<Tr::tr("Selected filler geometry requires review of assigned sleeving compatibility.");
        run.segmentIds=stableIds;run.wireIds=members;run.reviewIssues=std::move(reviewIssues);run.issues+=issues;run.issues.removeDuplicates();
        if (!next.isEmpty() && direction.joints.contains(end) && nodes.contains(end))
            reviewExitPaths(run,options.transitionLimits.value(end,nodes.value(end)->extra));
        bool finishedUnknown=false;
        if(!run.layers.empty()) for(const auto &sid:runIds) {
            const auto *s=segments.value(sid);
            const BundleDiameter bundle{run.bareOdMm,int(members.size()),{}};
            const auto stack=evaluateProtection(*s,library,bundle,h.settings.sleevingDiameterMarginPercent,true);
            for(const auto &section:stack.sections) {
                if(!section.outerDiameterMm){finishedUnknown=true;break;}
                run.finishedOdMm=std::max(run.finishedOdMm.value_or(0),*section.outerDiameterMm);
            }
            if(const auto *assigned=library.sleeving(s->sleevingId); assigned&&stack.primaryMaximumUnderlayMm) {
                const auto rec=recommendSleeving(library,sleevingFamilyName(*assigned),*stack.primaryMaximumUnderlayMm,
                    h.settings.sleevingDiameterMarginPercent,stack.primaryMinimumUnderlayMm,SleevingSizingPolicy::SmallestSuitable,
                    s->extra.value(u"primaryPassOverMm").toDouble());
                if(rec.sleeving) run.sleeve+=rec.sleeving->sizeLabel+u"; "_s;
            }
            for(const auto &nodeId:{s->nodeA,s->nodeB}) {
                const auto *node=nodes.value(nodeId);
                if(!node||node->type!=LayoutNodeType::Connector)continue;
                const auto c=std::find_if(h.connectors.begin(),h.connectors.end(),[&](const auto&candidate){return candidate.id==node->refId;});
                if(c==h.connectors.end())continue;
                const auto *boot=catalogPartByReference(library,c->extra.value(u"bootCatalogRef").toString());
                if(!boot)continue;
                for(const auto &entry:boot->value(u"openings").toArray()) {
                    const auto opening=entry.toObject();
                    if(opening.value(u"label").toString()==u"J")run.bootTail+=Tr::tr("%1 J %2/%3 mm; ")
                        .arg(catalogOrderingDisplay(*boot)).arg(opening.value(u"expandedIdMm").toDouble()).arg(opening.value(u"recoveredIdMm").toDouble());
                }
            }
        }
        run.issues += constructionProtectionIssues(h, library, run);
        run.issues.removeDuplicates();
        if(finishedUnknown)run.finishedOdMm.reset();
        if (run.sleeve.isEmpty() && run.bareOdMm > 0 && run.finishedOdMm) {
            const auto candidate = recommendSleeving(library,u"DR-25"_s,*run.finishedOdMm,
                h.settings.sleevingDiameterMarginPercent,*run.finishedOdMm,SleevingSizingPolicy::SmallestSuitable);
            if (candidate.sleeving)
                run.sleeve = Tr::tr("DR-25 %1 dimensional comparison; confirm material layers and assembly path.")
                    .arg(candidate.sleeving->sizeLabel);
        }
        if (run.finishedOdMm && run.bootTail.isEmpty())
            run.bootTail = Tr::tr("Estimated J requirement: supplied at least %1 mm; recovered at most %2 mm for 2 mm margin. Confirm actual finished outlet and pass-over.")
                .arg(*run.finishedOdMm * (1 + h.settings.sleevingDiameterMarginPercent / 100),0,'f',2)
                .arg(std::max(0.0,*run.finishedOdMm-2),0,'f',2);
        if(run.eligible()) for(const auto &line:fillerMaterials(run)) {
            FillerStock stock;
            stock.material=line.element.group;stock.partNumber=line.element.partNumber;
            stock.article=line.element.article;stock.odMm=line.element.odMm;
            allocatedFiller[fillerStockKey(stock)]+=line.totalMm;
        }
        plan.runs.push_back(std::move(run));
        if(progress)progress(int(visited.size()),scope.isEmpty()?int(h.layoutSegments.size()):int(scope.size()));
    }
    // Report adjoining runs' layer transitions and common elements.
    for(auto &run:plan.runs) for(const auto &other:plan.runs) {
        if(other.id==run.id)continue;
        bool touches=false;
        for(const auto &sid:run.segmentIds) {
            const auto *s=segments.value(sid);
            for(const auto &end:{s->nodeA,s->nodeB}) for(const auto &next:adjacent.values(end))
                if(other.segmentIds.contains(next))touches=true;
        }
        if(!touches)continue;
        int shared=0,moved=0;
        const auto otherPositions=allPositions(other);
        for(const auto *slot:allPositions(run)) {
            const auto it=std::find_if(otherPositions.begin(),otherPositions.end(),[&](auto *a){return a->element.id==slot->element.id;});
            if(it!=otherPositions.end()){++shared;if((*it)->layer!=slot->layer)++moved;}
        }
        if (other.startId==run.stopId && other.segmentIds.contains(run.continuation)) {
            run.transitions<<Tr::tr("Continue to %1: %2 retained elements; %3 layer changes.").arg(other.label).arg(shared).arg(moved);
            if (moved) run.issues<<Tr::tr("Junction %1 changes the layer of a continuing circuit.").arg(run.stopId);
        } else if (other.startId==run.stopId) {
            run.transitions<<Tr::tr("Branch to %1 at %2 mm: %3 departing elements.").arg(other.label)
                .arg(run.stationMm+run.axialMm).arg(shared);
        }
    }
    plan.cancelled=stop.stop_requested();
    return plan;
}

QJsonObject acceptedConstructionJson(const ConstructionPlan &plan,const QStringList &selected)
{
    QJsonArray runs;
    for(const auto &run:plan.runs) {
        if(!selected.contains(run.id)||!run.eligible())continue;
        QJsonArray elements;
        for(const auto *slot:allPositions(run)) {
            const auto &e=slot->element;
            QJsonObject item{{u"id"_s,e.id},{u"name"_s,e.name},{u"partNumber"_s,e.partNumber},
                {u"material"_s,e.group},{u"purpose"_s,e.purpose},{u"filler"_s,e.filler},
                {u"color"_s,e.color},{u"stripe"_s,e.stripe},{u"endpoints"_s,e.endpoints},
                {u"wireIds"_s,QJsonArray::fromStringList(e.wireIds)},{u"odMm"_s,e.odMm},
                {u"layer"_s,slot->layer},{u"slot"_s,slot->slot},{u"xMm"_s,slot->centerMm.x()},
                {u"yMm"_s,slot->centerMm.y()},{u"leftHand"_s,slot->leftHand},{u"pitchMm"_s,slot->pitchMm},
                {u"exitNode"_s,slot->exitNode},{u"destination"_s,slot->destination},{u"distanceToExitMm"_s,slot->distanceToExitMm},
                {u"turns"_s,slot->turns},{u"axialMm"_s,slot->axialMm},{u"helicalMm"_s,slot->helicalMm},
                {u"trimMm"_s,e.trimMm},{u"cutMm"_s,slot->cutMm},{u"quantity"_s,1}};
            if(e.filler) {
                if(!e.article.isEmpty())item[u"article"_s]=e.article;
                if(e.availableMm)item[u"availableMm"_s]=*e.availableMm;
            }
            if(e.costPerMetre)item[u"cost"_s]=slot->cutMm/1000 * *e.costPerMetre;
            elements.append(item);
        }
        runs.append(QJsonObject{{u"id"_s,run.id},{u"label"_s,run.label},{u"segments"_s,QJsonArray::fromStringList(run.segmentIds)},
            {u"bareOdMm"_s,run.bareOdMm},{u"axialMm"_s,run.axialMm},{u"elements"_s,elements},
            {u"startId"_s,run.startId},{u"stopId"_s,run.stopId},{u"stationMm"_s,run.stationMm},
            {u"componentDigest"_s,run.componentDigest},{u"branchId"_s,run.branchId},{u"continuation"_s,run.continuation},
            {u"startNode"_s,run.startNode},{u"stopNode"_s,run.stopNode},
            {u"roundness"_s,run.roundness},{u"maximumGapMm"_s,run.maximumGapMm},
            {u"finishedOdMm"_s,run.finishedOdMm ? QJsonValue(*run.finishedOdMm) : QJsonValue()},
            {u"sleeve"_s,run.sleeve},{u"bootTail"_s,run.bootTail},
            {u"transitions"_s,QJsonArray::fromStringList(run.transitions)}});
    }
    QJsonObject continuations;
    for (auto it=plan.continuations.cbegin();it!=plan.continuations.cend();++it)
        continuations.insert(it.key(),it.value());
    QJsonObject locks,limits;
    for (auto it=plan.locks.cbegin();it!=plan.locks.cend();++it)
        locks.insert(it.key(),QJsonArray{it.value().layer,it.value().slot});
    for (auto it=plan.transitionLimits.cbegin();it!=plan.transitionLimits.cend();++it)
        limits.insert(it.key(),it.value());
    return {{u"trunkStart"_s,plan.trunkStartId},{u"trunkEnd"_s,plan.trunkEndId},{u"continuations"_s,continuations},
        {u"locks"_s,locks},{u"transitionLimits"_s,limits},
        {u"fingerprint"_s,plan.fingerprint},{u"reviewRevision"_s,plan.reviewRevision},
        {u"approvedStockCount"_s,plan.approvedStockCount},{u"mixedStockAllowed"_s,plan.mixedStockAllowed},
        {u"mode"_s,plan.mode==ConstructionMode::Smallest?u"smallest"_s:u"smoothest"_s},
        {u"layMultiplier"_s,plan.layMultiplier},{u"layOverrideSource"_s,plan.layOverrideSource},{u"runs"_s,runs}};
}

QJsonObject currentAcceptedConstruction(const Harness &h,const Library &library)
{
    auto accepted=h.settings.extra.value(u"acceptedConstructionPlan").toObject();
    if (accepted.isEmpty() || accepted.value(u"fingerprint").toString()==constructionFingerprint(h,library)) return accepted;
    const auto components=componentIdentities(h,library);
    QJsonArray current;
    for (const auto &entry:accepted.value(u"runs").toArray()) {
        auto run=entry.toObject();
        const auto start=run.value(u"startId").toString(), stop=run.value(u"stopId").toString();
        const auto &component=components.value(start);
        if (component.digest.isEmpty() || component.digest!=run.value(u"componentDigest").toString()) continue;
        const auto segments=component.paths.value(start+u'\n'+stop);
        if (segments.isEmpty()) continue;
        run[u"segments"]=QJsonArray::fromStringList(segments);
        auto stable=segments;
        stable.sort();
        run[u"id"]=refKey(stable);
        current.append(run);
    }
    if (current.isEmpty()) return {};
    accepted[u"runs"]=current;
    return accepted;
}

ConstructionPlan readAcceptedConstruction(const QJsonObject &accepted)
{
    ConstructionPlan plan;
    plan.fingerprint = accepted.value(u"fingerprint").toString();
    plan.trunkStartId=accepted.value(u"trunkStart").toString();
    plan.trunkEndId=accepted.value(u"trunkEnd").toString();
    const auto continuations=accepted.value(u"continuations").toObject();
    for (auto it=continuations.begin();it!=continuations.end();++it) plan.continuations.insert(it.key(),it.value().toString());
    const auto limits=accepted.value(u"transitionLimits").toObject();
    for (auto it=limits.begin();it!=limits.end();++it) plan.transitionLimits.insert(it.key(),it.value().toObject());
    const auto locks=accepted.value(u"locks").toObject();
    for (auto it=locks.begin();it!=locks.end();++it) {
        const auto position=it.value().toArray();
        if (position.size()==2) plan.locks.insert(it.key(),{position[0].toInt(),position[1].toInt()});
    }
    plan.reviewRevision = accepted.value(u"reviewRevision").toString();
    if (plan.reviewRevision.isEmpty()) plan.reviewRevision=QString::fromLatin1(QCryptographicHash::hash(
        QJsonDocument(accepted).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex());
    plan.approvedStockCount=accepted.value(u"approvedStockCount").toInt(int(accepted.value(u"approvedFillerStock").toArray().size()));
    plan.mixedStockAllowed=accepted.value(u"mixedStockAllowed").toBool(accepted.value(u"allowMixedFiller").toBool(true));
    plan.layMultiplier = accepted.value(u"layMultiplier").toDouble(10);
    plan.layOverrideSource = accepted.value(u"layOverrideSource").toString();
    plan.mode = accepted.value(u"mode").toString() == u"smoothest" ? ConstructionMode::Smoothest : ConstructionMode::Smallest;
    for (const auto &entry : accepted.value(u"runs").toArray()) {
        const auto row = entry.toObject();
        ConstructionRun run;
        run.id = row.value(u"id").toString();
        run.label = row.value(u"label").toString();
        run.startNode = row.value(u"startNode").toString();
        run.stopNode = row.value(u"stopNode").toString();
        run.axialMm = row.value(u"axialMm").toDouble();
        run.bareOdMm = row.value(u"bareOdMm").toDouble();
        run.roundness = row.value(u"roundness").toDouble();
        run.maximumGapMm = row.value(u"maximumGapMm").toDouble();
        if (row.value(u"finishedOdMm").isDouble()) run.finishedOdMm = row.value(u"finishedOdMm").toDouble();
        run.sleeve = row.value(u"sleeve").toString();
        run.bootTail = row.value(u"bootTail").toString();
        run.componentDigest=row.value(u"componentDigest").toString();
        run.startId=row.value(u"startId").toString();
        run.stopId=row.value(u"stopId").toString();
        run.stationMm=row.value(u"stationMm").toDouble();
        run.branchId=row.value(u"branchId").toString();
        run.continuation=row.value(u"continuation").toString();
        for (const auto &segment : row.value(u"segments").toArray()) run.segmentIds << segment.toString();
        for (const auto &transition : row.value(u"transitions").toArray()) run.transitions << transition.toString();
        for (const auto &value : row.value(u"elements").toArray()) {
            const auto item = value.toObject();
            ConstructionSlot slot;
            auto &e = slot.element;
            e.id = item.value(u"id").toString(); e.name = item.value(u"name").toString();
            e.partNumber = item.value(u"partNumber").toString(); e.group = item.value(u"material").toString();
            e.color = item.value(u"color").toString(); e.stripe = item.value(u"stripe").toString();
            e.endpoints = item.value(u"endpoints").toString();
            e.purpose = item.value(u"purpose").toString(); e.filler = item.value(u"filler").toBool();
            e.odMm = item.value(u"odMm").toDouble(); e.trimMm = item.value(u"trimMm").toDouble();
            for (const auto &id : item.value(u"wireIds").toArray()) e.wireIds << id.toString();
            for (const auto &id : e.wireIds) if (!run.wireIds.contains(id)) run.wireIds << id;
            slot.layer = item.value(u"layer").toInt(); slot.slot = item.value(u"slot").toInt();
            if (slot.layer < 0 || slot.layer > 1000 || e.odMm <= 0) continue;
            slot.centerMm = {item.value(u"xMm").toDouble(),item.value(u"yMm").toDouble()};
            slot.exitNode=item.value(u"exitNode").toString();
            slot.destination=item.value(u"destination").toString();
            slot.distanceToExitMm=item.value(u"distanceToExitMm").toDouble();
            slot.leftHand = item.value(u"leftHand").toBool();
            slot.pitchMm = item.value(u"pitchMm").toDouble(); slot.turns = item.value(u"turns").toDouble();
            slot.axialMm = item.value(u"axialMm").toDouble(); slot.helicalMm = item.value(u"helicalMm").toDouble();
            slot.cutMm = item.value(u"cutMm").toDouble();
            if (e.filler) {
                e.article=item.value(u"article").toObject();
                if(item.value(u"availableMm").isDouble())e.availableMm=item.value(u"availableMm").toDouble();
                ++run.fillerCount; run.fillerLengthMm += slot.cutMm;
                if (item.value(u"cost").isDouble() && slot.cutMm>0) {
                    const double cost=item.value(u"cost").toDouble();
                    e.costPerMetre=cost*1000/slot.cutMm;
                    if (run.fillerCount==1) run.fillerCost=0;
                    if (run.fillerCost) *run.fillerCost+=cost;
                } else run.fillerCost.reset();
            }
            run.materialLengthMm += slot.cutMm;
            if (size_t(slot.layer) >= run.layers.size()) run.layers.resize(size_t(slot.layer) + 1);
            auto &layer = run.layers[size_t(slot.layer)];
            layer.number = slot.layer; layer.pitchMm = slot.pitchMm; layer.leftHand = slot.leftHand;
            layer.diameterMm = std::max(layer.diameterMm, 2 * QLineF(QPointF(),slot.centerMm).length() + e.odMm);
            layer.positions.push_back(std::move(slot));
        }
        plan.runs.push_back(std::move(run));
    }
    return plan;
}

QString constructionTextInUnits(QString text,Units units)
{
    if(units==Units::Millimeters)return text;
    static const QRegularExpression mm(QStringLiteral("(?<![\\w.])(-?\\d+(?:\\.\\d+)?(?:[eE][+-]?\\d+)?)(?:/(-?\\d+(?:\\.\\d+)?(?:[eE][+-]?\\d+)?))? mm\\b"));
    const auto number=[units](double value){return QString::number(mmToUnits(value,units),'f',2);};
    auto match=mm.match(text);
    while(match.hasMatch()) {
        QString replacement=number(match.captured(1).toDouble());
        if(!match.captured(2).isEmpty())replacement+=u'/'+number(match.captured(2).toDouble());
        replacement+=u' '+unitsSymbol(units);
        const auto start=match.capturedStart();
        text.replace(start,match.capturedLength(),replacement);
        match=mm.match(text,start+replacement.size());
    }
    return text;
}

QStringList constructionProtectionIssues(const Harness &h, const Library &library, const ConstructionRun &run)
{
    QStringList issues;
    if (run.layers.empty()) return issues;
    for (const auto &segment : h.layoutSegments) {
        if (!run.segmentIds.contains(segment.id)) continue;
        const auto review = reviewPrimarySleeve(segment, library, {run.bareOdMm, int(run.wireIds.size()), {}},
                                              h.settings.sleevingDiameterMarginPercent);
        if (!segment.sleevingId.isEmpty() && review.stack.primaryFit != SleevingFit::Fits)
            issues << Tr::tr("Assigned primary sleeve needs dimensional review on the layered underlay (%1). %2").arg(segment.id,primarySleeveFitDescription(review));
        for (const auto &layer : review.stack.layers)
            if (layer.installationConflict || !layer.coverageFits || layer.fit == SleevingFit::TooSmall
                || layer.fit == SleevingFit::ShrinkTooLoose || layer.fit == SleevingFit::BelowApplicationRange)
                issues << Tr::tr("Assigned protection layer needs review on the layered underlay (%1).").arg(segment.id);
    }
    issues.removeDuplicates();
    return issues;
}

QString constructionRevisionLabel(const ConstructionPlan &plan)
{
    return Tr::tr("%1 calculation %2 | Lay %3 | Approved stock %4 | %5").arg(
        plan.mode==ConstructionMode::Smoothest ? Tr::tr("Smoothest") : Tr::tr("Smallest"),
        (plan.reviewRevision.isEmpty()?plan.fingerprint:plan.reviewRevision).left(12)).arg(plan.layMultiplier)
        .arg(plan.approvedStockCount).arg(plan.mixedStockAllowed ? Tr::tr("Mixed gauges permitted") : Tr::tr("Single SKU"));
}

QString constructionRunState(const Harness &h, const Library &library, const ConstructionPlan &plan,
                             const ConstructionRun &run)
{
    const auto accepted = currentAcceptedConstruction(h, library);
    const auto candidate = acceptedConstructionJson(plan, {run.id});
    const auto runs = candidate.value(u"runs").toArray();
    if (!runs.isEmpty() && accepted.value(u"mode") == candidate.value(u"mode")) {
        for (const auto &entry : accepted.value(u"runs").toArray()) {
            const auto row = entry.toObject();
            if (row.value(u"id").toString() == run.id && row.value(u"elements") == runs.first().toObject().value(u"elements")) {
                if (!constructionProtectionIssues(h, library, run).isEmpty())
                    return Tr::tr("Accepted planning estimate; assigned protection needs review.");
                return Tr::tr("Accepted planning estimate; physical installation review required.");
            }
        }
    }
    if (!run.eligible() || !plan.issues.isEmpty() || !constructionProtectionIssues(h, library, run).isEmpty())
        return Tr::tr("Partial or held estimate; engineering review required.");
    return Tr::tr("Preliminary estimate; review and accept.");
}

QString constructionSleeveReview(const LayoutSegment &segment, const Library &library, double bareMm,
                                 int wireCount, double marginPercent, Units units)
{
    const auto precise = [units](double mm) {
        auto value = QString::number(mmToUnits(mm, units), 'f', 4) + u' ' + unitsSymbol(units);
        if (units != Units::Millimeters) value += Tr::tr(" (%1 mm)").arg(mm, 0, 'f', 4);
        return value;
    };
    const auto review = reviewPrimarySleeve(segment, library, {bareMm, wireCount, {}}, marginPercent);
    const auto &stack = review.stack;
    const auto *assigned = review.assigned;
    QString text;
    if (assigned) {
        text = Tr::tr("Assigned material %1 %2").arg(assigned->family, assigned->sizeLabel);
        if (assigned->kind == SleevingKind::HeatShrink) {
            text += Tr::tr("; expanded ID %1").arg(precise(assigned->innerDiameterMm));
            if (assigned->recoveredDiameterMm) text += Tr::tr("; recovered ID %1").arg(precise(*assigned->recoveredDiameterMm));
        }
    } else text = segment.sleevingId.isEmpty() ? Tr::tr("No primary sleeve assigned.")
        : Tr::tr("Assigned primary sleeve record missing: %1.").arg(segment.sleevingId);
    if (review.requiredIdMm)
        text += Tr::tr("\nPrimary underlay %1; required ID %2 (%3% margin).")
                .arg(precise(*stack.primaryMaximumUnderlayMm), precise(*review.requiredIdMm)).arg(marginPercent);
    if (assigned) {
        text += u'\n' + primarySleeveFitDescription(review);
        if (stack.primaryMinimumUnderlayMm && stack.primaryMaximumUnderlayMm)
            text += Tr::tr("\nProvisional recommendation: %1").arg(review.candidate.sleeving ? review.candidate.sleeving->sizeLabel
                : Tr::tr("No compatible size"));
        if (assigned->kind == SleevingKind::HeatShrink) {
            text += review.passOverMm > 0 ? Tr::tr("\nRecorded pass-over %1; required insertion ID %2 with margin.")
                    .arg(precise(review.passOverMm), precise(review.passOverMm * (1 + marginPercent / 100)))
                : Tr::tr("\nPass-over unmeasured; confirm largest obstruction before installation.");
            text += review.assemblySequence.isEmpty() ? Tr::tr("\nAssembly sequence unconfirmed.")
                : Tr::tr("\nRecorded assembly sequence: %1").arg(review.assemblySequence);
        }
    }
    if (const auto local = localProtectionDiameter(stack, 0, segment.lengthMm); local.maximumMm)
        text += Tr::tr("\nEstimated finished OD with assigned material %1; verify physical construction.")
                    .arg(precise(*local.maximumMm));
    return text;
}

QString constructionReport(const ConstructionPlan &plan,Units units)
{
    const auto precise=[units](double mm){return QString::number(mmToUnits(mm,units),'f',4)+u' '+unitsSymbol(units);};
    QString report=Tr::tr("Construction estimates - %1\n").arg(plan.mode==ConstructionMode::Smallest?Tr::tr("Smallest"):Tr::tr("Smoothest"));
    report+=Tr::tr("Planning geometry only. Confirm physical construction, transitions and installation.\n");
    report+=constructionRevisionLabel(plan)+u'\n';
    report+=Tr::tr("Lay multiplier %1; construction basis %2.\n").arg(plan.layMultiplier)
        .arg(plan.layOverrideSource.isEmpty()?Tr::tr("normal 8 to 12 range"):plan.layOverrideSource);
    for(const auto &issue:plan.issues)report+=issue+u'\n';
    for(const auto &run:plan.runs) {
        report+=Tr::tr("\n%1 (%2)\nAxial %3 mm; bare OD %4; gap %5; roundness %6%; fillers %7 (%8 mm)\n")
            .arg(run.label,run.segmentIds.join(u", "_s)).arg(run.axialMm).arg(precise(run.bareOdMm)).arg(precise(run.maximumGapMm))
            .arg(run.roundness*100).arg(run.fillerCount).arg(run.fillerLengthMm);
        report += Tr::tr("Start %1; stop %2. Provisional sleeve recommendation %3. Boot tail %4.\n").arg(run.startNode,run.stopNode,run.sleeve,run.bootTail);
        if(run.finishedOdMm)report+=Tr::tr("Estimated finished OD with assigned material %1 mm\n").arg(*run.finishedOdMm);
        report+=Tr::tr("Build station %1?%2 mm | %3 ? %4 | continuation %5\n")
            .arg(run.stationMm).arg(run.stationMm+run.axialMm).arg(run.startId,run.stopId,run.continuation);
        for(const auto &issue:run.issues+run.transitions)report+=issue+u'\n';
        if(run.fillerTrials)report+=Tr::tr("Evaluated %1 outer ring arrangements.\n").arg(run.fillerTrials);
        for(const auto &comparison:run.fillerComparisons)report+=comparison+u'\n';
        for(const auto *slot:allPositions(run)) {
            const auto &e=slot->element;
            report+=Tr::tr("%1 | %2 | %3 | layer %4 slot %5 | OD %6 | %7 | pitch %8 mm | turns %9 | axial %10 mm | ideal helical %11 mm | trim per end %12 mm | cut %13 mm\n")
                .arg(e.name,e.group,e.partNumber).arg(slot->layer).arg(slot->slot).arg(precise(e.odMm))
                .arg(slot->leftHand?Tr::tr("left"):Tr::tr("right")).arg(slot->pitchMm).arg(slot->turns).arg(slot->axialMm)
                .arg(slot->helicalMm).arg(e.trimMm).arg(slot->cutMm);
            if (!e.filler) report+=Tr::tr("  %1 | conductors %2 | %3 / %4 | exit %5 ? %6 after %7 mm | phase %8? ? %9?\n")
                .arg(e.id,e.wireIds.join(u", "_s),e.color,e.stripe,slot->exitNode,slot->destination)
                .arg(slot->distanceToExitMm).arg(std::atan2(slot->centerMm.y(),slot->centerMm.x())*180/pi)
                .arg(std::atan2(slot->endCenterMm().y(),slot->endCenterMm().x())*180/pi);
            if (e.filler) report += Tr::tr("  Purpose %1; quantity 1; cost %2.\n").arg(e.purpose,
                e.costPerMetre ? QString::number(slot->cutMm / 1000 * *e.costPerMetre,'f',2) : Tr::tr("unknown"));
            if(e.filler && !e.article.isEmpty())report+=Tr::tr("  %1; %2; %3; color %4; %5\n")
                .arg(e.article.value(u"orderingDesignation").toString(),e.article.value(u"manufacturer").toString(),
                     e.article.value(u"gauge").toString(),e.color,e.article.value(u"measuredSource").toString(e.article.value(u"odBasis").toString()));
        }
    }
    return constructionTextInUnits(report,units);
}

} // namespace tbh::calc
