// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/LabelSizingDialog.h"
#include "ui/LabelText.h"
#include "Document.h"
#include "calc/Protection.h"
#include "calc/LabelFit.h"
#include "calc/WireLength.h"
#include "commands/EntityCommands.h"
#include "commands/HarnessCommands.h"
#include "commands/UndoBatch.h"
#include "model/Library.h"
#include "ui/Format.h"
#include "ui/CatalogPicker.h"
#include "io/CatalogCsv.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCompleter>
#include <QStandardItemModel>
#include <QAbstractItemView>
#include <QTimer>
#include <QKeyEvent>
#include <QWheelEvent>
#include <QKeySequence>
#include <QPalette>
#include <QPointer>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QFont>
#include <QFontDatabase>
#include <QJsonArray>
#include <QPainter>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QScreen>
#include <QStringList>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <memory>
#include <limits>
#include <functional>
#include <tuple>

namespace tbh::app {
namespace {
class Tr { Q_DECLARE_TR_FUNCTIONS(tbh::app::LabelSizingDialog) };
class MultiplierSpinBox : public QDoubleSpinBox {
public:
    using QDoubleSpinBox::QDoubleSpinBox;
protected:
    QString textFromValue(double value) const override { return locale().toString(value,'g',8); }
};
// The preview scales its complete image to the actual available widget
// rectangle on every paint. A fixed-size pixmap in a QLabel can clip its
// left/right ends when the dialog or form field is narrower.
class LetteringPreview : public QWidget {
public:
    explicit LetteringPreview(QWidget *parent) : QWidget(parent) {
        setMinimumSize(140,48);
        setMaximumHeight(58);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Preferred);
    }
    QSize sizeHint() const override { return QSize(260,54); }
    void setImage(const QImage &image) { m_image=image;update(); }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.fillRect(rect(),palette().base());
        if(m_image.isNull())return;
        const QRect room=rect().adjusted(4,4,-4,-4);
        if(room.isEmpty())return;
        const QSize fitted=m_image.size().scaled(room.size(),Qt::KeepAspectRatio);
        QRect target(QPoint(),fitted);target.moveCenter(room.center());
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(target,m_image);
    }
private:
    QImage m_image;
};
QString shownLength(double mm,Units units,bool symbol=true)
{
    // Only presentation is rounded. All saved and calculated values remain doubles.
    const auto text=QLocale().toString(mmToUnits(mm,units),'g',6);
    return symbol?text+u' '+unitsSymbol(units):text;
}
QString precise(double mm,Units units,bool symbol=true,int digits=12)
{
    const auto text=QLocale().toString(mmToUnits(mm,units),'g',digits);
    return symbol?text+u' '+unitsSymbol(units):text;
}
std::optional<double> number(const QJsonObject &object,QStringView key)
{
    const auto value=object.value(key);
    return value.isDouble()&&std::isfinite(value.toDouble())?std::optional(value.toDouble()):std::nullopt;
}
QString materialDisplay(const QJsonObject &r,Units units)
{
    const auto detail=r.value(u"details").toObject();
    QString size=detail.value(u"nominalSize").toString();
    if(size.isEmpty()&&detail.value(u"nominalStockWidthMm").isDouble())
        size=shownLength(detail.value(u"nominalStockWidthMm").toDouble(),units);
    if(!size.isEmpty()&&detail.value(u"packagingMethod").isString())
        size+=u' '+detail.value(u"packagingMethod").toString();
    if(size.isEmpty()&&!detail.value(u"teDescription").toString().isEmpty())
        size=detail.value(u"teDescription").toString();
    if(size.isEmpty()&&r.value(u"expandedMm").isDouble())
        size=Tr::tr("%1 expanded").arg(shownLength(r.value(u"expandedMm").toDouble(),units));
    if(size.isEmpty())size=r.value(u"description").toString();
    QString color=r.value(u"color").toString();
    if(!detail.value(u"printColor").toString().isEmpty())
        color=Tr::tr("%1 on %2").arg(detail.value(u"printColor").toString(),color);
    QStringList fields{r.value(u"manufacturer").toString(),r.value(u"family").toString(),
        color.compare(u"clear",Qt::CaseInsensitive)==0?QStringLiteral("CLEAR"):color,size,r.value(u"partNumber").toString()};
    fields.removeAll(QString());
    return fields.join(QStringLiteral(" - "));
}

// The editable query is a separate widget, never a QComboBox line edit.
// Qt cannot copy the committed item text into it on focus, paste or activation.
class MaterialCombo : public QComboBox {
public:
    explicit MaterialCombo(QWidget *parent):QComboBox(parent),query(new QLineEdit(parent)),
        items(new QStandardItemModel(this)),search(new QCompleter(items,query.data())),normalPalette(palette())
    {
        setEditable(false);
        setSizeAdjustPolicy(AdjustToMinimumContentsLengthWithIcon);setMinimumContentsLength(14);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        query->setPlaceholderText(Tr::tr("Search materials"));
        query->setClearButtonEnabled(true);
        query->setMinimumWidth(100);query->setMaximumWidth(190);
        search->setCompletionMode(QCompleter::UnfilteredPopupCompletion);
        search->setCaseSensitivity(Qt::CaseInsensitive);
        // Attach as a custom completion widget: QLineEdit::setCompleter
        // also copies the completion's display string on activation (and
        // Windows emits that string after our index callback). Only the
        // stable-ID callback below may act on activation.
        search->setWidget(query);
        popup=search->popup();
        query->installEventFilter(this);
        popup->installEventFilter(this);
        connect(query.data(),&QLineEdit::textEdited,this,[this](const QString &text){
            refill(text);
            if(text.isEmpty()){popup->hide();return;}
            popup->setMinimumWidth(std::min({popup->sizeHintForColumn(0)+36,700,screen()->availableGeometry().width()-16}));
            search->setCompletionPrefix(QString());search->complete();
        });
        connect(this,qOverload<int>(&QComboBox::activated),this,[this](int index){
            if(index>=0)select(itemData(index).toString());
        });
        connect(search.data(),qOverload<const QModelIndex &>(&QCompleter::activated),this,[this](const QModelIndex &index){
            select(index.data(Qt::UserRole).toString());
        });
        connect(query.data(),&QLineEdit::editingFinished,this,[this]{
            QTimer::singleShot(0,this,[this]{if(popup&&query&&!popup->isVisible()&&!query->hasFocus())resetQuery();});
        });
    }
    ~MaterialCombo() override{
        // The row layout reparents the sibling query. Its destruction order
        // relative to this combo differs across platforms. Detach our event
        // filters before the completer or its popup/model can disappear.
        if(query){query->removeEventFilter(this);disconnect(query.data(),nullptr,this,nullptr);}
        if(popup)popup->removeEventFilter(this);
        if(search){disconnect(search.data(),nullptr,this,nullptr);delete search.data();}
    }
    QLineEdit *searchField() const{return query.data();}
    void setChoices(std::vector<CatalogChoice> list,const QString &initial)
    {
        choices=std::move(list);selected=initial;
        const QSignalBlocker block(this);
        clear();for(const auto &c:choices)addItem(c.label,c.id);
        restore();resetQuery();
    }
    void select(const QString &id){
        if(findData(id)<0){restore();resetQuery();return;}
        const bool changed=selected!=id;
        selected=id;restore();resetQuery();
        if(changed&&onChosen)onChosen(selected);
    }
    QString assignedId() const{return selected;}
    QString assignedLabel() const{
        const int i=findData(selected);return i<0?QString():itemText(i);
    }
    QString annotated(const CatalogChoice &c) const{
        return c.label+(c.id==recommended&&!recommended.isEmpty()?Tr::tr(" (Recommended)"):QString());
    }
    std::vector<CatalogChoice> browseChoices() const{
        auto result=choices;
        for(auto &c:result)c.label=annotated(c);
        return result;
    }
    void markRecommendation(const QString &id,const QString &qualification){
        recommendationText=qualification;
        query->setToolTip(qualification);
        if(id!=recommended){
            recommended=id;
            const QSignalBlocker block(this);
            for(int i=0;i<count();++i)setItemText(i,annotated(choices[size_t(i)]));
            refill(query->text());
        }
        restore();
    }
    QString recommendation() const{return recommendationText;}
    std::function<void(const QString &)> onChosen;
protected:
    bool eventFilter(QObject *object,QEvent *e) override{
        if(!query||!search||!popup)return QObject::eventFilter(object,e);
        if((object==query||object==popup)&&e->type()==QEvent::KeyPress){
            auto *key=static_cast<QKeyEvent *>(e);
            if(key->key()==Qt::Key_Escape&&(!query->text().isEmpty()||popup->isVisible())){
                resetQuery();return true;
            }
            if(object==query&&(key->key()==Qt::Key_Return||key->key()==Qt::Key_Enter)&&!popup->isVisible()){
                resetQuery();return true;
            }
        }
        if(object==popup&&e->type()==QEvent::Hide)
            QTimer::singleShot(0,this,[this]{if(query&&popup&&!query->hasFocus()&&!popup->isVisible())resetQuery();});
        if(object==query||object==popup)return QObject::eventFilter(object,e);
        return QComboBox::eventFilter(object,e);
    }
    void keyPressEvent(QKeyEvent *e) override{
        // Closed dropdown keyboard navigation must not silently assign.
        // Text/paste on the assignment control instead enters the blank query.
        if(e->matches(QKeySequence::Paste)||(!e->text().isEmpty()&&e->text().front().isPrint()&&e->key()!=Qt::Key_Space)){
            query->setFocus();QCoreApplication::sendEvent(query.data(),e);return;
        }
        if(e->key()==Qt::Key_Up||e->key()==Qt::Key_Down||e->key()==Qt::Key_Space||e->key()==Qt::Key_F4){showPopup();return;}
        QComboBox::keyPressEvent(e);
    }
    void wheelEvent(QWheelEvent *e) override{e->ignore();}
private:
    void resetQuery(){
        if(!query||!popup)return;
        popup->hide();
        query->clear();refill({});
    }
    void restore(){
        const QSignalBlocker block(this);
        setCurrentIndex(findData(selected));
        auto p=normalPalette;
        if(selected.isEmpty()||selected==u"@none"){
            p.setColor(QPalette::ButtonText,p.color(QPalette::Disabled,QPalette::ButtonText));
            p.setColor(QPalette::Text,p.color(QPalette::Disabled,QPalette::Text));
        }
        setPalette(p);
        setToolTip(Tr::tr("Current assignment: %1.").arg(assignedLabel())+u' '+recommendationText);
    }
    void refill(const QString &text){
        std::vector<std::pair<int,const CatalogChoice *>> matched;
        for(const auto &c:choices)if(auto score=io::catalog::searchRelevance(c.record,text))matched.emplace_back(*score,&c);
        std::stable_sort(matched.begin(),matched.end(),[](auto a,auto b){return a.first<b.first;});
        items->clear();
        for(auto [score,c]:matched){
            Q_UNUSED(score);
            auto *item=new QStandardItem(annotated(*c));
            item->setData(c->id,Qt::UserRole);items->appendRow(item);
        }
    }
    std::vector<CatalogChoice> choices;
    QString selected,recommended,recommendationText;
    QPointer<QLineEdit> query;
    QStandardItemModel *items;
    QPointer<QCompleter> search;
    QPointer<QAbstractItemView> popup;
    QPalette normalPalette;
};
}

static bool editLabelDraft(Document *document, const LayoutAccessory &original, bool creating, QWidget *parent)
{
    auto *model=document->model();
    const auto *branch=model->find<LayoutSegment>(original.segmentId);
    if(!branch||original.kind!=AccessoryKind::Label)return false;
    const LayoutSegment segment=*branch;
    const auto &h=model->harness();
    const auto &library=model->library();
    const auto units=h.info.units;
    const auto existing=original.extra.value(u"labelSizing").toObject();
    const auto originalState=calc::labelSizingState(original);
    auto manualLabelBasis=originalState.labelMm, manualCoverBasis=originalState.coverMm;
    const auto originalDefaults=calc::labelSizingDefaults(h.settings);
    const auto usage=calc::wiresBySegment(h,calc::LayoutGraph(h));
    const auto stack=calc::evaluateProtection(segment,library,calc::protectionBundleDiameter(h,library,segment,usage.value(segment.id)),
                                              h.settings.sleevingDiameterMarginPercent,true);
    QDialog dialog(parent);
    dialog.setWindowTitle(creating?Tr::tr("Add Label"):Tr::tr("Size label and clear cover"));
    QObject::connect(model,&HarnessModel::harnessReset,&dialog,&QDialog::reject);
    auto *outer=new QVBoxLayout(&dialog);
    auto *tabs=new QTabWidget(&dialog);
    outer->addWidget(tabs,1);
    const auto tab=[&](const QString &title){
        auto *scroll=new QScrollArea(tabs);
        scroll->setWidgetResizable(true);
        auto *content=new QWidget(scroll);
        auto *form=new QFormLayout(content);
        form->setContentsMargins(6,4,6,4);
        form->setVerticalSpacing(2);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        scroll->setWidget(content);
        tabs->addTab(scroll,title);
        return form;
    };
    auto *lengthsForm=tab(Tr::tr("Lengths"));
    auto *fitForm=tab(Tr::tr("Fit details"));
    // Measurements are stacked above their fields so even the longest
    // caption has its own full-width row at the supported narrow size.
    // Wrapped side-by-side QLabel captions can otherwise be vertically
    // clipped by the form's input-row height.
    fitForm->setRowWrapPolicy(QFormLayout::WrapAllRows);
    const auto field=[&](QFormLayout *form,const QString &caption,std::optional<double> value){
        auto *edit=new QLineEdit(value?precise(*value,units,false):QString(),&dialog);
        edit->setAccessibleName(caption);
        form->addRow(Tr::tr("%1 (%2)").arg(caption,unitsSymbol(units)),edit);
        return edit;
    };
    const auto valueOf=[&](QLineEdit *edit,std::optional<double> stored)->std::optional<double>{
        if(stored&&edit->text()==precise(*stored,units,false))return stored;
        if(edit->text().trimmed().isEmpty())return {};
        const auto parsed=parseLength(edit->text(),units);
        return parsed&&std::isfinite(*parsed)?parsed:std::nullopt;
    };
    auto *wording=new LabelTextEdit(&dialog);
    wording->setMinimumHeight(48);wording->setMaximumHeight(58);
    wording->setLabelTextIfDifferent(original.text);
    auto *preview=new LetteringPreview(&dialog);
    preview->setAccessibleName(Tr::tr("Scaled lettering preview"));
    auto *wordingRow=new QHBoxLayout;
    wordingRow->setSpacing(6);
    wordingRow->addWidget(wording,1);wordingRow->addWidget(preview,1);
    lengthsForm->addRow(Tr::tr("Text / preview"),wordingRow);
    preview->setToolTip(Tr::tr("Hard lines only. Preview scaled to fit: length across, wrap-direction height down. Tabs use four-space stops."));

    const QString requestedFamily=existing.value(u"fontFamily").toString(QStringLiteral("Arial"));
    const double savedPoints=existing.value(u"fontPointSize").toDouble(12);
    auto *fontFamily=new QComboBox(&dialog);
    fontFamily->setAccessibleName(Tr::tr("Font"));
    fontFamily->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    fontFamily->setMinimumContentsLength(12);
    fontFamily->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    for (const auto &family:QFontDatabase::families())fontFamily->addItem(family,family);
    int fontIndex=fontFamily->findData(requestedFamily);
    if(fontIndex<0){
        fontFamily->insertItem(0,Tr::tr("%1 (not installed or not listed)").arg(requestedFamily),requestedFamily);
        fontIndex=0;
    }
    fontFamily->setCurrentIndex(fontIndex);
    auto *fontPoints=new QDoubleSpinBox(&dialog);
    fontPoints->setAccessibleName(Tr::tr("Size (pt)"));
    fontPoints->setDecimals(1);fontPoints->setRange(1,300);fontPoints->setSingleStep(1);
    fontPoints->setValue(std::isfinite(savedPoints)&&savedPoints>=1&&savedPoints<=300?savedPoints:12);
    auto *fontRow=new QHBoxLayout;
    fontRow->setSpacing(6);
    fontRow->addWidget(fontFamily,1);fontRow->addWidget(new QLabel(Tr::tr("Size (pt)"),&dialog));fontRow->addWidget(fontPoints);
    lengthsForm->addRow(Tr::tr("Font"),fontRow);
    auto *validation=new QLabel(&dialog);validation->setAccessibleName(Tr::tr("Label sizing validation"));
    validation->setTextFormat(Qt::PlainText);
    validation->setWordWrap(true);lengthsForm->addRow(validation);
    auto *fontStatus=new QLabel(&dialog);
    fontStatus->setAccessibleName(Tr::tr("Resolved font and layout status"));
    fontStatus->setWordWrap(true);fitForm->addRow(fontStatus);
    auto *suggestWidth=new QLabel(&dialog);suggestWidth->setAccessibleName(Tr::tr("Suggested printed text length"));
    auto *suggestHeight=new QLabel(&dialog);suggestHeight->setAccessibleName(Tr::tr("Suggested text block height"));
    auto *suggested=new QHBoxLayout;
    suggested->setSpacing(8);
    suggested->addWidget(suggestWidth,1);suggested->addWidget(new QLabel(Tr::tr("Print-layout H"),&dialog));suggested->addWidget(suggestHeight,1);
    lengthsForm->addRow(Tr::tr("Print-layout W (estimate)"),suggested);
    auto *source=new QComboBox(&dialog);
    source->setAccessibleName(Tr::tr("Printed length source"));
    source->addItems({Tr::tr("Font suggestion"),Tr::tr("Measured / manual length")});
    const bool followsFont=existing.value(u"printedSource").toString()==u"font";
    const bool newUnsized=!originalState.printedMm&&!originalState.labelMm&&!originalState.coverMm;
    source->setCurrentIndex(followsFont||newUnsized?0:1);
    const auto savedManual=number(existing,u"manualLegendMm");
    const auto storedPrintWidth=number(existing,u"printWidthMm");
    const auto originalManual=savedManual?savedManual:(!followsFont?(storedPrintWidth?storedPrintWidth:originalState.printedMm):std::nullopt);
    QString manualText=originalManual?precise(*originalManual,units,false):QString();
    auto *printed=new QLineEdit(originalState.printedMm?precise(*originalState.printedMm,units,false):QString(),&dialog);
    printed->setAccessibleName(Tr::tr("Printed text length"));
    auto *printedRow=new QHBoxLayout;
    printedRow->setSpacing(6);
    printedRow->addWidget(source,1);printedRow->addWidget(printed,1);printedRow->addWidget(new QLabel(unitsSymbol(units),&dialog));
    lengthsForm->addRow(Tr::tr("Printed length source"),printedRow);
    if(source->currentIndex()==1)printed->setText(manualText);
    const auto savedAnchor=calc::storedLabelAnchor(original);
    auto anchors=calc::labelAnchors(h,segment);
    auto *fromConnector=new QComboBox(&dialog);
    fromConnector->setAccessibleName(Tr::tr("From connector"));
    fromConnector->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    fromConnector->setMinimumContentsLength(12);
    fromConnector->addItem(Tr::tr("Segment center offset (legacy/custom)"),-1);
    int anchorIndex=0;
    const auto sameRoute=[](const calc::LabelAnchor &a,const calc::LabelAnchor &b){
        return a.connectorId==b.connectorId&&a.nodeId==b.nodeId&&a.route==b.route&&a.fromNodeB==b.fromNodeB;
    };
    if(savedAnchor&&std::none_of(anchors.begin(),anchors.end(),[&](const auto &a){return sameRoute(a,*savedAnchor);}))
        anchors.push_back(*savedAnchor);
    double nearest=std::numeric_limits<double>::infinity();
    for(size_t i=0;i<anchors.size();++i){
        auto &a=anchors[i];
        const auto *c=model->find<Connector>(a.connectorId);
        if(savedAnchor&&sameRoute(a,*savedAnchor)){a=*savedAnchor;anchorIndex=int(i)+1;}
        const auto gap=calc::labelAnchorGap(h,segment,a,original.offsetMm,0.000001);
        QString name=c?(c->label.isEmpty()?c->partNumber:c->label):a.connectorId;
        fromConnector->addItem(Tr::tr("%1 - layout endpoint, via %2").arg(name,a.fromNodeB?Tr::tr("B"):Tr::tr("A")),int(i));
        if(creating&&gap&&*gap<nearest){nearest=*gap;anchorIndex=int(i)+1;}
    }
    fromConnector->setCurrentIndex(anchorIndex);
    auto *distance=new QLineEdit(precise(savedAnchor?savedAnchor->gapMm:original.offsetMm,units,false),&dialog);
    distance->setAccessibleName(Tr::tr("Distance"));
    distance->setToolTip(Tr::tr("Connector mode: distance along entered route from chosen datum to nearest finished label edge. Legacy mode: center offset from segment node A."));
    auto *distanceCaption=new QLabel(anchorIndex?Tr::tr("Nearest edge gap"):Tr::tr("Center offset"),&dialog);
    auto *placementRow=new QHBoxLayout;
    placementRow->setSpacing(5);placementRow->addWidget(fromConnector,2);placementRow->addWidget(distanceCaption);
    placementRow->addWidget(distance,1);placementRow->addWidget(new QLabel(unitsSymbol(units),&dialog));
    lengthsForm->addRow(Tr::tr("From connector"),placementRow);
    bool initializeGap=creating&&anchorIndex!=0;
    std::optional<double> placementCenter=original.offsetMm;
    auto gapBasis=savedAnchor?std::optional(savedAnchor->gapMm):std::nullopt;
    const auto readAnchor=[&]()->std::optional<calc::LabelAnchor>{
        const int index=fromConnector->currentData().toInt();
        if(index<0||size_t(index)>=anchors.size())return {};
        auto a=anchors[size_t(index)];
        if(const auto gap=valueOf(distance,gapBasis))a.gapMm=*gap;
        else a.gapMm=-1;
        return a;
    };
    QWidget::setTabOrder(wording,fontFamily);
    QWidget::setTabOrder(fontFamily,fontPoints);
    QWidget::setTabOrder(fontPoints,source);
    QWidget::setTabOrder(source,printed);
    auto *basisStatus=new QLabel(&dialog);basisStatus->setWordWrap(true);
    basisStatus->setAccessibleName(Tr::tr("Saved measurement basis"));
    fitForm->addRow(basisStatus);
    printed->setToolTip(Tr::tr("Font dimensions are estimates, not printer measurements. Measured text length remains independent; total extra axial length is split equally between both ends."));
    LabelTextSuggestion suggestion;
    QString measuredText,measuredFamily;
    double measuredPoints=0;
    bool staleBasis=false;
    const auto manualValue=[&]()->std::optional<double>{
        if(originalManual&&manualText==precise(*originalManual,units,false))return originalManual;
        if(!originalManual&&originalState.printedMm&&manualText==precise(*originalState.printedMm,units,false))return originalState.printedMm;
        const auto value=parseLength(manualText,units);
        return value&&std::isfinite(*value)&&*value>0?value:std::nullopt;
    };

    const auto factor=[&](const QString &name,double initial){
        auto *spin=new MultiplierSpinBox(&dialog);
        spin->setAccessibleName(name);
        spin->setRange(1,1000);
        spin->setDecimals(6);
        spin->setSingleStep(0.05);
        spin->setValue(initial);
        return spin;
    };
    auto *labelFactor=factor(Tr::tr("Label multiplier"),originalState.labelFactor.value_or(originalDefaults.label));
    auto *coverFactor=factor(Tr::tr("Clear-cover multiplier"),originalState.coverFactor.value_or(originalDefaults.cover));
    auto *labelDefault=new QCheckBox(Tr::tr("Use project default"),&dialog);
    auto *coverDefault=new QCheckBox(Tr::tr("Use project default"),&dialog);
    labelDefault->setAccessibleName(Tr::tr("Use project label multiplier"));
    coverDefault->setAccessibleName(Tr::tr("Use project cover multiplier"));
    labelDefault->setChecked(!originalState.labelFactor);
    coverDefault->setChecked(!originalState.coverFactor);
    const auto factorRow=[&](const QString &caption,QDoubleSpinBox *spin,QCheckBox *check){
        auto *row=new QHBoxLayout;
        row->setSpacing(6);
        row->addWidget(spin,1);
        row->addWidget(check);
        lengthsForm->addRow(caption,row);
    };
    factorRow(Tr::tr("Label multiplier"),labelFactor,labelDefault);
    factorRow(Tr::tr("Clear-cover multiplier"),coverFactor,coverDefault);
    const auto mode=[&](const QString &name,bool automatic,const QString &manualName,std::optional<double> saved){
        auto *combo=new QComboBox(&dialog);
        combo->addItems({Tr::tr("Automatic"),Tr::tr("Manual")});
        combo->setAccessibleName(name);
        combo->setCurrentIndex(automatic?0:1);
        auto *edit=new QLineEdit(!automatic&&saved?precise(*saved,units,false):QString(),&dialog);
        edit->setAccessibleName(manualName);
        auto *row=new QHBoxLayout;
        row->setSpacing(6);
        row->addWidget(combo,1);row->addWidget(new QLabel(Tr::tr("Manual override"),&dialog));
        row->addWidget(edit,1);row->addWidget(new QLabel(unitsSymbol(units),&dialog));
        lengthsForm->addRow(name,row);
        return std::pair{combo,edit};
    };
    const auto [labelMode,manualLabel]=mode(Tr::tr("Label length mode"),originalState.labelAutomatic,Tr::tr("Manual finished label length"),originalState.labelMm);
    const auto [coverMode,manualCover]=mode(Tr::tr("Cover length mode"),originalState.coverAutomatic,Tr::tr("Manual finished cover length"),originalState.coverMm);
    const auto coverIdentity=[&](const QString &id){
        if(id.isEmpty())return Tr::tr("None (unassigned)");
        if(const auto *record=catalogPartByReference(library,id))return materialDisplay(*record,units);
        if(const auto *cover=library.sleeving(id))return cover->family+u' '+cover->sizeLabel;
        return id;
    };
    QString stockNumber=original.partNumber,stockRef=original.extra.value(u"catalogRef").toString();
    const auto stockIdentity=[&]{
        if(const auto *record=catalogPartByReference(library,stockRef);record&&record->value(u"partNumber").toString()==stockNumber)
            return materialDisplay(*record,units);
        return stockNumber.isEmpty()?Tr::tr("None (unassigned)"):Tr::tr("Current/custom: %1").arg(stockNumber);
    };
    auto *stock=new MaterialCombo(&dialog);stock->setAccessibleName(Tr::tr("Label Type"));
    std::vector<CatalogChoice> markerChoices{{QStringLiteral("@none"),Tr::tr("None (unassigned)"),QJsonObject{{QStringLiteral("partNumber"),Tr::tr("None")}}}};
    QString initialStock=stockNumber.isEmpty()?QStringLiteral("@none"):stockRef;
    for(const auto *record:catalogAccessoryParts(library,AccessoryKind::Label))
        markerChoices.push_back({catalogReference(*record),materialDisplay(*record,units),*record});
    if(!stockNumber.isEmpty()&&std::none_of(markerChoices.begin(),markerChoices.end(),[&](const auto &c){return c.id==initialStock;})){
        initialStock=QStringLiteral("@current");
        markerChoices.push_back({initialStock,stockIdentity(),QJsonObject{{QStringLiteral("partNumber"),stockNumber}}});
    }
    stock->setChoices(std::move(markerChoices),initialStock);
    stock->searchField()->setAccessibleName(Tr::tr("Search Label Type"));
    auto *stockChoice=new QPushButton(Tr::tr("Browse..."),&dialog);
    stockChoice->setAccessibleName(Tr::tr("Browse label stock catalog"));stockChoice->setAutoDefault(false);
    auto *stockRow=new QHBoxLayout;stockRow->setSpacing(5);stockRow->addWidget(stock->searchField());stockRow->addWidget(stock,1);stockRow->addWidget(stockChoice);
    lengthsForm->addRow(Tr::tr("Label Type"),stockRow);
    auto *parts=new MaterialCombo(&dialog);parts->setAccessibleName(Tr::tr("Clear heat-shrink part"));
    std::vector<CatalogChoice> coverChoices{{QString(),Tr::tr("None - no cover"),QJsonObject{{QStringLiteral("partNumber"),Tr::tr("None")}}}};
    for(const auto &record:library.catalogParts)
        if(record.value(u"type").toString()==u"shrink-tubing"&&record.value(u"optical").toString()==u"clear"&&library.sleeving(catalogReference(record)))
            coverChoices.push_back({catalogReference(record),materialDisplay(record,units),record});
    if(!original.coverSleevingId.isEmpty()&&std::none_of(coverChoices.begin(),coverChoices.end(),[&](const auto &c){return c.id==original.coverSleevingId;}))
        coverChoices.push_back({original.coverSleevingId,Tr::tr("Keep existing - %1").arg(coverIdentity(original.coverSleevingId)),QJsonObject{{QStringLiteral("partNumber"),coverIdentity(original.coverSleevingId)}}});
    parts->setChoices(std::move(coverChoices),original.coverSleevingId);
    parts->searchField()->setAccessibleName(Tr::tr("Search Protection layer"));
    auto *coverBrowse=new QPushButton(Tr::tr("Browse..."),&dialog);
    coverBrowse->setAutoDefault(false);coverBrowse->setAccessibleName(Tr::tr("Browse clear protection catalog"));
    auto *coverRow=new QHBoxLayout;coverRow->setSpacing(5);coverRow->addWidget(parts->searchField());coverRow->addWidget(parts,1);coverRow->addWidget(coverBrowse);
    lengthsForm->addRow(Tr::tr("Protection layer"),coverRow);
    QWidget::setTabOrder(coverMode,manualCover);
    QWidget::setTabOrder(manualCover,stock->searchField());
    QWidget::setTabOrder(stock->searchField(),stock);
    QWidget::setTabOrder(stock,stockChoice);
    QWidget::setTabOrder(stockChoice,parts->searchField());
    QWidget::setTabOrder(parts->searchField(),parts);
    QWidget::setTabOrder(parts,coverBrowse);
    auto *recLabel=new QLabel(&dialog);recLabel->setWordWrap(true);recLabel->setAccessibleName(Tr::tr("Recommended label"));
    auto *recCover=new QLabel(&dialog);recCover->setWordWrap(true);recCover->setAlignment(Qt::AlignLeft|Qt::AlignTop);recCover->setTextFormat(Qt::PlainText);recCover->setAccessibleName(Tr::tr("Recommended clear protection"));
    auto *useLabel=new QPushButton(Tr::tr("Use Recommended"),&dialog);useLabel->setAutoDefault(false);
    useLabel->setAccessibleName(Tr::tr("Use recommended label"));
    auto *useCover=new QPushButton(Tr::tr("Use Recommended"),&dialog);useCover->setAutoDefault(false);
    useCover->setAccessibleName(Tr::tr("Use recommended clear protection"));
    const auto recRow=[&](const QString &name,QLabel *label,QPushButton *button){
        auto *row=new QHBoxLayout;row->setSpacing(4);row->addWidget(label,1);row->addWidget(button);lengthsForm->addRow(name,row);
    };
    recRow(Tr::tr("Recommended label"),recLabel,useLabel);
    auto *reviewClear=new QPushButton(Tr::tr("Fit details..."),&dialog);
    reviewClear->setAccessibleName(Tr::tr("Review clear cover inputs"));reviewClear->setAutoDefault(false);
    auto *clearActions=new QVBoxLayout;clearActions->setSpacing(3);clearActions->addWidget(useCover);
    clearActions->addWidget(reviewClear);clearActions->addStretch();
    auto *clearRow=new QHBoxLayout;clearRow->addWidget(recCover,1);clearRow->addLayout(clearActions);
    lengthsForm->addRow(Tr::tr("Recommended clear"),clearRow);
    reviewClear->hide();
    QString suggestedStock,suggestedCover;
    auto *fitBadge=new QLabel(&dialog);fitBadge->setAccessibleName(Tr::tr("Independent cover fit status"));
    fitBadge->setWordWrap(true);fitForm->addRow(fitBadge);
    if(originalState.legacyLabel||originalState.legacyCover){
        auto *legacy=new QLabel(Tr::tr("Older saved lengths have no known sizing mode and are retained as Manual. Choose Automatic deliberately to recalculate."),&dialog);
        legacy->setWordWrap(true); fitForm->addRow(legacy);
    }
    const auto resultLabel=[&](const QString &name){
        auto *label=new QLabel(&dialog);label->setAccessibleName(name);
        QFont font=label->font();font.setBold(true);label->setFont(font);
        return label;
    };
    auto *finishedLabel=resultLabel(Tr::tr("Finished label length"));
    auto *finishedCover=resultLabel(Tr::tr("Finished cover length"));finishedCover->setWordWrap(true);
    auto *labelEnd=resultLabel(Tr::tr("Label margin per end"));
    auto *coverEnd=resultLabel(Tr::tr("Cover overhang per end"));
    const auto resultRow=[&](const QString &title,QLabel *length,const QString &marginTitle,QLabel *margin){
        auto *row=new QHBoxLayout;row->setSpacing(8);row->addWidget(length,1);row->addWidget(new QLabel(marginTitle,&dialog));row->addWidget(margin,1);
        lengthsForm->addRow(title,row);
    };
    resultRow(Tr::tr("Finished label length"),finishedLabel,Tr::tr("Margin / end"),labelEnd);
    resultRow(Tr::tr("Finished cover length"),finishedCover,Tr::tr("Overhang / end"),coverEnd);
    auto *stockInfo=new QLabel(&dialog);stockInfo->setAccessibleName(Tr::tr("Label stock capacity"));stockInfo->setWordWrap(true);fitForm->addRow(stockInfo);
    auto *defaultsBox=new QGroupBox(Tr::tr("Project defaults (applied on OK)"),&dialog);
    auto *defaultsForm=new QFormLayout(defaultsBox);
    defaultsForm->setRowWrapPolicy(QFormLayout::WrapLongRows);
    defaultsForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    auto *projectLabel=factor(Tr::tr("Project label multiplier"),originalDefaults.label);
    auto *projectCover=factor(Tr::tr("Project clear-cover multiplier"),originalDefaults.cover);
    defaultsForm->addRow(Tr::tr("Default label multiplier"),projectLabel);
    defaultsForm->addRow(Tr::tr("Default clear-cover multiplier"),projectCover);
    auto *defaultHelp=new QLabel(Tr::tr("Changing defaults recalculates other explicitly automatic labels that follow them, only after validation and confirmation. Manual/legacy lengths stay fixed."),defaultsBox);
    defaultHelp->setWordWrap(true);defaultsForm->addRow(defaultHelp);
    fitForm->addRow(defaultsBox);

    auto *fitHelp=new QLabel(Tr::tr("Fit is independent of the length arithmetic. Missing measurements or source data remain Unknown; no part is automatically substituted."),&dialog);
    fitHelp->setWordWrap(true);fitForm->addRow(fitHelp);
    auto *printHeight=field(fitForm,Tr::tr("Measured pre-recovery printed height"),number(existing,u"measuredPrintHeightMm"));
    auto *printBand=field(fitForm,Tr::tr("Measured printable height of this printer/media"),number(existing,u"measuredPrintableHeightMm"));
    auto *printBandWidth=field(fitForm,Tr::tr("Measured printable axial width of this printer/media"),number(existing,u"measuredPrintableWidthMm"));
    auto *printerProfile=new QLineEdit(existing.value(u"printerProfile").toString(),&dialog);
    printerProfile->setAccessibleName(Tr::tr("Printer and media measurement reference"));
    fitForm->addRow(Tr::tr("Printer and media measurement reference"),printerProfile);
    auto *rawMarker=field(fitForm,Tr::tr("Measured pre-recovery label stock cut length"),number(existing,u"rawMarkerCutMm"));
    auto *installedWidth=field(fitForm,Tr::tr("Measured installed text width"),number(existing,u"installedTextWidthMm"));
    auto *installedHeight=field(fitForm,Tr::tr("Measured installed text height"),number(existing,u"installedTextHeightMm"));
    auto *measurementReview=new QCheckBox(Tr::tr("Measured text dimensions apply to current text and font"),&dialog);
    measurementReview->setChecked(existing.value(u"measurementBasisReviewed").toBool(true));
    fitForm->addRow(measurementReview);
    auto *constructionReview=new QCheckBox(Tr::tr("Completed OD measurements apply to current construction"),&dialog);
    const bool oldConstructionMeasurements=existing.contains(u"measuredSubstrateOdMm")||existing.contains(u"measuredCoveredOdMm")||existing.contains(u"measuredPerimeterMm")||existing.contains(u"clearanceMm")||existing.contains(u"measuredEndAOdMm")||existing.contains(u"measuredEndBOdMm");
    constructionReview->setChecked(calc::constructionMeasurementsCurrent(existing,stack)&&(!oldConstructionMeasurements||existing.contains(u"constructionBasis")));
    fitForm->addRow(constructionReview);
    auto *substrateOd=field(fitForm,Tr::tr("Measured uniform round substrate OD beneath marker"),number(existing,u"measuredSubstrateOdMm"));
    auto *perimeter=field(fitForm,Tr::tr("Measured limiting usable substrate perimeter (not OD)"),number(existing,u"measuredPerimeterMm"));
    auto *reserved=field(fitForm,Tr::tr("Installed unusable/overlap perimeter (round OD basis; blank unknown)"),number(existing,u"installedReservedPerimeterMm"));
    auto *protrusion=field(fitForm,Tr::tr("Measured maximum over-marker OD at knot/protrusion"),number(existing,u"localProtrusionOdMm"));
    auto *build=field(fitForm,Tr::tr("Maximum radial label build including overlap"),number(existing,u"radialBuildMm"));
    auto *maximum=field(fitForm,Tr::tr("Measured maximum OD over label"),number(existing,u"measuredCoveredOdMm"));
    auto *minimum=field(fitForm,Tr::tr("Measured minimum OD at cover ends"),number(existing,u"measuredMinimumOdMm"));
    auto *clearance=field(fitForm,Tr::tr("Maximum OD tube must pass"),number(existing,u"clearanceMm"));
    auto *actualExpanded=field(fitForm,Tr::tr("Measured actual expanded ID of selected clear tube"),number(existing,u"measuredActualExpandedIdMm"));
    auto *endA=field(fitForm,Tr::tr("Measured minimum OD at cover end A"),number(existing,u"measuredEndAOdMm"));
    auto *endB=field(fitForm,Tr::tr("Measured minimum OD at cover end B"),number(existing,u"measuredEndBOdMm"));
    auto *installPath=new QComboBox(&dialog);
    installPath->setAccessibleName(Tr::tr("Installation path"));
    installPath->addItem(Tr::tr("Unknown / measure entire pass-over path"),QStringLiteral("unknown"));
    installPath->addItem(Tr::tr("Installed locally before obstructions (no connector pass-over)"),QStringLiteral("local-only"));
    installPath->setCurrentIndex(std::max(0,installPath->findData(existing.value(u"installationPath").toString())));
    fitForm->addRow(Tr::tr("Installation sequence"),installPath);
    auto *slide=field(fitForm,Tr::tr("Documented diametrical slide allowance"),number(existing,u"diametricalSlideAllowanceMm"));
    auto *grip=field(fitForm,Tr::tr("Documented diametrical grip allowance"),number(existing,u"diametricalGripAllowanceMm"));
    auto *processReviewed=new QCheckBox(Tr::tr("Installation process reviewed for this exact material and assembly"),&dialog);
    processReviewed->setChecked(existing.value(u"installationProcessReviewed").toBool());
    fitForm->addRow(processReviewed);
    auto *recoveryBasis=new QComboBox(&dialog);
    recoveryBasis->setAccessibleName(Tr::tr("Cover recovery length basis"));
    recoveryBasis->addItem(Tr::tr("Unknown - full-recovery bound conditional"),QStringLiteral("unknown"));
    recoveryBasis->addItem(Tr::tr("Documented full-recovery bound applicable"),QStringLiteral("full-recovery"));
    recoveryBasis->addItem(Tr::tr("Measured / trimmed finished coverage"),QStringLiteral("trimmed"));
    recoveryBasis->setCurrentIndex(std::max(0,recoveryBasis->findData(existing.value(u"coverRecoveryBasis").toString())));
    fitForm->addRow(Tr::tr("Cover recovery length basis"),recoveryBasis);
    auto *cutTol=field(fitForm,Tr::tr("Raw cut length tolerance (+/-) before waste"),number(existing,u"coverCutToleranceMm"));
    auto *cutOverride=field(fitForm,Tr::tr("Raw cover cut length override"),number(existing,u"coverCutOverrideMm"));
    auto *datumOffset=field(fitForm,Tr::tr("Physical datum to layout endpoint offset"),savedAnchor?std::optional(savedAnchor->datumOffsetMm):std::nullopt);
    auto *keepout=field(fitForm,Tr::tr("Measured connector/boot/backshell keep-out length from datum"),number(existing,u"datumKeepoutMm"));
    auto *defaultGap=field(defaultsForm,Tr::tr("Default connector edge gap (blank = clicked position)"),number(h.settings.extra.value(u"labelSizingDefaults").toObject(),u"defaultEdgeGapMm"));
    const auto originalTemperature=number(existing,u"temperatureC");
    const QString temperatureText=originalTemperature?QLocale().toString(*originalTemperature,'g',12):QString();
    auto *temperature=new QLineEdit(temperatureText,&dialog);
    temperature->setAccessibleName(Tr::tr("Expected service temperature"));
    fitForm->addRow(Tr::tr("Expected service temperature (°C)"),temperature);
    auto *fitSummary=new QLabel(&dialog);fitSummary->setAccessibleName(Tr::tr("Cover fit and cut details"));fitSummary->setWordWrap(true);fitForm->addRow(fitSummary);
    QObject::connect(reviewClear,&QPushButton::clicked,&dialog,[&]{
        tabs->setCurrentIndex(1);
        if(auto *scroll=qobject_cast<QScrollArea *>(tabs->widget(1))){
            // Start at the first relevant area, not the unrelated font/defaults.
            QWidget *target=build;
            const QString reason=recCover->text();
            for(auto *field:std::initializer_list<QWidget *>{constructionReview,build,clearance,endA,endB,slide,grip,temperature,processReviewed}){
                const auto caption=field==constructionReview?constructionReview->text():field==processReviewed?processReviewed->text():field->accessibleName();
                if(!caption.isEmpty()&&reason.contains(caption.toUpper())){target=field;break;}
            }
            scroll->ensureWidgetVisible(target,0,70);
            target->setFocus();
        }
    });
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);
    outer->addWidget(buttons);
    QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);

    const auto defaults=[&]{return calc::LabelSizingFactors{projectLabel->value(),projectCover->value()};};
    const auto state=[&]{
        auto s=originalState;
        s.printedMm=source->currentIndex()==0
            ? (suggestion.usable?std::optional(suggestion.sizeMm.width()):std::nullopt) : manualValue();
        if(const auto installed=valueOf(installedWidth,number(existing,u"installedTextWidthMm"));measurementReview->isChecked()&&installed&&*installed>0)
            s.printedMm=*installed; // axial planning uses installed W when explicitly known
        s.labelMm=valueOf(manualLabel,manualLabelBasis);
        s.coverMm=valueOf(manualCover,manualCoverBasis);
        s.labelAutomatic=labelMode->currentIndex()==0;s.coverAutomatic=coverMode->currentIndex()==0;
        s.labelFactor=labelDefault->isChecked()?std::nullopt:std::optional(labelFactor->value());
        s.coverFactor=coverDefault->isChecked()?std::nullopt:std::optional(coverFactor->value());
        return s;
    };
    QString fitError;
    const auto fitDraft=[&](LayoutAccessory &a)->bool{
        auto info=a.extra.value(u"labelSizing").toObject();
        for(const auto &[edit,key]:{std::pair{build,QStringView(u"radialBuildMm")},std::pair{maximum,QStringView(u"measuredCoveredOdMm")},
            std::pair{minimum,QStringView(u"measuredMinimumOdMm")},std::pair{clearance,QStringView(u"clearanceMm")},
            std::pair{printHeight,QStringView(u"measuredPrintHeightMm")},std::pair{installedWidth,QStringView(u"installedTextWidthMm")},
            std::pair{installedHeight,QStringView(u"installedTextHeightMm")},std::pair{substrateOd,QStringView(u"measuredSubstrateOdMm")},
            std::pair{perimeter,QStringView(u"measuredPerimeterMm")},std::pair{protrusion,QStringView(u"localProtrusionOdMm")},
            std::pair{endA,QStringView(u"measuredEndAOdMm")},std::pair{endB,QStringView(u"measuredEndBOdMm")},
            std::pair{slide,QStringView(u"diametricalSlideAllowanceMm")},std::pair{grip,QStringView(u"diametricalGripAllowanceMm")},
            std::pair{cutTol,QStringView(u"coverCutToleranceMm")},std::pair{cutOverride,QStringView(u"coverCutOverrideMm")},
            std::pair{printBand,QStringView(u"measuredPrintableHeightMm")},std::pair{printBandWidth,QStringView(u"measuredPrintableWidthMm")},
            std::pair{rawMarker,QStringView(u"rawMarkerCutMm")},std::pair{keepout,QStringView(u"datumKeepoutMm")},std::pair{reserved,QStringView(u"installedReservedPerimeterMm")},std::pair{actualExpanded,QStringView(u"measuredActualExpandedIdMm")}}){
            if(edit->text().trimmed().isEmpty()){info.remove(key);continue;}
            const auto v=valueOf(edit,number(existing,key));
            if(!v||*v<0||(*v==0&&key!=u"radialBuildMm"&&key!=u"coverCutToleranceMm"&&key!=u"datumKeepoutMm"&&key!=u"installedReservedPerimeterMm")){
                fitError=Tr::tr("Invalid fit measurement: %1. Enter a valid nonnegative build or positive diameter, or clear it if unknown.").arg(edit->accessibleName());
                return false;
            }
            info[key.toString()]=*v;
        }
        if(info.contains(u"measuredMinimumOdMm")&&(!info.contains(u"measuredCoveredOdMm")||info.value(u"measuredMinimumOdMm").toDouble()>info.value(u"measuredCoveredOdMm").toDouble())){
            fitError=Tr::tr("Minimum OD requires a maximum OD and must not exceed it.");return false;
        }
        if(temperature->text().trimmed().isEmpty())info.remove(u"temperatureC");
        else {
            bool ok=false;
            const double value=originalTemperature&&temperature->text()==temperatureText?*originalTemperature:QLocale().toDouble(temperature->text(),&ok);
            if((!ok&&!(originalTemperature&&temperature->text()==temperatureText))||!std::isfinite(value)){fitError=Tr::tr("Enter a valid service temperature or leave unknown.");return false;}
            info[u"temperatureC"]=value;
        }
        info[u"labelFitVersion"]=1;
        info[u"measurementBasisReviewed"]=measurementReview->isChecked();
        info[u"constructionBasisReviewed"]=constructionReview->isChecked();
        if(constructionReview->isChecked())info[u"constructionBasis"]=stack.constructionBasis;
        info[u"printerProfile"]=printerProfile->text().trimmed();
        info[u"installationPath"]=installPath->currentData().toString();
        info[u"installationProcessReviewed"]=processReviewed->isChecked();
        info[u"coverRecoveryBasis"]=recoveryBasis->currentData().toString();
        info[u"printedSource"]=source->currentIndex()==0?QStringLiteral("font"):QStringLiteral("measured");
        if(const auto w=source->currentIndex()==0?(suggestion.usable?std::optional(suggestion.sizeMm.width()):std::nullopt):manualValue())
            info[u"printWidthMm"]=*w;
        else info.remove(u"printWidthMm");
        if(suggestion.usable)info[u"suggestedHeightMm"]=suggestion.sizeMm.height();else info.remove(u"suggestedHeightMm");
        a.extra[u"labelSizing"]=info;
        for(auto *edit:{datumOffset,defaultGap}){
            if(!edit->text().trimmed().isEmpty()){
                const auto n=parseLength(edit->text(),units);
                if(!n||!std::isfinite(*n)||*n<0){fitError=Tr::tr("Datum offset and default gap must be nonnegative lengths.");return false;}
            }
        }
        fitError.clear();return true;
    };
    const auto coverBounds=[&](const LayoutAccessory &a,const QJsonObject *record,double target){
        return calc::labelCoverLengths(record?*record:QJsonObject{},target,a.extra.value(u"labelSizing").toObject());
    };
    const auto geometry=[&](const LayoutAccessory &a,double ll,double lc){
        return calc::labelGeometry(a,stack,ll,lc);
    };
    const auto selectedFitText=[&](const LayoutAccessory &a){
        if(a.coverSleevingId.isEmpty())return Tr::tr("No cover selected; no cover fit check applies.");
        if(const auto *record=catalogPartByReference(library,a.coverSleevingId)){
            const auto info=a.extra.value(u"labelSizing").toObject();
            const auto bounds=coverBounds(a,record,a.coverLengthMm);
            const auto g=geometry(a,info.value(u"labelMm").toDouble(),bounds.installedMaximumMm.value_or(a.coverLengthMm));
            const auto reason=calc::labelClearCoverFit(*record,g,info);
            return reason.isEmpty()?(g.envelopeEstimated?Tr::tr("Estimated conservative geometry passes; verify measurements and installation."):Tr::tr("Documented sizing checks pass; verify installation independently.")):reason;
        }
        return Tr::tr("Unknown - selected cover has no exact professional record.");
    };
    std::optional<calc::LabelSizingLengths> calculated;
    QStringList stockIssues;
    const auto assignStock=[&](LayoutAccessory &a){
        a.partNumber=stockNumber;
        if(stockRef.isEmpty())a.extra.remove(u"catalogRef");else a.extra[u"catalogRef"]=stockRef;
    };
    bool updating=false;
    const auto refresh=[&]{
        if(updating)return;
        updating=true;
        const QString text=wording->labelText();
        const QString family=fontFamily->currentData().toString();
        const double points=fontPoints->value();
        if(text!=measuredText||family!=measuredFamily||points!=measuredPoints){
            measuredText=text;measuredFamily=family;measuredPoints=points;
            suggestion=suggestLabelText(text,family,points);
            preview->setImage(suggestion.preview);
        }
        const auto showSuggestion=[&](QLabel *label,double amount){
            label->setText(suggestion.usable?shownLength(amount,units):Tr::tr("Unavailable"));
        };
        showSuggestion(suggestWidth,suggestion.sizeMm.width());
        showSuggestion(suggestHeight,suggestion.sizeMm.height());
        QString fontMessage=Tr::tr("Regular font: %1.").arg(suggestion.resolvedFamily);
        if(family.compare(suggestion.resolvedFamily,Qt::CaseInsensitive)!=0)
            fontMessage=Tr::tr("Requested %1; actual resolved font %2.").arg(family,suggestion.resolvedFamily);
        if(!suggestion.glyphFamilies.isEmpty())
            fontMessage+=Tr::tr(" Glyph fonts: %1.").arg(suggestion.glyphFamilies.join(QStringLiteral(", ")));
        if(suggestion.missingGlyphs)fontMessage+=Tr::tr(" Resolved font lacks glyph coverage; choose a font covering the wording or use measured length. The preview may show missing-glyph markers.");
        if(text.trimmed().isEmpty())fontMessage+=Tr::tr(" No usable lettering; keep a measured length or enter text.");
        fontStatus->setText(fontMessage);
        staleBasis = originalState.printedMm && (
            (normalizeLabelText(existing.value(u"legendText").toString(original.text)) != text) ||
            (existing.value(u"fontFamily").isString() && requestedFamily != family) ||
            (existing.value(u"fontPointSize").isDouble() && savedPoints != points) ||
            (followsFont && (existing.value(u"resolvedFontFamily").toString()!=suggestion.resolvedFamily ||
                existing.value(u"fontLayoutPolicy").toString()!=u"hard-lines-720dpi-tabs4-v1" ||
                existing.value(u"suggestedWidthMm").toDouble()!=suggestion.sizeMm.width() ||
                existing.value(u"suggestedHeightMm").toDouble()!=suggestion.sizeMm.height())));
        basisStatus->setText(staleBasis?Tr::tr("Saved dimensions belong to earlier wording/font/layout. Review the draft before applying; saved values are retained until OK."):
            (originalState.printedMm&&!existing.value(u"fontFamily").isString()?Tr::tr("Older saved measured length retained; proposed font is not its documented measurement basis."):QString()));
        basisStatus->setVisible(!basisStatus->text().isEmpty());
        {
            const QSignalBlocker blocker(printed);
            printed->setReadOnly(source->currentIndex()==0);
            const QString shown=source->currentIndex()==0?(suggestion.usable?shownLength(suggestion.sizeMm.width(),units,false):QString()):manualText;
            if(printed->text()!=shown)printed->setText(shown);
        }
        for(const auto &[check,spin,project]:{std::tuple{labelDefault,labelFactor,projectLabel},std::tuple{coverDefault,coverFactor,projectCover}}){
            spin->setEnabled(!check->isChecked());
            if(check->isChecked()){const QSignalBlocker blocker(spin);spin->setValue(project->value());}
        }
        manualLabel->setEnabled(labelMode->currentIndex()==1);
        manualCover->setEnabled(coverMode->currentIndex()==1);
        const auto s=state();
        QString error;
        calc::LabelSizingFailure failure;
        calculated=calc::calculateLabelSizing(s,defaults(),&error,&failure,!parts->assignedId().isEmpty());
        if(failure==calc::LabelSizingFailure::TextExceedsLabel&&s.printedMm&&s.labelMm){
            QString required=precise(*s.printedMm,units),available=precise(*s.labelMm,units);
            if(required==available){required=precise(*s.printedMm,units,true,17);available=precise(*s.labelMm,units,true,17);}
            error=Tr::tr("TEXT IS LONGER THAN THE FIXED LABEL LENGTH")+u'\n'+error+
                Tr::tr("\nRequired text length: %1; available fixed label length: %2 (along the harness).").arg(required,available);
        }
        const auto show=[&](QLabel *label,double value){label->setText(calculated?shownLength(value,units):QStringLiteral("—"));};
        show(finishedLabel,calculated?calculated->labelMm:0);show(finishedCover,calculated?calculated->coverMm:0);
        show(labelEnd,calculated?calculated->labelEndMm:0);show(coverEnd,calculated?calculated->coverEndMm:0);
        auto anchor=readAnchor();
        if(anchor){
            anchor->datumOffsetMm=valueOf(datumOffset,savedAnchor?std::optional(savedAnchor->datumOffsetMm):std::nullopt).value_or(0);
            if(calculated&&initializeGap){
                const auto defaultValue=valueOf(defaultGap,number(h.settings.extra.value(u"labelSizingDefaults").toObject(),u"defaultEdgeGapMm"));
                if(const auto gap=(creating&&defaultValue)?defaultValue:calc::labelAnchorGap(h,segment,*anchor,placementCenter.value_or(original.offsetMm),calculated->labelMm)){
                    anchor->gapMm=*gap;gapBasis=*gap;
                    gapBasis=*gap;const QSignalBlocker block(distance);distance->setText(precise(*gap,units,false));
                }
                initializeGap=false;
            }
            placementCenter=calculated?calc::labelAnchorCenter(h,segment,*anchor,calculated->labelMm):std::optional(original.offsetMm);
        }else placementCenter=valueOf(distance,original.offsetMm);
        distanceCaption->setText(anchor?Tr::tr("Nearest edge gap"):Tr::tr("Center offset"));
        const auto offset=placementCenter;
        const bool coverSelected=!parts->assignedId().isEmpty();
        if(calculated&&!coverSelected){
            finishedCover->setText(calculated->coverMm>0?finishedCover->text()+Tr::tr(" (suggested)"):Tr::tr("Unassigned / unset"));
            coverEnd->setToolTip(Tr::tr("Suggested overhang only. No protective material is installed."));
        }else coverEnd->setToolTip(QString());
        LayoutAccessory a=original;
        a.text=text;a.offsetMm=offset.value_or(original.offsetMm);assignStock(a);a.coverSleevingId=parts->assignedId();
        if(calculated)calc::storeLabelSizing(a,s,*calculated);
        const bool fitValid=fitDraft(a);
        const auto info=a.extra.value(u"labelSizing").toObject();
        const auto *selectedRecord=catalogPartByReference(library,a.coverSleevingId);
        const auto bounds=coverBounds(a,selectedRecord,calculated?calculated->coverMm:0);
        const double occupiedCover=coverSelected?bounds.installedMaximumMm.value_or(calculated?calculated->coverMm:0):0;
        if(calculated&&coverSelected){
            finishedCover->setText(shownLength(calculated->coverMm,units)+
                (bounds.installedMaximumMm?Tr::tr(" (target; upper %1%2)").arg(shownLength(*bounds.installedMaximumMm,units),bounds.conditional?Tr::tr(", conditional"):QString()):
                Tr::tr(" (target; upper unknown)")));
            coverEnd->setToolTip(bounds.installedMaximumMm?Tr::tr("Target overhang shown; upper occupancy per end %1.").arg(precise((*bounds.installedMaximumMm-calculated->labelMm)/2,units)):Tr::tr("Target only; verify actual installed overhang."));
        }
        auto occupied=calculated.value_or(calc::LabelSizingLengths{});
        if(coverSelected)occupied.coverMm=occupiedCover;
        const bool branchFits=calculated&&offset&&calc::labelSizingFitsBranch(occupied,*offset,segment.lengthMm,coverSelected);
        QStringList warnings;
        if(!error.isEmpty())warnings<<error;
        if(calculated&&!branchFits){
            if(!offset||*offset<0||*offset>segment.lengthMm)warnings<<Tr::tr("INVALID DISTANCE OR CONNECTOR PATH - review saved route, datum and gap. Position is not moved until Apply.");
            else{
                const bool labelOnlyFits=calc::labelSizingFitsBranch(occupied,*offset,segment.lengthMm,false);
                const bool coverFailure=coverSelected&&labelOnlyFits;
                warnings<<(coverFailure?Tr::tr("CLEAR COVER EXTENDS PAST THE END OF THIS BRANCH"):Tr::tr("LABEL EXTENDS PAST THE END OF THIS BRANCH"))+
                    Tr::tr("\nRequired length %1; available centered length %2. Review gap or length.").arg(precise(coverFailure?occupied.coverMm:occupied.labelMm,units),precise(2*std::min(*offset,segment.lengthMm-*offset),units));
            }
        }
        const auto g=geometry(a,calculated?calculated->labelMm:s.labelMm.value_or(0),coverSelected?occupiedCover:(calculated?calculated->coverMm:0));
        const auto textDimensions=calc::labelTextDimensions(info);
        stockIssues.clear();
        if(!constructionReview->isChecked())stockIssues<<Tr::tr("CONSTRUCTION CHANGED OR MEASUREMENT BASIS UNCONFIRMED: REVIEW COMPLETED OD MEASUREMENTS.");
        if(!measurementReview->isChecked())stockIssues<<Tr::tr("Saved measured text dimensions require confirmation for the revised text/font; not used as current installed evidence.");
        bool hardFailure=false;
        const auto displayCheck=[&](const calc::LabelFitCheck &check,const QString &headline,const QString &missing,const QString &remedy){
            if(check.requiredMm&&check.availableMm&&*check.requiredMm>*check.availableMm){
                const bool estimated=check.state==calc::LabelFitState::Estimated;
                warnings<<(estimated?Tr::tr("ESTIMATED: "):QString())+headline+
                    Tr::tr("\nRequired %1; available %2. %3").arg(precise(*check.requiredMm,units),precise(*check.availableMm,units),remedy);
                if(check.state==calc::LabelFitState::Fails)hardFailure=true;
            }else if(check.state==calc::LabelFitState::Unknown)stockIssues<<missing;
        };
        const auto wrap=calc::labelCircumferenceCheck(textDimensions,g);
        displayCheck(wrap,Tr::tr("THE HARNESS DOES NOT HAVE ENOUGH CIRCUMFERENCE FOR THIS MESSAGE HEIGHT."),
            Tr::tr("Wrap fit cannot yet be checked: measured installed text height and usable substrate perimeter required."),
            Tr::tr("Reduce font size or lines; verify installed geometry."));
        const auto *marker=catalogPartByReference(library,stockRef);
        if(marker&&marker->value(u"partNumber").toString()==stockNumber){
            auto media=*marker;
            // Applicable measured printer band is separate from the installed perimeter.
            if(!info.value(u"printerProfile").toString().isEmpty()){
                if(auto band=number(info,u"measuredPrintableHeightMm")){
                    if(auto upper=number(media,u"printableWidthMm"))*band=std::min(*band,*upper);
                    if(media.value(u"details").toObject().value(u"nominalStockWidthMm").isDouble())
                        if(auto upper=number(media,u"widthMm"))*band=std::min(*band,*upper);
                    media[u"printableWidthMm"]=*band;
                }
                if(auto band=number(info,u"measuredPrintableWidthMm")){
                    if(auto upper=number(media,u"printableLengthMm"))*band=std::min(*band,*upper);
                    if(auto upper=number(media,u"lengthMm"))*band=std::min(*band,*upper);
                    media[u"printableLengthMm"]=*band;
                }
            }
            displayCheck(calc::markerPrintHeightCheck(media,textDimensions),Tr::tr("TEXT EXCEEDS THE PRINTABLE HEIGHT OF THIS LABEL."),
                Tr::tr("Exact printer/media printable band unknown."),Tr::tr("Review print-layout height and stock width."));
            displayCheck(calc::markerPrintWidthCheck(media,textDimensions),Tr::tr("TEXT EXCEEDS THIS LABEL'S PRINTABLE LENGTH"),
                Tr::tr("Exact printable axial length unknown."),Tr::tr("Review pre-recovery print width."));
            displayCheck(calc::markerDiameterCheck(*marker,g),Tr::tr("SELECTED LABEL DOES NOT FIT THIS HARNESS DIAMETER."),
                Tr::tr("Exact label cable range or substrate OD unknown."),Tr::tr("Choose suitable stock or measure the completed underlay."));
            if(auto capacity=number(*marker,u"lengthMm"))
                stockIssues<<Tr::tr("Published raw stock length %1; not an installed length or exact printable band.").arg(precise(*capacity,units));
            if(auto raw=number(info,u"rawMarkerCutMm"))
                if(auto capacity=number(*marker,u"lengthMm");capacity&&*raw>*capacity){
                    warnings<<Tr::tr("LABEL CUT LENGTH EXCEEDS PHYSICAL STOCK. Required %1; available %2.").arg(precise(*raw,units),precise(*capacity,units));
                    hardFailure=true;
                }
        }else stockIssues<<Tr::tr("Exact stock and print capacity unknown.");
        if(coverSelected){
            if(bounds.insufficientCut||bounds.stockTooShort){warnings<<Tr::tr("CLEAR COVER CUT LENGTH OR STOCK CAPACITY IS INSUFFICIENT.");hardFailure=true;}
            const auto reason=selectedFitText(a);
            if(reason.contains(QStringLiteral("CLEAR COVER DOES NOT FIT THE ASSEMBLY"),Qt::CaseInsensitive)){
                warnings<<reason+Tr::tr(" Required path OD %1; measured tube ID %2.").arg(precise(g.installationMaximumMm.value_or(0),units),precise(number(info,u"measuredActualExpandedIdMm").value_or(0),units));hardFailure=true;
            }
            if(reason.contains(Tr::tr("Outside guaranteed sizing window"),Qt::CaseInsensitive)||reason.contains(Tr::tr("Outside documented service temperature"),Qt::CaseInsensitive))
                warnings<<Tr::tr("CLEAR COVER: %1. Review actual dimensions and process.").arg(reason);
            if(!bounds.installedMaximumMm)stockIssues<<Tr::tr("Installed coverage length bounds unknown; target only, verify actual cut and intrusion.");
            if(bounds.conditional)stockIssues<<Tr::tr("Full-recovery length bounds are conditional; confirm applicability or measured/trimmed coverage.");
        }
        if(!fitValid)warnings<<fitError;
        if(anchor&&calculated){
            const auto keep=number(info,u"datumKeepoutMm");
            if(keep&&anchor->gapMm<*keep){
                warnings<<Tr::tr("LABEL INTRUDES INTO CONNECTOR KEEP-OUT. Gap %1; required %2.").arg(precise(anchor->gapMm,units),precise(*keep,units));hardFailure=true;
            }
            if(coverSelected){
                const double edgeGap=anchor->gapMm-(occupiedCover-calculated->labelMm)/2;
                if(edgeGap<keep.value_or(0)){
                    warnings<<Tr::tr("CLEAR COVER INTRUDES INTO CONNECTOR KEEP-OUT. Edge gap %1; required %2.").arg(precise(edgeGap,units),precise(keep.value_or(0),units));hardFailure=true;
                }
            }
            if(const auto *c=model->find<Connector>(anchor->connectorId);c&&(!c->backshellPartNumber.isEmpty()||!c->strainReliefPartNumber.isEmpty())&&!keep)
                stockIssues<<Tr::tr("Measure connector/backshell/boot keep-out from the chosen datum; no physical intrusion clearance is established.");
        }
        if(warnings.isEmpty())validation->setText(coverSelected?Tr::tr("Centered finished lengths fit within the branch. Fit details show print and installation limits."):
            Tr::tr("Centered finished label fits within the branch. None selected: cover length suggested only. Review wrap/stock in Fit details."));
        else validation->setText(warnings.join(u'\n'));
        const auto dim=[&](std::optional<double> n){return n?precise(*n,units):Tr::tr("unknown");};
        if(calculated&&wrap.state==calc::LabelFitState::Unknown)
            validation->setText(validation->text()+Tr::tr("\nInstalled wrap fit unknown: enter installed text height and local usable perimeter."));
        if(textDimensions.installedWidthMm||textDimensions.installedHeightMm)
            validation->setText(validation->text()+Tr::tr("\nMeasured installed text W %1 / H %2.").arg(dim(textDimensions.installedWidthMm),dim(textDimensions.installedHeightMm)));
        stockInfo->setText(stockIdentity()+u'\n'+Tr::tr("Pre-recovery print W %1 / H %2; installed text W %3 / H %4. Substrate usable perimeter %5 (%6).")
            .arg(dim(textDimensions.printWidthMm),dim(textDimensions.printHeightMm),dim(textDimensions.installedWidthMm),dim(textDimensions.installedHeightMm),
                 dim(g.usablePerimeterMm),g.perimeterEstimated?Tr::tr("round packing/layer estimate"):Tr::tr("measured or unknown"))
                 + (stockIssues.isEmpty() ? QString{} : u'\n' + stockIssues.join(u'\n')));
        fitBadge->setText(Tr::tr("Current cover: %1. %2").arg(coverIdentity(a.coverSleevingId),selectedFitText(a)));
        fitSummary->setText(Tr::tr("Substrate OD %1 to %2; over-marker max %3; installation-path max %4; contact A %5, B %6. %7")
            .arg(dim(g.substrate.minimumMm),dim(g.substrate.maximumMm),dim(g.overMarkerMaximumMm),dim(g.installationMaximumMm),
                dim(g.endAContactMm),dim(g.endBContactMm),g.envelopeEstimated?Tr::tr("Estimated assembly; measure before manufacture."):QString())
            +(coverSelected?Tr::tr("\nTarget coverage %1; raw cut before waste %2; conditional installed range %3 to %4.")
              .arg(precise(bounds.targetMm,units),precise(bounds.minimumCutMm,units),dim(bounds.installedMinimumMm),dim(bounds.installedMaximumMm)):QString()));
        // Diameter-based marker recommendation is explicitly qualified; an
        // unknown print band or glyph transform cannot imply fully verified fit.
        if(coverSelected&&selectedRecord&&selectedRecord->value(u"details").toObject().contains(u"manufacturerSuppliedCutToleranceBandsMm"))
            fitSummary->setText(fitSummary->text()+Tr::tr("\nManufacturer-supplied cut tolerance table is in the catalog drawing; use an applicable measured/entered cutting tolerance."));
        if(coverSelected&&cutTol->text().trimmed().isEmpty())
            fitSummary->setText(fitSummary->text()+Tr::tr("\nCut tolerance unknown; raw cut is a bound before negative tolerance."));
        const double half=calculated?calculated->labelMm/2:0;
        const QString sleeveReason=calc::sleeveRecommendationIssue(stack,a.offsetMm-half,a.offsetMm+half);
        const auto *rec=calculated&&fitValid&&sleeveReason.isEmpty()?calc::recommendedMarker(library,g,textDimensions,marker?marker->value(u"color").toString():QString()):nullptr;
        const bool selectedCandidateFailed=rec&&catalogReference(*rec)==stockRef&&hardFailure;
        if(selectedCandidateFailed)rec=nullptr;
        suggestedStock=rec?catalogReference(*rec):QString();
        const QString markerQualification=rec?Tr::tr("%1 (%2 OD %3-%4; print/installed fit review)").arg(materialDisplay(*rec,units),
            g.substrate.estimated?Tr::tr("estimated"):Tr::tr("measured"),dim(g.substrate.minimumMm),dim(g.substrate.maximumMm)):
            (!sleeveReason.isEmpty()?sleeveReason:!fitValid?fitError.toUpper():!calculated?Tr::tr("RESOLVE LABEL LENGTH INPUTS"):
             !g.substrate.minimumMm||!g.substrate.maximumMm?Tr::tr("MISSING COMPLETED SLEEVE OD DATA ? REVIEW FIT DETAILS"):
             selectedCandidateFailed?Tr::tr("SELECTED CANDIDATE FAILS SIZING ? REVIEW WARNINGS"):
             Tr::tr("NO CANDIDATE PASSES LOCAL DIAMETER AND TEXT BOUNDS"));
        // The separate assignment control already shows Current. Keep the
        // first-open row compact; Browse and tooltip carry full qualification.
        recLabel->setText(rec?Tr::tr("%1 %2 (%3 OD %4-%5; print/installed fit review)").arg(
            rec->value(u"manufacturer").toString(),rec->value(u"partNumber").toString(),
            g.substrate.estimated?Tr::tr("estimated"):Tr::tr("measured"),dim(g.substrate.minimumMm),dim(g.substrate.maximumMm)):markerQualification);
        recLabel->setToolTip(markerQualification);
        stock->markRecommendation(suggestedStock,markerQualification);useLabel->setEnabled(rec&&suggestedStock!=stockRef);
        const bool markerBasisMatches=marker&&!hardFailure&&sleeveReason.isEmpty()&&(!rec||suggestedStock==stockRef);
        if(calculated&&anchor)calc::storeLabelAnchor(a,anchor);
        auto *recommended=calculated&&fitValid&&markerBasisMatches&&offset
            ?calc::recommendedClearCover(library,a,stack,calculated->labelMm,calculated->coverMm,segment.lengthMm):nullptr;
        bool planningCover=false;
        if(!recommended&&calculated&&fitValid&&markerBasisMatches&&offset){
            recommended=calc::recommendedClearCover(library,a,stack,calculated->labelMm,calculated->coverMm,segment.lengthMm,true);
            planningCover=recommended!=nullptr;
        }
        suggestedCover=recommended?catalogReference(*recommended):QString();
        QStringList missingCover;
        if(!calc::constructionMeasurementsCurrent(info,stack))
            missingCover<<Tr::tr("Completed OD measurements apply to current construction");
        if(!g.overMarkerMaximumMm)missingCover<<Tr::tr("Measured maximum OD over label or Maximum radial label build including overlap");
        if(!g.installationMaximumMm)missingCover<<Tr::tr("Maximum OD tube must pass (or applicable Installation sequence)");
        if(!g.endAContactMm)missingCover<<Tr::tr("Measured minimum OD at cover end A");
        if(!g.endBContactMm)missingCover<<Tr::tr("Measured minimum OD at cover end B");
        if(!number(info,u"diametricalSlideAllowanceMm"))missingCover<<Tr::tr("Documented diametrical slide allowance");
        if(!number(info,u"diametricalGripAllowanceMm"))missingCover<<Tr::tr("Documented diametrical grip allowance");
        if(!info.value(u"temperatureC").isDouble())missingCover<<Tr::tr("Expected service temperature");
        if(!processReviewed->isChecked())missingCover<<Tr::tr("Installation process reviewed for this exact material and assembly");
        const auto missingText=[&]{return Tr::tr("MISSING:")+QStringLiteral("\n\u2022 ")+missingCover.join(QStringLiteral("\n\u2022 ")).toUpper();};
        QString coverRecommendation,compactCover;
        if(recommended){
            const auto candidateBounds=coverBounds(a,recommended,calculated->coverMm);
            auto candidateDraft=a;
            if(planningCover&&!number(info,u"clearanceMm")){
                auto planInfo=info;planInfo[u"installationPath"]=QStringLiteral("local-only");candidateDraft.extra[u"labelSizing"]=planInfo;
            }
            const auto candidateGeometry=geometry(candidateDraft,calculated->labelMm,*candidateBounds.installedMaximumMm);
            coverRecommendation=Tr::tr("%1 (%2; path %3, ends %4/%5%6)").arg(materialDisplay(*recommended,units),
                candidateGeometry.envelopeEstimated?Tr::tr("estimated"):Tr::tr("measured"),dim(candidateGeometry.installationMaximumMm),
                dim(candidateGeometry.endAContactMm),dim(candidateGeometry.endBContactMm),candidateBounds.conditional?Tr::tr("; recovery conditional"):QString());
            compactCover=Tr::tr("%1 (%2; path %3, ends %4/%5%6)").arg(recommended->value(u"partNumber").toString(),
                candidateGeometry.envelopeEstimated?Tr::tr("estimated"):Tr::tr("measured"),dim(candidateGeometry.installationMaximumMm),
                dim(candidateGeometry.endAContactMm),dim(candidateGeometry.endBContactMm),candidateBounds.conditional?Tr::tr("; conditional"):QString());
            if(planningCover){compactCover=Tr::tr("%1 ? estimated planning; REVIEW INSTALLATION").arg(recommended->value(u"partNumber").toString());coverRecommendation+=Tr::tr(" ? DIMENSIONAL PLANNING ONLY; REVIEW PATH, ALLOWANCES, SERVICE AND PROCESS.");}
        }else if(!sleeveReason.isEmpty())coverRecommendation=sleeveReason;
        else if(!fitValid)coverRecommendation=fitError.toUpper();
        else if(!calculated||!offset)coverRecommendation=Tr::tr("RESOLVE COVERAGE LENGTH AND PLACEMENT");
        else if(!markerBasisMatches)coverRecommendation=Tr::tr("SELECT/REVIEW LABEL SIZE AND INSTALLED BUILD FIRST");
        else if(missingCover.isEmpty())coverRecommendation=Tr::tr("NO CANDIDATE PASSES COVER SIZING BOUNDS");
        if(calculated&&offset&&marker&&!missingCover.isEmpty()&&(!recommended||planningCover)){
            const auto list=missingText();
            if(!coverRecommendation.isEmpty())coverRecommendation+=u'\n';
            coverRecommendation+=list;
            compactCover=coverRecommendation;
        }
        if(recommended&&suggestedCover==a.coverSleevingId){
            coverRecommendation += u'\n' + withDiagnostic(DiagnosticCode::ClearCoverAlreadyApplied,
                Tr::tr("RECOMMENDED PART ALREADY APPLIED"));
            // Keep the eligible compact row readable at the default height.
            if(!compactCover.isEmpty())compactCover+=Tr::tr(" - ALREADY APPLIED");
        }
        reviewClear->setVisible(calculated&&marker&&(!recommended||planningCover));
        recCover->setText(compactCover.isEmpty()?coverRecommendation:compactCover);
        recCover->setToolTip(coverRecommendation);
        parts->markRecommendation(suggestedCover,coverRecommendation);useCover->setEnabled(recommended&&suggestedCover!=a.coverSleevingId);
        buttons->button(QDialogButtonBox::Ok)->setEnabled(branchFits&&fitValid&&!hardFailure);
        updating=false;
    };
    const auto textBasisChanged=[&]{
        if(!printHeight->text().trimmed().isEmpty()||!installedWidth->text().trimmed().isEmpty()||!installedHeight->text().trimmed().isEmpty()){
            const QSignalBlocker block(measurementReview);measurementReview->setChecked(false);
        }
        refresh();
    };
    QObject::connect(wording,&QPlainTextEdit::textChanged,&dialog,textBasisChanged);
    QObject::connect(fontFamily,&QComboBox::currentIndexChanged,&dialog,textBasisChanged);
    QObject::connect(fontPoints,&QDoubleSpinBox::valueChanged,&dialog,textBasisChanged);
    QObject::connect(measurementReview,&QCheckBox::toggled,&dialog,refresh);
    QObject::connect(constructionReview,&QCheckBox::toggled,&dialog,refresh);
    QObject::connect(source,&QComboBox::currentIndexChanged,&dialog,[&]{
        if(source->currentIndex()==1&&manualText.isEmpty()&&originalState.printedMm)
            manualText=precise(*originalState.printedMm,units,false);
        refresh();
    });
    QObject::connect(printed,&QLineEdit::textChanged,&dialog,[&]{
        if(source->currentIndex()==1)manualText=printed->text();
        refresh();
    });
    for(auto *edit:{manualLabel,manualCover,distance,build,maximum,minimum,clearance,temperature,printHeight,installedWidth,installedHeight,substrateOd,perimeter,protrusion,endA,endB,slide,grip,cutTol,cutOverride,datumOffset,defaultGap,printBand,printBandWidth,printerProfile,rawMarker,keepout,reserved,actualExpanded})QObject::connect(edit,&QLineEdit::textChanged,&dialog,refresh);
    for(auto *spin:{labelFactor,coverFactor,projectLabel,projectCover})QObject::connect(spin,&QDoubleSpinBox::valueChanged,&dialog,refresh);
    for(auto *check:{labelDefault,coverDefault})QObject::connect(check,&QCheckBox::toggled,&dialog,refresh);
    QObject::connect(labelMode,&QComboBox::currentIndexChanged,&dialog,[&]{
        if(labelMode->currentIndex()==1&&calculated){
            manualLabelBasis=calculated->labelMm;
            manualLabel->setText(precise(*manualLabelBasis,units,false));
        }else if(labelMode->currentIndex()==0){
            manualLabel->clear();
        }
        refresh();
    });
    QObject::connect(coverMode,&QComboBox::currentIndexChanged,&dialog,[&]{
        if(coverMode->currentIndex()==1&&calculated){
            manualCoverBasis=calculated->coverMm;
            manualCover->setText(precise(*manualCoverBasis,units,false));
        }else if(coverMode->currentIndex()==0){
            manualCover->clear();
        }
        refresh();
    });
    QObject::connect(distance,&QLineEdit::textEdited,&dialog,[&]{initializeGap=false;});
    QObject::connect(fromConnector,&QComboBox::currentIndexChanged,&dialog,[&]{
        const auto center=placementCenter.value_or(original.offsetMm);
        if(auto anchor=readAnchor()){
            if(calculated){
                if(const auto gap=calc::labelAnchorGap(h,segment,*anchor,center,calculated->labelMm)){
                    gapBasis=*gap;const QSignalBlocker block(distance);distance->setText(precise(*gap,units,false));
                }
            }else initializeGap=true;
        }else{initializeGap=false;const QSignalBlocker block(distance);distance->setText(precise(center,units,false));}
        refresh();
    });
    QObject::connect(installPath,&QComboBox::currentIndexChanged,&dialog,refresh);
    QObject::connect(recoveryBasis,&QComboBox::currentIndexChanged,&dialog,refresh);
    QObject::connect(processReviewed,&QCheckBox::toggled,&dialog,refresh);
    QString confirmedCover=original.coverSleevingId;
    parts->onChosen=[&](const QString &choice){
        if(!choice.isEmpty()&&choice!=confirmedCover){
            // A physical ID measurement is tied to the exact tube identity.
            const QSignalBlocker blocker(actualExpanded);actualExpanded->clear();
            confirmedCover=choice;
        }
        refresh();
    };
    stock->onChosen=[&](const QString &choice){
        const QString before=stockRef;
        if(choice==QStringLiteral("@none")){stockNumber.clear();stockRef.clear();}
        else if(choice==QStringLiteral("@current")){stockNumber=original.partNumber;stockRef=original.extra.value(u"catalogRef").toString();}
        else if(const auto *r=catalogPartByReference(library,choice)){stockRef=choice;stockNumber=r->value(u"partNumber").toString();}
        if(before!=stockRef){
            // Installed marker build/shape and print layout belong to the
            // exact material; never transfer a measurement silently.
            const QSignalBlocker b1(build),b2(maximum),b3(printHeight),b4(installedWidth),b5(installedHeight),b6(printBand),b7(printBandWidth),b8(printerProfile),b9(rawMarker);
            build->clear();maximum->clear();printHeight->clear();installedWidth->clear();installedHeight->clear();printBand->clear();printBandWidth->clear();printerProfile->clear();rawMarker->clear();
        }
        refresh();
    };
    QObject::connect(useLabel,&QPushButton::clicked,&dialog,[&]{if(!suggestedStock.isEmpty())stock->select(suggestedStock);});
    QObject::connect(useCover,&QPushButton::clicked,&dialog,[&]{if(!suggestedCover.isEmpty())parts->select(suggestedCover);});
    QObject::connect(stockChoice,&QPushButton::clicked,&dialog,[&]{
        const auto chosen=chooseCatalogPart(&dialog,Tr::tr("Choose Label Type"),Tr::tr("Choose exact label stock; sizing remains a separate check.")+u'\n'+stock->recommendation(),
            Tr::tr("Label stock choices"),Tr::tr("Label stock documentation"),stock->browseChoices(),stock->assignedId(),
            [](const CatalogChoice &choice){return choice.label.toHtmlEscaped()+catalogSourceLinks(choice.record);});
        if(chosen)stock->select(*chosen);
    });
    QObject::connect(coverBrowse,&QPushButton::clicked,&dialog,[&]{
        auto choices=parts->browseChoices();
        for(auto &choice:choices)if(choice.id.isEmpty())choice.id=QStringLiteral("@none");
        const auto chosen=chooseCatalogPart(&dialog,Tr::tr("Choose protection layer"),Tr::tr("Choose clear heat-shrink or None; review fit separately.")+u'\n'+parts->recommendation(),
            Tr::tr("Clear protection choices"),Tr::tr("Clear protection documentation"),std::move(choices),parts->assignedId().isEmpty()?QStringLiteral("@none"):parts->assignedId(),
            [](const CatalogChoice &choice){return choice.label.toHtmlEscaped()+catalogSourceLinks(choice.record);});
        if(chosen)parts->select(*chosen==QStringLiteral("@none")?QString():*chosen);
    });
    refresh();
    QObject::connect(buttons,&QDialogButtonBox::accepted,&dialog,[&]{
        const auto s=state();const auto factors=defaults();
        const auto lengths=calc::calculateLabelSizing(s,factors,nullptr,nullptr,!parts->assignedId().isEmpty());
        const auto offset=placementCenter;
        if(!lengths||!offset||!buttons->button(QDialogButtonBox::Ok)->isEnabled())return;
        LayoutAccessory edited=original;
        edited.text=wording->labelText();
        edited.offsetMm=*offset;
        assignStock(edited);
        edited.coverSleevingId=parts->assignedId();
        calc::storeLabelSizing(edited,s,*lengths);
        if(!fitDraft(edited))return;
        if(auto anchor=readAnchor()){
            anchor->datumOffsetMm=valueOf(datumOffset,savedAnchor?std::optional(savedAnchor->datumOffsetMm):std::nullopt).value_or(0);
            calc::storeLabelAnchor(edited,anchor);
        }else calc::storeLabelAnchor(edited,{});
        auto sizing=edited.extra.value(u"labelSizing").toObject();
        sizing[u"legendText"]=edited.text;
        sizing[u"fontFamily"]=fontFamily->currentData().toString();
        sizing[u"fontPointSize"]=fontPoints->value();
        sizing[u"printedSource"]=source->currentIndex()==0?QStringLiteral("font"):QStringLiteral("measured");
        sizing[u"resolvedFontFamily"]=suggestion.resolvedFamily;
        QJsonArray glyphFonts;for(const auto &f:suggestion.glyphFamilies)glyphFonts.append(f);
        sizing[u"fontGlyphFamilies"]=glyphFonts;
        sizing[u"fontLayoutPolicy"]=QStringLiteral("hard-lines-720dpi-tabs4-v1");
        if(suggestion.usable){
            sizing[u"suggestedWidthMm"]=suggestion.sizeMm.width();
            sizing[u"suggestedHeightMm"]=suggestion.sizeMm.height();
        }else{
            sizing.remove(u"suggestedWidthMm");sizing.remove(u"suggestedHeightMm");
        }
        if(const auto v=manualValue())sizing[u"manualLegendMm"]=*v;else sizing.remove(u"manualLegendMm");
        edited.extra[u"labelSizing"]=sizing;
        edited.extra.remove(u"detachedCoverLengthMm");
        auto settings=calc::withLabelSizingDefaults(model->harness().settings,factors);
        auto projectSizing=settings.extra.value(u"labelSizingDefaults").toObject();
        if(auto gap=valueOf(defaultGap,number(h.settings.extra.value(u"labelSizingDefaults").toObject(),u"defaultEdgeGapMm"));gap&&*gap>=0)
            projectSizing[u"defaultEdgeGapMm"]=*gap;
        else projectSizing.remove(u"defaultEdgeGapMm");
        settings.extra[u"labelSizingDefaults"]=projectSizing;
        const bool changeDefaults=factors!=originalDefaults;
        const bool changeSettings=changeDefaults||projectSizing.value(u"defaultEdgeGapMm")!=h.settings.extra.value(u"labelSizingDefaults").toObject().value(u"defaultEdgeGapMm");
        std::vector<LayoutAccessory> others;
        if(changeDefaults)for(const auto &other:model->harness().accessories){
            if(other.kind!=AccessoryKind::Label||other.id==original.id)continue;
            const auto info=other.extra.value(u"labelSizing").toObject();
            const auto otherState=calc::labelSizingState(other);
            const bool labelDepends=info.value(u"labelMode").toString()==u"automatic"&&!otherState.labelFactor&&factors.label!=originalDefaults.label;
            const bool coverDepends=info.value(u"coverMode").toString()==u"automatic"&&(labelDepends||(!otherState.coverFactor&&factors.cover!=originalDefaults.cover));
            if(!labelDepends&&!coverDepends)continue;
            QString why;
            const auto next=calc::calculateLabelSizing(otherState,factors,&why,nullptr,!other.coverSleevingId.isEmpty());
            const auto *otherBranch=model->find<LayoutSegment>(other.segmentId);
            auto otherCenter=std::optional(other.offsetMm);
            if(next&&otherBranch)if(auto anchor=calc::storedLabelAnchor(other))otherCenter=calc::labelAnchorCenter(h,*otherBranch,*anchor,next->labelMm);
            auto occupancy=next.value_or(calc::LabelSizingLengths{});
            if(next&&!other.coverSleevingId.isEmpty()&&info.value(u"labelFitVersion").toInt()==1){
                const auto *r=catalogPartByReference(library,other.coverSleevingId);
                if(r)occupancy.coverMm=calc::labelCoverLengths(*r,next->coverMm,info).installedMaximumMm.value_or(next->coverMm);
            }
            if(!next||!otherBranch||!otherCenter||!calc::labelSizingFitsBranch(occupancy,*otherCenter,otherBranch->lengthMm,!other.coverSleevingId.isEmpty())
                ||(info.value(u"legendText").isString()&&info.value(u"legendText").toString()!=other.text)){
                QMessageBox::warning(&dialog,Tr::tr("Review project defaults"),Tr::tr("Cannot apply new defaults: label %1 needs review of its measurement, manual lengths or branch clearance. %2").arg(other.text,why));
                return;
            }
            LayoutAccessory update=other;auto saved=info;update.offsetMm=*otherCenter;
            if(labelDepends)saved[u"labelMm"]=next->labelMm;
            if(coverDepends){saved[u"coverMm"]=next->coverMm;if(!update.coverSleevingId.isEmpty())update.coverLengthMm=next->coverMm;}
            update.extra[u"labelSizing"]=saved;
            if(update!=other)others.push_back(std::move(update));
        }
        QString confirmation=Tr::tr("Apply the draft text/font, finished lengths, distance and selected materials to this project.");
        confirmation+=Tr::tr("\n\nLabel stock: %1").arg(stockIdentity());
        confirmation+=Tr::tr("\n\nCover: %1\nCover fit: %2").arg(coverIdentity(edited.coverSleevingId),selectedFitText(edited));
        if(!edited.coverSleevingId.isEmpty()){
            const auto b=coverBounds(edited,catalogPartByReference(library,edited.coverSleevingId),edited.coverLengthMm);
            confirmation+=Tr::tr("\nTarget finished coverage %1; planned raw cut before waste %2.").arg(precise(b.targetMm,units),precise(b.minimumCutMm,units));
            if(b.installedMinimumMm&&b.installedMaximumMm)confirmation+=Tr::tr("\n%1 installed interval %2 to %3.").arg(b.conditional?Tr::tr("Conditional"):Tr::tr("Reviewed"),precise(*b.installedMinimumMm,units),precise(*b.installedMaximumMm,units));
        }
        if (!stockIssues.isEmpty()) confirmation += Tr::tr("\n\nStock review\n%1").arg(stockIssues.join(u'\n'));
        if(staleBasis)
            confirmation+=Tr::tr("\n\nThe saved measurement basis differs. Confirm the reviewed text, font and effective lettering length.");
        if(source->currentIndex()==0 && fontFamily->currentData().toString().compare(suggestion.resolvedFamily,Qt::CaseInsensitive)!=0)
            confirmation+=Tr::tr("\nThe requested font resolves to %1; confirm using this substitute estimate.").arg(suggestion.resolvedFamily);
        if(changeSettings)confirmation+=Tr::tr("\n\nUpdate project defaults and recalculate %1 other explicitly automatic label(s)? Manual and legacy lengths are retained.").arg(others.size());
        QMessageBox confirm(QMessageBox::Question,Tr::tr("Apply label and cover settings?"),
            Tr::tr("Apply label and cover settings?"),QMessageBox::NoButton,&dialog);
        confirm.setTextFormat(Qt::PlainText);
        confirm.setInformativeText(confirmation);
        auto *apply=confirm.addButton(Tr::tr("Apply settings"),QMessageBox::AcceptRole);
        auto *back=confirm.addButton(Tr::tr("Back to edit"),QMessageBox::RejectRole);
        apply->setObjectName(QStringLiteral("applyLabelSettings"));
        back->setObjectName(QStringLiteral("backToLabelEdit"));
        confirm.setDefaultButton(back);
        confirm.setEscapeButton(back);
        confirm.exec();
        if(confirm.clickedButton()!=apply)return;
        UndoBatch batch(document->undoStack(),creating?Tr::tr("Add label"):Tr::tr("Size label and clear cover"));
        if(changeSettings)batch.push(std::make_unique<SetHarnessSettingsCommand>(model,settings));
        for(const auto &other:others)batch.push(std::make_unique<UpdateEntityCommand<LayoutAccessory>>(model,other,Tr::tr("Recalculate automatic label")));
        if(creating)batch.push(std::make_unique<AddEntityCommand<LayoutAccessory>>(model,edited,Placements{},Tr::tr("Add label")));
        else if(edited!=original)batch.push(std::make_unique<UpdateEntityCommand<LayoutAccessory>>(model,edited,Tr::tr("Size label and clear cover")));
        dialog.accept();
    });
    // Fit the initial dialog to the monitor rather than requiring the user to
    // make it larger. The scroll-area remains a fallback for constrained screens.
    const QRect room=(parent?parent->screen():dialog.screen())->availableGeometry();
    const int width=std::min(1020,room.width()-32);
    dialog.setMinimumWidth(std::min(600,width));
    dialog.resize(width,std::min(810,room.height()-42));
    dialog.move(room.center()-QPoint(dialog.width()/2,dialog.height()/2));
    return dialog.exec()==QDialog::Accepted;
}

void sizeLabelAndCover(Document *document,const QString &accessoryId,QWidget *parent)
{
    if(const auto *current=document->model()->find<LayoutAccessory>(accessoryId)){
        const auto original=*current;
        editLabelDraft(document,original,false,parent);
    }
}

QString addLabelAndCover(Document *document,const QString &segmentId,double offsetMm,QWidget *parent)
{
    LayoutAccessory draft;
    draft.id=newId();draft.kind=AccessoryKind::Label;draft.segmentId=segmentId;draft.offsetMm=offsetMm;
    return editLabelDraft(document,draft,true,parent)?draft.id:QString();
}
} // namespace tbh::app
