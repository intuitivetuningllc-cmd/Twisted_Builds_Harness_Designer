// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/ProtectionDialog.h"
#include "ui/CatalogPicker.h"

#include "Document.h"
#include "calc/Protection.h"
#include "calc/WireLength.h"
#include "commands/EntityCommands.h"
#include "model/Library.h"
#include "model/Queries.h"
#include "ui/Format.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QStringList>
#include <QTableWidget>
#include <QTextBrowser>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace tbh::app {
namespace {

class Tr
{
    Q_DECLARE_TR_FUNCTIONS(tbh::app::ProtectionDialog)
};

QString partLabel(const Library &library, const QString &id)
{
    if (const auto *part = library.sleeving(id))
        return Tr::tr("%1 — %2").arg(part->family, part->sizeLabel);
    if (const auto *tape = calc::tapeRecord(library, id))
        return Tr::tr("Tape/wrap: %1 %2 — %3").arg(tape->value(u"manufacturer").toString(),
            tape->value(u"family").toString(), tape->value(u"partNumber").toString());
    return id.isEmpty() ? Tr::tr("Unassigned") : Tr::tr("Missing %1").arg(id);
}

QString fitLabel(calc::SleevingFit fit)
{
    switch (fit) {
    case calc::SleevingFit::Fits: return Tr::tr("Fits");
    case calc::SleevingFit::TooSmall: return Tr::tr("Too small");
    case calc::SleevingFit::ShrinkTooLoose: return Tr::tr("Recovered ID too large");
    case calc::SleevingFit::BelowApplicationRange: return Tr::tr("Below application range");
    case calc::SleevingFit::Unknown: return Tr::tr("Fit unknown");
    }
    return {};
}

QString sizingLabel(ProtectionSizing mode, bool branchLocked)
{
    if (branchLocked)
        return Tr::tr("Branch locked");
    switch (mode) {
    case ProtectionSizing::Automatic: return Tr::tr("Automatic");
    case ProtectionSizing::Manual: return Tr::tr("Manual");
    case ProtectionSizing::Locked: return withDiagnostic(DiagnosticCode::LockedProtection, Tr::tr("Locked"));
    }
    return {};
}

QString diameter(std::optional<double> value, Units units)
{
    return value ? formatLength(*value, units) : Tr::tr("Unknown");
}

QString coverage(const calc::ProtectionInterval &interval, Units units)
{
    return Tr::tr("%1 to %2 from A").arg(formatLength(interval.startMm, units), formatLength(interval.endMm, units));
}

void captureLock(ProtectionLayer &layer, const calc::ProtectionLayerFit &fit)
{
    layer.hasLockBaseline = true;
    layer.lockedUnderlayMm = fit.maximumUnderlayMm;
    layer.lockedMinimumUnderlayMm = fit.minimumUnderlayMm;
    layer.lockedFit = int(fit.fit);
}

void forgetLock(ProtectionLayer &layer)
{
    layer.hasLockBaseline = false;
    layer.lockedUnderlayMm.reset();
    layer.lockedMinimumUnderlayMm.reset();
    layer.lockedFit = -1;
}

QString evidence(const Library &library, const QString &id)
{
    const auto *part = library.sleeving(id);
    const QString ref = part ? part->extra.value(u"catalogRef").toString() : id;
    const auto record = std::find_if(library.catalogParts.begin(), library.catalogParts.end(),
                                     [&](const QJsonObject &p) { return catalogReference(p) == ref; });
    if (record == library.catalogParts.end())
        return Tr::tr("Manufacturer material, temperature rating and measured thermal protection are unavailable.");
    const auto field = [&](QStringView key) {
        const auto value = record->value(key);
        return value.isDouble() ? QLocale().toString(value.toDouble(), 'g', 7) : value.toString();
    };
    const auto validLink = [](const QUrl &url) {
        return url.isValid() && !url.host().isEmpty() && (url.scheme() == u"https" || url.scheme() == u"http");
    };
    const auto link = [&](const QUrl &url, const QString &label) {
        return validLink(url) ? QStringLiteral("<a href=\"%1\">%2</a>")
            .arg(url.toString(QUrl::FullyEncoded).toHtmlEscaped(), label.toHtmlEscaped()) : QString();
    };
    const auto sources = record->value(u"sources").toArray();
    const auto sourceUrl = [&](const QJsonObject &item) {
        const QUrl current(item.value(u"currentUrl").toString());
        return validLink(current) ? current : QUrl(item.value(u"url").toString());
    };
    QString html;
    for (const auto &source : sources) {
        const QJsonObject item = source.toObject();
        const QString title = item.value(u"title").toString();
        const QString anchor = link(sourceUrl(item), title.isEmpty() ? Tr::tr("Manufacturer documentation") : title);
        if (!anchor.isEmpty())
            html += QStringLiteral("<p>%1 %2</p>").arg(anchor, item.value(u"revision").toString().toHtmlEscaped());
    }
    if (html.isEmpty()) {
        for (const auto &key : {QStringView(u"datasheetUrl"), QStringView(u"productUrl")}) {
            const QString anchor = link(QUrl(field(key)), Tr::tr("Manufacturer documentation"));
            if (!anchor.isEmpty())
                html += QStringLiteral("<p>%1</p>").arg(anchor);
        }
    }
    const QString unknown = Tr::tr("Unknown");
    const QString low = field(u"serviceMinC");
    const QString high = field(u"serviceMaxC");
    const QString thermal = low.isEmpty() && high.isEmpty() ? unknown
        : Tr::tr("%1 to %2 °C (%3)").arg(low.isEmpty() ? unknown : low, high.isEmpty() ? unknown : high,
                                         field(u"temperatureQualifier").isEmpty() ? Tr::tr("qualification unavailable")
                                                                                  : field(u"temperatureQualifier"));
    QString reduction;
    for (const auto &value : record->value(u"thermalTests").toArray()) {
        const QJsonObject test = value.toObject();
        if (!test.value(u"deltaC").isDouble())
            continue;
        const QString result = Tr::tr("%1 °C reduction").arg(QLocale().toString(test.value(u"deltaC").toDouble()));
        const QString source = test.value(u"sourceC").isDouble()
            ? Tr::tr("source %1 °C").arg(QLocale().toString(test.value(u"sourceC").toDouble())) : QString();
        QStringList conditions{result};
        for (const auto &condition : {source, test.value(u"method").toString(), test.value(u"qualifier").toString(),
                                      test.value(u"sample").toString(), test.value(u"notes").toString()}) {
            if (!condition.isEmpty())
                conditions << condition;
        }
        const int sourceIndex = test.value(u"sourceIndex").toInt(-1);
        const QString reference = sourceIndex >= 0 && sourceIndex < sources.size()
            ? link(sourceUrl(sources[sourceIndex].toObject()), Tr::tr("Test source")) : QString();
        reduction += QStringLiteral("<li>%1 %2</li>").arg(conditions.join(QStringLiteral(" · ")).toHtmlEscaped(), reference);
    }
    const QString material = field(u"material");
    html += QStringLiteral("<p>%1</p><table cellspacing=\"8\"><tr><th>%2</th><th>%3</th></tr><tr><td>%4</td><td>%5</td></tr></table>")
        .arg(Tr::tr("Material: %1").arg(material.isEmpty() ? unknown : material).toHtmlEscaped(),
             Tr::tr("Material temperature rating / resistance").toHtmlEscaped(),
             Tr::tr("Measured thermal protection").toHtmlEscaped(), thermal.toHtmlEscaped(),
             reduction.isEmpty() ? Tr::tr("Data unavailable").toHtmlEscaped() : QStringLiteral("<ul>%1</ul>").arg(reduction));
    return html;
}

bool editLayer(ProtectionLayer &layer, const LayoutSegment &segment, const Library &library,
               Units units, const QStringList &endpoints, QWidget *parent, bool coverageOnly = false, bool tapeOnly = false)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(coverageOnly ? Tr::tr("Edit Installed Coverage and Cut Length") : Tr::tr("Protection Layer"));
    auto *outer = new QVBoxLayout(&dialog);
    auto *scroll = new QScrollArea(&dialog);
    scroll->setWidgetResizable(true);
    auto *fields = new QWidget(scroll);
    auto *form = new QFormLayout(fields);
    scroll->setWidget(fields);
    outer->addWidget(scroll,1);
    auto *parts = new CatalogPicker(Tr::tr("Protection library part"), fields);
    std::vector<CatalogChoice> choices;
    auto sorted = library.sleevings;
    std::sort(sorted.begin(), sorted.end(), [&](const Sleeving &a, const Sleeving &b) {
        return partLabel(library, a.id).localeAwareCompare(partLabel(library, b.id)) < 0;
    });
    if (!tapeOnly)
        for (const Sleeving &part : sorted) {
            const auto *record=catalogPartByReference(library,part.extra.value(u"catalogRef").toString());
            const auto label=partLabel(library,part.id);
            // Native entries remain searchable by their own name/size/ID;
            // the synthetic search fields are never persisted as catalog data.
            QJsonObject search=record?*record:QJsonObject{{QStringLiteral("partNumber"),part.id},
                {QStringLiteral("family"),part.family},{QStringLiteral("description"),label}};
            choices.push_back({part.id,label,std::move(search)});
        }
    for (const auto *record : catalogTapeParts(library)) {
        const auto ref = catalogReference(*record);
        choices.push_back({ref,partLabel(library, ref),*record});
    }
    if (!layer.sleevingId.isEmpty() && std::none_of(choices.begin(),choices.end(),[&](const auto &c){return c.id==layer.sleevingId;}))
        choices.push_back({layer.sleevingId,partLabel(library, layer.sleevingId),
            QJsonObject{{QStringLiteral("partNumber"),layer.sleevingId},{QStringLiteral("description"),partLabel(library,layer.sleevingId)}}});
    parts->setChoices(std::move(choices),layer.sleevingId);
    form->addRow(Tr::tr("&Library part"), parts);
    auto *full = new QCheckBox(Tr::tr("Cover the whole branch"), &dialog);
    full->setChecked(!layer.lengthMm);
    form->addRow(full);
    auto *origin = new QComboBox(&dialog);
    origin->addItems({Tr::tr("A — %1").arg(endpoints[0]), Tr::tr("B — %1").arg(endpoints[1])});
    origin->setCurrentIndex(layer.fromNodeB ? 1 : 0);
    form->addRow(Tr::tr("&Measure from"), origin);
    const auto lengthField = [&](const QString &label, std::optional<double> initial) {
        auto *edit = new QLineEdit(initial ? formatLength(*initial, units, false) : QString(), &dialog);
        edit->setAccessibleName(label);
        form->addRow(Tr::tr("%1 (%2)").arg(label, unitsSymbol(units)), edit);
        return edit;
    };
    auto *offset = lengthField(Tr::tr("Start offset"), layer.offsetMm);
    auto *length = lengthField(Tr::tr("Installed coverage length"), layer.lengthMm);
    auto *calculated = new QLabel(&dialog);
    form->addRow(Tr::tr("Calculated cut length"), calculated);
    auto *overrideLength = lengthField(Tr::tr("Manual cut length before waste"), layer.cutLengthOverrideMm);
    overrideLength->setPlaceholderText(Tr::tr("Use calculated length"));
    auto *cutReason = new QLineEdit(layer.cutLengthReason, &dialog);
    cutReason->setAccessibleName(Tr::tr("Reason for manual cut length"));
    form->addRow(Tr::tr("Reason for manual cut length"), cutReason);
    auto *inside=new QCheckBox(Tr::tr("Install below primary sleeve"),&dialog);
    inside->setChecked(calc::belowPrimarySleeve(layer));form->addRow(inside);
    auto *measure = lengthField(Tr::tr("Measured maximum underlying OD"), layer.measuredUnderlayMm);
    auto *overlap = new QDoubleSpinBox(&dialog);
    overlap->setRange(0, 99.99);
    overlap->setSuffix(QStringLiteral(" %"));
    overlap->setValue(layer.tapeOverlapPercent.value_or(50));
    form->addRow(Tr::tr("Tape overlap (confirm installation method)"), overlap);
    auto *startTurns = new QDoubleSpinBox(&dialog);
    auto *endTurns = new QDoubleSpinBox(&dialog);
    for (auto *turns : {startTurns, endTurns}) turns->setRange(0, 100);
    startTurns->setValue(layer.tapeStartTurns);
    endTurns->setValue(layer.tapeEndTurns);
    form->addRow(Tr::tr("Extra turns at measured-from end"), startTurns);
    form->addRow(Tr::tr("Extra turns at opposite end"), endTurns);
    auto *direction = new QComboBox(&dialog);
    direction->addItems({Tr::tr("Clockwise"), Tr::tr("Counterclockwise")});
    direction->setCurrentIndex(layer.tapeClockwise ? 0 : 1);
    form->addRow(Tr::tr("Wrap viewed from measured-from end"), direction);
    auto *waste = new QDoubleSpinBox(&dialog);
    waste->setRange(-1, 1000);
    waste->setSpecialValueText(Tr::tr("Project waste"));
    waste->setSuffix(QStringLiteral(" %"));
    waste->setValue(layer.tapeWastePercent.value_or(-1));
    form->addRow(Tr::tr("Tape waste override"), waste);
    auto *install = lengthField(Tr::tr("Minimum ID needed on installation path"), layer.installationClearanceMm);
    auto *mode = new QComboBox(&dialog);
    mode->addItems({Tr::tr("Automatic — ask before applying a recommendation"), Tr::tr("Manual — keep this part")});
    mode->setCurrentIndex(layer.sizing == ProtectionSizing::Manual ? 1 : 0);
    form->addRow(Tr::tr("&Sizing"), mode);
    auto *visible = new QCheckBox(Tr::tr("Show on drawing"), &dialog);
    visible->setChecked(layer.visible);
    form->addRow(visible);
    auto *notes = new QLineEdit(layer.notes, &dialog);
    form->addRow(Tr::tr("&Notes"), notes);
    auto *details = new QTextBrowser(&dialog);
    details->setOpenExternalLinks(true);
    details->setMinimumHeight(105);
    form->addRow(details);
    const auto isTape = [&] {
        return calc::tapeRecord(library, parts->chosenId()) ||
            (layer.tapeOverlapPercent && parts->chosenId() == layer.sleevingId);
    };
    const auto refreshDetails = [&] {
        details->setHtml(evidence(library, parts->chosenId()));
        for (auto *field : {overlap, startTurns, endTurns}) form->setRowVisible(field, !coverageOnly && isTape());
        form->setRowVisible(direction, !coverageOnly && isTape());
        form->setRowVisible(waste, !coverageOnly && isTape());
    };
    QObject::connect(parts, &CatalogPicker::choiceChanged, &dialog, refreshDetails);
    if (coverageOnly) {
        for (QWidget *field : std::initializer_list<QWidget *>{parts, inside, measure, install, mode, visible, notes, details})
            form->setRowVisible(field, false);
    }
    const auto number = [units](QLineEdit *field, std::optional<double> original) {
        if (!field->isModified())
            return original;
        return field->text().trimmed().isEmpty() ? std::nullopt : parseLength(field->text(), units);
    };
    const auto showCut = [&] {
        const auto installed = full->isChecked() ? std::optional(segment.lengthMm) : number(length, layer.lengthMm);
        if (!installed || *installed <= 0) {
            calculated->setText(Tr::tr("Enter the installed length."));
            return;
        }
        const auto *part = library.sleeving(parts->chosenId());
        if (isTape()) {
            calculated->setText(Tr::tr("Calculated from local branch diameters in Layer Manager after saving this edit."));
            return;
        }
        const double automatic = calc::protectionCutLength(part, *installed);
        QString preview = formatLength(automatic, units);
        if (part && part->extra.value(u"axialChange").isDouble())
            preview += Tr::tr(" · Includes documented axial change");
        if (const auto manual = number(overrideLength, layer.cutLengthOverrideMm); manual && *manual + 1e-7 < automatic)
            preview += Tr::tr(" · Manual length is shorter");
        calculated->setText(preview);
    };
    const auto enableCoverage = [=] {
        for (QWidget *field : std::initializer_list<QWidget *>{origin, offset, length})
            field->setEnabled(!full->isChecked());
    };
    QObject::connect(full, &QCheckBox::toggled, &dialog, enableCoverage);
    QObject::connect(full, &QCheckBox::toggled, &dialog, showCut);
    QObject::connect(length, &QLineEdit::textEdited, &dialog, showCut);
    QObject::connect(overrideLength, &QLineEdit::textEdited, &dialog, showCut);
    QObject::connect(parts, &CatalogPicker::choiceChanged, &dialog, showCut);
    enableCoverage();
    showCut();
    refreshDetails();
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    outer->addWidget(buttons);
    buttons->button(QDialogButtonBox::Ok)->setEnabled(coverageOnly || parts->canApply());
    QObject::connect(parts,&CatalogPicker::stateChanged,&dialog,[&]{
        buttons->button(QDialogButtonBox::Ok)->setEnabled(coverageOnly || parts->canApply());
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        const auto start = number(offset, layer.offsetMm);
        const auto span = number(length, layer.lengthMm);
        const auto od = number(measure, layer.measuredUnderlayMm);
        const auto installOd = number(install, layer.installationClearanceMm);
        const auto manualCut = number(overrideLength, layer.cutLengthOverrideMm);
        const auto validOptional = [](QLineEdit *field, std::optional<double> v) {
            return field->text().trimmed().isEmpty() || (v && std::isfinite(*v) && *v > 0);
        };
        if ((!coverageOnly && !parts->canApply()) || (!full->isChecked() && (!start || !std::isfinite(*start) || *start < 0
                                || !span || !std::isfinite(*span) || *span <= 0 || *start + *span > segment.lengthMm + 1e-8))
            || !validOptional(measure, od) || !validOptional(install, installOd) || !validOptional(overrideLength, manualCut)
            || (manualCut && cutReason->text().trimmed().isEmpty())) {
            QMessageBox::warning(&dialog, Tr::tr("Check the layer"),
                                 Tr::tr("Choose a part, keep coverage within the branch and enter a reason for any manual cut length."));
            return;
        }
        layer.cutLengthOverrideMm = manualCut;
        layer.cutLengthReason = manualCut ? cutReason->text().trimmed() : QString();
        layer.offsetMm = full->isChecked() ? 0 : *start;
        layer.lengthMm = full->isChecked() ? std::nullopt : span;
        layer.fromNodeB = origin->currentIndex() == 1;
        if (!coverageOnly) {
            const bool tape = isTape();
            layer.sleevingId = parts->chosenId();
            if(inside->isChecked())layer.extra[u"belowPrimarySleeve"]=true;else layer.extra.remove(u"belowPrimarySleeve");
            layer.tapeOverlapPercent = tape ? std::optional(overlap->value()) : std::nullopt;
            layer.tapeStartTurns = tape ? startTurns->value() : 0;
            layer.tapeEndTurns = tape ? endTurns->value() : 0;
            layer.tapeClockwise = !tape || direction->currentIndex() == 0;
            layer.tapeWastePercent = tape && waste->value() >= 0 ? std::optional(waste->value()) : std::nullopt;
            layer.measuredUnderlayMm = od;
            layer.installationClearanceMm = installOd;
            layer.sizing = mode->currentIndex() == 0 ? ProtectionSizing::Automatic : ProtectionSizing::Manual;
            layer.visible = visible->isChecked();
            layer.notes = notes->text();
        }
        dialog.accept();
    });
    dialog.resize(740,680);
    return dialog.exec() == QDialog::Accepted;
}

// Installed lace is an actual covered construction interval. Its peak
// diametrical build is entered from a measured or justified planned sample,
// not inferred from spool size or represented as a cable tie.
bool editLacing(ProtectionLayer &layer,const LayoutSegment &segment,const Library &library,Units units,QWidget *parent)
{
    QDialog dialog(parent);dialog.setWindowTitle(Tr::tr("Installed lacing"));
    auto *form=new QFormLayout(&dialog);
    auto *material=new QLineEdit(layer.extra.value(u"installedLacingMaterial").toString(),&dialog);
    material->setAccessibleName(Tr::tr("Installed lacing material"));
    auto *browse=new QPushButton(Tr::tr("Browse..."),&dialog);
    browse->setAccessibleName(Tr::tr("Browse installed lacing catalog"));browse->setAutoDefault(false);
    auto *materialRow=new QHBoxLayout;materialRow->addWidget(material,1);materialRow->addWidget(browse);
    form->addRow(Tr::tr("Material / exact identification"),materialRow);
    QString assignedRef=layer.extra.value(u"installedLacingCatalogRef").toString();
    auto *whole=new QCheckBox(Tr::tr("Whole branch"),&dialog);whole->setChecked(!layer.lengthMm);form->addRow(whole);
    auto *from=new QComboBox(&dialog);from->addItems({Tr::tr("From A"),Tr::tr("From B")});from->setCurrentIndex(layer.fromNodeB);form->addRow(Tr::tr("Coverage datum"),from);
    auto *offset=new QLineEdit(formatLength(layer.offsetMm,units,false),&dialog);form->addRow(Tr::tr("Offset (%1)").arg(unitsSymbol(units)),offset);
    auto *length=new QLineEdit(layer.lengthMm?formatLength(*layer.lengthMm,units,false):QString(),&dialog);form->addRow(Tr::tr("Coverage length (%1)").arg(unitsSymbol(units)),length);
    auto *peak=new QLineEdit(layer.extra.value(u"installedLacingPeakBuildMm").isDouble()?formatLength(layer.extra.value(u"installedLacingPeakBuildMm").toDouble(),units,false):QString(),&dialog);
    peak->setAccessibleName(Tr::tr("Lacing peak diametrical build"));form->addRow(Tr::tr("Peak OD addition (%1)").arg(unitsSymbol(units)),peak);
    auto *basis=new QLineEdit(layer.extra.value(u"installedLacingBuildBasis").toString(),&dialog);basis->setAccessibleName(Tr::tr("Lacing build basis"));form->addRow(Tr::tr("Measured / planned basis"),basis);
    // A new identity invalidates any earlier material-specific peak assumption.
    QObject::connect(material,&QLineEdit::textEdited,&dialog,[&]{
        assignedRef.clear();peak->clear();basis->clear();
    });
    QObject::connect(browse,&QPushButton::clicked,&dialog,[&]{
        std::vector<CatalogChoice> choices;
        for(const auto &record:library.catalogParts)
            if(record.value(u"category").toString()==u"lacing-ties"&&record.value(u"type").toString()==u"lacing")
                choices.push_back({catalogReference(record),catalogChoiceLabel(record),record});
        const auto chosen=chooseCatalogPart(&dialog,Tr::tr("Choose installed lacing material"),
            Tr::tr("Search by maker or part number. Installed peak OD must be entered separately; catalog dimensions do not establish it."),
            Tr::tr("Installed lacing choices"),Tr::tr("Installed lacing documentation"),std::move(choices),assignedRef,
            [](const CatalogChoice &c){return c.label.toHtmlEscaped()+catalogSourceLinks(c.record);});
        if(!chosen)return;
        const auto *record=catalogPartByReference(library,*chosen);if(!record)return;
        if(*chosen!=assignedRef){peak->clear();basis->clear();}
        assignedRef=*chosen;
        material->setText(record->value(u"manufacturer").toString()+u' '+record->value(u"partNumber").toString());
    });
    auto *inside=new QCheckBox(Tr::tr("Install below primary sleeve"),&dialog);inside->setChecked(calc::belowPrimarySleeve(layer));form->addRow(inside);
    auto *note=new QLabel(Tr::tr("Enter the local peak diametrical addition over the underlay (leave blank if unknown). This is not uniform wall or lace consumption."),&dialog);note->setWordWrap(true);form->addRow(note);
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);form->addRow(buttons);
    QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    QObject::connect(buttons,&QDialogButtonBox::accepted,&dialog,[&]{
        const auto o=parseLength(offset->text(),units),l=parseLength(length->text(),units),b=parseLength(peak->text(),units);
        if(material->text().trimmed().isEmpty()||(!whole->isChecked()&&(!o||!l||*o<0||*l<=0||*o+*l>segment.lengthMm))
            ||(!peak->text().trimmed().isEmpty()&&(!b||*b<0||basis->text().trimmed().isEmpty()))){
            QMessageBox::warning(&dialog,Tr::tr("Review lacing"),Tr::tr("Identify material, valid coverage and the basis of any peak build."));return;
        }
        layer.sleevingId.clear();layer.sizing=ProtectionSizing::Manual;layer.tapeOverlapPercent.reset();
        layer.offsetMm=whole->isChecked()?0:*o;layer.lengthMm=whole->isChecked()?std::nullopt:l;layer.fromNodeB=from->currentIndex()==1;
        layer.extra[u"installedLacingMaterial"]=material->text().trimmed();
        if(assignedRef.isEmpty())layer.extra.remove(u"installedLacingCatalogRef");
        else layer.extra[u"installedLacingCatalogRef"]=assignedRef;
        if(b&&!peak->text().trimmed().isEmpty()){layer.extra[u"installedLacingPeakBuildMm"]=*b;layer.extra[u"installedLacingBuildBasis"]=basis->text().trimmed();}
        else {layer.extra.remove(u"installedLacingPeakBuildMm");layer.extra.remove(u"installedLacingBuildBasis");}
        if(inside->isChecked())layer.extra[u"belowPrimarySleeve"]=true;else layer.extra.remove(u"belowPrimarySleeve");
        dialog.accept();
    });
    dialog.resize(550,350);return dialog.exec()==QDialog::Accepted;
}

} // namespace

void manageProtectionLayers(Document *document, const QString &segmentId, QWidget *parent, bool addImmediately,
                            const QString &selectedLayerId, bool tapeOnly)
{
    HarnessModel *model = document->model();
    const auto *source = model->find<LayoutSegment>(segmentId);
    if (!source)
        return;
    LayoutSegment draft = *source;
    const auto &harness = model->harness();
    const auto &library = model->library();
    if (tapeOnly && catalogTapeParts(library).empty()) {
        QMessageBox::information(parent, Tr::tr("No tape library records"),
            Tr::tr("Open Parts Library > Update Library > Review All Missing Library Updates. "
                   "Select the records, click Apply, then OK in Parts Library to save. No layer was added."));
        return;
    }
    const auto units = harness.info.units;
    const auto wires = calc::wiresBySegment(harness, calc::LayoutGraph(harness)).value(segmentId);
    const auto bundle = calc::protectionBundleDiameter(harness, library, *source, wires);
    const double margin = harness.settings.sleevingDiameterMarginPercent;
    const QStringList endpoints{layoutEndpointLabel(harness, draft.nodeA), layoutEndpointLabel(harness, draft.nodeB)};
    if (addImmediately && !draft.protectionLocked) {
        ProtectionLayer layer;
        layer.id = newId();
        if (!editLayer(layer, draft, library, units, endpoints, parent, false, tapeOnly))
            return;
        draft.protectionLayers.push_back(std::move(layer));
    }

    QDialog dialog(parent);
    dialog.setWindowTitle(Tr::tr("Branch Layer Manager — %1").arg(layoutBranchLabel(harness, draft)));
    dialog.resize(900, 590);
    auto *layout = new QVBoxLayout(&dialog);
    auto *summary = new QLabel(Tr::tr("Inside to outside | A: %1 | B: %2%3").arg(endpoints[0], endpoints[1],
        bundle.estimatedWireIds.empty() ? QString() : Tr::tr(" | Wire OD includes estimates")), &dialog);
    summary->setWordWrap(true);
    layout->addWidget(summary);
    auto *table = new QTableWidget(&dialog);
    table->setColumnCount(5);
    table->setHorizontalHeaderLabels({Tr::tr("Part"), Tr::tr("Installed coverage"), Tr::tr("Sizing"), Tr::tr("Fit"),
                                      Tr::tr("Cut before waste")});
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    // The stretched Part column gets its display width during dialog layout.
    QObject::connect(table->horizontalHeader(), &QHeaderView::sectionResized,
                     table, &QTableWidget::resizeRowsToContents, Qt::QueuedConnection);
    layout->addWidget(table, 2);
    auto *actions = new QHBoxLayout;
    layout->addLayout(actions);
    const auto button = [&](const QString &text) {
        auto *result = new QPushButton(text, &dialog);
        actions->addWidget(result);
        return result;
    };
    auto *add = button(Tr::tr("Add Additional Protection Layer"));
    auto *addLace=button(Tr::tr("Add Installed Lacing"));
    auto *edit = button(Tr::tr("Edit"));
    auto *editCoverage = button(Tr::tr("Edit Coverage…"));
    auto *remove = button(Tr::tr("Remove"));
    auto *inward = button(Tr::tr("Move Inward"));
    auto *outward = button(Tr::tr("Move Outward"));
    auto *toggleDrawing = button(Tr::tr("Hide"));
    auto *lock = button(Tr::tr("Lock Layer"));
    auto *lockBranch = new QCheckBox(Tr::tr("Lock All Layers"), &dialog);
    lockBranch->setChecked(draft.protectionLocked);
    layout->addWidget(lockBranch);
    auto *reviews=new QHBoxLayout;layout->addLayout(reviews);
    auto *omitTape=new QCheckBox(Tr::tr("Tape not required for this branch"),&dialog);
    auto *omitLace=new QCheckBox(Tr::tr("Lacing not required for this branch"),&dialog);
    const auto currentRequirements = calc::protectionRequirements(draft);
    omitTape->setChecked(currentRequirements.tapeWaived);omitLace->setChecked(currentRequirements.lacingWaived);
    reviews->addWidget(omitTape);reviews->addWidget(omitLace);
    QObject::connect(omitTape,&QCheckBox::toggled,&dialog,[&](bool v){auto state=calc::protectionRequirements(draft); state.tapeWaived=v; calc::setProtectionRequirements(draft,state);});
    QObject::connect(omitLace,&QCheckBox::toggled,&dialog,[&](bool v){auto state=calc::protectionRequirements(draft); state.lacingWaived=v; calc::setProtectionRequirements(draft,state);});
    auto *requirements = new QHBoxLayout;
    layout->addLayout(requirements);
    auto *requireTape = new QCheckBox(Tr::tr("Tape required for this branch"), &dialog);
    auto *requireLace = new QCheckBox(Tr::tr("Lacing required for this branch"), &dialog);
    requireTape->setChecked(currentRequirements.tapeRequired);
    requireLace->setChecked(currentRequirements.lacingRequired);
    requireTape->setToolTip(Tr::tr("Missing tape is a problem unless the current construction has an explicit waiver."));
    requireLace->setToolTip(Tr::tr("Missing lacing is a problem unless the current construction has an explicit waiver."));
    requirements->addWidget(requireTape);
    requirements->addWidget(requireLace);
    QObject::connect(requireTape, &QCheckBox::toggled, &dialog, [&](bool value) {
        auto state=calc::protectionRequirements(draft); state.tapeRequired=value; calc::setProtectionRequirements(draft,state);
        if (value) omitTape->setChecked(false);
    });
    QObject::connect(requireLace, &QCheckBox::toggled, &dialog, [&](bool value) {
        auto state=calc::protectionRequirements(draft); state.lacingRequired=value; calc::setProtectionRequirements(draft,state);
        if (value) omitLace->setChecked(false);
    });
    auto *details = new QTextBrowser(&dialog);
    details->setOpenExternalLinks(true);
    layout->addWidget(details, 1);
    auto *recommendation = new QPushButton(Tr::tr("Review Sizing Change"), &dialog);
    layout->addWidget(recommendation);
    auto *guidance = new QLabel(&dialog);
    guidance->setWordWrap(true);
    layout->addWidget(guidance);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    calc::ProtectionStack stack;
    const auto selected = [&] { return table->currentRow() - 2; };
    const auto refreshSelection = [&] {
        const int row = selected();
        const bool hasLayer = row >= 0 && size_t(row) < draft.protectionLayers.size();
        const bool editable = hasLayer && !draft.protectionLocked && draft.protectionLayers[size_t(row)].sizing != ProtectionSizing::Locked;
        for (auto *control : {edit, remove, inward, outward})
            control->setEnabled(editable);
        inward->setEnabled(editable && row > 0 && draft.protectionLayers[size_t(row - 1)].sizing != ProtectionSizing::Locked);
        outward->setEnabled(editable && size_t(row + 1) < draft.protectionLayers.size()
                            && draft.protectionLayers[size_t(row + 1)].sizing != ProtectionSizing::Locked);
        add->setEnabled(!draft.protectionLocked);addLace->setEnabled(!draft.protectionLocked);
        editCoverage->setEnabled(hasLayer && !calc::isInstalledLacing(draft.protectionLayers[size_t(row)]));
        toggleDrawing->setEnabled(hasLayer);
        lock->setEnabled(hasLayer && !draft.protectionLocked);
        recommendation->setEnabled(false);
        if (!hasLayer) {
            guidance->setText(Tr::tr("Select a protection layer to review fit, coverage and cut length."));
            QStringList sections;
            for (const auto &section : stack.sections)
                sections << Tr::tr("%1 · %n added layer(s) · installed OD %2", nullptr, int(section.layerIds.size()))
                    .arg(coverage(section.interval, units), diameter(section.outerDiameterMm, units));
            const QString intervals = Tr::tr("Local protection intervals") + u'\n' + sections.join(u'\n');
            if (table->currentRow() == 1 && !draft.sleevingId.isEmpty()) {
                details->setHtml(evidence(library, draft.sleevingId)
                    + QStringLiteral("<pre>%1</pre>").arg(intervals.toHtmlEscaped()));
            } else {
                details->setPlainText(intervals);
            }
            return;
        }
        const auto &layer = draft.protectionLayers[size_t(row)];
        const auto &fit = stack.layers[size_t(row)];
        lock->setText(layer.sizing == ProtectionSizing::Locked ? Tr::tr("Unlock Layer") : Tr::tr("Lock Layer"));
        toggleDrawing->setText(layer.visible ? Tr::tr("Hide") : Tr::tr("Show"));
        recommendation->setEnabled(editable && layer.sizing == ProtectionSizing::Automatic && !fit.suggestedSleevingId.isEmpty());
        QString guidanceText = fit.sizingGuidance;
        if (draft.protectionLocked || layer.sizing == ProtectionSizing::Locked)
            guidanceText.prepend(Tr::tr("Sizing is locked. Unlock it before replacing the part. "));
        else if (layer.sizing == ProtectionSizing::Manual)
            guidanceText.prepend(Tr::tr("Manual sizing keeps the assigned part. "));
        guidance->setText(guidanceText);
        recommendation->setToolTip(guidanceText);
        QString text = Tr::tr("Layer ID %1 | underlying OD %2 to %3 | maximum installed OD %4")
            .arg(layer.id, diameter(fit.minimumUnderlayMm, units), diameter(fit.maximumUnderlayMm, units),
                 diameter(fit.maximumInstalledMm, units));
        if (layer.measuredUnderlayMm)
            text += Tr::tr(" | Measured override");
        if (!fit.coverageFits)
            text += Tr::tr(" | Coverage exceeds branch length");
        if (fit.installationConflict)
            text += Tr::tr(" | Installation clearance is insufficient");
        else if (fit.installationUnconfirmed)
            text += Tr::tr(" | Installation path clearance unconfirmed");
        if (fit.lockChanged)
            text += Tr::tr(" | Locked baseline changed from %1 to %2").arg(diameter(layer.lockedUnderlayMm, units),
                                                                          diameter(fit.maximumUnderlayMm, units));
        if (fit.unverifiedPart)
            text += Tr::tr(" | Unverified part dimensions");
        if (!fit.suggestedSleevingId.isEmpty())
            text += Tr::tr(" | Suggested %1").arg(partLabel(library, fit.suggestedSleevingId));
        const QString cut = fit.tapeQuantityUnknown && !layer.cutLengthOverrideMm ? Tr::tr("Tape cut quantity unavailable") : layer.cutLengthOverrideMm
            ? Tr::tr("Calculated cut %1 · manual %2 before waste · reason %3")
                .arg(formatLength(fit.calculatedCutLengthMm, units), formatLength(fit.cutLengthMm, units), layer.cutLengthReason)
            : Tr::tr("Calculated cut %1 before waste").arg(formatLength(fit.cutLengthMm, units));
        details->setHtml(QStringLiteral("<p>%1</p><p>%2</p>%3<p>%4</p>")
            .arg(text.toHtmlEscaped(), cut.toHtmlEscaped(), evidence(library, layer.sleevingId), layer.notes.toHtmlEscaped()));
    };
    const auto refresh = [&](int row) {
        stack = calc::evaluateProtection(draft, library, bundle, margin,true);
        table->setRowCount(int(draft.protectionLayers.size()) + 2);
        const auto setRow = [&](int line, const QStringList &values) {
            for (qsizetype i = 0; i < values.size(); ++i)
                table->setItem(line, int(i), new QTableWidgetItem(values[i]));
        };
        setRow(0, {Tr::tr("Routed wires and cables"), Tr::tr("Whole branch"), {},
                   diameter(bundle.diameterMm > 0 ? std::optional(bundle.diameterMm) : std::nullopt, units), {}});
        const auto *primary = library.sleeving(draft.sleevingId);
        setRow(1, {Tr::tr("Primary (between BELOW and OUTSIDE layers): %1").arg(partLabel(library, draft.sleevingId)),
                   draft.sleevingId.isEmpty() ? QString() : Tr::tr("Whole branch"),
                   draft.protectionLocked ? Tr::tr("Branch locked") : Tr::tr("Existing assignment"),
                   primary ? fitLabel(stack.primaryFit) : QString(),
                   draft.sleevingId.isEmpty() ? QString() : formatLength(draft.lengthMm, units)});
        for (size_t i = 0; i < draft.protectionLayers.size(); ++i) {
            const auto &layer = draft.protectionLayers[i];
            const auto &fit = stack.layers[i];
            QString status = !fit.coverageFits ? Tr::tr("Check coverage")
                : fit.installationConflict ? Tr::tr("Check clearance") : fitLabel(fit.fit);
            if (layer.tapeOverlapPercent && fit.coverageFits)
                status = fit.tapeQuantityUnknown ? Tr::tr("Quantity unknown") : Tr::tr("Ideal wrap estimate");
            if (fit.lockChanged)
                status += Tr::tr(" · Lock changed");
            if(calc::isInstalledLacing(layer))status=fit.maximumInstalledMm?Tr::tr("Estimated peak OD"):Tr::tr("Missing peak build data.");
            const QString identity=calc::isInstalledLacing(layer)?Tr::tr("Installed lacing: %1").arg(layer.extra.value(u"installedLacingMaterial").toString()):partLabel(library,layer.sleevingId);
            setRow(int(i) + 2, {(calc::belowPrimarySleeve(layer)?Tr::tr("BELOW: "):Tr::tr("OUTSIDE: "))+identity + (layer.visible ? QString() : Tr::tr(" (hidden)")),
                               coverage(fit.interval, units), sizingLabel(layer.sizing, draft.protectionLocked), status,
                               fit.tapeQuantityUnknown && !layer.cutLengthOverrideMm ? Tr::tr("Unknown") : layer.cutLengthOverrideMm ? Tr::tr("%1 (manual)").arg(formatLength(fit.cutLengthMm, units))
                                                         : formatLength(fit.cutLengthMm, units)});
        }
        table->resizeRowsToContents();
        table->selectRow(std::clamp(row + 2, 0, table->rowCount() - 1));
        refreshSelection();
    };
    QObject::connect(table, &QTableWidget::itemSelectionChanged, &dialog, refreshSelection);
    QObject::connect(add, &QPushButton::clicked, &dialog, [&] {
        ProtectionLayer layer;
        layer.id = newId();
        if (editLayer(layer, draft, library, units, endpoints, &dialog)) {
            draft.protectionLayers.push_back(std::move(layer));
            refresh(int(draft.protectionLayers.size()) - 1);
        }
    });
    QObject::connect(addLace,&QPushButton::clicked,&dialog,[&]{
        ProtectionLayer layer;layer.id=newId();
        if(editLacing(layer,draft,library,units,&dialog)){draft.protectionLayers.push_back(std::move(layer));refresh(int(draft.protectionLayers.size())-1);}
    });
    QObject::connect(edit, &QPushButton::clicked, &dialog, [&] {
        const int row = selected();
        auto &layer=draft.protectionLayers[size_t(row)];
        if (calc::isInstalledLacing(layer)?editLacing(layer,draft,library,units,&dialog):editLayer(layer, draft, library, units, endpoints, &dialog))
            refresh(row);
    });
    QObject::connect(editCoverage, &QPushButton::clicked, &dialog, [&] {
        const int row = selected();
        if (row >= 0 && editLayer(draft.protectionLayers[size_t(row)], draft, library, units, endpoints, &dialog, true))
            refresh(row);
    });
    QObject::connect(table, &QTableWidget::cellDoubleClicked, &dialog, [&](int row, int column) {
        if (row >= 2 && (column == 1 || column == 4))
            editCoverage->click();
    });
    QObject::connect(remove, &QPushButton::clicked, &dialog, [&] {
        const int row = selected();
        draft.protectionLayers.erase(draft.protectionLayers.begin() + row);
        refresh(row);
    });
    const auto move = [&](int direction) {
        const int row = selected();
        std::swap(draft.protectionLayers[size_t(row)], draft.protectionLayers[size_t(row + direction)]);
        refresh(row + direction);
    };
    QObject::connect(inward, &QPushButton::clicked, &dialog, [&] { move(-1); });
    QObject::connect(outward, &QPushButton::clicked, &dialog, [&] { move(1); });
    QObject::connect(toggleDrawing, &QPushButton::clicked, &dialog, [&] {
        const int row = selected();
        auto &layer = draft.protectionLayers[size_t(row)];
        layer.visible = !layer.visible;
        refresh(row);
    });
    QObject::connect(lock, &QPushButton::clicked, &dialog, [&] {
        const int row = selected();
        auto &layer = draft.protectionLayers[size_t(row)];
        if (layer.sizing == ProtectionSizing::Locked) {
            layer.sizing = layer.automaticBeforeLock ? ProtectionSizing::Automatic : ProtectionSizing::Manual;
            layer.automaticBeforeLock = false;
            forgetLock(layer);
        } else {
            captureLock(layer, stack.layers[size_t(row)]);
            layer.automaticBeforeLock = layer.sizing == ProtectionSizing::Automatic;
            layer.sizing = ProtectionSizing::Locked;
        }
        refresh(row);
    });
    QObject::connect(lockBranch, &QCheckBox::toggled, &dialog, [&](bool checked) {
        draft.protectionLocked = checked;
        for (size_t i = 0; i < draft.protectionLayers.size(); ++i) {
            if (draft.protectionLayers[i].sizing != ProtectionSizing::Locked) {
                if (checked)
                    captureLock(draft.protectionLayers[i], stack.layers[i]);
                else
                    forgetLock(draft.protectionLayers[i]);
            }
        }
        refresh(selected());
    });
    QObject::connect(recommendation, &QPushButton::clicked, &dialog, [&] {
        const int row = selected();
        const auto &fit = stack.layers[size_t(row)];
        auto &layer = draft.protectionLayers[size_t(row)];
        const double newLength = calc::assignedProtectionCutLength(layer, library.sleeving(fit.suggestedSleevingId),
                                                                  fit.interval.lengthMm());
        const QString message = Tr::tr("Replace %1 (%2 cut length) with %3 (%4 cut length) for %5?")
            .arg(partLabel(library, layer.sleevingId), formatLength(fit.cutLengthMm, units),
                 partLabel(library, fit.suggestedSleevingId), formatLength(newLength, units), coverage(fit.interval, units));
        if (QMessageBox::question(&dialog, Tr::tr("Apply Sizing Change"), message) == QMessageBox::Yes) {
            layer.sleevingId = fit.suggestedSleevingId;
            refresh(row);
        }
    });
    const auto initial = std::find_if(draft.protectionLayers.begin(), draft.protectionLayers.end(),
                                      [&](const auto &layer) { return layer.id == selectedLayerId; });
    refresh(initial != draft.protectionLayers.end() ? int(initial - draft.protectionLayers.begin())
            : addImmediately ? int(draft.protectionLayers.size()) - 1 : -2);
    if (dialog.exec() == QDialog::Accepted && draft != *source){
        const auto tapePresent=[](const auto &s){return std::any_of(s.protectionLayers.begin(),s.protectionLayers.end(),[](const auto &l){return l.tapeOverlapPercent.has_value();});};
        const auto lacePresent=[](const auto &s){return std::any_of(s.protectionLayers.begin(),s.protectionLayers.end(),[](const auto &l){return calc::isInstalledLacing(l);});};
        if(tapePresent(draft)&&!tapePresent(*source))draft.extra.remove(u"optionalTapeNotRequired");
        if(lacePresent(draft)&&!lacePresent(*source))draft.extra.remove(u"optionalLaceNotRequired");
        if(calc::sleeveChoiceSignature(draft)!=calc::sleeveChoiceSignature(*source)){
            draft.extra.remove(u"optionalTapeNotRequired");draft.extra.remove(u"optionalLaceNotRequired");
        }
        document->undoStack()->push(new UpdateEntityCommand<LayoutSegment>(model, draft, Tr::tr("Edit branch protection layers")));
    }
}

} // namespace tbh::app
