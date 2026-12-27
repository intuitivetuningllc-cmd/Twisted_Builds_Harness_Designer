// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "calc/Construction.h"

namespace tbh::testing {
using namespace Qt::StringLiterals;

inline Harness concentricFixture(bool longBranch=false)
{
    Harness h;
    h.info.name=u"Concentric test"_s;
    h.info.units=Units::Millimeters;
    h.settings.cutLengthAdderPercent=20;
    h.settings.calculatedLayTakeUp=true;
    auto node=[&](const QString &id,double x,double y,bool junction) {
        LayoutNode n;
        n.id=id;
        n.position={x,y};
        if (junction) {
            n.extra={{u"constructionClearanceMm"_s,0.0},{u"constructionTravelMm"_s,20.0}};
        } else {
            n.type=LayoutNodeType::Connector;
            n.refId=u"C"_s+id;
            Connector c;
            c.id=c.label=n.refId;
            h.connectors.push_back(c);
        }
        h.layoutNodes.push_back(n);
    };
    auto edge=[&](const QString &id,const QString &start,const QString &end,double length) {
        LayoutSegment s;
        s.id=id;
        s.nodeA=start;
        s.nodeB=end;
        s.lengthMm=length;
        h.layoutSegments.push_back(s);
    };
    node(u"start"_s,0,0,false);
    node(u"T200"_s,200,0,true);
    node(u"T500"_s,500,0,true);
    node(u"T800"_s,800,0,true);
    node(u"finish"_s,1000,0,false);
    node(u"A"_s,200,longBranch?1500:90,false);
    node(u"B"_s,500,90,false);
    node(u"C"_s,800,90,false);
    edge(u"main1"_s,u"start"_s,u"T200"_s,200);
    edge(u"main2"_s,u"T200"_s,u"T500"_s,300);
    edge(u"main3"_s,u"T500"_s,u"T800"_s,300);
    edge(u"main4"_s,u"T800"_s,u"finish"_s,200);
    if (longBranch) {
        node(u"child"_s,200,300,true);
        node(u"D"_s,320,300,false);
        edge(u"side1"_s,u"T200"_s,u"child"_s,300);
        edge(u"side2"_s,u"child"_s,u"A"_s,1200);
        edge(u"side3"_s,u"child"_s,u"D"_s,120);
    } else edge(u"side1"_s,u"T200"_s,u"A"_s,90);
    edge(u"sideB"_s,u"T500"_s,u"B"_s,90);
    edge(u"sideC"_s,u"T800"_s,u"C"_s,90);
    for (int i=0;i<61;++i) {
        const QString destination=i<7 ? u"finish"_s : i<19 ? u"C"_s : i<37 ? u"B"_s
            : longBranch && i>=44 ? u"D"_s : u"A"_s;
        Wire w;
        w.id=w.circuitId=u"W%1"_s.arg(i+1,2,10,QLatin1Char('0'));
        w.gauge={20,GaugeSystem::Awg};
        w.baseColor=i<7 ? u"red"_s : u"blue"_s;
        w.stripeColor=i%2 ? u"white"_s : QString{};
        w.extra={{u"measuredOdMm"_s,1.0},{u"odMeasurementSource"_s,u"Synthetic boundary fixture"_s}};
        const auto pin=[&](const QString &id) {
            for (auto &c:h.connectors) if (c.id==u"C"_s+id) {
                Pin p;
                p.id=w.id+id;
                p.label=QString::number(c.pins.size()+1);
                c.pins.push_back(p);
                return PinRef{c.id,p.id};
            }
            return PinRef{};
        };
        w.endA=pin(u"start"_s);
        w.endB=pin(destination);
        if (i%2) std::swap(w.endA,w.endB);
        h.wires.push_back(w);
    }
    return h;
}

inline calc::ConstructionOptions concentricOptions()
{
    calc::ConstructionOptions options;
    options.trunkStartId=u"start"_s;
    options.trunkEndId=u"finish"_s;
    return options;
}
}
