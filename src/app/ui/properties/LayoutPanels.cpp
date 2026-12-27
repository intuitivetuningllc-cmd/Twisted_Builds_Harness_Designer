// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/properties/LayoutPanels.h"

#include "Document.h"
#include "calc/Bundle.h"
#include "calc/Construction.h"
#include <QJsonArray>
#include "calc/LayoutGeometry.h"
#include "calc/Protection.h"
#include "calc/LabelFit.h"
#include "calc/WireLength.h"
#include "commands/EntityCommands.h"
#include "commands/EditOps.h"
#include "model/Queries.h"
#include "model/Library.h"
#include "io/CatalogCsv.h"
#include "ui/Format.h"
#include "ui/CatalogPicker.h"
#include "ui/LabelSizingDialog.h"
#include "ui/LabelText.h"
#include <QTextDocument>
#include "ui/ProtectionDialog.h"
#include "ui/properties/PanelWidgets.h"
#include "ui/properties/HousingBootPanel.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QMessageBox>
#include <QMap>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QGroupBox>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSet>
#include <QLocale>
#include <QVBoxLayout>
#include <QResizeEvent>

#include <algorithm>
#include <cmath>

namespace tbh::app {

namespace {
// QFormLayout can compress a wrapped full-row label below its height-for-width
// when the dock narrows. Keep the actual text height available to the scroll area.
class WrappedDetailLabel final : public QLabel {
public:
    explicit WrappedDetailLabel(QWidget *parent) : QLabel(parent) { setWordWrap(true); }
    void syncHeight() {
        if (width() > 0 && isVisible()) {
            const int needed = heightForWidth(width());
            if (needed >= 0 && minimumHeight() != needed) setMinimumHeight(needed);
        }
    }
protected:
    void resizeEvent(QResizeEvent *event) override {
        QLabel::resizeEvent(event);
        syncHeight();
    }
};
}

// ---- SegmentPanel -------------------------------------------------------------------

SegmentPanel::SegmentPanel(Document *document, QWidget *parent)
    : QWidget(parent)
    , m_document(document)
    , m_length(new QLineEdit(this))
    , m_units(new QLabel(this))
    , m_geometry(new QLabel(this))
    , m_label(new QLineEdit(this))
    , m_wireCount(new QLabel(this))
    , m_wires(new QListWidget(this))
    , m_bundle(new QLabel(this))
    , m_bundleNote(new WrappedDetailLabel(this))
    , m_family(new QComboBox(this))
    , m_size(new QComboBox(this))
    , m_sleevePartNumber(new WrappedDetailLabel(this))
    , m_passOver(new QDoubleSpinBox(this))
    , m_assemblySequence(new QLineEdit(this))
    , m_maximumProtection(new QCheckBox(tr("Maximum protection ranking"), this))
    , m_fit(new WrappedDetailLabel(this))
    , m_recommendation(new WrappedDetailLabel(this))
    , m_useRecommended(new QPushButton(tr("Use"), this))
    , m_addOnSleeving(new QCheckBox(tr("&Count sleeve in BOM"), this))
    , m_layerSummary(new WrappedDetailLabel(this))
    , m_manageLayers(new QPushButton(tr("Manage Layers…"), this))
{
    m_length->setPlaceholderText(tr("enter the branch length"));
    m_length->setToolTip(tr("Specified branch centerline length."));
    m_geometry->setWordWrap(true);
    m_label->setPlaceholderText(tr("optional, e.g. Trunk"));
    m_length->setAccessibleName(tr("Segment length"));
    m_wires->setAccessibleName(tr("Wires through this segment"));
    m_family->setAccessibleName(tr("Sleeving type"));
    m_size->setAccessibleName(tr("Sleeving size"));
    for (auto *combo : {m_family, m_size}) {
        combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        combo->setMinimumContentsLength(10);
        combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    m_layerSummary->setAccessibleName(tr("Branch layer summary"));
    m_bundleNote->setAccessibleName(tr("Branch sizing comparison"));
    m_fit->setAccessibleName(tr("Assigned sleeve fit"));
    m_recommendation->setAccessibleName(tr("Sleeving recommendation"));
    auto *lengthRow = new QHBoxLayout;
    lengthRow->addWidget(m_length, 1);
    lengthRow->addWidget(m_units);
    auto *form = new QFormLayout;
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->addRow(tr("Length:"), lengthRow);
    form->addRow(m_geometry);
    auto *addLabel = new QPushButton(tr("Add Label…"), this);
    addLabel->setAccessibleName(tr("Add Label"));
    form->addRow(addLabel);
    connect(addLabel, &QPushButton::clicked, this, [this] {
        if (const auto *branch = m_document->model()->find<LayoutSegment>(m_id)) {
            const QString id = branch->id;
            const double center = branch->lengthMm / 2;
            addLabelAndCover(m_document, id, center, this);
        }
    });
    QFont bold = m_bundle->font();
    bold.setBold(true);
    m_bundle->setFont(bold);
    for (QLabel *label : {m_bundleNote, m_fit, m_recommendation})
        label->setWordWrap(true);
    m_bundle->setToolTip(tr("Bundle diameter D = sqrt(sum of wire OD\u00b2 / packing factor)."));
    form->addRow(tr("Bundle (packing estimate):"), m_bundle);
    form->addRow(m_bundleNote);

    auto *sleeving = new QGroupBox(tr("Sleeving"), this);
    auto *sleevingForm = new QFormLayout(sleeving);
    sleevingForm->setRowWrapPolicy(QFormLayout::WrapLongRows);
    sleevingForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    sleevingForm->addRow(tr("Type:"), m_family);
    sleevingForm->addRow(tr("Size:"), m_size);
    m_sleevePartNumber->setWordWrap(true);
    m_sleevePartNumber->setAccessibleName(tr("Selected sleeve part number"));
    sleevingForm->addRow(tr("Part number:"), m_sleevePartNumber);
    m_passOver->setRange(0, 10000);
    m_passOver->setDecimals(2);
    m_passOver->setSpecialValueText(tr("Not measured"));
    m_passOver->setAccessibleName(tr("Largest pass-over obstruction"));
    m_passOver->setSuffix(tr(" mm"));
    sleevingForm->addRow(tr("Largest pass-over:"), m_passOver);
    m_assemblySequence->setPlaceholderText(tr("e.g. before installing housings"));
    m_assemblySequence->setAccessibleName(tr("Sleeve assembly sequence"));
    sleevingForm->addRow(tr("Assembly sequence:"), m_assemblySequence);
    sleevingForm->addRow(m_maximumProtection);
    sleevingForm->addRow(m_fit);
    sleevingForm->addRow(m_recommendation);
    auto *useRow = new QHBoxLayout;
    useRow->addStretch();
    useRow->addWidget(m_useRecommended);
    sleevingForm->addRow(useRow);
    m_useRecommended->setText(tr("Use Recommended Size"));
    m_addOnSleeving->setToolTip(tr("This segment carries only factory wires, so its sleeving is taken to be the "
                                   "factory harness's own and is left out of the BOM. Check this when the "
                                   "build adds it, e.g. over a cut and splice into the factory harness."));
    sleevingForm->addRow(m_addOnSleeving);
    auto *layers = new QGroupBox(tr("Branch Layer Manager"), this);
    auto *layerLayout = new QVBoxLayout(layers);
    m_layerSummary->setWordWrap(true);
    layerLayout->addWidget(m_layerSummary);
    layerLayout->addWidget(m_manageLayers);
    auto *addLayer = new QPushButton(tr("Add Layer…"), layers);
    addLayer->setAccessibleName(tr("Add Additional Protection Layer"));
    layerLayout->addWidget(addLayer);
    connect(m_manageLayers, &QPushButton::clicked, this, [this] { manageProtectionLayers(m_document, m_id, this); });
    connect(addLayer, &QPushButton::clicked, this, [this] { manageProtectionLayers(m_document, m_id, this, true); });

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(sleeving);
    layout->addWidget(layers);
    auto *branchName = new QFormLayout;
    branchName->setRowWrapPolicy(QFormLayout::WrapLongRows);
    branchName->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_label->setAccessibleName(tr("Branch name"));
    branchName->addRow(tr("Branch name:"), m_label);
    layout->addLayout(branchName);
    layout->addWidget(m_wireCount);
    layout->addWidget(m_wires, 1);

    connect(m_family, &QComboBox::activated, this, [this] {
        m_familyChoice = m_family->currentData().toString();
        if (m_familyChoice->isEmpty())
            assignSleeving({}); // "None" removes the sleeving
        refresh();
    });
    connect(m_size, &QComboBox::activated, this, [this] {
        const QString id = m_size->currentData().toString();
        if (!id.isEmpty())
            assignSleeving(id);
    });
    const auto storeAssembly = [this] {
        auto *model = m_document->model();
        const auto *segment = model->find<LayoutSegment>(m_id);
        if (!segment || segment->protectionLocked) return;
        auto updated = *segment;
        if (m_passOver->value() > 0) updated.extra[QStringLiteral("primaryPassOverMm")] = m_passOver->value();
        else updated.extra.remove(u"primaryPassOverMm");
        if (!m_assemblySequence->text().trimmed().isEmpty())
            updated.extra[QStringLiteral("primaryAssemblySequence")] = m_assemblySequence->text().trimmed();
        else updated.extra.remove(u"primaryAssemblySequence");
        if (updated != *segment)
            m_document->undoStack()->push(new UpdateEntityCommand<LayoutSegment>(model, updated, tr("Edit sleeve assembly measurements")));
    };
    connect(m_passOver, &QDoubleSpinBox::editingFinished, this, storeAssembly);
    connect(m_assemblySequence, &QLineEdit::editingFinished, this, storeAssembly);
    connect(m_maximumProtection, &QCheckBox::toggled, this, &SegmentPanel::refresh);
    connect(m_useRecommended, &QPushButton::clicked, this, [this] {
        const auto *preview = m_document->constructionPreview();
        const bool proposed = preview && std::any_of(preview->runs.begin(), preview->runs.end(),
            [this](const auto &run) { return run.segmentIds.contains(m_id); });
        if (proposed && QMessageBox::question(this, tr("Assign proposed sleeve"),
            tr("Change the assigned material to the proposed size? This changes purchasing and invalidates the construction preview. Recalculate and review the new assignment."),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
        assignSleeving(m_recommendedId);
    });
    connect(m_addOnSleeving, &QCheckBox::toggled, this, [this](bool checked) {
        HarnessModel *model = m_document->model();
        const LayoutSegment *current = model->find<LayoutSegment>(m_id);
        if (!current || current->addOnSleeving == checked)
            return;
        LayoutSegment updated = *current;
        updated.addOnSleeving = checked;
        m_document->undoStack()->push(new UpdateEntityCommand<LayoutSegment>(
            model, updated, checked ? tr("Count sleeving in BOM") : tr("Leave sleeving out of BOM")));
    });
    connect(m_length, &QLineEdit::editingFinished, this, &SegmentPanel::commit);
    connect(m_label, &QLineEdit::editingFinished, this, &SegmentPanel::commit);
    HarnessModel *model = document->model();
    // Wire usage depends on the whole graph; refresh on any change while visible.
    for (auto signal : {&HarnessModel::entityAdded, &HarnessModel::entityChanged, &HarnessModel::entityRemoved})
        connect(model, signal, this, [this] {
            if (isVisible())
                refresh();
        });
    connect(document, &Document::constructionPreviewChanged, this, &SegmentPanel::refresh);
    connect(model, &HarnessModel::infoChanged, this, &SegmentPanel::refresh);
    connect(model, &HarnessModel::settingsChanged, this, &SegmentPanel::refresh);
    connect(model, &HarnessModel::libraryChanged, this, &SegmentPanel::refresh);
}

void SegmentPanel::assignSleeving(const QString &sleevingId)
{
    HarnessModel *model = m_document->model();
    const LayoutSegment *current = model->find<LayoutSegment>(m_id);
    if (!current || current->protectionLocked || current->sleevingId == sleevingId)
        return;
    LayoutSegment updated = *current;
    updated.sleevingId = sleevingId;
    updated.extra.remove(u"optionalTapeNotRequired");updated.extra.remove(u"optionalLaceNotRequired");
    m_document->undoStack()->push(new UpdateEntityCommand<LayoutSegment>(
        model, updated, sleevingId.isEmpty() ? tr("Remove sleeving") : tr("Assign sleeving")));
}

void SegmentPanel::setSegment(const QString &id)
{
    if (id != m_id)
        m_familyChoice.reset();
    m_id = id;
    refresh();
}

void SegmentPanel::refresh()
{
    const Harness &h = m_document->model()->harness();
    const LayoutSegment *s = m_document->model()->find<LayoutSegment>(m_id);
    if (!s)
        return;
    const QSignalBlocker b1(m_length), b2(m_label);
    m_length->setText(s->lengthMm > 0 ? formatLength(s->lengthMm, h.info.units, false) : QString());
    m_units->setText(unitsSymbol(h.info.units));
    const auto *a = m_document->model()->find<LayoutNode>(s->nodeA);
    const auto *b = m_document->model()->find<LayoutNode>(s->nodeB);
    m_geometry->clear();
    if (a && b) {
        const double measured = calc::layoutLength(a->position, b->position, s->bend);
        if (s->lengthMm <= 0)
            m_geometry->setText(tr("Measured centerline %1 mm. Set a specified length.").arg(measured, 0, 'f', 2));
        else if (std::abs(measured - s->lengthMm) > 0.01)
            m_geometry->setText(tr("Measured %1 mm · Specified %2 mm. Use Review and Repair Length on the layout.")
                                    .arg(measured, 0, 'f', 2).arg(s->lengthMm, 0, 'f', 2));
    }
    m_label->setText(s->label);
    const auto allUsage = calc::wiresBySegment(h, calc::LayoutGraph(h));
    const auto usage = allUsage.value(m_id);
    {
        const QSignalBlocker b3(m_addOnSleeving);
        m_addOnSleeving->setChecked(s->addOnSleeving);
        m_addOnSleeving->setVisible(calc::factoryOnlyParts(h, allUsage).segmentIds.contains(m_id));
    }
    m_wireCount->setText(tr("%n wire(s) pass through this segment:", nullptr, int(usage.size())));
    m_wires->clear();
    for (const QString &wireId : usage) {
        if (const Wire *w = m_document->model()->find<Wire>(wireId))
            m_wires->addItem(describeWire(h, *w));
    }

    // Bundle diameter (plan 8.2).
    const Library &library = m_document->model()->library();
    const Units units = h.info.units;
    const auto packed = calc::bundleDiameter(h, library, usage);
    const auto bundle = calc::protectionBundleDiameter(h, library, *s, usage);
    const auto stack = calc::evaluateProtection(*s, library, bundle, h.settings.sleevingDiameterMarginPercent,true);
    const auto *preview = m_document->constructionPreview();
    const calc::ConstructionRun *previewRun = nullptr;
    if (preview && preview->fingerprint == calc::constructionFingerprint(h, library))
        for (const auto &run : preview->runs) if (run.segmentIds.contains(s->id)) { previewRun = &run; break; }
    const auto *stale = m_document->staleConstructionPreview();
    const bool staleBranch = stale && std::any_of(stale->runs.begin(), stale->runs.end(),
        [&](const auto &run) { return run.segmentIds.contains(s->id); });
    const auto reviewBundle = previewRun
        ? calc::BundleDiameter{previewRun->bareOdMm, int(previewRun->wireIds.size()), {}} : bundle;
    QStringList layerLines;
    for (size_t i = 0; i < stack.layers.size(); ++i) {
        const auto &fit = stack.layers[i];
        const auto &layer = s->protectionLayers[i];
        const auto *part = library.sleeving(layer.sleevingId);
        QString identity;
        if (calc::isInstalledLacing(layer))
            identity = tr("Installed lacing: %1").arg(layer.extra.value(u"installedLacingMaterial").toString());
        else if (const auto *record = catalogPartByReference(library, layer.sleevingId))
            identity = QStringList{record->value(u"manufacturer").toString(), record->value(u"family").toString(),
                                   record->value(u"partNumber").toString()}.join(u' ');
        else if (part)
            identity = part->family + u' ' + part->sizeLabel;
        else
            identity = tr("Unresolved layer (review in Manage Layers)");
        QString summary = tr("%1. %2 · %3 covered").arg(i + 1)
            .arg(identity, formatLength(fit.interval.lengthMm(), units));
        if(calc::belowPrimarySleeve(layer)) summary+=tr(" (BELOW PRIMARY SLEEVE)");
        if (fit.lockChanged || !fit.coverageFits || fit.installationConflict || fit.fit != calc::SleevingFit::Fits)
            summary += tr(" · Review fit");
        layerLines << summary;
    }
    if (s->protectionLocked)
        layerLines.prepend(tr("Branch sizing locked"));
    m_layerSummary->setText(layerLines.isEmpty() ? tr("No additional layers") : layerLines.join(u'\n'));
    m_bundle->setText(tr("\u00d8 %1").arg(formatLength(bundle.diameterMm, units)));
    m_bundleNote->setVisible(true);
    const auto precise=[units](double mm){return QLocale().toString(mmToUnits(mm,units),'f',4)+u' '+unitsSymbol(units);};
    const auto diameterMargin=h.settings.sleevingDiameterMarginPercent;
    const QString packedBasis=tr("Equivalent packed area (%1% packing): bare %2; bare + %4% margin %3.")
        .arg(h.settings.packingFactor*100,0,'f',1).arg(precise(packed.diameterMm),precise(packed.diameterMm*(1+diameterMargin/100))).arg(diameterMargin,0,'f',1);
    const auto packedReview = u'\n' + tr("Packed-area comparison only.") + u'\n'
        + calc::constructionSleeveReview(*s, library, packed.diameterMm, packed.wireCount, diameterMargin, units);
    QString basis;
    if (bundle.acceptedConstruction)
        basis += u'\n' + tr("Accepted layered estimate: bare %1. Assigned protection fit uses this underlay.").arg(precise(bundle.diameterMm))
            + u'\n' + calc::constructionSleeveReview(*s, library, bundle.diameterMm, bundle.wireCount, diameterMargin, units);
    if (!bundle.acceptedConstruction && h.settings.extra.contains(u"acceptedConstructionPlan")
        && calc::currentAcceptedConstruction(h,library).isEmpty()) {
        const auto saved = h.settings.extra.value(u"acceptedConstructionPlan").toObject();
        for (const auto &entry : saved.value(u"runs").toArray())
            if (entry.toObject().value(u"segments").toArray().contains(s->id)) {
                basis += tr("\nSaved accepted construction needs recalculation after project changes.");
                break;
            }
    }
    if (previewRun) {
        basis += u'\n' + tr("Current layered preview: bare %1.").arg(precise(previewRun->bareOdMm))
            + u'\n' + calc::constructionRevisionLabel(*preview)
            + u'\n' + calc::constructionRunState(h, library, *preview, *previewRun)
            + u'\n' + calc::constructionSleeveReview(*s, library, previewRun->bareOdMm, int(previewRun->wireIds.size()), diameterMargin, units);
    } else if (staleBranch) {
        basis += tr("\nPrevious layered preview is stale. Recalculate before reviewing its sleeve requirement.");
    }
    if (!basis.isEmpty()) basis += u'\n';
    basis += packedBasis + packedReview;
    basis = basis.trimmed();
    if(!bundle.estimatedWireIds.empty())basis+=tr("\n~ %n wire(s) have estimated outside diameters.",nullptr,int(bundle.estimatedWireIds.size()));
    m_bundleNote->setText(basis);

    // Sleeving (plan 8.3). Family: the assigned sleeving's, else the user's pick, else the first.
    const Sleeving *assigned = library.sleeving(s->sleevingId);
    QStringList families;
    for (const auto &entry : library.sleevings) {
        const auto name = calc::sleevingFamilyName(entry);
        if (!families.contains(name)) families << name;
    }
    QString family;
    if (m_familyChoice && (m_familyChoice->isEmpty() || families.contains(*m_familyChoice)))
        family = *m_familyChoice;
    else if (assigned)
        family = calc::sleevingFamilyName(*assigned);
    else if (!families.isEmpty())
        family = families.first();
    const QSignalBlocker b3(m_family), b4(m_size);
    m_family->clear();
    m_family->addItem(tr("None"), QString());
    for (const QString &f : families)
        m_family->addItem(f, f);
    m_family->setCurrentIndex(std::max(0, m_family->findData(family)));
    m_family->setToolTip(m_family->currentText());

    m_size->clear();
    std::vector<const Sleeving *> sizes;
    for (const Sleeving &entry : library.sleevings) {
        if (calc::sleevingFamilyName(entry) == family)
            sizes.push_back(&entry);
    }
    std::sort(sizes.begin(), sizes.end(),
              [](const Sleeving *a, const Sleeving *b) { return a->innerDiameterMm < b->innerDiameterMm; });
    m_size->addItem(family.isEmpty() ? QString() : tr("Choose a size"), QString());
    for (const Sleeving *entry : sizes) {
        // Catalog projections store the ordering number in sizeLabel. The size
        // selector presents dimensions, and the selected article has its own field.
        const auto *record = catalogPartByReference(library,entry->extra.value(u"catalogRef").toString());
        QString text = record ? QString() : entry->sizeLabel;
        const double minimum = entry->extra.value(u"applicationMinMm").toDouble();
        const double maximum = entry->extra.value(u"applicationMaxMm").toDouble();
        if (minimum > 0 && maximum > 0)
            text += tr(" Bundle %1 to %2").arg(formatLength(minimum, units), formatLength(maximum, units));
        else if (entry->innerDiameterMm > 0)
            text += record && entry->recoveredDiameterMm
                ? tr("%1 expanded / %2 recovered").arg(formatLength(entry->innerDiameterMm, units),formatLength(*entry->recoveredDiameterMm, units))
                : tr(" %1 inside").arg(formatLength(entry->innerDiameterMm, units));
        if (record) {
            if (text.isEmpty()) text = tr("Dimensions unavailable");
            text += tr(" (%1)").arg(record->value(u"manufacturer").toString());
        }
        const auto verification = entry->extra.value(u"verification").toString();
        if (entry->approximate && verification != u"source-backed" && verification != u"reviewed")
            text += tr(" - approx.");
        m_size->addItem(text.trimmed(), entry->id);
        if (record) m_size->setItemData(m_size->count()-1,catalogOrderingDisplay(*record),Qt::ToolTipRole);
    }
    if (!s->sleevingId.isEmpty() && m_size->findData(s->sleevingId) < 0)
        m_size->addItem(assigned ? tr("Current assignment retained") : tr("Unresolved assignment retained"), s->sleevingId);
    m_size->setCurrentIndex(std::max(0, m_size->findData(s->sleevingId)));
    m_size->setToolTip(m_size->currentText() + (s->sleevingId.isEmpty() ? QString() : u'\n' + s->sleevingId));
    const auto *article = assigned ? catalogPartByReference(library, assigned->extra.value(u"catalogRef").toString()) : nullptr;
    m_sleevePartNumber->setText(article ? catalogOrderingDisplay(*article)
        : assigned ? tr("Legacy record: %1").arg(assigned->family) : tr("None"));
    const QSignalBlocker passBlock(m_passOver), assemblyBlock(m_assemblySequence);
    m_passOver->setValue(s->extra.value(u"primaryPassOverMm").toDouble());
    m_assemblySequence->setText(s->extra.value(u"primaryAssemblySequence").toString());
    m_passOver->setEnabled(!s->protectionLocked);
    m_assemblySequence->setEnabled(!s->protectionLocked);
    m_family->setEnabled(!s->protectionLocked);
    m_size->setEnabled(!s->protectionLocked && !family.isEmpty());

    const double margin = h.settings.sleevingDiameterMarginPercent;
    const auto ranking = m_maximumProtection->isChecked() ? calc::SleevingSizingPolicy::LargestSnugRecovery
        : calc::SleevingSizingPolicy::SmallestSuitable;
    const auto sleeveReview = calc::reviewPrimarySleeve(*s, library, reviewBundle, margin, family, ranking);
    const auto basisName = previewRun ? tr("current layered preview") : bundle.acceptedConstruction
        ? tr("accepted layered estimate") : tr("packed-area estimate only");
    m_fit->setVisible(!s->sleevingId.isEmpty());
    m_fit->setToolTip(s->sleevingId);
    if (!assigned && !s->sleevingId.isEmpty()) m_fit->setText(tr("Missing sleeve record. Choose a size to reassign."));
    if (assigned) {
        m_fit->setText(tr("%1 %2 (%3). %4").arg(assigned->family, assigned->sizeLabel, basisName,
            calc::primarySleeveFitDescription(sleeveReview)));
        if (staleBranch) m_fit->setText(m_fit->text() + tr("\nLayered preview stale. Recalculate before reviewing the conflict."));
    }
    if (assigned && assigned->approximate && !assigned->extra.contains(u"catalogRef"))
        m_fit->setText(m_fit->text() + tr("\nApproximate sleeve dimensions lack a manufacturer part reference. Review or explicitly reassign."));
    m_recommendedId.clear();
    if (family.isEmpty()) m_recommendation->setText(tr("Add sleeving first."));
    else if(!sleeveReview.stack.primaryMaximumUnderlayMm||!sleeveReview.stack.primaryMinimumUnderlayMm)
        m_recommendation->setText(tr("Missing underlay dimensional data."));
    else {
        const auto &rec = sleeveReview.candidate;
        const auto &reviewStack = sleeveReview.stack;
        const QString needed=formatLength(rec.requiredInnerDiameterMm,units);
        if(!rec.sleeving) m_recommendation->setText(rec.fit==calc::SleevingFit::Unknown?
            tr("Missing sleeve dimensional data for %1.").arg(family):tr("No compatible size in %1.").arg(family));
        else {
            m_recommendedId=rec.sleeving->id;
            const QString underlay = *reviewStack.primaryMinimumUnderlayMm == *reviewStack.primaryMaximumUnderlayMm
                ? formatLength(*reviewStack.primaryMaximumUnderlayMm,units)
                : tr("%1 to %2").arg(formatLength(*reviewStack.primaryMinimumUnderlayMm,units),
                                     formatLength(*reviewStack.primaryMaximumUnderlayMm,units));
            QString text=tr("Recommended size (%1): %2 (underlay %3)").arg(previewRun ? tr("current layered preview") :
                bundle.acceptedConstruction ? tr("accepted layered estimate") : tr("packed-area estimate"), rec.sleeving->sizeLabel,underlay);
            if(!rec.sleeving->extra.contains(u"applicationMinMm"))text+=tr("; needs %1 inside").arg(needed);
            if(s->sleevingId==m_recommendedId)text+=tr("\nRecommended size already assigned.");
            if (s->extra.value(u"primaryPassOverMm").toDouble() <= 0 && rec.sleeving->kind == SleevingKind::HeatShrink)
                text += tr("\nConfirm insertion path and largest obstruction.");
            m_recommendation->setText(text);
        }
    }
    if(s->protectionLocked)m_recommendation->setText(m_recommendation->text()+tr("\nAssignment locked."));
    m_useRecommended->setText(previewRun ? tr("Assign Proposed Size...") : tr("Use Recommended Size"));
    m_useRecommended->setEnabled(!staleBranch && !s->protectionLocked && !m_recommendedId.isEmpty() && m_recommendedId != s->sleevingId);
    for (auto *label : {m_bundleNote, m_sleevePartNumber, m_fit, m_recommendation, m_layerSummary})
        static_cast<WrappedDetailLabel *>(label)->syncHeight();
}

void SegmentPanel::commit()
{
    HarnessModel *model = m_document->model();
    const LayoutSegment *current = model->find<LayoutSegment>(m_id);
    if (!current)
        return;
    const Units units = model->harness().info.units;
    LayoutSegment updated = *current;
    updated.label = m_label->text();
    const QString text = m_length->text();
    const QString shown = current->lengthMm > 0 ? formatLength(current->lengthMm, units, false) : QString();
    if (text != shown) {
        const auto mm = text.trimmed().isEmpty() ? std::optional(0.0) : parseLength(text, units);
        if (!mm) {
            refresh();
            return;
        }
        updated.lengthMm = *mm;
    }
    if (updated != *current) {
        QString error;
        if (auto command = editLayoutSegmentGeometry(model, updated, tr("Edit segment"), error))
            m_document->undoStack()->push(command.release());
        else if (!error.isEmpty()) {
            refresh();
            m_geometry->setText(error);
        }
    }
}

// ---- LayoutNodePanel ------------------------------------------------------------------

LayoutNodePanel::LayoutNodePanel(Document *document, QWidget *parent)
    : QWidget(parent)
    , m_document(document)
    , m_ref(new QComboBox(this))
    , m_segments(new QLabel(this))
    , m_housingBoot(new HousingBootPanel(document, this))
    , m_breakout(new QGroupBox(tr("Branch breakout boot"), this))
    , m_breakoutStatus(new QLabel(m_breakout))
    , m_chooseBreakout(new QPushButton(tr("Choose Breakout Boot…"), m_breakout))
    , m_removeBreakout(new QPushButton(tr("Remove breakout boot"), m_breakout))
{
    m_ref->setAccessibleName(tr("Layout item represents"));
    m_ref->setToolTip(tr("What this point in the layout is: a connector, a splice, a wire end, or a "
                         "plain branch point."));
    auto *form = new QFormLayout(this);
    form->addRow(tr("Represents:"), m_ref);
    form->addRow(tr("Segments:"), m_segments);
    form->addRow(m_housingBoot);
    auto *breakoutLayout = new QVBoxLayout(m_breakout);
    m_breakoutStatus->setWordWrap(true);
    m_breakoutStatus->setAccessibleName(tr("Breakout boot fit"));
    breakoutLayout->addWidget(m_breakoutStatus);
    breakoutLayout->addWidget(m_chooseBreakout);
    breakoutLayout->addWidget(m_removeBreakout);
    form->addRow(m_breakout);
    connect(m_ref, &QComboBox::activated, this, &LayoutNodePanel::commit);
    connect(m_chooseBreakout, &QPushButton::clicked, this, &LayoutNodePanel::chooseBreakoutBoot);
    connect(m_removeBreakout, &QPushButton::clicked, this, [this] {
        auto *model = m_document->model();
        const auto *node = model->find<LayoutNode>(m_id);
        if (!node) return;
        auto edited = *node;
        for (const auto key : {u"breakoutCatalogRef", u"breakoutPartNumber", u"breakoutOpenings", u"breakoutMeasuredOdMm", u"breakoutIncludeInBom"})
            edited.extra.remove(QStringView(key));
        m_document->undoStack()->push(new UpdateEntityCommand<LayoutNode>(model, edited, tr("Remove breakout boot")));
    });
    HarnessModel *model = document->model();
    for (auto signal : {&HarnessModel::entityAdded, &HarnessModel::entityChanged, &HarnessModel::entityRemoved})
        connect(model, signal, this, [this] {
            if (isVisible())
                refresh();
        });
    connect(model, &HarnessModel::libraryChanged, this, &LayoutNodePanel::refresh);
    connect(model, &HarnessModel::settingsChanged, this, &LayoutNodePanel::refresh);
}

void LayoutNodePanel::setNode(const QString &id)
{
    m_id = id;
    refresh();
}

void LayoutNodePanel::refresh()
{
    const Harness &h = m_document->model()->harness();
    const LayoutNode *node = m_document->model()->find<LayoutNode>(m_id);
    m_housingBoot->setConnector(node && node->type == LayoutNodeType::Connector ? node->refId : QString());
    if (!node) {
        m_breakout->hide();
        return;
    }
    QSet<QString> taken;
    for (const LayoutNode &n : h.layoutNodes) {
        if (n.id != m_id)
            taken.insert(n.refId);
        for (const QString &id : n.sharedRefIds)
            taken.insert(id);
    }
    const QSignalBlocker blocker(m_ref);
    m_ref->clear();
    m_ref->addItem(tr("Branch point (nothing)"), QString());
    for (const LayoutRef &ref : layoutRefs(h)) {
        if (!taken.contains(ref.refId))
            m_ref->addItem(ref.label, ref.refId);
    }
    m_ref->setCurrentIndex(std::max(0, m_ref->findData(node->refId)));
    int segments = 0;
    for (const LayoutSegment &s : h.layoutSegments)
        segments += (s.nodeA == m_id || s.nodeB == m_id) ? 1 : 0;
    m_segments->setText(QString::number(segments));
    const auto ref = node->extra.value(u"breakoutCatalogRef").toString();
    m_breakout->setVisible((node->type == LayoutNodeType::Branch && segments >= 3) || !ref.isEmpty());
    m_chooseBreakout->setEnabled(node->type == LayoutNodeType::Branch
        && !catalogBreakoutBoots(m_document->model()->library(), segments).empty());
    m_removeBreakout->setVisible(!ref.isEmpty());
    auto status = tr("Choose a documented part and map the drawing openings to the connected branches.");
    if (!ref.isEmpty()) {
        if (const auto *part = catalogPartByReference(m_document->model()->library(), ref)) {
            const auto fit = calc::evaluateBreakoutBoot(h, m_document->model()->library(), *node, *part);
            status = tr("%1\nInstalled fit: %2").arg(catalogChoiceLabel(*part), fit.condition);
        } else {
            status = tr("%1\nThe saved breakout article is unavailable.").arg(node->extra.value(u"breakoutPartNumber").toString());
        }
    }
    m_breakoutStatus->setText(status);
}

void LayoutNodePanel::chooseBreakoutBoot()
{
    auto *model = m_document->model();
    const auto *node = model->find<LayoutNode>(m_id);
    if (!node || node->type != LayoutNodeType::Branch)
        return;
    const auto id = node->id;
    const auto prior = node->extra.value(u"breakoutCatalogRef").toString();
    QList<const LayoutSegment *> branches;
    for (const auto &segment : model->harness().layoutSegments) {
        if (segment.nodeA == id || segment.nodeB == id)
            branches << &segment;
    }
    std::vector<CatalogChoice> choices;
    for (const auto *part : catalogBreakoutBoots(model->library(), branches.size()))
        choices.push_back({catalogReference(*part), catalogChoiceLabel(*part), *part});
    const auto selected = chooseCatalogPart(this, tr("Choose Breakout Boot"), tr("Select an article for this branch point."),
        tr("Breakout boot choices"), tr("Breakout boot details"), std::move(choices), prior,
        [](const CatalogChoice &choice) {
            return tr("<p>%1</p>%2").arg(choice.record.value(u"description").toString().toHtmlEscaped(), catalogSourceLinks(choice.record));
        });
    if (!selected) return;
    const auto *part = catalogPartByReference(model->library(), *selected);
    const auto *current = model->find<LayoutNode>(id);
    if (!part || !current) return;
    LayoutNode edited = *current;
    const auto labels = breakoutOpeningLabels(*part);
    const auto partNumber = part->value(u"partNumber").toString();
    const auto savedMap = *selected == prior ? edited.extra.value(u"breakoutOpenings").toObject() : QJsonObject{};
    const auto savedDiameters = edited.extra.value(u"breakoutMeasuredOdMm").toObject();
    QDialog mapping(this);
    mapping.setWindowTitle(tr("Map Breakout Openings"));
    auto *form = new QFormLayout(&mapping);
    struct BranchFields {
        QComboBox *opening;
        QDoubleSpinBox *minimum;
        QDoubleSpinBox *maximum;
    };
    QMap<QString, BranchFields> fields;
    for (const auto &branch : model->harness().layoutSegments) {
        if (branch.nodeA != id && branch.nodeB != id) continue;
        auto *field = new QComboBox(&mapping);
        field->addItem(tr("Choose opening"), QString());
        for (const auto &label : labels) field->addItem(label, label);
        field->setCurrentIndex(std::max(0, field->findData(savedMap.value(branch.id).toString())));
        const auto caption = branch.label.isEmpty() ? tr("Branch %1").arg(fields.size() + 1) : branch.label;
        field->setAccessibleName(tr("Opening for %1").arg(caption));
        const auto previouslyMeasured = savedDiameters.value(branch.id).toObject();
        const auto measurement = [&](const QString &name, QJsonValue saved) {
            auto *input = new QDoubleSpinBox(&mapping);
            input->setAccessibleName(name);
            input->setRange(0, 1000);
            input->setDecimals(3);
            input->setSuffix(tr(" mm"));
            input->setSpecialValueText(tr("Unmeasured"));
            input->setValue(saved.toDouble());
            return input;
        };
        auto *min = measurement(tr("Minimum finished OD for %1").arg(caption), previouslyMeasured.value(u"minimum"));
        auto *max = measurement(tr("Maximum finished OD for %1").arg(caption), previouslyMeasured.value(u"maximum"));
        auto *line = new QHBoxLayout;
        line->addWidget(field);
        line->addWidget(min);
        line->addWidget(max);
        form->addRow(caption, line);
        fields.insert(branch.id, {field, min, max});
    }
    auto *include = new QCheckBox(tr("Include this article in the BOM"), &mapping);
    include->setChecked(*selected == prior && edited.extra.value(u"breakoutIncludeInBom").toBool());
    form->addRow(include);
    auto *note = new QLabel(tr("For each leg, enter the measured minimum and maximum finished OD if available. Verify installation geometry before ordering."), &mapping);
    note->setWordWrap(true);
    form->addRow(note);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &mapping);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &mapping, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &mapping, &QDialog::reject);
    const auto readMap = [&] {
        QJsonObject result;
        for (auto it = fields.cbegin(); it != fields.cend(); ++it)
            result[it.key()] = it->opening->currentData().toString();
        return result;
    };
    const auto validate = [&] {
        QSet<QString> chosen;
        bool validDiameters = true;
        for (const auto &field : fields) {
            chosen.insert(field.opening->currentData().toString());
            const double minimum = field.minimum->value(), maximum = field.maximum->value();
            validDiameters &= (minimum == 0 && maximum == 0) || (minimum > 0 && maximum >= minimum);
        }
        buttons->button(QDialogButtonBox::Ok)->setEnabled(validDiameters && chosen.size() == labels.size() && !chosen.contains(QString()));
    };
    for (const auto &field : fields) {
        connect(field.opening, &QComboBox::currentIndexChanged, &mapping, validate);
        connect(field.minimum, &QDoubleSpinBox::valueChanged, &mapping, validate);
        connect(field.maximum, &QDoubleSpinBox::valueChanged, &mapping, validate);
    }
    validate();
    if (mapping.exec() != QDialog::Accepted) return;
    edited.extra[u"breakoutCatalogRef"] = *selected;
    edited.extra[u"breakoutPartNumber"] = partNumber;
    edited.extra[u"breakoutOpenings"] = readMap();
    QJsonObject measuredDiameters;
    for (auto it = fields.cbegin(); it != fields.cend(); ++it) {
        if (it->minimum->value() > 0)
            measuredDiameters[it.key()] = QJsonObject{{QStringLiteral("minimum"), it->minimum->value()},
                                                     {QStringLiteral("maximum"), it->maximum->value()}};
    }
    if (measuredDiameters.isEmpty()) edited.extra.remove(u"breakoutMeasuredOdMm");
    else edited.extra[u"breakoutMeasuredOdMm"] = measuredDiameters;
    edited.extra[u"breakoutIncludeInBom"] = include->isChecked();
    const auto *unchanged = model->find<LayoutNode>(id);
    const auto *stock = catalogPartByReference(model->library(), *selected);
    if (unchanged && stock && breakoutAssignmentMatches(model->harness(), edited, *stock) && edited != *unchanged)
        m_document->undoStack()->push(new UpdateEntityCommand<LayoutNode>(model, edited, tr("Assign breakout boot")));
}

void LayoutNodePanel::commit()
{
    HarnessModel *model = m_document->model();
    const LayoutNode *current = model->find<LayoutNode>(m_id);
    if (!current)
        return;
    LayoutNode updated = *current;
    updated.refId = m_ref->currentData().toString();
    updated.type = LayoutNodeType::Branch;
    for (const LayoutRef &ref : layoutRefs(model->harness())) {
        if (ref.refId == updated.refId)
            updated.type = ref.nodeType;
    }
    if (updated.type == LayoutNodeType::Branch || updated.type == LayoutNodeType::Connector)
        updated.sharedRefIds.clear(); // only splice and free end points share their point
    if (updated != *current)
        m_document->undoStack()->push(new UpdateEntityCommand<LayoutNode>(model, updated, tr("Edit layout node")));
}

// ---- AccessoryPanel ------------------------------------------------------------------

AccessoryPanel::AccessoryPanel(Document *document, QWidget *parent)
    : QWidget(parent)
    , m_document(document)
    , m_kind(new QComboBox(this))
    , m_text(new LabelTextEdit(this))
    , m_partNumber(new QLineEdit(this))
    , m_cover(new QComboBox(this))
    , m_distance(new QLineEdit(this))
    , m_distanceUnits(new QLabel(this))
    , m_distanceNote(new QLabel(this))
    , m_notes(new CommitTextEdit(this))
    , m_labelFields(new QWidget(this))
    , m_sizeClamp(new QPushButton(tr("Review Clamp Size…"), this))
    , m_clampBundleClass(new QComboBox(this))
    , m_catalogStock(new QPushButton(tr("Catalog…"), this))
{
    m_kind->addItem(tr("Label"), int(AccessoryKind::Label));
    m_kind->addItem(tr("Zip tie / strain relief"), int(AccessoryKind::Tie));
    m_kind->setAccessibleName(tr("Accessory kind"));
    m_text->setAccessibleName(tr("Label text"));
    m_text->setPlaceholderText(tr("what is printed, e.g. ECU or a logo"));
    m_partNumber->setAccessibleName(tr("Accessory part number"));
    m_partNumber->setPlaceholderText(tr("label stock or tie part number"));
    m_cover->setAccessibleName(tr("Label cover"));
    m_cover->setToolTip(tr("Protective cover over the label, e.g. clear heat shrink, from the sleeving "
                           "library. Its length is added to the sleeving totals in the BOM."));
    m_distance->setAccessibleName(tr("Distance along the segment"));
    m_distanceNote->setWordWrap(true);
    m_distanceNote->setEnabled(false);

    auto *labelForm = new QFormLayout(m_labelFields);
    labelForm->setContentsMargins(0, 0, 0, 0);
    labelForm->addRow(tr("&Text:"), m_text);
    labelForm->addRow(tr("&Cover:"), m_cover);
    auto *sizing = new QPushButton(tr("Size Label / Clear Cover…"), m_labelFields);
    connect(sizing, &QPushButton::clicked, this, &AccessoryPanel::sizeLabel);
    labelForm->addRow(sizing);

    auto *distanceRow = new QHBoxLayout;
    distanceRow->addWidget(m_distance, 1);
    distanceRow->addWidget(m_distanceUnits);
    auto *form = new QFormLayout;
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->addRow(tr("&Kind:"), m_kind);
    auto *partRow = new QHBoxLayout;
    partRow->addWidget(m_partNumber, 1);
    partRow->addWidget(m_catalogStock);
    auto *partLabel = new QLabel(tr("&Part number:"), this);
    partLabel->setBuddy(m_partNumber);
    form->addRow(partLabel, partRow);
    connect(m_catalogStock, &QPushButton::clicked, this, &AccessoryPanel::chooseCatalogStock);
    form->addRow(m_labelFields);
    form->addRow(m_sizeClamp);
    m_clampBundleClass->addItem(tr("Unknown"), QString());
    m_clampBundleClass->addItem(tr("Soft"), QStringLiteral("soft"));
    m_clampBundleClass->addItem(tr("Hard"), QStringLiteral("hard"));
    m_clampBundleClass->setAccessibleName(tr("Clamp bundle material"));
    form->addRow(tr("Clamp bundle material"), m_clampBundleClass);
    connect(m_clampBundleClass, &QComboBox::activated, this, [this] {
        auto *model = m_document->model();
        const auto *accessory = model->find<LayoutAccessory>(m_id);
        if (!accessory)
            return;
        LayoutAccessory updated = *accessory;
        updated.extra[u"clampBundleClass"] = m_clampBundleClass->currentData().toString();
        if (updated != *accessory)
            m_document->undoStack()->push(new UpdateEntityCommand<LayoutAccessory>(
                model, updated, tr("Set clamp bundle material")));
    });
    connect(m_sizeClamp, &QPushButton::clicked, this, &AccessoryPanel::sizeClamp);
    auto *distanceLabel = new QLabel(tr("&Distance:"), this);
    distanceLabel->setBuddy(m_distance);
    form->addRow(distanceLabel, distanceRow);
    form->addRow(m_distanceNote);
    form->addRow(tr("&Notes:"), m_notes);
    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addStretch();

    m_text->onCommit = [this] { commitLabelText(); };
    for (QLineEdit *edit : {m_partNumber, m_distance})
        connect(edit, &QLineEdit::editingFinished, this, &AccessoryPanel::commit);
    connect(m_kind, &QComboBox::activated, this, &AccessoryPanel::commit);
    connect(m_cover, &QComboBox::activated, this, &AccessoryPanel::commit);
    m_notes->onCommit = [this] { commit(); };
    HarnessModel *model = document->model();
    connect(model, &HarnessModel::entityChanged, this, [this](EntityKind kind, const QString &) {
        if (kind == EntityKind::LayoutAccessory || kind == EntityKind::LayoutSegment || kind == EntityKind::LayoutNode)
            refresh();
    });
    connect(model, &HarnessModel::libraryChanged, this, &AccessoryPanel::refresh);
    connect(model, &HarnessModel::infoChanged, this, &AccessoryPanel::refresh);
}

void AccessoryPanel::setAccessory(const QString &id)
{
    if (m_id != id) {
        commitLabelText();
        m_id = id;
        if (const auto *accessory = m_document->model()->find<LayoutAccessory>(id))
            m_text->setLabelTextIfDifferent(accessory->text);
    }
    refresh();
}

void AccessoryPanel::refresh()
{
    HarnessModel *model = m_document->model();
    const LayoutAccessory *a = model->find<LayoutAccessory>(m_id);
    if (!a)
        return;
    const Harness &h = model->harness();
    const Units units = h.info.units;
    const QSignalBlocker b1(m_kind), b2(m_text), b3(m_partNumber), b4(m_cover), b6(m_distance);
    m_kind->setCurrentIndex(m_kind->findData(int(a->kind)));
    m_labelFields->setVisible(a->kind == AccessoryKind::Label);
    m_sizeClamp->setVisible(a->kind == AccessoryKind::Tie);
    m_clampBundleClass->setVisible(a->kind == AccessoryKind::Tie);
    if (auto *form = qobject_cast<QFormLayout *>(m_clampBundleClass->parentWidget()->layout())) {
        if (auto *label = form->labelForField(m_clampBundleClass))
            label->setVisible(a->kind == AccessoryKind::Tie);
    }
    m_clampBundleClass->setCurrentIndex(std::max(0, m_clampBundleClass->findData(a->extra.value(u"clampBundleClass").toString())));
    const QString chooser = a->kind == AccessoryKind::Label ? tr("Choose Label Stock from Catalog…") : tr("Choose Cable Tie from Catalog…");
    m_catalogStock->setAccessibleName(chooser);
    m_catalogStock->setToolTip(chooser);
    if (!m_text->document()->isModified())
        m_text->setLabelTextIfDifferent(a->text);
    m_partNumber->setText(a->partNumber);
    // Heat shrink first: the usual label cover.
    m_cover->clear();
    m_cover->addItem(tr("None"), QString());
    const Library &library = model->library();
    for (const bool shrink : {true, false}) {
        for (const Sleeving &s : library.sleevings) {
            if ((s.kind == SleevingKind::HeatShrink) == shrink)
                m_cover->addItem(QStringLiteral("%1 %2").arg(s.family, s.sizeLabel), s.id);
        }
    }
    if (!a->coverSleevingId.isEmpty() && m_cover->findData(a->coverSleevingId) < 0)
        m_cover->addItem(tr("%1 (not in library)").arg(a->coverSleevingId), a->coverSleevingId);
    m_cover->setCurrentIndex(m_cover->findData(a->coverSleevingId));
    m_distanceUnits->setText(unitsSymbol(units));
    m_distance->setText(formatLength(a->offsetMm, units, false));
    const LayoutSegment *segment = model->find<LayoutSegment>(a->segmentId);
    const LayoutNode *from = segment ? model->find<LayoutNode>(segment->nodeA) : nullptr;
    QString fromName = from ? layoutRefLabel(h, from->refId) : QString();
    if (fromName.isEmpty())
        fromName = tr("the branch point");
    m_distanceNote->setText(segment && segment->lengthMm > 0
                                ? tr("From %1, along a segment %2 long.").arg(fromName, formatLength(segment->lengthMm, units))
                                : tr("From %1. Give the segment a length to place it by distance.").arg(fromName));
    m_distance->setEnabled(segment && segment->lengthMm > 0);
    m_notes->setTextIfDifferent(a->notes);
}

void AccessoryPanel::commit()
{
    HarnessModel *model = m_document->model();
    const LayoutAccessory *current = model->find<LayoutAccessory>(m_id);
    if (!current)
        return;
    const Units units = model->harness().info.units;
    LayoutAccessory updated = *current;
    updated.kind = AccessoryKind(m_kind->currentData().toInt());
    updated.partNumber = m_partNumber->text().trimmed();
    if (updated.partNumber != current->partNumber || updated.kind != current->kind)
        updated.extra.remove(u"catalogRef");
    updated.coverSleevingId = updated.kind == AccessoryKind::Label ? m_cover->currentData().toString() : QString();
    if (updated.coverSleevingId != current->coverSleevingId) {
        if (updated.coverSleevingId.isEmpty()) {
            // Keep the desired physical length for explicit reattachment,
            // without opting an older unsized label into new cut calculations.
            if (updated.kind == AccessoryKind::Label && current->coverLengthMm > 0) {
                if (updated.extra.value(u"labelSizing").isObject()) {
                    auto sizing = updated.extra.value(u"labelSizing").toObject();
                    sizing[u"coverMm"] = current->coverLengthMm;
                    updated.extra[u"labelSizing"] = sizing;
                } else {
                    updated.extra[u"detachedCoverLengthMm"] = current->coverLengthMm;
                }
            }
            updated.coverLengthMm = 0;
        } else if (current->coverSleevingId.isEmpty()) {
            updated.coverLengthMm = calc::labelSizingState(*current).coverMm.value_or(
                current->extra.value(u"detachedCoverLengthMm").toDouble(current->coverLengthMm));
            updated.extra.remove(u"detachedCoverLengthMm");
        }
    }
    const LayoutSegment *segment = model->find<LayoutSegment>(updated.segmentId);
    if (const auto distance = parseLength(m_distance->text(), units);
        m_distance->text() != formatLength(current->offsetMm, units, false) && distance && segment && segment->lengthMm > 0)
        updated.offsetMm = std::clamp(*distance, 0.0, segment->lengthMm);
    if(updated.offsetMm!=current->offsetMm&&segment)if(auto anchor=calc::storedLabelAnchor(updated)){
        if(auto length=calc::labelSizingState(updated).labelMm)
            if(auto gap=calc::labelAnchorGap(model->harness(),*segment,*anchor,updated.offsetMm,*length);gap&&*gap>=0){
                anchor->gapMm=*gap;calc::storeLabelAnchor(updated,anchor);
            }
    }
    updated.notes = m_notes->toPlainText();
    if (updated != *current)
        m_document->undoStack()->push(new UpdateEntityCommand<LayoutAccessory>(
            model, updated, updated.kind == AccessoryKind::Label ? tr("Edit label") : tr("Edit tie")));
    else
        refresh(); // undo invalid input
}

void AccessoryPanel::commitLabelText()
{
    if (!m_text->document()->isModified()) return;
    auto *model = m_document->model();
    const auto *current = model->find<LayoutAccessory>(m_id);
    if (!current || current->kind != AccessoryKind::Label) return;
    const auto text = m_text->labelText();
    m_text->document()->setModified(false);
    if (text == current->text) return;
    auto edited = *current;
    edited.text = text;
    m_document->undoStack()->push(new UpdateEntityCommand<LayoutAccessory>(model, edited, tr("Edit label text")));
}

void AccessoryPanel::chooseCatalogStock()
{
    auto *model = m_document->model();
    const auto *current = model->find<LayoutAccessory>(m_id);
    if (!current) return;
    const auto kind = current->kind;
    const auto id = current->id;
    const bool label = kind == AccessoryKind::Label;
    const QString title = label ? tr("Choose Label Stock from Catalog") : tr("Choose Cable Tie from Catalog");
    const auto candidates = catalogAccessoryParts(model->library(), kind);
    if (candidates.empty()) {
        QMessageBox::information(this, title, tr("No unambiguous matching stock records in the Parts Library. Manual part-number entry is still available."));
        return;
    }
    std::vector<CatalogChoice> rows;
    for(const auto *part:candidates) rows.push_back({catalogReference(*part),catalogChoiceLabel(*part),*part});
    const auto selection=chooseCatalogPart(this,title,tr("Choose an exact manufacturer part. Existing placement and settings will not change."),
        tr("Accessory catalog stock"),tr("Accessory catalog source and stock information"),std::move(rows),
        current->extra.value(u"catalogRef").toString(),[&](const CatalogChoice &choice){
        const auto &part=choice.record;
        QString html = QStringLiteral("<h3>%1</h3><p>%2</p><p>%3</p>")
            .arg(choice.label.toHtmlEscaped(), tr("Evidence: %1").arg(part.value(u"verification").toString()).toHtmlEscaped(),
                 (label ? tr("Stock identity only. Label text, placement, cover and sizing remain unchanged; verify print and fit requirements.")
                        : tr("One placed tie is one BOM piece. Check fit and installation independently.")).toHtmlEscaped());
        if (!label && part.value(u"packageQuantity").isDouble())
            html += QStringLiteral("<p>%1</p>").arg(tr("Package quantity: %1 (procurement information, not placement quantity).")
                .arg(part.value(u"packageQuantity").toDouble()).toHtmlEscaped());
        return html+catalogSourceLinks(part);
    });
    if(!selection) return;
    current = model->find<LayoutAccessory>(id);
    if (!current || current->kind != kind) return;
    const auto ref = *selection;
    const auto choices = catalogAccessoryParts(model->library(), kind);
    const auto it = std::find_if(choices.begin(), choices.end(), [&](const auto *part) { return catalogReference(*part) == ref; });
    if (it == choices.end()) return;
    LayoutAccessory updated = *current;
    updated.partNumber = (*it)->value(u"partNumber").toString();
    updated.extra[u"catalogRef"] = ref;
    if (updated != *current)
        m_document->undoStack()->push(new UpdateEntityCommand<LayoutAccessory>(model, updated,
            label ? tr("Assign label stock") : tr("Assign cable tie")));
}

void AccessoryPanel::sizeLabel()
{
    commitLabelText();
    sizeLabelAndCover(m_document,m_id,this);
}

void AccessoryPanel::sizeClamp()
{
    auto *model = m_document->model();
    const auto *a = model->find<LayoutAccessory>(m_id);
    const auto *segment = a ? model->find<LayoutSegment>(a->segmentId) : nullptr;
    if (!a || !segment || a->kind != AccessoryKind::Tie) return;
    const auto &h = model->harness();
    const auto &library = model->library();
    const auto usage = calc::wiresBySegment(h, calc::LayoutGraph(h));
    const auto stack = calc::evaluateProtection(*segment, library, calc::protectionBundleDiameter(h, library, *segment, usage.value(segment->id)),
                                                h.settings.sleevingDiameterMarginPercent);
    const auto local = calc::localProtectionDiameter(stack, a->offsetMm, a->offsetMm);
    auto candidates = catalogClampParts(library);
    if (candidates.empty()) {
        QMessageBox::information(this, tr("Clamp sizing"), tr("No clamp records. Add documented parts to the Mounting Hardware library."));
        return;
    }
    const QString bundleClass = a->extra.value(u"clampBundleClass").toString();
    const auto fit = [&](const QJsonObject &part) { return calc::clampDiameterFit(part, local, bundleClass); };
    std::stable_sort(candidates.begin(), candidates.end(), [&](const auto *lhs, const auto *rhs) {
        return fit(*lhs) == calc::SleevingFit::Fits && fit(*rhs) != calc::SleevingFit::Fits;
    });
    std::vector<CatalogChoice> rows;
    for (const auto *p : candidates) {
        const auto f = fit(*p);
        const QString status = f == calc::SleevingFit::Fits ? tr("OD range passes") : f == calc::SleevingFit::TooSmall ? tr("Too small")
            : f == calc::SleevingFit::BelowApplicationRange ? tr("Too loose") : tr("Fit unknown");
        rows.push_back({catalogReference(*p),catalogChoiceLabel(*p)+tr(" — %1").arg(status),*p});
    }
    const QString od = local.minimumMm && local.maximumMm ? tr("%1–%2 mm%3").arg(*local.minimumMm, 0, 'g', 6).arg(*local.maximumMm, 0, 'g', 6)
        .arg(local.estimated ? tr(" (estimated)") : QString()) : tr("unknown");
    const auto id=a->id;
    const auto selection=chooseCatalogPart(this,tr("Clamp diameter review"),
        tr("Local protected OD: %1. Choose an actual clamp only if intended; a cable tie is a different stock type. Check mounting, temperature, footprint and loads separately.").arg(od),
        tr("Clamp catalog choices"),tr("Clamp catalog source and fit information"),std::move(rows),
        a->extra.value(u"catalogRef").toString(),[&](const CatalogChoice &choice){
            return QStringLiteral("<h3>%1</h3><p>%2</p>").arg(choice.label.toHtmlEscaped(),
                tr("Evidence: %1. An explicit selection does not establish fit.").arg(choice.record.value(u"verification").toString()).toHtmlEscaped())
                +catalogSourceLinks(choice.record);
        });
    if(!selection)return;
    a=model->find<LayoutAccessory>(id);
    const auto *chosen=catalogPartByReference(model->library(),*selection);
    if(!a||a->kind!=AccessoryKind::Tie||!chosen||chosen->value(u"type").toString()!=u"clamp") return;
    LayoutAccessory updated = *a;
    updated.partNumber = chosen->value(u"partNumber").toString();
    updated.extra[u"catalogRef"] = catalogReference(*chosen);
    if(updated!=*a)m_document->undoStack()->push(new UpdateEntityCommand<LayoutAccessory>(model, updated, tr("Assign clamp")));
}

} // namespace tbh::app
