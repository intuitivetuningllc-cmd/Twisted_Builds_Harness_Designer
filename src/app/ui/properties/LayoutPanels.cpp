// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/properties/LayoutPanels.h"

#include "Document.h"
#include "calc/Bundle.h"
#include "calc/Protection.h"
#include "calc/WireLength.h"
#include "commands/EntityCommands.h"
#include "model/Queries.h"
#include "model/Library.h"
#include "io/CatalogCsv.h"
#include "ui/Format.h"
#include "ui/ProtectionDialog.h"
#include "ui/properties/PanelWidgets.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QMessageBox>
#include <QInputDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QJsonArray>
#include <QLineEdit>
#include <QGroupBox>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSet>
#include <QTextBrowser>
#include <QLocale>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace tbh::app {

// ---- SegmentPanel -------------------------------------------------------------------

SegmentPanel::SegmentPanel(Document *document, QWidget *parent)
    : QWidget(parent)
    , m_document(document)
    , m_length(new QLineEdit(this))
    , m_units(new QLabel(this))
    , m_label(new QLineEdit(this))
    , m_wireCount(new QLabel(this))
    , m_wires(new QListWidget(this))
    , m_bundle(new QLabel(this))
    , m_bundleNote(new QLabel(this))
    , m_family(new QComboBox(this))
    , m_size(new QComboBox(this))
    , m_fit(new QLabel(this))
    , m_recommendation(new QLabel(this))
    , m_useRecommended(new QPushButton(tr("Use"), this))
    , m_addOnSleeving(new QCheckBox(tr("&Added in this build (count in BOM)"), this))
    , m_layerSummary(new QLabel(this))
    , m_manageLayers(new QPushButton(tr("Manage Layers…"), this))
{
    m_length->setPlaceholderText(tr("enter the branch length"));
    m_length->setToolTip(tr("Measured branch length. The drawing is not to scale; this value is used "
                            "for wire lengths."));
    m_label->setPlaceholderText(tr("optional, e.g. Trunk"));
    m_length->setAccessibleName(tr("Segment length"));
    m_wires->setAccessibleName(tr("Wires through this segment"));
    m_family->setAccessibleName(tr("Sleeving type"));
    m_size->setAccessibleName(tr("Sleeving size"));
    auto *lengthRow = new QHBoxLayout;
    lengthRow->addWidget(m_length, 1);
    lengthRow->addWidget(m_units);
    auto *form = new QFormLayout;
    form->addRow(tr("Length:"), lengthRow);
    form->addRow(tr("&Label:"), m_label);
    QFont bold = m_bundle->font();
    bold.setBold(true);
    m_bundle->setFont(bold);
    for (QLabel *label : {m_bundleNote, m_fit, m_recommendation})
        label->setWordWrap(true);
    m_bundle->setToolTip(tr("Bundle diameter D = sqrt(sum of wire OD\u00b2 / packing factor)."));
    form->addRow(tr("Bundle:"), m_bundle);
    form->addRow(m_bundleNote);

    auto *sleeving = new QGroupBox(tr("Sleeving"), this);
    auto *sleevingForm = new QFormLayout(sleeving);
    sleevingForm->addRow(tr("Type:"), m_family);
    sleevingForm->addRow(tr("Size:"), m_size);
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
    auto *addLayer = new QPushButton(tr("Add Additional Protection Layer…"), layers);
    layerLayout->addWidget(addLayer);
    connect(m_manageLayers, &QPushButton::clicked, this, [this] { manageProtectionLayers(m_document, m_id, this); });
    connect(addLayer, &QPushButton::clicked, this, [this] { manageProtectionLayers(m_document, m_id, this, true); });

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(sleeving);
    layout->addWidget(layers);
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
    connect(m_useRecommended, &QPushButton::clicked, this, [this] { assignSleeving(m_recommendedId); });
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
    const calc::BundleDiameter bundle = calc::bundleDiameter(h, library, usage);
    const auto stack = calc::evaluateProtection(*s, library, bundle, h.settings.sleevingDiameterMarginPercent);
    QStringList layerLines;
    for (size_t i = 0; i < stack.layers.size(); ++i) {
        const auto &fit = stack.layers[i];
        const auto &layer = s->protectionLayers[i];
        const auto *part = library.sleeving(layer.sleevingId);
        QString summary = tr("%1. %2 · %3 covered").arg(i + 1)
            .arg(part ? part->family + u' ' + part->sizeLabel : layer.sleevingId, formatLength(fit.interval.lengthMm(), units));
        if (fit.lockChanged || !fit.coverageFits || fit.installationConflict || fit.fit != calc::SleevingFit::Fits)
            summary += tr(" · Review fit");
        layerLines << summary;
    }
    if (s->protectionLocked)
        layerLines.prepend(tr("Branch sizing locked"));
    m_layerSummary->setText(layerLines.isEmpty() ? tr("No additional layers") : layerLines.join(u'\n'));
    m_bundle->setText(tr("\u00d8 %1").arg(formatLength(bundle.diameterMm, units)));
    m_bundleNote->setVisible(!bundle.estimatedWireIds.empty());
    m_bundleNote->setText(tr("~ %n wire(s) have no outer diameter in the parts library for their type and "
                             "gauge; their size is estimated from the gauge.",
                             nullptr, int(bundle.estimatedWireIds.size())));

    // Sleeving (plan 8.3). Family: the assigned sleeving's, else the user's pick, else the first.
    const Sleeving *assigned = library.sleeving(s->sleevingId);
    const QStringList families = library.sleevingFamilies();
    QString family;
    if (m_familyChoice && (m_familyChoice->isEmpty() || families.contains(*m_familyChoice)))
        family = *m_familyChoice;
    else if (assigned)
        family = assigned->family;
    else if (!families.isEmpty())
        family = families.first();
    const QSignalBlocker b3(m_family), b4(m_size);
    m_family->clear();
    m_family->addItem(tr("None"), QString());
    for (const QString &f : families)
        m_family->addItem(f, f);
    m_family->setCurrentIndex(std::max(0, m_family->findData(family)));

    m_size->clear();
    std::vector<const Sleeving *> sizes;
    for (const Sleeving &entry : library.sleevings) {
        if (entry.family == family)
            sizes.push_back(&entry);
    }
    std::sort(sizes.begin(), sizes.end(),
              [](const Sleeving *a, const Sleeving *b) { return a->innerDiameterMm < b->innerDiameterMm; });
    m_size->addItem(family.isEmpty() ? QString() : tr("Choose a size"), QString());
    for (const Sleeving *entry : sizes) {
        QString text = entry->sizeLabel;
        const double minimum = entry->extra.value(u"applicationMinMm").toDouble();
        const double maximum = entry->extra.value(u"applicationMaxMm").toDouble();
        if (minimum > 0 && maximum > 0)
            text = tr("%1 (bundle %2 to %3)").arg(text, formatLength(minimum, units), formatLength(maximum, units));
        else if (entry->innerDiameterMm > 0)
            text = tr("%1 (%2 inside)").arg(text, formatLength(entry->innerDiameterMm, units));
        if (entry->approximate)
            text += tr(" - approx.");
        m_size->addItem(text, entry->id);
    }
    m_size->setCurrentIndex(std::max(0, m_size->findData(s->sleevingId)));
    m_family->setEnabled(!s->protectionLocked);
    m_size->setEnabled(!s->protectionLocked && !family.isEmpty());

    const double margin = h.settings.sleevingDiameterMarginPercent;
    m_fit->setVisible(assigned != nullptr);
    if (assigned) {
        switch (calc::checkSleeving(*assigned, bundle.diameterMm, margin)) {
        case calc::SleevingFit::Fits:
            m_fit->setText(tr("Assigned %1 %2 fits.").arg(assigned->family, assigned->sizeLabel));
            break;
        case calc::SleevingFit::TooSmall:
            m_fit->setText(tr("Assigned %1 %2 is too small for this bundle.").arg(assigned->family, assigned->sizeLabel));
            break;
        case calc::SleevingFit::ShrinkTooLoose:
            m_fit->setText(tr("Assigned %1 %2 fits over the bundle but will not shrink tight on it.")
                               .arg(assigned->family, assigned->sizeLabel));
            break;
        case calc::SleevingFit::BelowApplicationRange:
            m_fit->setText(tr("The bundle is below the application diameter range for %1.").arg(assigned->sizeLabel));
            break;
        case calc::SleevingFit::Unknown:
            m_fit->setText(tr("Fit is unknown for %1. Check the bundle dimensions and manufacturer data.").arg(assigned->sizeLabel));
            break;
        }
    }

    m_recommendedId.clear();
    if (family.isEmpty() || usage.empty()) {
        m_recommendation->setText(usage.empty() ? tr("No wires pass through this segment yet.")
                                                : tr("Pick a sleeving type to get a size recommendation."));
    } else {
        const calc::SleevingRecommendation rec = calc::recommendSleeving(library, family, bundle.diameterMm, margin);
        const QString needed = formatLength(rec.requiredInnerDiameterMm, units);
        if (!rec.sleeving) {
            const bool catalog = std::any_of(sizes.begin(), sizes.end(),
                [](const Sleeving *sleeving) { return sleeving->extra.contains(u"catalogRef"); });
            m_recommendation->setText(catalog ? tr("No compatible size with sufficient fit data in %1.").arg(family)
                : tr("Nothing in %1 is big enough (needs %2 inside).").arg(family, needed));
        } else {
            m_recommendedId = rec.sleeving->id;
            QString text = tr("Recommended: %1 (needs %2 inside, %3 % margin).")
                               .arg(rec.sleeving->sizeLabel, needed)
                               .arg(QLocale().toString(margin));
            if (rec.fit == calc::SleevingFit::ShrinkTooLoose)
                text += QLatin1Char(' ') + tr("It will not shrink tight on this bundle.");
            if (rec.sleeving->extra.contains(u"applicationMinMm") && rec.sleeving->extra.contains(u"applicationMaxMm"))
                text = tr("Recommended: %1 (within the manufacturer application range).").arg(rec.sleeving->sizeLabel);
            if (rec.sleeving->approximate && !rec.sleeving->extra.contains(u"catalogRef"))
                text += QLatin1Char(' ') + tr("Catalog size is approximate.");
            m_recommendation->setText(text);
        }
    }
    m_useRecommended->setEnabled(!s->protectionLocked && !m_recommendedId.isEmpty() && m_recommendedId != s->sleevingId);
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
    if (updated != *current)
        m_document->undoStack()->push(new UpdateEntityCommand<LayoutSegment>(model, updated, tr("Edit segment")));
}

// ---- LayoutNodePanel ------------------------------------------------------------------

LayoutNodePanel::LayoutNodePanel(Document *document, QWidget *parent)
    : QWidget(parent)
    , m_document(document)
    , m_ref(new QComboBox(this))
    , m_segments(new QLabel(this))
{
    m_ref->setToolTip(tr("What this point in the layout is: a connector, a splice, a wire end, or a "
                         "plain branch point."));
    auto *form = new QFormLayout(this);
    form->addRow(tr("Represents:"), m_ref);
    form->addRow(tr("Segments:"), m_segments);
    connect(m_ref, &QComboBox::activated, this, &LayoutNodePanel::commit);
    HarnessModel *model = document->model();
    for (auto signal : {&HarnessModel::entityAdded, &HarnessModel::entityChanged, &HarnessModel::entityRemoved})
        connect(model, signal, this, [this] {
            if (isVisible())
                refresh();
        });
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
    if (!node)
        return;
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
    , m_text(new QLineEdit(this))
    , m_partNumber(new QLineEdit(this))
    , m_cover(new QComboBox(this))
    , m_coverLength(new QLineEdit(this))
    , m_coverUnits(new QLabel(this))
    , m_distance(new QLineEdit(this))
    , m_distanceUnits(new QLabel(this))
    , m_distanceNote(new QLabel(this))
    , m_notes(new CommitTextEdit(this))
    , m_labelFields(new QWidget(this))
    , m_sizeClamp(new QPushButton(tr("Review Clamp Size…"), this))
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
    m_coverLength->setAccessibleName(tr("Cover length"));
    m_distance->setAccessibleName(tr("Distance along the segment"));
    m_distanceNote->setWordWrap(true);
    m_distanceNote->setEnabled(false);

    auto *coverLengthRow = new QHBoxLayout;
    coverLengthRow->addWidget(m_coverLength, 1);
    coverLengthRow->addWidget(m_coverUnits);
    auto *labelForm = new QFormLayout(m_labelFields);
    labelForm->setContentsMargins(0, 0, 0, 0);
    labelForm->addRow(tr("&Text:"), m_text);
    labelForm->addRow(tr("&Cover:"), m_cover);
    labelForm->addRow(tr("Cover length:"), coverLengthRow);
    auto *sizing = new QPushButton(tr("Size Label / Clear Cover…"), m_labelFields);
    connect(sizing, &QPushButton::clicked, this, &AccessoryPanel::sizeLabel);
    labelForm->addRow(sizing);

    auto *distanceRow = new QHBoxLayout;
    distanceRow->addWidget(m_distance, 1);
    distanceRow->addWidget(m_distanceUnits);
    auto *form = new QFormLayout;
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
    connect(m_sizeClamp, &QPushButton::clicked, this, &AccessoryPanel::sizeClamp);
    auto *distanceLabel = new QLabel(tr("&Distance:"), this);
    distanceLabel->setBuddy(m_distance);
    form->addRow(distanceLabel, distanceRow);
    form->addRow(m_distanceNote);
    form->addRow(tr("&Notes:"), m_notes);
    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addStretch();

    for (QLineEdit *edit : {m_text, m_partNumber, m_coverLength, m_distance})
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
    m_id = id;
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
    const QSignalBlocker b1(m_kind), b2(m_text), b3(m_partNumber), b4(m_cover), b5(m_coverLength), b6(m_distance);
    m_kind->setCurrentIndex(m_kind->findData(int(a->kind)));
    m_labelFields->setVisible(a->kind == AccessoryKind::Label);
    m_sizeClamp->setVisible(a->kind == AccessoryKind::Tie);
    const QString chooser = a->kind == AccessoryKind::Label ? tr("Choose Label Stock from Catalog…") : tr("Choose Cable Tie from Catalog…");
    m_catalogStock->setAccessibleName(chooser);
    m_catalogStock->setToolTip(chooser);
    m_text->setText(a->text);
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
    m_coverLength->setText(a->coverLengthMm > 0 ? formatLength(a->coverLengthMm, units, false) : QString());
    m_coverLength->setEnabled(!a->coverSleevingId.isEmpty());
    m_coverUnits->setText(unitsSymbol(units));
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
    updated.text = m_text->text().trimmed();
    updated.partNumber = m_partNumber->text().trimmed();
    if (updated.partNumber != current->partNumber || updated.kind != current->kind)
        updated.extra.remove(u"catalogRef");
    updated.coverSleevingId = updated.kind == AccessoryKind::Label ? m_cover->currentData().toString() : QString();
    if (updated.coverSleevingId.isEmpty()) {
        updated.coverLengthMm = 0;
    } else if (m_coverLength->text() == (current->coverLengthMm > 0 ? formatLength(current->coverLengthMm, units, false) : QString())) {
        // Preserve full stored precision on unrelated property changes.
    } else if (m_coverLength->text().trimmed().isEmpty()) {
        updated.coverLengthMm = 0;
    } else if (const auto length = parseLength(m_coverLength->text(), units); length && *length >= 0) {
        updated.coverLengthMm = *length;
    }
    const LayoutSegment *segment = model->find<LayoutSegment>(updated.segmentId);
    if (const auto distance = parseLength(m_distance->text(), units);
        m_distance->text() != formatLength(current->offsetMm, units, false) && distance && segment && segment->lengthMm > 0)
        updated.offsetMm = std::clamp(*distance, 0.0, segment->lengthMm);
    updated.notes = m_notes->toPlainText();
    if (updated != *current)
        m_document->undoStack()->push(new UpdateEntityCommand<LayoutAccessory>(
            model, updated, updated.kind == AccessoryKind::Label ? tr("Edit label") : tr("Edit tie")));
    else
        refresh(); // undo invalid input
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
    QDialog dialog(this);
    dialog.setWindowTitle(title);
    auto *form = new QVBoxLayout(&dialog);
    auto *parts = new QComboBox(&dialog);
    parts->setAccessibleName(tr("Accessory catalog stock"));
    parts->addItem(tr("Choose exact stock"), QString());
    for (const auto *part : candidates) {
        const auto text = QStringLiteral("%1 — %2 — %3 (%4)")
            .arg(part->value(u"manufacturer").toString(), part->value(u"partNumber").toString(),
                 part->value(u"description").toString(), part->value(u"type").toString());
        parts->addItem(text, catalogReference(*part));
    }
    form->addWidget(parts);
    auto *details = new QTextBrowser(&dialog);
    details->setAccessibleName(tr("Accessory catalog source and stock information"));
    details->setOpenExternalLinks(true);
    form->addWidget(details, 1);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addWidget(buttons);
    const auto update = [&] {
        const auto *part = catalogPartByReference(model->library(), parts->currentData().toString());
        buttons->button(QDialogButtonBox::Ok)->setEnabled(part != nullptr);
        if (!part) {
            details->setPlainText(tr("Choose an exact manufacturer part. Existing placement and settings will not change."));
            return;
        }
        QString html = QStringLiteral("<h3>%1</h3><p>%2</p><p>%3</p>")
            .arg(parts->currentText().toHtmlEscaped(), tr("Evidence: %1").arg(part->value(u"verification").toString()).toHtmlEscaped(),
                 (label ? tr("Stock identity only. Label text, placement, cover and sizing remain unchanged; verify print and fit requirements.")
                        : tr("One placed tie is one BOM piece. Check fit and installation independently.")).toHtmlEscaped());
        if (!label && part->value(u"packageQuantity").isDouble())
            html += QStringLiteral("<p>%1</p>").arg(tr("Package quantity: %1 (procurement information, not placement quantity).")
                .arg(part->value(u"packageQuantity").toDouble()).toHtmlEscaped());
        QSet<QString> seen;
        const auto link = [&](const QString &url, const QString &caption) {
            if (!io::catalog::isWebUrl(url) || seen.contains(url)) return;
            seen.insert(url);
            html += QStringLiteral("<p><a href=\"%1\">%2</a></p>").arg(url.toHtmlEscaped(), caption.toHtmlEscaped());
        };
        link(part->value(u"productUrl").toString(), tr("Manufacturer product page"));
        link(part->value(u"datasheetUrl").toString(), tr("Datasheet"));
        for (const auto &value : part->value(u"sources").toArray()) {
            const auto source = value.toObject();
            const auto caption = source.value(u"title").toString(tr("Technical source"));
            link(source.value(u"currentUrl").toString(), caption);
            link(source.value(u"url").toString(), caption);
        }
        if (seen.isEmpty()) html += QStringLiteral("<p>%1</p>").arg(tr("No documentation link recorded.").toHtmlEscaped());
        details->setHtml(html);
    };
    connect(parts, &QComboBox::currentIndexChanged, &dialog, update);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    parts->setCurrentIndex(std::max(0, parts->findData(current->extra.value(u"catalogRef").toString())));
    update();
    dialog.resize(720, 360);
    if (dialog.exec() != QDialog::Accepted) return;
    current = model->find<LayoutAccessory>(id);
    if (!current || current->kind != kind) return;
    const auto ref = parts->currentData().toString();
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
    auto *model = m_document->model();
    const auto *current = model->find<LayoutAccessory>(m_id);
    const auto *segment = current ? model->find<LayoutSegment>(current->segmentId) : nullptr;
    if (!current || !segment || current->kind != AccessoryKind::Label) return;
    const auto &h = model->harness();
    const auto &library = model->library();
    const auto usage = calc::wiresBySegment(h, calc::LayoutGraph(h));
    const auto stack = calc::evaluateProtection(*segment, library, calc::bundleDiameter(h, library, usage.value(segment->id)),
                                                h.settings.sleevingDiameterMarginPercent);
    const auto existing = current->extra.value(u"labelSizing").toObject();
    const auto units = h.info.units;
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Size label and clear cover"));
    auto *form = new QFormLayout(&dialog);
    auto *help = new QLabel(tr("Measure the actual printed legend. Default finished label = 125% of legend; cover = 125% of label. "
                               "Cover fit is independent of length. Review the selected part before applying."), &dialog);
    help->setWordWrap(true);
    form->addRow(help);
    const auto lengthInput = [&](const QString &caption, QStringView key) {
        const auto v = existing.value(key);
        auto *edit = new QLineEdit(v.isDouble() ? formatLength(v.toDouble(), units, false) : QString(), &dialog);
        form->addRow(tr("%1 (%2)").arg(caption, unitsSymbol(units)), edit);
        return edit;
    };
    auto *legend = lengthInput(tr("Measured printed legend length"), u"legendMm");
    auto *length = lengthInput(tr("Finished label length (blank = suggested)"), u"labelMm");
    auto *cover = new QLineEdit(current->coverLengthMm > 0 ? formatLength(current->coverLengthMm, units, false) : QString(), &dialog);
    form->addRow(tr("Finished cover length (blank = suggested) (%1)").arg(unitsSymbol(units)), cover);
    auto *build = lengthInput(tr("Maximum radial label build including overlap"), u"radialBuildMm");
    auto *measured = lengthInput(tr("Measured maximum OD over label (optional)"), u"measuredCoveredOdMm");
    auto *minimum = lengthInput(tr("Measured minimum OD at cover ends (optional)"), u"measuredMinimumOdMm");
    auto *clearance = lengthInput(tr("Maximum OD tube must pass"), u"clearanceMm");
    auto *temperature = new QLineEdit(existing.value(u"temperatureC").isDouble() ? QLocale().toString(existing.value(u"temperatureC").toDouble()) : QString(), &dialog);
    form->addRow(tr("Expected service temperature (°C)"), temperature);
    auto *parts = new QComboBox(&dialog);
    auto *summary = new QLabel(&dialog);
    summary->setWordWrap(true);
    summary->setMinimumWidth(440);
    form->addRow(tr("Clear heat-shrink part"), parts);
    form->addRow(summary);
    const auto getLength = [&](QLineEdit *edit, QStringView key) -> std::optional<double> {
        if (!edit->isModified() && existing.value(key).isDouble()) return existing.value(key).toDouble();
        return parseLength(edit->text(), units);
    };
    const auto draft = [&]() -> std::optional<LayoutAccessory> {
        const auto textMm = getLength(legend, u"legendMm");
        if (!textMm || *textMm <= 0) return {};
        const auto labelMm = length->text().trimmed().isEmpty() ? std::optional(*textMm * 1.25) : getLength(length, u"labelMm");
        if (!labelMm || *labelMm < *textMm) return {};
        const auto coverMm = cover->text().trimmed().isEmpty() ? std::optional(*labelMm * 1.25)
            : !cover->isModified() ? std::optional(current->coverLengthMm) : parseLength(cover->text(), units);
        if (!coverMm || *coverMm < *labelMm) return {};
        QJsonObject info{{QStringLiteral("legendMm"), *textMm}, {QStringLiteral("labelMm"), *labelMm},
                         {QStringLiteral("legendText"), current->text}};
        for (const auto &[edit, key] : {std::pair{build, QStringView(u"radialBuildMm")},
                                        std::pair{measured, QStringView(u"measuredCoveredOdMm")},
                                        std::pair{minimum, QStringView(u"measuredMinimumOdMm")},
                                        std::pair{clearance, QStringView(u"clearanceMm")}}) {
            if (edit->text().trimmed().isEmpty()) continue;
            const auto v = getLength(edit, key);
            if (!v || *v < 0 || (*v == 0 && key != u"radialBuildMm")) return {};
            info[key.toString()] = *v;
        }
        if (info.contains(u"measuredMinimumOdMm") && (!info.contains(u"measuredCoveredOdMm")
            || info.value(u"measuredMinimumOdMm").toDouble() > info.value(u"measuredCoveredOdMm").toDouble())) return {};
        if (!temperature->text().trimmed().isEmpty()) {
            bool ok = false;
            const double v = QLocale().toDouble(temperature->text(), &ok);
            if (!ok || !std::isfinite(v)) return {};
            info[u"temperatureC"] = v;
        }
        LayoutAccessory result = *current;
        result.coverLengthMm = *coverMm;
        result.extra[u"labelSizing"] = info;
        if (result.offsetMm - *coverMm / 2 < 0 || result.offsetMm + *coverMm / 2 > segment->lengthMm) return {};
        return result;
    };
    const auto optionalField = [](const QJsonObject &o, QStringView key) -> std::optional<double> {
        return o.value(key).isDouble() ? std::optional(o.value(key).toDouble()) : std::nullopt;
    };
    const auto fit = [&](const QJsonObject &record, const LayoutAccessory &a) {
        const auto info = a.extra.value(u"labelSizing").toObject();
        return calc::clearCoverFit(record, calc::labelUnderlay(a, stack), optionalField(info, u"clearanceMm"),
                                   optionalField(info, u"temperatureC"), h.settings.sleevingDiameterMarginPercent);
    };
    const auto refresh = [&] {
        const auto a = draft();
        const auto id = parts->currentData().toString();
        const QSignalBlocker blocker(parts);
        parts->clear();
        parts->addItem(tr("No selection — keep existing cover"), QString());
        std::vector<const QJsonObject *> options;
        for (const auto &p : library.catalogParts)
            if (p.value(u"type").toString() == u"shrink-tubing" && p.value(u"optical").toString() == u"clear"
                && library.sleeving(catalogReference(p))) options.push_back(&p);
        std::stable_sort(options.begin(), options.end(), [&](const auto *lhs, const auto *rhs) {
            const bool l = a && fit(*lhs, *a).isEmpty(); const bool r = a && fit(*rhs, *a).isEmpty();
            return l != r ? l : lhs->value(u"expandedMm").toDouble() < rhs->value(u"expandedMm").toDouble();
        });
        for (const auto *p : options) {
            const auto reason = a ? fit(*p, *a) : tr("Enter sizing inputs");
            parts->addItem(tr("%1 %2 %3 — %4").arg(p->value(u"manufacturer").toString(), p->value(u"family").toString(),
                p->value(u"partNumber").toString(), reason.isEmpty() ? tr("Documented checks pass") : reason), catalogReference(*p));
        }
        const int selected = parts->findData(id.isEmpty() ? current->coverSleevingId : id);
        parts->setCurrentIndex(std::max(0, selected));
    };
    const auto updateSummary = [&] {
        auto a = draft();
        if (!a) { summary->setText(tr("Enter valid lengths; center the label where the entire cover fits the branch.")); return; }
        const auto id = parts->currentData().toString();
        if (!id.isEmpty()) a->coverSleevingId = id;
        const auto info = a->extra.value(u"labelSizing").toObject();
        const auto local = calc::labelUnderlay(*a, stack);
        QString result = tr("Finished label %1; finished cover %2; local OD %3 to %4.")
            .arg(formatLength(info.value(u"labelMm").toDouble(), units), formatLength(a->coverLengthMm, units),
                 local.minimumMm ? formatLength(*local.minimumMm, units) : tr("unknown"),
                 local.maximumMm ? formatLength(*local.maximumMm, units) : tr("unknown"));
        if (!a->coverSleevingId.isEmpty()) {
            result += tr(" Cut %1 before waste.").arg(formatLength(calc::labelCoverCutLength(*a, library), units));
            const auto *s = library.sleeving(a->coverSleevingId);
            if (!s || !s->extra.value(u"axialChange").isDouble()) result += tr(" Axial change is not documented; cut currently equals installed length.");
        }
        for (const auto &p : library.catalogParts) if (catalogReference(p) == a->coverSleevingId) {
            result += tr(" Expanded/recovered %1/%2 mm; %3; adhesive: %4; %5. %6")
                .arg(p.value(u"expandedMm").toDouble()).arg(p.value(u"recoveredMm").toDouble())
                .arg(p.value(u"material").toString(), p.value(u"adhesive").toString(), p.value(u"verification").toString(), fit(p, *a));
        }
        if (parts->count() == 1) result += tr(" No documented clear tubing in this library; add exact records in Parts Library.");
        for (const auto &p : library.catalogParts) {
            if (p.value(u"category").toString() == u"labels-markers" && p.value(u"partNumber").toString() == a->partNumber
                && p.value(u"printableLengthMm").isDouble() && p.value(u"printableLengthMm").toDouble() < info.value(u"legendMm").toDouble())
                result += tr(" Check label stock: documented printable length is shorter than the measured legend.");
        }
        summary->setText(result);
    };
    for (auto *edit : {legend, length, cover, build, measured, minimum, clearance, temperature})
        connect(edit, &QLineEdit::textEdited, &dialog, [&] { refresh(); updateSummary(); });
    connect(parts, &QComboBox::currentIndexChanged, &dialog, updateSummary);
    refresh(); updateSummary();
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        auto a = draft();
        if (!a) return;
        const auto id = parts->currentData().toString();
        if (!id.isEmpty()) a->coverSleevingId = id;
        if (a->coverSleevingId.isEmpty()) a->coverLengthMm = 0;
        if (QMessageBox::question(&dialog, tr("Apply explicit size selection"), tr("Apply the displayed installed lengths and selected part? Unknown or incompatible fits remain for review.")) != QMessageBox::Yes) return;
        m_document->undoStack()->push(new UpdateEntityCommand<LayoutAccessory>(model, *a, tr("Size label and clear cover")));
        dialog.accept();
    });
    dialog.resize(660, 480);
    dialog.exec();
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
    const auto stack = calc::evaluateProtection(*segment, library, calc::bundleDiameter(h, library, usage.value(segment->id)),
                                                h.settings.sleevingDiameterMarginPercent);
    const auto local = calc::localProtectionDiameter(stack, a->offsetMm, a->offsetMm);
    auto candidates = catalogClampParts(library);
    if (candidates.empty()) {
        QMessageBox::information(this, tr("Clamp sizing"), tr("No clamp records. Add documented parts to the Mounting Hardware library."));
        return;
    }
    std::stable_sort(candidates.begin(), candidates.end(), [&](const auto *lhs, const auto *rhs) {
        return calc::applicationDiameterFit(*lhs, local) == calc::SleevingFit::Fits && calc::applicationDiameterFit(*rhs, local) != calc::SleevingFit::Fits;
    });
    QStringList labels;
    int existingIndex = 0;
    for (const auto *p : candidates) {
        const auto f = calc::applicationDiameterFit(*p, local);
        const QString status = f == calc::SleevingFit::Fits ? tr("OD range passes") : f == calc::SleevingFit::TooSmall ? tr("Too small")
            : f == calc::SleevingFit::BelowApplicationRange ? tr("Too loose") : tr("Fit unknown");
        if (catalogReference(*p) == a->extra.value(u"catalogRef").toString()) existingIndex = labels.size();
        labels << tr("%1 %2 %3 — %4").arg(p->value(u"manufacturer").toString(), p->value(u"family").toString(), p->value(u"partNumber").toString(), status);
    }
    const QString od = local.minimumMm && local.maximumMm ? tr("%1–%2 mm%3").arg(*local.minimumMm, 0, 'g', 6).arg(*local.maximumMm, 0, 'g', 6)
        .arg(local.estimated ? tr(" (estimated)") : QString()) : tr("unknown");
    bool ok = false;
    const QString selection = QInputDialog::getItem(this, tr("Clamp diameter review"),
        tr("Local protected OD: %1. Check mounting, temperature, clamp footprint and loads separately.\nSelect an exact part; no automatic substitution:").arg(od),
        labels, existingIndex, false, &ok);
    if (!ok) return;
    const int index = labels.indexOf(selection);
    if (index < 0) return;
    const auto *chosen = candidates[size_t(index)];
    if (QMessageBox::question(this, tr("Assign clamp"), tr("Assign %1? This replaces the accessory part number, not its physical location. Review source: %2")
        .arg(selection, chosen->value(u"productUrl").toString())) != QMessageBox::Yes) return;
    LayoutAccessory updated = *a;
    updated.partNumber = chosen->value(u"partNumber").toString();
    updated.extra[u"catalogRef"] = catalogReference(*chosen);
    m_document->undoStack()->push(new UpdateEntityCommand<LayoutAccessory>(model, updated, tr("Assign clamp")));
}

} // namespace tbh::app
