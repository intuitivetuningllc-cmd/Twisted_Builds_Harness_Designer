// SPDX-License-Identifier: GPL-3.0-or-later
#include "commands/CatalogPlacement.h"
#include "commands/EntityCommands.h"
#include "Document.h"
#include "io/DeviceApplications.h"
#include "model/ConnectorCatalog.h"
#include "model/Library.h"
#include "schematic/SchematicItems.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QSet>
#include <algorithm>

namespace tbh::app {
using namespace Qt::StringLiterals;
namespace {
class Tr { Q_DECLARE_TR_FUNCTIONS(CatalogPlacement) };
const QJsonObject *exactCatalogHousing(const Library &library,const QString &maker,const QString &pn)
{
    const QJsonObject *match=nullptr;
    for(const auto &record:library.catalogParts)if(record.value(u"category").toString()==u"connectors" &&
        record.value(u"partNumber").toString().compare(pn,Qt::CaseInsensitive)==0 && catalogManufacturerMatches(record,maker)){
        if(match)return nullptr;
        match=&record;
    }
    return match;
}
bool sameDevice(const Connector &connector,const CatalogPlacementRequest &request)
{
    if(!request.device||!connector.deviceMember)return false;
    const auto &d=*connector.deviceMember;
    return d.definitionId==request.device->id && d.definitionVersion==request.device->definitionVersion &&
        (d.extra.value(u"side").toString()==u"mate")==request.mate;
}
bool sameHousing(const Connector &c,const QJsonObject &record)
{
    if(c.deviceMember)return false;
    const auto ref=c.extra.value(u"catalogRef").toString();
    return !ref.isEmpty()?ref==catalogReference(record):
        c.partNumber.compare(record.value(u"partNumber").toString(),Qt::CaseInsensitive)==0 &&
        catalogManufacturerMatches(record,c.manufacturer);
}
const LayoutNode *placedNode(const Harness &h,const QString &id)
{
    const auto it=std::find_if(h.layoutNodes.begin(),h.layoutNodes.end(),[&](const auto &node){
        return node.refId==id||std::find(node.sharedRefIds.begin(),node.sharedRefIds.end(),id)!=node.sharedRefIds.end();
    });
    return it==h.layoutNodes.end()?nullptr:&*it;
}
bool isPlaced(const Harness &h,const QString &id,bool layout)
{
    // Legacy connectors without explicit coordinates were auto-placed on the first sheet.
    return layout?placedNode(h,id)!=nullptr:!h.schematic.explicitlyUnplaced(id);
}
QString uniqueLabel(const QString &base,QSet<QString> &used)
{
    QString label=base;int suffix=2;
    while(used.contains(label))label=base+u' '+QString::number(suffix++);
    used.insert(label);return label;
}
std::optional<Connector> makeGeneric(const Library &library,const QJsonObject &selected,const QString &label)
{
    const auto pn=selected.value(u"partNumber").toString();
    const auto make=selected.value(u"manufacturer").toString();
    const auto ref=catalogReference(selected);
    const auto *record=catalogPartByReference(library,ref);
    const ConnectorPart *native=library.connectorPart(pn);
    if(record){
        if(record->value(u"verification").toString()==u"conflict"||!connectorCavities(*record).valid()||
            !native||native->extra.value(u"catalogRef").toString()!=ref)return {};
    }else if(!native||native->manufacturer.compare(make,Qt::CaseInsensitive)!=0||
             !selected.contains(u"native")||!validCavityLabels(native->cavityLabels)||!native->extra.value(u"catalogRef").toString().isEmpty())return {};
    Connector c;c.id=newId();c.label=label;c.partNumber=native->partNumber;c.manufacturer=native->manufacturer;
    c.description=native->description;c.gender=native->gender;
    if(record)c.extra[u"catalogRef"]=ref;
    if(native->extra.value(u"cavityLabelsUnverified").toBool())c.extra[u"cavityLabelsUnverified"]=true;
    for(const auto &name:native->cavityLabels){Pin pin;pin.id=newId();pin.label=name;c.pins.push_back(std::move(pin));}
    if(pn.startsWith(u"TB-REF-",Qt::CaseInsensitive))c.extra[u"deviceOnlyPort"]=true;
    setConnectorBootMode(c,BootSelectionMode::Automatic);
    return c;
}
}

Connector makeDeviceConnector(const io::DeviceDefinition &d,const io::DeviceConnectorDefinition &p,const Library &library,
    const QString &instanceId,const QString &label,bool mate)
{
    if(d.reviewOnly)return {};
    Connector c;c.id=newId();c.label=label;
    c.partNumber=mate?p.matePartNumber:p.housingPartNumber;
    c.manufacturer=mate?(p.mateManufacturer.isEmpty()?p.housingManufacturer:p.mateManufacturer):p.housingManufacturer;
    const auto side=mate?Tr::tr("Harness mate"):p.housingSide;
    if(c.partNumber.isEmpty()){
        c.extra[u"deviceOnlyPort"]=true;
        c.description=p.batteryStud?Tr::tr("Device battery stud"):Tr::tr("Documented logical port; exact housing identity pending");
    }
    if(const auto *record=exactCatalogHousing(library,c.manufacturer,c.partNumber)){
        c.extra[u"catalogRef"]=catalogReference(*record);
        c.description=record->value(u"description").toString();
        const auto contacts=record->value(u"contacts").toString();
        c.gender=contacts==u"male"?Gender::Male:contacts==u"female"?Gender::Female:Gender::None;
    }
    if(p.batteryStud)c.extra[u"deviceBatteryStud"]=true;
    if(!mate&&p.providedWithDevice)c.extra[u"deviceProvidedHousing"]=true;
    if(c.partNumber.startsWith(u"TB-REF-",Qt::CaseInsensitive))c.extra[u"deviceOnlyPort"]=true;
    c.extra[u"cavityLabelsUnverified"]=true;
    if(!side.isEmpty())c.extra[u"deviceSide"]=side;
    if(!p.orderingDesignation.isEmpty())c.extra[u"deviceOrderingDesignation"]=p.orderingDesignation;
    if(!d.installationWarning.isEmpty())c.extra[u"deviceWiringWarning"]=d.installationWarning;
    if(!d.orientationNote.isEmpty())c.extra[u"deviceOrientationNote"]=d.orientationNote;
    if(!d.documentation.isEmpty())c.extra[u"deviceDocumentation"]=QJsonArray::fromStringList(d.documentation);
    c.extra[u"deviceMatePartNumber"]=mate?p.housingPartNumber:p.matePartNumber;
    c.extra[u"deviceWedgePartNumber"]=mate?p.mateWedgePartNumber:p.wedgePartNumber;
    c.extra[u"deviceMateWedgePartNumber"]=mate?p.wedgePartNumber:p.mateWedgePartNumber;
    if(!p.batteryStud)setConnectorBootMode(c,BootSelectionMode::Automatic);
    c.deviceMember=DeviceMembership{instanceId,d.id,d.definitionVersion,p.role,d.source.revision,d.source.url.toString(),p.functionPage,{}};
    if(mate)c.deviceMember->extra[u"side"]=u"mate"_s;
    for(const auto &position:p.pins){
        Pin pin;pin.id=newId();pin.label=position.label.isEmpty()?p.role+QString::number(position.position):position.label;
        pin.baseFunction=position.baseFunction;
        if(!position.wireColor.isEmpty())pin.extra[u"deviceWireColor"]=position.wireColor;
        if(!position.direction.isEmpty())pin.extra[u"deviceDirection"]=position.direction;
        if(!position.alternativeFunctions.isEmpty())pin.extra[u"alternativeFunctions"]=QJsonArray::fromStringList(position.alternativeFunctions);
        c.pins.push_back(std::move(pin));
    }
    return c;
}

std::vector<CatalogPlacementMatch> catalogPlacementMatches(const Harness &h,const CatalogPlacementRequest &request)
{
    std::vector<CatalogPlacementMatch> result;
    for(const auto &c:h.connectors) {
        if(request.device){
            if(!sameDevice(c,request))continue;
            const auto id=c.deviceMember->instanceId;
            auto found=std::find_if(result.begin(),result.end(),[&](const auto &entry){return entry.id==id;});
            if(found==result.end())result.push_back({id,c.label});
            else found->label+=u", "_s+c.label;
        }else if(sameHousing(c,request.part)){
            result.push_back({c.id,c.label+(isPlaced(h,c.id,request.layout)?Tr::tr(" (placed)"):Tr::tr(" (available to place)"))});
        }
    }
    return result;
}
std::vector<CanvasView::PlacementGhost> CatalogPlacementPlan::ghosts() const
{
    std::vector<CanvasView::PlacementGhost> result;
    for(const auto &entry:members)if(!entry.alreadyPlaced)result.push_back({entry.bounds.translated(entry.offset),entry.connector.label});
    return result;
}

std::optional<CatalogPlacementPlan> prepareCatalogPlacement(const Harness &h,const Library &library,
    const CatalogPlacementRequest &request,const QString &sheetId,const QString &existingId,QString *error)
{
    CatalogPlacementPlan plan;plan.request=request;plan.sheetId=sheetId;
    const auto fail=[&](const QString &text)->std::optional<CatalogPlacementPlan>{if(error)*error=text;return {};};
    QSet<QString> labels;for(const auto &c:h.connectors)labels.insert(c.label);
    if(request.device){
        const auto &d=*request.device;
        if(!io::devicePlacementAllowed(d))return fail(Tr::tr("The selected configuration requires verification before placement."));
        if(io::isRotaryKeypad(d) && (d.connectors.size()!=2 || d.connectors[0].role!=u"C" || d.connectors[1].role!=u"I"))
            return fail(Tr::tr("Select a complete rotary keypad package with both C and I ports."));
        const QString instance=existingId.isEmpty()?newId():existingId;
        QString labelBase=d.manufacturer+u' '+d.name;
        if(!existingId.isEmpty()){
            const auto found=std::find_if(h.connectors.begin(),h.connectors.end(),[&](const auto &c){return sameDevice(c,request)&&c.deviceMember->instanceId==instance;});
            if(found==h.connectors.end())return fail(Tr::tr("The selected device instance is no longer present."));
            const auto suffix=found->label.lastIndexOf(u" Conn "_s);
            if(suffix>=0)labelBase=found->label.left(suffix);
        }else{
            int number=1;while(std::any_of(h.connectors.begin(),h.connectors.end(),[&](const auto &c){
                return c.label.startsWith((number==1?labelBase:labelBase+u' '+QString::number(number))+u" Conn "_s);
            }))++number;
            if(number>1)labelBase+=u' '+QString::number(number);
        }
        for(const auto &p:d.connectors){
            if(request.mate&&p.matePartNumber.isEmpty())return fail(Tr::tr("The selected mating article is unavailable."));
            const Connector *existing=nullptr;
            if(!existingId.isEmpty())for(const auto &c:h.connectors)if(sameDevice(c,request)&&c.deviceMember->instanceId==instance&&c.deviceMember->role==p.role){
                if(existing)return fail(Tr::tr("This device instance has duplicate port assignments requiring review."));
                existing=&c;
            }
            if(existing){plan.members.push_back({*existing,true,isPlaced(h,existing->id,request.layout)});plan.matchedLabels<<existing->label;}
            else plan.members.push_back({makeDeviceConnector(d,p,library,instance,uniqueLabel(labelBase+u" Conn "_s+p.role,labels),request.mate)});
        }
    }else{
        if(request.part.isEmpty())return fail(Tr::tr("Select an exact connector article."));
        if(!existingId.isEmpty()){
            const auto found=std::find_if(h.connectors.begin(),h.connectors.end(),[&](const auto &c){return c.id==existingId&&sameHousing(c,request.part);});
            if(found==h.connectors.end())return fail(Tr::tr("The selected connector is no longer available."));
            plan.members.push_back({*found,true,isPlaced(h,found->id,request.layout)});plan.matchedLabels<<found->label;
        }else {
            const auto label=uniqueLabel(request.part.value(u"partNumber").toString(),labels);
            const auto connector=makeGeneric(library,request.part,label);
            if(!connector)return fail(Tr::tr("The exact connector definition is missing or has ambiguous cavity labels. Review the library."));
            plan.members.push_back({*connector});
        }
    }
    double vertical=0;
    for(auto &entry:plan.members)if(!entry.alreadyPlaced){
        entry.offset={0,vertical};
        if(request.layout)entry.bounds=QRectF(-30,-30,360,100);
        else entry.bounds=QRectF(-ConnectorItem::kStubLength,-4,
            ConnectorItem::kWidth+2*ConnectorItem::kStubLength,ConnectorItem::kHeaderHeight+entry.connector.pins.size()*ConnectorItem::kRowHeight+8);
        vertical+=entry.bounds.height()+60;
    }
    return plan;
}
bool commitCatalogPlacement(Document *document,const CatalogPlacementPlan &plan,QPointF origin,Selection *selected)
{
    if(plan.request.device&&!io::devicePlacementAllowed(*plan.request.device))return false;
    auto *model=document->model();const auto &h=model->harness();
    if(!plan.request.layout&&std::none_of(h.schematic.sheets.begin(),h.schematic.sheets.end(),[&](const auto &s){return s.id==plan.sheetId;}))return false;
    for(const auto &entry:plan.members){
        const auto *current=model->find<Connector>(entry.connector.id);
        if(entry.existing&&(!current||*current!=entry.connector||entry.alreadyPlaced!=isPlaced(h,current->id,plan.request.layout)))return false;
        if(!entry.existing&&current)return false;
    }
    const QString text=Tr::tr("Place library selection");
    auto command=std::make_unique<QUndoCommand>(text);
    Selection selection;
    for(const auto &entry:plan.members){
        const auto id=entry.connector.id;const auto pos=origin+entry.offset;
        selection.connectors.insert(id);
        if(entry.alreadyPlaced){
            if(plan.request.layout)if(const auto *node=placedNode(h,id))selection.layoutNodes.insert(node->id);
            continue;
        }
        if(plan.request.layout){
            if(!entry.existing)new AddEntityCommand<Connector>(model,entry.connector,{},text,command.get(),true);
            LayoutNode node{newId(),LayoutNodeType::Connector,id,pos,{}};
            selection.layoutNodes.insert(node.id);
            new AddEntityCommand<LayoutNode>(model,std::move(node),{},text,command.get());
        }else{
            SchematicPlacement placement;placement.position=pos;placement.sheetId=plan.sheetId;
            if(!entry.existing)new AddEntityCommand<Connector>(model,entry.connector,{{id,placement}},text,command.get());
            else new SetPlacementsCommand(model,{{id,placement}},text,command.get());
        }
    }
    if(command->childCount())document->undoStack()->push(command.release());
    if(selected)*selected=selection;
    return true;
}
}
