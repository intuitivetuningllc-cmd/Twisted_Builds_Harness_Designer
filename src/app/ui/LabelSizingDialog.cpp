// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/LabelSizingDialog.h"
#include "ui/LabelText.h"
#include "Document.h"
#include "calc/Protection.h"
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
        setMinimumSize(140,60);
        setMaximumHeight(74);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Preferred);
    }
    QSize sizeHint() const override { return QSize(260,68); }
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
    const auto stack=calc::evaluateProtection(segment,library,calc::bundleDiameter(h,library,usage.value(segment.id)),
                                              h.settings.sleevingDiameterMarginPercent);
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
        form->setContentsMargins(8,8,8,8);
        form->setVerticalSpacing(3);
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
    wording->setMinimumHeight(60);wording->setMaximumHeight(74);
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
    suggested->addWidget(suggestWidth,1);suggested->addWidget(new QLabel(Tr::tr("Text height (wrap direction)"),&dialog));suggested->addWidget(suggestHeight,1);
    lengthsForm->addRow(Tr::tr("Suggested text length"),suggested);
    auto *source=new QComboBox(&dialog);
    source->setAccessibleName(Tr::tr("Printed length source"));
    source->addItems({Tr::tr("Font suggestion"),Tr::tr("Measured / manual length")});
    const bool followsFont=existing.value(u"printedSource").toString()==u"font";
    const bool newUnsized=!originalState.printedMm&&!originalState.labelMm&&!originalState.coverMm;
    source->setCurrentIndex(followsFont||newUnsized?0:1);
    const auto savedManual=number(existing,u"manualLegendMm");
    const auto originalManual=savedManual?savedManual:(!followsFont?originalState.printedMm:std::nullopt);
    QString manualText=originalManual?precise(*originalManual,units,false):QString();
    auto *printed=new QLineEdit(originalState.printedMm?precise(*originalState.printedMm,units,false):QString(),&dialog);
    printed->setAccessibleName(Tr::tr("Printed text length"));
    auto *printedRow=new QHBoxLayout;
    printedRow->setSpacing(6);
    printedRow->addWidget(source,1);printedRow->addWidget(printed,1);printedRow->addWidget(new QLabel(unitsSymbol(units),&dialog));
    lengthsForm->addRow(Tr::tr("Printed length source"),printedRow);
    if(source->currentIndex()==1)printed->setText(manualText);
    auto *distance=field(lengthsForm,Tr::tr("Distance"),original.offsetMm);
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
        if(const auto *record=catalogPartByReference(library,id))
            return Tr::tr("%1 %2").arg(record->value(u"manufacturer").toString(),record->value(u"partNumber").toString());
        if(const auto *cover=library.sleeving(id))return cover->family+u' '+cover->sizeLabel;
        return id;
    };
    QString stockNumber=original.partNumber,stockRef=original.extra.value(u"catalogRef").toString();
    const auto stockIdentity=[&]{
        if(const auto *record=catalogPartByReference(library,stockRef);record&&record->value(u"partNumber").toString()==stockNumber)
            return record->value(u"manufacturer").toString()+u' '+stockNumber;
        return stockNumber.isEmpty()?Tr::tr("None (unassigned)"):Tr::tr("Current/custom: %1").arg(stockNumber);
    };
    auto *stockChoice=new QPushButton(stockIdentity(),&dialog);
    stockChoice->setAccessibleName(Tr::tr("Label Type"));
    stockChoice->setAutoDefault(false);
    stockChoice->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    lengthsForm->addRow(Tr::tr("Label Type"),stockChoice);
    auto *parts=new QComboBox(&dialog);parts->setAccessibleName(Tr::tr("Clear heat-shrink part"));
    parts->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    parts->setMinimumContentsLength(14);
    parts->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    const QString keep=Tr::tr("Keep existing — %1").arg(coverIdentity(original.coverSleevingId));
    parts->addItem(Tr::tr("None — no cover"),QString());
    if(!original.coverSleevingId.isEmpty())parts->addItem(keep,original.coverSleevingId);
    parts->setCurrentIndex(std::max(0,parts->findData(original.coverSleevingId)));
    auto *coverBrowse=new QPushButton(Tr::tr("Browse…"),&dialog);
    coverBrowse->setAutoDefault(false);coverBrowse->setAccessibleName(Tr::tr("Browse clear protection catalog"));
    auto *coverRow=new QHBoxLayout;coverRow->setSpacing(6);coverRow->addWidget(parts,1);coverRow->addWidget(coverBrowse);
    lengthsForm->addRow(Tr::tr("Protection layer"),coverRow);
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
    auto *finishedCover=resultLabel(Tr::tr("Finished cover length"));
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
    auto *build=field(fitForm,Tr::tr("Maximum radial label build including overlap"),number(existing,u"radialBuildMm"));
    auto *maximum=field(fitForm,Tr::tr("Measured maximum OD over label"),number(existing,u"measuredCoveredOdMm"));
    auto *minimum=field(fitForm,Tr::tr("Measured minimum OD at cover ends"),number(existing,u"measuredMinimumOdMm"));
    auto *clearance=field(fitForm,Tr::tr("Maximum OD tube must pass"),number(existing,u"clearanceMm"));
    const auto originalTemperature=number(existing,u"temperatureC");
    const QString temperatureText=originalTemperature?QLocale().toString(*originalTemperature,'g',12):QString();
    auto *temperature=new QLineEdit(temperatureText,&dialog);
    temperature->setAccessibleName(Tr::tr("Expected service temperature"));
    fitForm->addRow(Tr::tr("Expected service temperature (°C)"),temperature);
    auto *fitSummary=new QLabel(&dialog);fitSummary->setAccessibleName(Tr::tr("Cover fit and cut details"));fitSummary->setWordWrap(true);fitForm->addRow(fitSummary);
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);
    outer->addWidget(buttons);
    QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);

    const auto defaults=[&]{return calc::LabelSizingFactors{projectLabel->value(),projectCover->value()};};
    const auto state=[&]{
        auto s=originalState;
        s.printedMm=source->currentIndex()==0
            ? (suggestion.usable?std::optional(suggestion.sizeMm.width()):std::nullopt) : manualValue();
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
            std::pair{minimum,QStringView(u"measuredMinimumOdMm")},std::pair{clearance,QStringView(u"clearanceMm")}}){
            if(edit->text().trimmed().isEmpty()){info.remove(key);continue;}
            const auto v=valueOf(edit,number(existing,key));
            if(!v||*v<0||(*v==0&&key!=u"radialBuildMm")){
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
        a.extra[u"labelSizing"]=info;
        fitError.clear();return true;
    };
    const auto fit=[&](const QJsonObject &record,const LayoutAccessory &a){
        const auto info=a.extra.value(u"labelSizing").toObject();
        return calc::clearCoverFit(record,calc::labelUnderlay(a,stack),number(info,u"clearanceMm"),number(info,u"temperatureC"),h.settings.sleevingDiameterMarginPercent);
    };
    const auto selectedFitText=[&](const LayoutAccessory &a){
        if(a.coverSleevingId.isEmpty())return Tr::tr("No cover selected; no cover fit check applies.");
        if(const auto *record=catalogPartByReference(library,a.coverSleevingId)){
            const auto reason=fit(*record,a);
            return reason.isEmpty()?Tr::tr("Documented checks pass; verify installation independently."):reason;
        }
        return Tr::tr("Unknown — selected cover has no exact professional record.");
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
        calculated=calc::calculateLabelSizing(s,defaults(),&error,&failure);
        if(failure==calc::LabelSizingFailure::TextExceedsLabel&&s.printedMm&&s.labelMm){
            QString required=precise(*s.printedMm,units),available=precise(*s.labelMm,units);
            if(required==available){required=precise(*s.printedMm,units,true,17);available=precise(*s.labelMm,units,true,17);}
            error=Tr::tr("TEXT IS LONGER THAN THE FIXED LABEL LENGTH")+u'\n'+error+
                Tr::tr("\nRequired text length: %1; available fixed label length: %2 (along the harness).").arg(required,available);
        }
        const auto show=[&](QLabel *label,double value){label->setText(calculated?shownLength(value,units):QStringLiteral("—"));};
        show(finishedLabel,calculated?calculated->labelMm:0);show(finishedCover,calculated?calculated->coverMm:0);
        show(labelEnd,calculated?calculated->labelEndMm:0);show(coverEnd,calculated?calculated->coverEndMm:0);
        const auto offset=valueOf(distance,original.offsetMm);
        const bool coverSelected=!parts->currentData().toString().isEmpty();
        if(calculated&&!coverSelected){
            finishedCover->setText(finishedCover->text()+Tr::tr(" (suggested)"));
            coverEnd->setToolTip(Tr::tr("Suggested overhang only. No protective material is installed."));
        }else coverEnd->setToolTip(QString());
        const bool branchFits=calculated&&offset&&calc::labelSizingFitsBranch(*calculated,*offset,segment.lengthMm,coverSelected);
        if(calculated&&!branchFits){
            if(!offset||*offset<0||*offset>segment.lengthMm)error=Tr::tr("INVALID DISTANCE — enter a distance from 0 to %1.").arg(precise(segment.lengthMm,units));
            else{
                const bool labelOnlyFits=calc::labelSizingFitsBranch(*calculated,*offset,segment.lengthMm,false);
                const bool coverFailure=coverSelected&&labelOnlyFits;
                const double occupied=coverFailure?calculated->coverMm:calculated->labelMm;
                error=(coverFailure?Tr::tr("CLEAR COVER EXTENDS PAST THE END OF THIS BRANCH"):Tr::tr("LABEL EXTENDS PAST THE END OF THIS BRANCH"))+
                    Tr::tr("\nRequired length %1; available centered length %2. Change Distance or shorten the finished length.")
                    .arg(precise(occupied,units),precise(2*std::min(*offset,segment.lengthMm-*offset),units));
            }
        }
        const auto *stock=catalogPartByReference(library,stockRef);
        QString stockText=Tr::tr("Desired length is not a change to physical stock. ");
        QString stockFailure;
        stockIssues.clear();
        if(stock&&stock->value(u"partNumber").toString()==stockNumber&&stock->value(u"category").toString()==u"labels-markers"){
            stockText+=Tr::tr("Stock %1 %2. ").arg(stock->value(u"manufacturer").toString(),stockNumber);
            if(const auto n=number(*stock,u"lengthMm"))stockText+=Tr::tr("Stored overall/segment length %1 (not printable capacity). ").arg(precise(*n,units));
            const QString evidence=stock->value(u"verification").toString();
            const bool documented=evidence==u"source-backed"||evidence==u"reviewed";
            if(const auto n=number(*stock,u"printableLengthMm");documented&&n&&*n>0){
                stockText+=Tr::tr("Documented printable length %1. ").arg(precise(*n,units));
                if(s.printedMm&&*s.printedMm>*n){
                    stockIssues<<Tr::tr("Printed text exceeds documented printable length %1.").arg(precise(*n,units));
                    stockFailure=Tr::tr("TEXT EXCEEDS THIS LABEL'S PRINTABLE LENGTH\nRequired %1; available %2. Change stock, text or font.").arg(precise(*s.printedMm,units),precise(*n,units));
                }
                if(suggestion.usable&&suggestion.sizeMm.width()>*n){
                    stockIssues<<Tr::tr("Font estimate exceeds printable length %1.").arg(precise(*n,units));
                    if(stockFailure.isEmpty())stockFailure=Tr::tr("FONT ESTIMATE EXCEEDS THIS LABEL'S PRINTABLE LENGTH\nEstimated %1; available %2. Review stock, text or font.").arg(precise(suggestion.sizeMm.width(),units),precise(*n,units));
                }
            }else stockIssues<<Tr::tr("Printable capacity unknown; verify stock.");
            if(const auto n=number(*stock,u"printableWidthMm");documented&&n&&*n>0){
                stockText+=Tr::tr("Documented printable width %1 (wrap direction). ").arg(precise(*n,units));
                if(suggestion.usable&&suggestion.sizeMm.height()>*n){
                    stockIssues<<Tr::tr("Estimated text block height %1 exceeds documented printable width %2 of %3.").arg(precise(suggestion.sizeMm.height(),units),precise(*n,units),stockNumber);
                    stockFailure=Tr::tr("TEXT HEIGHT EXCEEDS THIS LABEL'S PRINTABLE WIDTH\nEstimated height %1; available %2. Change stock, text or font.").arg(precise(suggestion.sizeMm.height(),units),precise(*n,units));
                }
            }else stockIssues<<Tr::tr("Printable wrap-direction capacity unknown.");
        }else stockIssues<<Tr::tr("Exact stock or printable capacity unknown.");
        if(!stockIssues.isEmpty())stockText+=stockIssues.join(u' ')+u' ';
        stockText+=Tr::tr("Wrap fit cannot yet be checked. Axial fit does not establish wrap circumference, overlap or printer fit.");
        stockInfo->setText(stockText);
        LayoutAccessory a=original;
        a.text=text;
        a.offsetMm=offset.value_or(original.offsetMm);
        assignStock(a);
        a.coverSleevingId=parts->currentData().toString();
        if(calculated)calc::storeLabelSizing(a,s,*calculated);
        const bool fitValid=fitDraft(a);
        std::vector<const QJsonObject *> options;
        for(const auto &record:library.catalogParts) if(record.value(u"type").toString()==u"shrink-tubing"&&record.value(u"optical").toString()==u"clear"&&library.sleeving(catalogReference(record))) options.push_back(&record);
        const auto selected=parts->currentData().toString();
        const auto fitted=[&](const QJsonObject &record){
            if(!calculated||!fitValid)return Tr::tr("Unknown — enter sizing and fit inputs");
            auto candidate=a;candidate.coverSleevingId=catalogReference(record);candidate.coverLengthMm=calculated->coverMm;
            return fit(record,candidate);
        };
        std::stable_sort(options.begin(),options.end(),[&](const auto *lhs,const auto *rhs){
            const bool l=fitted(*lhs).isEmpty(),r=fitted(*rhs).isEmpty();
            return l!=r?l:lhs->value(u"expandedMm").toDouble()<rhs->value(u"expandedMm").toDouble();
        });
        {
            const QSignalBlocker blocker(parts);
            parts->clear();parts->addItem(Tr::tr("None — no cover"),QString());
            if(!original.coverSleevingId.isEmpty()){
                parts->addItem(keep,original.coverSleevingId);
                parts->setItemData(parts->count()-1,keep,Qt::ToolTipRole);
            }
            for(const auto *record:options){
                const auto ref=catalogReference(*record);
                if(ref==original.coverSleevingId)continue;
                const auto reason=fitted(*record);
                const QString identity=coverIdentity(ref);
                parts->addItem(Tr::tr("%1 — %2").arg(identity,reason.isEmpty()?Tr::tr("checks pass"):Tr::tr("review fit")),ref);
                parts->setItemData(parts->count()-1,Tr::tr("%1 (%2) — %3").arg(identity,record->value(u"family").toString(),
                    reason.isEmpty()?Tr::tr("Documented checks pass"):reason),Qt::ToolTipRole);
            }
            parts->setCurrentIndex(std::max(0,parts->findData(selected)));
        }
        a.coverSleevingId=parts->currentData().toString();
        QString detail,fitText;
        if(!fitValid)fitText=fitError;
        else if(!calculated&&!a.coverSleevingId.isEmpty())fitText=Tr::tr("Unknown — enter valid lengths.");
        else fitText=selectedFitText(a);
        parts->setToolTip(coverIdentity(a.coverSleevingId)+QStringLiteral(" — ")+fitText);
        fitBadge->setText(Tr::tr("Cover: %1\nFit: %2 (see Fit details).").arg(coverIdentity(a.coverSleevingId),fitText));
        if(error.isEmpty()&&!fitValid)error=fitError;
        if(error.isEmpty()&&!stockFailure.isEmpty())error=stockFailure;
        if(error.isEmpty()&&coverSelected&&fitValid&&calculated){
            if(const auto *record=catalogPartByReference(library,a.coverSleevingId)){
                const auto reason=fit(*record,a);
                const auto unknown=QCoreApplication::translate("tbh::calc::Protection","Unknown:");
                const auto undocumented=QCoreApplication::translate("tbh::calc::Protection","Not documented as clear tubing");
                if(!reason.isEmpty()&&!reason.startsWith(unknown)&&reason!=undocumented){
                    const auto local=calc::labelUnderlay(a,stack);
                    const auto info=a.extra.value(u"labelSizing").toObject();
                    QString dimensions;
                    if(reason==QCoreApplication::translate("tbh::calc::Protection","Expanded ID too small")){
                        const double required=std::max(local.maximumMm.value_or(0)*(1+h.settings.sleevingDiameterMarginPercent/100),number(info,u"clearanceMm").value_or(0));
                        dimensions=Tr::tr("Required expanded ID %1; documented %2. ").arg(precise(required,units),precise(record->value(u"expandedMm").toDouble(),units));
                    }else if(reason==QCoreApplication::translate("tbh::calc::Protection","Recovered ID too large for reliable grip")&&local.minimumMm){
                        dimensions=Tr::tr("Recovered ID %1; minimum local OD %2. ").arg(precise(record->value(u"recoveredMm").toDouble(),units),precise(*local.minimumMm,units));
                    }else if(reason==QCoreApplication::translate("tbh::calc::Protection","Outside documented application diameter range")){
                        dimensions=Tr::tr("Local OD %1 to %2; documented bounds %3 to %4. ")
                            .arg(local.minimumMm?precise(*local.minimumMm,units):Tr::tr("unknown"),local.maximumMm?precise(*local.maximumMm,units):Tr::tr("unknown"),
                                 number(*record,u"applicationMinMm")?precise(*number(*record,u"applicationMinMm"),units):Tr::tr("unknown"),
                                 number(*record,u"applicationMaxMm")?precise(*number(*record,u"applicationMaxMm"),units):Tr::tr("unknown"));
                    }
                    error=reason.toUpper()+u'\n'+dimensions+Tr::tr("Review measurements in Fit details or choose another cover.");
                }
            }
        }
        validation->setText(error.isEmpty()?(coverSelected
            ?Tr::tr("Centered finished lengths fit within the branch. Review stock/cover capacity and unknown wrap fit in Fit details.")
            :Tr::tr("Centered finished label fits within the branch. None selected: cover length is suggested only. Review stock and unknown wrap fit in Fit details.")):error);
        detail=fitText;
        if(calculated){
            const auto local=calc::labelUnderlay(a,stack);
            detail+=Tr::tr("\nLocal OD %1 to %2.").arg(local.minimumMm?precise(*local.minimumMm,units):Tr::tr("unknown"),local.maximumMm?precise(*local.maximumMm,units):Tr::tr("unknown"));
            if(!a.coverSleevingId.isEmpty()){
                detail+=Tr::tr(" Finished cover %1; cut before waste %2.").arg(precise(calculated->coverMm,units),precise(calc::labelCoverCutLength(a,library),units));
                const auto *sleeving=library.sleeving(a.coverSleevingId);
                if(!sleeving||!sleeving->extra.value(u"axialChange").isDouble())detail+=Tr::tr(" Axial change is not documented; cut currently equals installed length.");
                else detail+=Tr::tr(" Includes documented axial change.");
            }
        }
        if(const auto *record=catalogPartByReference(library,a.coverSleevingId)){
            const auto dim=[&](QStringView key){return number(*record,key)?precise(*number(*record,key),units):Tr::tr("unknown");};
            detail+=Tr::tr("\nExpanded ID %1; recovered ID %2. Material %3; adhesive %4; verification %5.").arg(dim(u"expandedMm"),dim(u"recoveredMm"),record->value(u"material").toString(),record->value(u"adhesive").toString(Tr::tr("unknown")),record->value(u"verification").toString());
        }
        if(options.empty())detail+=Tr::tr("\nNo documented clear tubing choices; existing cover retained.");
        fitSummary->setText(detail);
        buttons->button(QDialogButtonBox::Ok)->setEnabled(branchFits&&fitValid);
        updating=false;
    };
    QObject::connect(wording,&QPlainTextEdit::textChanged,&dialog,refresh);
    QObject::connect(fontFamily,&QComboBox::currentIndexChanged,&dialog,refresh);
    QObject::connect(fontPoints,&QDoubleSpinBox::valueChanged,&dialog,refresh);
    QObject::connect(source,&QComboBox::currentIndexChanged,&dialog,[&]{
        if(source->currentIndex()==1&&manualText.isEmpty()&&originalState.printedMm)
            manualText=precise(*originalState.printedMm,units,false);
        refresh();
    });
    QObject::connect(printed,&QLineEdit::textChanged,&dialog,[&]{
        if(source->currentIndex()==1)manualText=printed->text();
        refresh();
    });
    for(auto *edit:{manualLabel,manualCover,distance,build,maximum,minimum,clearance,temperature})QObject::connect(edit,&QLineEdit::textChanged,&dialog,refresh);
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
    QObject::connect(parts,&QComboBox::currentIndexChanged,&dialog,refresh);
    QObject::connect(stockChoice,&QPushButton::clicked,&dialog,[&]{
        std::vector<CatalogChoice> choices{{QStringLiteral("@none"),Tr::tr("None (unassigned)"),QJsonObject{{QStringLiteral("partNumber"),Tr::tr("None")}}}};
        QString initial=stockNumber.isEmpty()?QStringLiteral("@none"):stockRef;
        for(const auto *record:catalogAccessoryParts(library,AccessoryKind::Label))
            choices.push_back({catalogReference(*record),catalogChoiceLabel(*record),*record});
        if(!stockNumber.isEmpty()&&std::none_of(choices.begin(),choices.end(),[&](const auto &choice){return choice.id==initial;})){
            initial=QStringLiteral("@current");
            choices.push_back({initial,stockIdentity(),QJsonObject{{QStringLiteral("partNumber"),stockNumber}}});
        }
        const auto chosen=chooseCatalogPart(&dialog,Tr::tr("Choose Label Type"),Tr::tr("Choose exact label stock; sizing remains a separate check."),
            Tr::tr("Label stock choices"),Tr::tr("Label stock documentation"),std::move(choices),initial,
            [](const CatalogChoice &choice){return catalogChoiceLabel(choice.record).toHtmlEscaped()+catalogSourceLinks(choice.record);});
        if(!chosen||*chosen==QStringLiteral("@current"))return;
        if(*chosen==QStringLiteral("@none")){stockNumber.clear();stockRef.clear();}
        else if(const auto *record=catalogPartByReference(library,*chosen)){stockRef=*chosen;stockNumber=record->value(u"partNumber").toString();}
        stockChoice->setText(stockIdentity());stockChoice->setToolTip(stockIdentity());refresh();
    });
    QObject::connect(coverBrowse,&QPushButton::clicked,&dialog,[&]{
        std::vector<CatalogChoice> choices{{QStringLiteral("@none"),Tr::tr("None — no cover"),QJsonObject{{QStringLiteral("partNumber"),Tr::tr("None")}}}};
        const auto initial=parts->currentData().toString();
        for(int i=0;i<parts->count();++i){
            const auto id=parts->itemData(i).toString();if(id.isEmpty())continue;
            const auto *record=catalogPartByReference(library,id);
            choices.push_back({id,parts->itemText(i),record?*record:QJsonObject{{QStringLiteral("partNumber"),coverIdentity(id)}}});
        }
        const auto chosen=chooseCatalogPart(&dialog,Tr::tr("Choose protection layer"),Tr::tr("Choose clear heat-shrink or None; review fit separately."),
            Tr::tr("Clear protection choices"),Tr::tr("Clear protection documentation"),std::move(choices),initial.isEmpty()?QStringLiteral("@none"):initial,
            [](const CatalogChoice &choice){return choice.label.toHtmlEscaped()+catalogSourceLinks(choice.record);});
        if(chosen)parts->setCurrentIndex(parts->findData(*chosen==QStringLiteral("@none")?QString():*chosen));
    });
    refresh();
    QObject::connect(buttons,&QDialogButtonBox::accepted,&dialog,[&]{
        const auto s=state();const auto factors=defaults();
        const auto lengths=calc::calculateLabelSizing(s,factors);
        const auto offset=valueOf(distance,original.offsetMm);
        if(!lengths||!offset||!calc::labelSizingFitsBranch(*lengths,*offset,segment.lengthMm,!parts->currentData().toString().isEmpty()))return;
        LayoutAccessory edited=original;
        edited.text=wording->labelText();
        edited.offsetMm=*offset;
        assignStock(edited);
        edited.coverSleevingId=parts->currentData().toString();
        calc::storeLabelSizing(edited,s,*lengths);
        if(!fitDraft(edited))return;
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
        const bool changeDefaults=factors!=originalDefaults;
        std::vector<LayoutAccessory> others;
        if(changeDefaults)for(const auto &other:model->harness().accessories){
            if(other.kind!=AccessoryKind::Label||other.id==original.id)continue;
            const auto info=other.extra.value(u"labelSizing").toObject();
            const auto otherState=calc::labelSizingState(other);
            const bool labelDepends=info.value(u"labelMode").toString()==u"automatic"&&!otherState.labelFactor&&factors.label!=originalDefaults.label;
            const bool coverDepends=info.value(u"coverMode").toString()==u"automatic"&&(labelDepends||(!otherState.coverFactor&&factors.cover!=originalDefaults.cover));
            if(!labelDepends&&!coverDepends)continue;
            QString why;
            const auto next=calc::calculateLabelSizing(otherState,factors,&why);
            const auto *otherBranch=model->find<LayoutSegment>(other.segmentId);
            if(!next||!otherBranch||!calc::labelSizingFitsBranch(*next,other.offsetMm,otherBranch->lengthMm,!other.coverSleevingId.isEmpty())
                ||(info.value(u"legendText").isString()&&info.value(u"legendText").toString()!=other.text)){
                QMessageBox::warning(&dialog,Tr::tr("Review project defaults"),Tr::tr("Cannot apply new defaults: label %1 needs review of its measurement, manual lengths or branch clearance. %2").arg(other.text,why));
                return;
            }
            LayoutAccessory update=other;auto saved=info;
            if(labelDepends)saved[u"labelMm"]=next->labelMm;
            if(coverDepends){saved[u"coverMm"]=next->coverMm;if(!update.coverSleevingId.isEmpty())update.coverLengthMm=next->coverMm;}
            update.extra[u"labelSizing"]=saved;
            if(update!=other)others.push_back(std::move(update));
        }
        QString confirmation=Tr::tr("Apply the draft text/font, finished lengths, distance and selected materials to this project.");
        confirmation+=Tr::tr("\n\nLabel stock: %1").arg(stockIdentity());
        confirmation+=Tr::tr("\n\nCover: %1\nCover fit: %2").arg(coverIdentity(edited.coverSleevingId),selectedFitText(edited));
        if(!stockIssues.isEmpty())confirmation+=Tr::tr("\n\nStock review: %1").arg(stockIssues.join(u' '));
        if(staleBasis)
            confirmation+=Tr::tr("\n\nThe saved measurement basis differs. Confirm the reviewed text, font and effective lettering length.");
        if(source->currentIndex()==0 && fontFamily->currentData().toString().compare(suggestion.resolvedFamily,Qt::CaseInsensitive)!=0)
            confirmation+=Tr::tr("\nThe requested font resolves to %1; confirm using this substitute estimate.").arg(suggestion.resolvedFamily);
        if(changeDefaults)confirmation+=Tr::tr("\n\nUpdate project defaults and recalculate %1 other explicitly automatic label(s)? Manual and legacy lengths are retained.").arg(others.size());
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
        if(changeDefaults)batch.push(std::make_unique<SetHarnessSettingsCommand>(model,calc::withLabelSizingDefaults(model->harness().settings,factors)));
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
    dialog.resize(width,std::min(690,room.height()-50));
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
