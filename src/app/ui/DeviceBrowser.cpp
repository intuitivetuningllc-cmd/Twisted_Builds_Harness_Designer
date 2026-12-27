// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeviceBrowser.h"
#include "io/Review151.h"
#include "ui/ConnectorPreview.h"
#include "ui/CatalogPicker.h"
#include "model/ConnectorCatalog.h"
#include "model/Library.h"
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QScrollBar>
#include <QTimer>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTextBrowser>
#include <QVBoxLayout>
#include <algorithm>

namespace tbh::app {
using namespace Qt::StringLiterals;
namespace {
class Tr { Q_DECLARE_TR_FUNCTIONS(DeviceBrowser) };
const auto favoriteKey=u"catalog/favorites"_s, recentKey=u"catalog/recentlyUsed"_s;
const QJsonObject *exactRecord(const Library &library,const QString &make,const QString &number)
{
    const QJsonObject *found=nullptr;
    for(const auto &part:library.catalogParts)if(part.value(u"category").toString()==u"connectors" &&
        part.value(u"partNumber").toString().compare(number,Qt::CaseInsensitive)==0 && catalogManufacturerMatches(part,make)) {
        if(found)return nullptr;
        found=&part;
    }
    return found;
}
QString configurationPrefix(const io::DeviceDefinition &d) {return u"device:"_s+io::deviceConfigurationKey(d)+u'/';}
QStringList historyFor(bool favorites){return favorites?catalogFavorites():catalogRecents();}
bool availableConfiguration(const QString &key,const io::DeviceDefinition &d) {
    if(!key.startsWith(configurationPrefix(d)))return false;
    const auto tail=key.mid(configurationPrefix(d).size()).split(u'/');
    if(tail.size()!=2 || (tail[1]!=u"selected" && tail[1]!=u"mate"))return false;
    QStringList roles;
    for(const auto &port:d.connectors)roles<<port.role;
    const auto saved=tail[0].split(u'+');
    if(saved!=roles && (io::isRotaryKeypad(d) || saved.size()!=1 || !roles.contains(saved.front())))return false;
    if(tail[1]==u"mate")for(const auto &port:d.connectors)
        if(saved.contains(port.role)&&port.matePartNumber.isEmpty())return false;
    return true;
}
}
QString partHistoryKey(const QJsonObject &record){return u"part:"_s+catalogReference(record);}
QString catalogPlacementKey(const CatalogPlacementRequest &request)
{
    if(!request.device)return request.part.isEmpty()?QString():partHistoryKey(request.part);
    QStringList roles;for(const auto &p:request.device->connectors)roles<<p.role;
    return configurationPrefix(*request.device)+roles.join(u'+')+(request.mate?u"/mate"_s:u"/selected"_s);
}
QStringList catalogFavorites(){return QSettings().value(favoriteKey).toStringList();}
QStringList catalogRecents(){return QSettings().value(recentKey).toStringList();}
void toggleCatalogFavorite(const QString &key)
{
    if(key.isEmpty())return;
    auto list=catalogFavorites();
    if(!list.removeAll(key))list<<key;
    QSettings().setValue(favoriteKey,list);
}
void recordCatalogUse(const QString &key)
{
    if(key.isEmpty())return;
    auto list=catalogRecents();list.removeAll(key);list.prepend(key);
    while(list.size()>40)list.removeLast();
    QSettings().setValue(recentKey,list);
}
void removeCatalogHistory(bool favorites,const QString &key)
{
    auto list=historyFor(favorites);
    list.removeAll(key);
    QSettings().setValue(favorites?favoriteKey:recentKey,list);
}

void clearCatalogHistory(bool favorites,const QString &prefix)
{
    auto list=historyFor(favorites);
    list.removeIf([&](const QString &key){return key.startsWith(prefix);});
    QSettings().setValue(favorites?favoriteKey:recentKey,list);
}

QString devicePinoutHtml(const io::DeviceDefinition &d,const io::DeviceConnectorDefinition &p,
    const Library &library,bool mate)
{
    const auto exactNumber=mate?p.matePartNumber:p.housingPartNumber;
    const auto make=mate?(p.mateManufacturer.isEmpty()?p.housingManufacturer:p.mateManufacturer):p.housingManufacturer;
    QString html=u"<h3>%1</h3><p>%2<br>%3</p>"_s.arg(io::deviceApplicationName(d).toHtmlEscaped(),
        Tr::tr("Revision %1 | %2 | %3").arg(d.source.revision,io::devicePortName(d,p),mate?Tr::tr("Harness mate"):p.housingSide).toHtmlEscaped(),
        Tr::tr("%1 %2").arg(make,io::devicePortIdentity(p)).toHtmlEscaped());
    if(mate)html+=u"<p>"_s+Tr::tr("Selected mating article %1").arg(exactNumber).toHtmlEscaped()+u"</p>"_s;
    if(!p.matePartNumber.isEmpty())html+=u"<p>"_s+Tr::tr("Documented mating option %1 %2").arg(p.mateManufacturer,p.matePartNumber).toHtmlEscaped()+u"</p>"_s;
    if(d.reviewOnly)
        html+=u"<p><b>"_s+Tr::tr("Review only — placement and automatic pin assignment are disabled. Logical source references only.").toHtmlEscaped()+u"</b></p>"_s
            +u"<p>"_s+d.coverageNote.toHtmlEscaped()+u"</p>"_s;
    else if(!p.deviceFace.isEmpty()&&!mate)
        html+=u"<p>"_s+Tr::tr("Device face: %1").arg(p.deviceFace.value(u"keying").toString()).toHtmlEscaped()+u"</p>"_s;
    else if(const auto *record=exactRecord(library,make,exactNumber))
        html+=u"<p>"_s+catalogPinoutCaption(*record).toHtmlEscaped()+u"</p>"_s;
    else html+=u"<p>"_s+Tr::tr("Logical pinout; exact physical face requires review.").toHtmlEscaped()+u"</p>"_s;
    const bool hasDirection=std::any_of(p.pins.begin(),p.pins.end(),[](const auto &pin){return !pin.direction.isEmpty();});
    html+=u"<table border='1' cellspacing='0' cellpadding='4'><tr><th>"_s+Tr::tr("Cavity / reference").toHtmlEscaped()+u"</th><th>"_s+
        (d.reviewOnly?Tr::tr("Source reference and verification"):Tr::tr("Base function")).toHtmlEscaped()+u"</th><th>"_s+
        (d.reviewOnly?Tr::tr("Direction / paired output"):hasDirection?Tr::tr("Color / direction"):Tr::tr("Color")).toHtmlEscaped()+u"</th></tr>"_s;
    for(const auto &pin:p.pins){
        QString function=pin.baseFunction+(pin.alternativeFunctions.isEmpty()?QString():u" / "_s+pin.alternativeFunctions.join(u" / "_s));
        QString detail=pin.wireColor;
        if(!d.reviewOnly&&!pin.direction.isEmpty())detail+=(detail.isEmpty()?QString():u" | "_s)+pin.direction;
        if(d.reviewOnly){
            if(pin.referenceStatus==u"documented")function=Tr::tr("Documented: %1").arg(function);
            else if(pin.referenceStatus==u"claim")function=Tr::tr("Unverified source claim: %1").arg(pin.referenceText);
            else if(pin.referenceStatus==u"nc")function=Tr::tr("Explicit NC (source status)");
            else if(pin.referenceStatus==u"na")function=Tr::tr("Explicit N/A (source status)");
            else if(pin.referenceStatus==u"conflict")function=Tr::tr("Conflict — %1").arg(pin.referenceText);
            else if(pin.referenceStatus==u"nonroutable")function=Tr::tr("Non-routable source indication: %1").arg(pin.referenceText);
            else function=Tr::tr("Unknown — no assignment");
            if(pin.referenceStatus==u"documented"&&!pin.referenceText.isEmpty())function+=u" | "_s+pin.referenceText;
            detail=pin.direction;
            if(!pin.pairedOutput.isEmpty())detail+=u" | "_s+Tr::tr("Both contacts required: %1").arg(pin.pairedOutput);
        }
        if (!mate && !d.reviewOnly) {
            const DeviceMembership member{{},d.id,d.definitionVersion,p.role,d.source.revision,d.source.url.toString(),p.functionPage,{}};
            const auto rating = io::review::rating(member,pin.label.isEmpty()?p.role+QString::number(pin.position):pin.label,pin.baseFunction);
            const auto current = io::review::ratingText(rating);
            if (!current.isEmpty()) detail += u" | "_s + current;
            const auto key=d.id+u'|'+QString::number(d.definitionVersion)+u'|'+p.role+u'|'
                +(pin.label.isEmpty()?p.role+QString::number(pin.position):pin.label);
            const auto accepted=io::review::acceptedEvidence(library,u"ratings",key);
            if (!accepted.isEmpty()) detail += u" | "_s + Tr::tr("Reviewed fields %1").arg(accepted.size());
        }
        html+=u"<tr><td>%1</td><td>%2</td><td>%3</td></tr>"_s.arg(
        (pin.label.isEmpty()?p.role+QString::number(pin.position):pin.label).toHtmlEscaped(),
        function.toHtmlEscaped(),detail.toHtmlEscaped());
    }
    html+=u"</table>"_s;
    if(d.reviewOnly&&p.unlabelledPositions>0)
        html+=u"<p>"_s+Tr::tr("%1 position(s) have no established cavity label.").arg(p.unlabelledPositions).toHtmlEscaped()+u"</p>"_s;
    if(!p.referenceNote.isEmpty())html+=u"<p>"_s+p.referenceNote.toHtmlEscaped()+u"</p>"_s;
    html+=u"<p>%1</p><p>%2</p>"_s.arg(d.installationWarning.toHtmlEscaped(),d.orientationNote.toHtmlEscaped());
    if(!d.source.url.isEmpty())html+=u"<p><a href='%1'>%2</a></p>"_s.arg(d.source.url.toString().toHtmlEscaped(),d.source.title.toHtmlEscaped());
    return html;
}

DeviceBrowser::DeviceBrowser(QWidget *parent):QWidget(parent)
{
    auto *layout=new QVBoxLayout(this);
    auto *filters=new QHBoxLayout;
    m_search=new QLineEdit(this);m_search->setAccessibleName(tr("Device search"));m_search->setPlaceholderText(tr("Search device, revision, port, part number"));m_search->setClearButtonEnabled(true);
    filters->addWidget(m_search,2);
    auto combo=[&](const QString &name){
        auto *box=new QComboBox(this);
        box->setAccessibleName(name);
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        box->setMinimumContentsLength(10);
        box->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        filters->addWidget(box,1);
        return box;
    };
    m_brand=combo(tr("Device manufacturer filter"));m_model=combo(tr("Device model filter"));m_portFilter=combo(tr("Device port filter"));
    m_history=combo(tr("Device navigation filter"));m_history->addItems({tr("All devices"),tr("Favorites"),tr("Recently Used"),tr("Review only")});
    auto *clear=new QPushButton(tr("Clear filters"),this);filters->addWidget(clear);
    layout->addLayout(filters);
    m_count=new QLabel(this);layout->addWidget(m_count);
    m_results=new QTableWidget(this);m_results->setAccessibleName(tr("Device configurations"));
    m_results->setColumnCount(4);m_results->setHorizontalHeaderLabels({tr("Device"),tr("Revision"),tr("Connector variant"),tr("Ports / exact parts")});
    m_results->setEditTriggers(QAbstractItemView::NoEditTriggers);m_results->setSelectionBehavior(QAbstractItemView::SelectRows);m_results->setSelectionMode(QAbstractItemView::SingleSelection);
    m_results->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_results->setColumnWidth(0,280);m_results->setColumnWidth(1,180);m_results->setColumnWidth(2,160);m_results->setColumnWidth(3,430);
    m_results->horizontalHeader()->restoreState(QSettings().value(u"catalog/deviceHeader44"_s).toByteArray());
    connect(m_results->horizontalHeader(),&QHeaderView::sectionResized,this,[this]{QSettings().setValue(u"catalog/deviceHeader44"_s,m_results->horizontalHeader()->saveState());});
    layout->addWidget(m_results,2);
    auto *form=new QFormLayout;m_variant=new QComboBox(this);m_variant->setAccessibleName(tr("Connector version"));
    m_placement=new QComboBox(this);m_placement->setAccessibleName(tr("Device placement options"));
    m_previewPort=new QComboBox(this);m_previewPort->setAccessibleName(tr("Preview device port"));
    for(auto *box:{m_variant,m_placement,m_previewPort}){
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        box->setMinimumContentsLength(12);
    }
    form->addRow(tr("Connector version"),m_variant);form->addRow(tr("Placement"),m_placement);form->addRow(tr("Preview port"),m_previewPort);layout->addLayout(form);
    m_coverage=new QLabel(this);m_coverage->setWordWrap(true);layout->addWidget(m_coverage);
    m_preview=new QTextBrowser(this);m_preview->setAccessibleName(tr("Device pinout preview"));m_preview->setOpenLinks(false);
    connect(m_preview,&QTextBrowser::anchorClicked,this,[this](const QUrl &url){openCatalogPublicLink(url,this);});
    layout->addWidget(m_preview,3);
    auto *actions=new QHBoxLayout;
    m_face=new QPushButton(tr("Physical face / mating options"),this);
    m_schematic=new QPushButton(tr("Add to Schematic"),this);m_layout=new QPushButton(tr("Add to Layout"),this);
    m_complete=new QPushButton(tr("Add Complete Device"),this);m_favorite=new QPushButton(tr("Add to Favorites"),this);
    m_removeRecent=new QPushButton(tr("Remove Recent"),this);
    auto *clearHistory=new QPushButton(tr("Clear shown history"),this);
    for(auto *button:{m_face,m_schematic,m_layout,m_complete,m_favorite,m_removeRecent,clearHistory}){button->setAutoDefault(false);actions->addWidget(button);}
    layout->addLayout(actions);
    QStringList brands,models,ports;
    for(const auto &d:io::deviceDefinitions())if(!d.legacyOnly){
        if(!brands.contains(d.manufacturer))brands<<d.manufacturer;
        const auto model=io::deviceApplicationName(d);if(!models.contains(model))models<<model;
        for(const auto &p:d.connectors)if(!ports.contains(p.role))ports<<p.role;
    }
    for(auto pair:{std::pair{m_brand,brands},std::pair{m_model,models},std::pair{m_portFilter,ports}}){
        pair.first->addItem(pair.first==m_brand?tr("All manufacturers"):pair.first==m_model?tr("All models"):tr("All ports"),QString());pair.second.sort(Qt::CaseInsensitive);
        for(const auto &value:pair.second)pair.first->addItem(value,value);
    }
    connect(m_search,&QLineEdit::textChanged,this,&DeviceBrowser::populate);
    for(auto *box:{m_brand,m_model,m_portFilter,m_history})connect(box,&QComboBox::currentIndexChanged,this,&DeviceBrowser::populate);
    connect(clear,&QPushButton::clicked,this,[this]{m_search->clear();for(auto *box:{m_brand,m_model,m_portFilter,m_history})box->setCurrentIndex(0);populate();});
    connect(m_results,&QTableWidget::itemSelectionChanged,this,&DeviceBrowser::selectDevice);
    connect(m_variant,&QComboBox::currentIndexChanged,this,&DeviceBrowser::updatePorts);
    connect(m_placement,&QComboBox::currentIndexChanged,this,[this]{
        const int port=m_previewPort->findData(m_placement->currentData());if(port>=0)m_previewPort->setCurrentIndex(port);
        updatePreview();
    });
    connect(m_previewPort,&QComboBox::currentIndexChanged,this,&DeviceBrowser::updatePreview);
    connect(m_schematic,&QPushButton::clicked,this,[this]{auto selected=selection();if(selected.device&&io::devicePlacementAllowed(*selected.device))emit placementRequested(selected);});
    connect(m_layout,&QPushButton::clicked,this,[this]{auto selected=selection(true);if(selected.device&&io::devicePlacementAllowed(*selected.device))emit placementRequested(selected);});
    connect(m_complete,&QPushButton::clicked,this,[this]{if(!selection().device || !io::isRotaryKeypad(*selection().device))m_placement->setCurrentIndex(0);auto selected=selection();if(selected.device&&io::devicePlacementAllowed(*selected.device))emit placementRequested(selected);});
    connect(m_favorite,&QPushButton::clicked,this,[this]{toggleCatalogFavorite(catalogPlacementKey(selection()));if(m_history->currentIndex()==1)populate();else updatePreview();});
    connect(m_removeRecent,&QPushButton::clicked,this,[this]{removeCatalogHistory(false,catalogPlacementKey(selection()));populate();});
    connect(clearHistory,&QPushButton::clicked,this,[this]{if(m_history->currentIndex()==1||m_history->currentIndex()==2){clearCatalogHistory(m_history->currentIndex()==1,u"device:"_s);populate();}});
    connect(m_face,&QPushButton::clicked,this,[this]{
        if(m_variant->currentIndex()<0||m_variant->currentData().toInt()<0||m_previewPort->currentIndex()<0)return;
        const auto &d=*m_selectedVariants[size_t(m_variant->currentData().toInt())];const auto &p=d.connectors[size_t(m_previewPort->currentIndex())];
        const auto chosen=selection();const auto number=chosen.mate?p.matePartNumber:p.housingPartNumber;
        const auto make=chosen.mate&&!p.mateManufacturer.isEmpty()?p.mateManufacturer:p.housingManufacturer;
        if(const auto *record=exactRecord(m_library,make,number))showCatalogConnectorFace(*record,this);
    });
    populate();
}

void DeviceBrowser::setLibrary(const Library &library){m_library=library;updatePreview();}
void DeviceBrowser::saveView() const
{
    QSettings settings;
    settings.beginGroup(u"catalog/devices"_s);
    settings.setValue(u"query"_s,m_search->text());
    settings.setValue(u"brand"_s,m_brand->currentData());
    settings.setValue(u"model"_s,m_model->currentData());
    settings.setValue(u"port"_s,m_portFilter->currentData());
    settings.setValue(u"history"_s,m_history->currentIndex());
    settings.setValue(u"preview"_s,m_previewPort->currentData());
    settings.setValue(u"placement"_s,m_placement->currentData());
    const auto chosen=selection();
    settings.setValue(u"device"_s,chosen.device?io::deviceConfigurationKey(*chosen.device):QString{});
    settings.setValue(u"resultOffset"_s,m_results->verticalScrollBar()->value());
    settings.setValue(u"detailOffset"_s,m_preview->verticalScrollBar()->value());
}

void DeviceBrowser::restoreView()
{
    QSettings settings;
    settings.beginGroup(u"catalog/devices"_s);
    if (!settings.contains(u"query"_s)) return;
    const auto restore=[&](QComboBox *box,const QString &key) {
        const QSignalBlocker block(box);
        box->setCurrentIndex(std::max(0,box->findData(settings.value(key))));
    };
    const QSignalBlocker searchBlock(m_search),historyBlock(m_history);
    m_search->setText(settings.value(u"query"_s).toString());
    restore(m_brand,u"brand"_s);
    restore(m_model,u"model"_s);
    restore(m_portFilter,u"port"_s);
    m_history->setCurrentIndex(std::clamp(settings.value(u"history"_s).toInt(),0,3));
    populate();
    const auto selected=settings.value(u"device"_s).toString();
    for (size_t i=0;i<m_groups.size();++i) {
        if (io::deviceConfigurationKey(*m_groups[i].front())!=selected) continue;
        m_results->selectRow(int(i));
        restore(m_placement,u"placement"_s);
        restore(m_previewPort,u"preview"_s);
        updatePreview();
        const auto offset=settings.value(u"resultOffset"_s).toInt(),detail=settings.value(u"detailOffset"_s).toInt();
        QTimer::singleShot(0,this,[this,selected,offset,detail]{
            const auto current=selection();
            if (!current.device || io::deviceConfigurationKey(*current.device)!=selected) return;
            m_results->verticalScrollBar()->setValue(offset);
            m_preview->verticalScrollBar()->setValue(detail);
        });
        break;
    }
}
void DeviceBrowser::restrictToDevice(const QString &id)
{
    m_restrictedId=id;populate();
    if(m_results->rowCount())m_results->selectRow(0);
}
void DeviceBrowser::showDevice(const QString &id,const QString &port,bool mate)
{
    m_restrictedId.clear();
    for(auto *box:{m_brand,m_model,m_portFilter,m_history})box->setCurrentIndex(0);
    m_search->clear();
    populate();
    for(size_t row=0;row<m_groups.size();++row)
        if(m_groups[row].front()->id==id){m_results->selectRow(int(row));break;}
    const auto preview=m_previewPort->findData(port);
    if(preview>=0)m_previewPort->setCurrentIndex(preview);
    if(mate && selection().device) {
        if(io::isRotaryKeypad(*selection().device))m_placement->setCurrentIndex(1);
        else {
            m_restoredConfiguration=configurationPrefix(*selection().device)+port+u"/mate"_s;
            updatePreview();
        }
    }
}
void DeviceBrowser::populate()
{
    const auto old=selection();
    const auto query=m_search->text();
    const int navigation=m_history->currentIndex();
    const bool savedNavigation=navigation==1||navigation==2;
    const auto history=navigation==1?catalogFavorites():catalogRecents();
    m_groups.clear();m_groupHistory.clear();
    struct Ranked{int score;std::vector<const io::DeviceDefinition *> group;QString key;};std::vector<Ranked> ranked;
    for(const auto &d:io::deviceDefinitions()) {
        if(d.legacyOnly||(navigation==3&&!d.reviewOnly))continue;
        if(!m_restrictedId.isEmpty()&&d.id!=m_restrictedId&&!(m_restrictedId==u"ecumaster.keypad15"&&io::isRotaryKeypad(d)))continue;
        if(!m_brand->currentData().toString().isEmpty()&&m_brand->currentData().toString()!=d.manufacturer)continue;
        if(!m_model->currentData().toString().isEmpty()&&m_model->currentData().toString()!=io::deviceApplicationName(d))continue;
        if(!m_portFilter->currentData().toString().isEmpty()&&std::none_of(d.connectors.begin(),d.connectors.end(),[&](const auto &p){return p.role==m_portFilter->currentData().toString();}))continue;
        const auto score=io::deviceSearchRelevance(d,nullptr,query);if(!score)continue;
        if(savedNavigation){
            for(qsizetype i=0;i<history.size();++i)if(availableConfiguration(history[i],d))
                ranked.push_back({int(i),{&d},history[i]});
        } else ranked.push_back({io::isRotaryKeypad(d) && !query.trimmed().isEmpty() && *score != 1 ? 0 : *score,{&d},{}});
    }
    std::stable_sort(ranked.begin(),ranked.end(),[](const auto &a,const auto &b){
        if(a.score != b.score) return a.score < b.score;
        const bool keypadA = io::isRotaryKeypad(*a.group.front()), keypadB = io::isRotaryKeypad(*b.group.front());
        if (keypadA != keypadB) return keypadA;
        if(keypadA)
            return io::deviceVariantName(*a.group.front()) < io::deviceVariantName(*b.group.front());
        return false;
    });
    const QSignalBlocker blocker(m_results);m_results->setRowCount(0);
    int selected=-1;
    for(const auto &row:ranked){
        m_groups.push_back(row.group);m_groupHistory<<row.key;const auto &d=*row.group.front();QStringList ports;
        const auto savedRoles=row.key.isEmpty()?QStringList{}:row.key.mid(configurationPrefix(d).size()).section(u'/',0,0).split(u'+');
        for(const auto &p:d.connectors)if(savedRoles.empty()||savedRoles.contains(p.role))
            ports<<io::devicePortName(d,p)+u": "_s+(row.key.endsWith(u"/mate")?p.matePartNumber:io::devicePortIdentity(p));
        const QStringList values{io::deviceApplicationName(d),d.source.revision,row.group.size()>1?tr("%1 variants").arg(row.group.size()):io::deviceVariantName(d),ports.join(u" | "_s)};
        const int r=m_results->rowCount();m_results->insertRow(r);
        for(int c=0;c<values.size();++c){auto *item=new QTableWidgetItem(values[c]);item->setToolTip(values[c]);m_results->setItem(r,c,item);}
        if(!row.key.isEmpty()&&row.key==catalogPlacementKey(old))selected=r;
        else if(row.key.isEmpty()&&old.device&&std::any_of(row.group.begin(),row.group.end(),[&](const auto *candidate){return candidate->id==old.device->id;}))selected=r;
    }
    QStringList unavailable;
    if(savedNavigation)for(const auto &key:history)if(key.startsWith(u"device:")&&
        std::none_of(io::deviceDefinitions().begin(),io::deviceDefinitions().end(),[&](const auto &d){return !d.legacyOnly&&availableConfiguration(key,d);}))unavailable<<key;
    m_count->setText(tr("%1 matching device(s) | %2 unavailable saved configurations").arg(m_groups.size()).arg(unavailable.size()));
    m_count->setToolTip(unavailable.join(u'\n'));
    if(selected>=0)m_results->selectRow(selected);else if(!m_groups.empty())m_results->selectRow(0);
    selectDevice();
}
void DeviceBrowser::selectDevice()
{
    const int row=m_results->currentRow();m_restoredConfiguration=row>=0&&row<m_groupHistory.size()?m_groupHistory[row]:QString();m_selectedVariants=row>=0&&size_t(row)<m_groups.size()?m_groups[size_t(row)]:std::vector<const io::DeviceDefinition *>{};
    {const QSignalBlocker blocker(m_variant);m_variant->clear();
        if(m_selectedVariants.size()>1)m_variant->addItem(tr("Choose connector version"),-1);
        for(size_t i=0;i<m_selectedVariants.size();++i){
            const auto *d=m_selectedVariants[i];
            m_variant->addItem(io::deviceVariantName(*d).isEmpty()?d->source.revision:io::deviceVariantName(*d),int(i));
        }}
    updatePorts();
}
void DeviceBrowser::updatePorts()
{
    const QSignalBlocker placeBlock(m_placement),previewBlock(m_previewPort);
    m_placement->clear();m_previewPort->clear();
    const int i=m_variant->currentIndex()<0?-1:m_variant->currentData().toInt();
    if(i>=0&&size_t(i)<m_selectedVariants.size()){
        const auto &d=*m_selectedVariants[size_t(i)];
        m_placement->addItem(io::isRotaryKeypad(d) ? tr("Complete package – device side") : tr("Complete Device"),QString());
        if (io::isRotaryKeypad(d)) m_placement->addItem(tr("Complete package – harness mates"),u"@mate"_s);
        for(const auto &p:d.connectors){
            if(!io::isRotaryKeypad(d))m_placement->addItem(io::devicePortName(d,p),p.role);
            m_previewPort->addItem(io::devicePortName(d,p),p.role);
        }
        auto role=m_portFilter->currentData().toString();
        if(!m_restoredConfiguration.isEmpty()){
            auto saved=m_restoredConfiguration.mid(configurationPrefix(d).size()).section(u'/',0,0);
            role=saved.contains(u'+')?QString():saved;
        }
        if(io::isRotaryKeypad(d)) {
            if(m_restoredConfiguration.endsWith(u"/mate")) m_placement->setCurrentIndex(1);
            const int preview=m_previewPort->findData(role);if(preview>=0)m_previewPort->setCurrentIndex(preview);
        } else {
            const int match=m_placement->findData(role);if(match>0){m_placement->setCurrentIndex(match);m_previewPort->setCurrentIndex(match-1);}
        }
    }
    updatePreview();
}
CatalogPlacementRequest DeviceBrowser::selection(bool layout) const
{
    CatalogPlacementRequest request;request.layout=layout;
    const int i=m_variant->currentIndex()<0?-1:m_variant->currentData().toInt();if(i<0||size_t(i)>=m_selectedVariants.size())return request;
    request.device=*m_selectedVariants[size_t(i)];
    request.mate=m_restoredConfiguration.endsWith(u"/mate");
    const auto role=m_placement->currentData().toString();
    if(io::isRotaryKeypad(*request.device)) request.mate = role == u"@mate";
    else if(!role.isEmpty())std::erase_if(request.device->connectors,[&](const auto &p){return p.role!=role;});
    return request;
}
void DeviceBrowser::updatePreview()
{
    const auto selected=selection();const bool valid=selected.device.has_value()&&!selected.device->connectors.empty();
    const bool placeable=valid&&io::devicePlacementAllowed(*selected.device);
    for(auto *button:{m_schematic,m_layout,m_complete})button->setEnabled(placeable);
    m_favorite->setEnabled(valid);
    m_face->setEnabled(false);m_preview->clear();m_coverage->clear();m_coverage->setToolTip({});
    m_removeRecent->setEnabled(valid&&catalogRecents().contains(catalogPlacementKey(selected)));
    if(valid){
        const auto &d=*m_selectedVariants[size_t(m_variant->currentData().toInt())];
        QStringList summary;for(const auto &p:selected.device->connectors)summary<<io::devicePortName(d,p)+u" "_s+(selected.mate?p.matePartNumber:io::devicePortIdentity(p));
        QString coverage=d.coverageNote;
        if(std::any_of(d.connectors.begin(),d.connectors.end(),[](const auto &p){return !p.batteryStud&&p.housingPartNumber.isEmpty();}))
            coverage+=tr(" Incomplete physical coverage; unresolved articles have logical positions only.");
        m_coverage->setText(d.reviewOnly?tr("Review only. Select a port to inspect its source references and verification requirements.")
            :tr("Placement: %1. %2").arg(summary.join(u" | "_s),coverage));
        m_coverage->setToolTip(coverage);
        const int port=m_previewPort->currentIndex();
        if(port>=0&&size_t(port)<d.connectors.size()){
            const auto &p=d.connectors[size_t(port)];
            m_preview->setHtml(devicePinoutHtml(d,p,m_library,selected.mate));
            m_face->setEnabled(!d.reviewOnly&&exactRecord(m_library,selected.mate&&!p.mateManufacturer.isEmpty()?p.mateManufacturer:p.housingManufacturer,selected.mate?p.matePartNumber:p.housingPartNumber));
        }
        m_favorite->setText(catalogFavorites().contains(catalogPlacementKey(selected))?tr("Remove Favorite"):tr("Add to Favorites"));
    }else m_preview->setPlainText(tr("Choose a documented device configuration."));
    emit selectionChanged();
}

std::optional<io::DeviceDefinition> chooseDeviceConfiguration(QWidget *parent,const Library &library,const QString &id)
{
    QDialog dialog(parent);dialog.setWindowTitle(Tr::tr("Choose device configuration"));
    auto *layout=new QVBoxLayout(&dialog);auto *browser=new DeviceBrowser(&dialog);browser->setLibrary(library);browser->restrictToDevice(id);layout->addWidget(browser,1);
    // Properties commits through its existing reviewed group placement path.
    for(auto *button:browser->findChildren<QPushButton *>())if(button->text()==Tr::tr("Add to Layout")||
        button->text()==Tr::tr("Add Complete Device")||button->text()==Tr::tr("Add to Schematic"))button->hide();
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);layout->addWidget(buttons);
    QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    QObject::connect(buttons,&QDialogButtonBox::accepted,&dialog,[&]{const auto picked=browser->selection();if(picked.device&&io::devicePlacementAllowed(*picked.device))dialog.accept();});
    const auto ready=[&]{const auto picked=browser->selection();buttons->button(QDialogButtonBox::Ok)->setEnabled(picked.device&&io::devicePlacementAllowed(*picked.device));};
    QObject::connect(browser,&DeviceBrowser::selectionChanged,&dialog,ready);ready();
    dialog.resize(980,710);
    if(dialog.exec()!=QDialog::Accepted)return {};
    return browser->selection().device;
}
}
