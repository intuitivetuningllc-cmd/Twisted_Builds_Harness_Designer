// SPDX-License-Identifier: GPL-3.0-or-later
#include "io/DeviceApplications.h"
#include "io/CatalogCsv.h"
#include "model/ConnectorCatalog.h"
#include "model/Library.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QHash>
#include <QRegularExpression>
#include <algorithm>

namespace tbh::io {
namespace {
using namespace Qt::StringLiterals;
class Tr { Q_DECLARE_TR_FUNCTIONS(DeviceApplications) };

QString compact(QStringView text)
{
    QString result;
    // A plus suffix is a model distinction (for example T12 and T12+).
    for(const auto c:text)if(c.isLetterOrNumber() || c==u'+')result+=c;
    return result.toCaseFolded();
}

// Pass 3 audit identifiers are secondary search keys, independent of article numbers.
const QHash<QString, QString> &auditIds()
{
    static const QHash<QString, QString> ids{
        {u"moristech.p32-black-box-pdm.review"_s, u"D024"_s},
        {u"moristech.p30-black-box-pdm.review"_s, u"D025"_s},
        {u"moristech.p14-black-box-pdm.review"_s, u"D026"_s},
        {u"syltech.fluid-temperature-sensor-flylead-msts-fl-clt-ss.review"_s, u"D001"_s},
        {u"bosch.pressure-sensor-for-liquid-10-bar-0-281-006-119.review"_s, u"D005"_s},
        {u"borgwarner.garrett-borgwarner-turbo-speed-sensor-179430.review"_s, u"D007"_s},
        {u"dynam-labs.vcu.review"_s, u"D008"_s},
        {u"maxxecu.gen2-sport.review"_s, u"D010"_s},
        {u"maxxecu.gen2-track.review"_s, u"D014"_s},
        {u"holley.efi-programmable-8-channel-injector-driver-module.review"_s, u"D022"_s},
        {u"haltech.ht-038006-tacho-output-adaptor.review"_s, u"D023"_s},
        {u"scs.delta-abs-gen-2-rev-3.review"_s, u"D028"_s},
        {u"hp-electronik.powerbox-hp8440.review"_s, u"D029"_s},
        {u"haltech.gps-speed-input-module.review"_s, u"D039"_s},
        {u"motorsport-electronics.apex-24-pdm.review"_s, u"D047"_s},
        {u"link-ecu.link-remote-e-throttle-module-115-1000.review"_s, u"D056"_s},
        {u"canchecked.mce18-v3.review"_s, u"D062"_s},
        {u"dtafast.t12-plus.review"_s, u"D065"_s},
        {u"dtafast.t12.review"_s, u"D066"_s},
        {u"rife.100-psi-pressure-sensor-transducer-1-8-npt.review"_s, u"D073"_s},
        {u"injector-dynamics.1050-xds.review"_s, u"D074"_s},
        {u"bosch.tps-sensor-0-280-122-001-0280122001.review"_s, u"D078"_s},
        {u"haltech.ht-010136-4-bar-motorsport-map-sensor.review"_s, u"D079"_s},
        {u"bosch.0-261-231-173-knock-sensor-0261231173.review"_s, u"D080"_s},
        {u"syltech.flex-fuel-sensor-ss-0616-101.review"_s, u"D081"_s},
        {u"motec.e888.review"_s, u"D083"_s},
        {u"bosch.combined-pressure-and-temperature-sensor-pst-f-1.review"_s, u"D084"_s},
        {u"asmoto.membranepanel.review"_s, u"D087"_s},
        {u"delphi.25037225-intake-air-temp-sensor.review"_s, u"D091"_s},
        {u"bosch.0-261-231-045-0261231045-knock-sensor.review"_s, u"D092"_s},
        {u"toyota.2jz-cam-sensor.review"_s, u"D096"_s},
        {u"rife.3-bar-dtm-series-map-sensor-1-8-npt.review"_s, u"D102"_s},
        {u"rife.100-psi-dtm-series-pressure-sensor-transducer.review"_s, u"D103"_s},
        {u"rife.double-sensor-block-2-m5-inputs.review"_s, u"D109"_s},
        {u"turbolamik.tcu-2-0.review"_s, u"D114"_s},
        {u"bosch.t-map-sensor-4-bar-130-deg-c.review"_s, u"D115"_s},
        {u"syltech.mscs-10-bar-gauge-pressure-temperature-sensor.review"_s, u"D117"_s},
        {u"continental.ethanol-sensor-13577429.review"_s, u"D124"_s},
        {u"haltech.ic-7.review"_s, u"D126"_s},
        {u"maxxecu.relay-box-v3.review"_s, u"D130"_s},
        {u"rife.quad-block.review"_s, u"D132"_s},
        {u"msel.solid-state-master-relay-club-battery-isolator.review"_s, u"D137"_s},
        {u"haltech.elite-can-hub-4-port.review"_s, u"D138"_s},
        {u"motec.m170.review"_s, u"D143"_s},
        {u"bosch.0-261-230-119-3-bar-map-sensor.review"_s, u"D156"_s},
        {u"ecumaster.lambda-to-can-rev-1"_s, u"D158"_s},
        {u"ecumaster.lambda-to-can-rev-2"_s, u"D158"_s},
        {u"toyota.1996-1999-ep91-glanza-v-windscreen-wiper-motor.review"_s, u"D159"_s},
        {u"toyota.1998-1999-ep91-toyota-starlet-glanza-v-body-connectors.review"_s, u"D161"_s},
        {u"toyota.4e-fte-distributor-cam-sensor.review"_s, u"D162"_s},
        {u"mw.pro-drag1-250mj-s3.review"_s, u"D163"_s},
        {u"ecumaster.edl-1"_s, u"D165"_s},
        {u"link-ecu.g4x-xtremex.review"_s, u"D171"_s},
        {u"maxxecu.gen2-race.review"_s, u"D179"_s},
        {u"link-ecu.g4-storm.review"_s, u"D183"_s},
        {u"link-ecu.g4x-atomx.review"_s, u"D184"_s},
        {u"link-ecu.g4x-stormx.review"_s, u"D186"_s},
        {u"haltech.ic-7.legacy-review"_s, u"D126"_s},
        {u"syltech.mscs-4p-g10-n8-rev-2-02-base"_s, u"D117"_s},
    };
    return ids;
}

QString roleQuery(const DeviceDefinition &definition,QStringList &terms)
{
    if(terms.size()<2)return {};
    for(const auto &port:definition.connectors) {
        if(port.role.size()!=1)continue;
        const auto it=std::find_if(terms.begin(),terms.end(),[&](const auto &term){
            return term.compare(port.role,Qt::CaseInsensitive)==0;
        });
        if(it!=terms.end()){
            terms.erase(it);return port.role;
        }
    }
    return {};
}
}

bool isRotaryKeypad(const DeviceDefinition &d)
{
    return d.id.startsWith(u"ecumaster.keypad15-");
}
QString deviceConfigurationKey(const DeviceDefinition &d)
{
    return d.id+u'/' + QString::number(d.definitionVersion);
}
QString deviceApplicationName(const DeviceDefinition &d)
{
    return isRotaryKeypad(d)?Tr::tr("ECUMaster 15-position CAN Keypad with Rotary Switches"):d.manufacturer+u' '+d.name;
}
QString deviceVariantName(const DeviceDefinition &d)
{
    if(d.reviewOnly)return Tr::tr("Review only");
    if(!isRotaryKeypad(d))return {};
    if(d.id.endsWith(u"-amphenol"))return Tr::tr("Amphenol");
    if(d.id.endsWith(u"-b"))return Tr::tr("Deutsch sealed B");
    return Tr::tr("Molex A");
}
QString devicePortName(const DeviceDefinition &d,const DeviceConnectorDefinition &p)
{
    if(isRotaryKeypad(d))return p.role==u"C"?Tr::tr("C / CAN and power"):Tr::tr("I / External inputs");
    return p.role;
}
QString devicePortIdentity(const DeviceConnectorDefinition &p)
{
    QString result=p.housingPartNumber.isEmpty()?Tr::tr("Housing identity pending"):p.housingPartNumber;
    if(!p.orderingDesignation.isEmpty())result+=u" ("_s+p.orderingDesignation+u')';
    return result;
}
QString deviceApplicationText(const DeviceApplication &a)
{
    const auto &d=*a.device;const auto &p=*a.port;
    const auto part=a.mate?p.matePartNumber:p.housingPartNumber;
    return Tr::tr("%1 %2 | Revision %3 | %4 | %5 | %6")
        .arg(deviceApplicationName(d),deviceVariantName(d),d.source.revision,devicePortName(d,p),a.side,part).simplified();
}

std::optional<int> deviceSearchRelevance(const DeviceDefinition &definition,
    const DeviceConnectorDefinition *port,const QString &query)
{
    QString cleaned=query.toCaseFolded();cleaned.replace(u',',u' ');
    auto terms=cleaned.simplified().split(u' ',Qt::SkipEmptyParts);
    const auto role=roleQuery(definition,terms);
    if(port && !role.isEmpty() && port->role!=role)return {};
    if(!port) {
        std::optional<int> best;
        for(const auto &member:definition.connectors)
            if(const auto score=deviceSearchRelevance(definition,&member,query);score && (!best||*score<*best))best=score;
        return best;
    }
    if(terms.empty()) return 6;
    const auto number=port->housingPartNumber.toCaseFolded(),mate=port->matePartNumber.toCaseFolded();
    if(cleaned.trimmed()==number || (!mate.isEmpty()&&cleaned.trimmed()==mate))return 1;
    QStringList fields{definition.manufacturer,definition.name,deviceApplicationName(definition),
        deviceVariantName(definition),definition.source.revision,devicePortName(definition,*port),
        port->housingManufacturer,port->housingPartNumber,port->matePartNumber,port->orderingDesignation};
    fields+=definition.aliases;
    if (const auto audit = auditIds().value(definition.id); !audit.isEmpty()) fields << audit;
    static const QRegularExpression dtArticle(u"^(dtm|dtp|dt)0[46]-([0-9]{1,2})[ps]"_s);
    for(const auto &article:{number,mate}){
        const auto match=dtArticle.match(article);
        if(match.hasMatch())fields<<match.captured(1)+QString::number(match.captured(2).toInt());
    }
    for(const auto &field:fields)
        if(compact(field)==compact(cleaned)&&!compact(cleaned).isEmpty())return 3;
    if(std::all_of(terms.begin(),terms.end(),[&](const auto &term){
        const auto key=compact(term);
        return !key.isEmpty() && std::any_of(fields.begin(),fields.end(),[&](const auto &field){return compact(field).contains(key);});
    }))return 6;
    return {};
}

std::optional<int> applicationSearchRelevance(const DeviceApplication &app,const QString &query)
{
    return deviceSearchRelevance(*app.device,app.port,query);
}

std::vector<DeviceApplication> connectorApplications(const QJsonObject &record,const Library &library)
{
    Q_UNUSED(library);
    std::vector<DeviceApplication> result;
    if(record.value(u"category").toString()!=u"connectors")return result;
    using Index=QHash<QString,std::vector<DeviceApplication>>;
    static const Index byNumber=[] {
        Index index;
        for(const auto &d:deviceDefinitions())if(!d.legacyOnly)for(const auto &p:d.connectors){
            if(!p.housingPartNumber.isEmpty()){
                const auto side=p.housingSide.isEmpty()?(p.providedWithDevice?Tr::tr("Device port"):Tr::tr("Documented housing")):p.housingSide;
                index[p.housingPartNumber.trimmed().toCaseFolded()].push_back({&d,&p,false,side});
            }
            if(!p.matePartNumber.isEmpty())index[p.matePartNumber.trimmed().toCaseFolded()].push_back({&d,&p,true,Tr::tr("Harness mate")});
        }
        return index;
    }();
    const auto it=byNumber.constFind(record.value(u"partNumber").toString().trimmed().toCaseFolded());
    if(it==byNumber.cend())return result;
    for(const auto &app:*it){
        const auto &p=*app.port;
        const auto make=app.mate&&!p.mateManufacturer.isEmpty()?p.mateManufacturer:p.housingManufacturer;
        if(catalogManufacturerMatches(record,make))result.push_back(app);
    }
    return result;
}

bool isDevicePortSearch(const QString &query)
{
    auto terms=query.toCaseFolded().replace(u',',u' ').simplified().split(u' ',Qt::SkipEmptyParts);
    if(terms.size()<2)return false;
    for(const auto &device:deviceDefinitions())if(!device.legacyOnly){
        auto remaining=terms;
        const auto role=roleQuery(device,remaining);
        if(role.isEmpty())continue;
        // Require the remaining words to identify the device itself. A generic
        // housing query such as "DTM8 key A" must keep its physical search rules.
        QStringList names{device.manufacturer,device.name,deviceApplicationName(device),deviceVariantName(device)};
        names+=device.aliases;
        if(std::all_of(remaining.begin(),remaining.end(),[&](const QString &term){
            return std::any_of(names.begin(),names.end(),[&](const QString &name){return compact(name).contains(compact(term));});
        }))return true;
    }
    return false;
}

std::optional<int> connectorSearchRelevance(const QJsonObject &record,const std::vector<DeviceApplication> &applications,
    const QString &query,bool requirePortApplication)
{
    if(requirePortApplication&&std::none_of(applications.begin(),applications.end(),[&](const auto &app){return applicationSearchRelevance(app,query).has_value();}))return {};
    auto best=catalog::searchRelevance(record,query);
    // Catalog family/key and ordering-number filters describe the physical article.
    // An application link cannot broaden these exact physical filters.
    static const QRegularExpression physicalFilter(u"(?:^|[ ,])(?:dtm|dtp|dt)(?:[0-9]|[ ,]+[0-9])|(?:^|[ ,])[0-9]{1,2}[ ,]+(?:dtm|dtp|dt)(?:$|[ ,])|(?:^|[ ,])key[ ,]+[a-z0-9]+"_s,QRegularExpression::CaseInsensitiveOption);
    if(physicalFilter.match(query).hasMatch())return best;
    if(record.value(u"category").toString()==u"connectors"&&!query.trimmed().isEmpty()){
        const auto key=compact(query);
        for(const auto field:{QStringView(u"applicationAliases"),QStringView(u"manufacturerAliases")})
            for(const auto &alias:record.value(field).toArray())if(!key.isEmpty()&&compact(alias.toString())==key&&(!best||*best>2))best=2;
    }
    for(const auto &application:applications) {
        if(const auto rank=applicationSearchRelevance(application,query)) {
            const int score=std::max(2,*rank);
            if(!best||score<*best)best=score;
        }
    }
    return best;
}
const DeviceApplication *bestApplication(const std::vector<DeviceApplication> &applications,const QString &query)
{
    const DeviceApplication *best=nullptr;int score=100;
    for(const auto &application:applications) {
        const auto match=applicationSearchRelevance(application,query);
        if(match&&*match<score){best=&application;score=*match;}
    }
    return best?best:applications.empty()?nullptr:&applications.front();
}
}
