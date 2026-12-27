// SPDX-License-Identifier: GPL-3.0-or-later
#include "diagnostics/LocalDiagnostics.h"
#include "ui/properties/HousingBootPanel.h"

#include "Document.h"
#include "calc/Protection.h"
#include "commands/EntityCommands.h"
#include "model/ConnectorCatalog.h"
#include "model/Library.h"
#include "ui/ConnectorPreview.h"

#include <QComboBox>
#include <QAbstractItemView>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QFontMetrics>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QRegularExpression>
#include <numbers>
#include <QScreen>
#include <QSet>
#include <QSignalBlocker>
#include <QTimer>
#include <QUndoStack>
#include <QVBoxLayout>

#include <algorithm>

namespace tbh::app {
using namespace Qt::StringLiterals;

namespace {
QString baseNumber(const QJsonObject &record)
{
    return record.value(u"details").toObject().value(u"basePartNumber").toString();
}

bool hasBoot(const Connector &c)
{
    return connectorBootAssignment(c).assigned();
}

bool canSwitch(const Connector &c, const QJsonObject &record)
{
    if (c.deviceMember || hasBoot(c) || !c.backshellPartNumber.isEmpty() || !c.strainReliefPartNumber.isEmpty())
        return false;
    QSet<QString> labels;
    for (const auto &pin : c.pins) labels.insert(pin.label);
    const auto cavities = record.value(u"cavities").toArray();
    if (labels.size() != qsizetype(c.pins.size()) || labels.size() != cavities.size()) return false;
    for (const auto &value : cavities)
        if (!labels.contains(value.toString())) return false;
    return true;
}

const QJsonObject *targetRecord(const Library &library, const QJsonObject &from, const QString &pn)
{
    const auto *target = documentedConnector(library, from.value(u"manufacturer").toString(), pn);
    const auto *projected = library.connectorPart(pn);
    if (!target || !projected || projected->extra.value(u"catalogRef").toString() != catalogReference(*target))
        return nullptr;
    return target;
}
} // namespace

HousingBootPanel::HousingBootPanel(Document *document, QWidget *parent)
    : QWidget(parent)
    , m_document(document)
    , m_variant(new QComboBox(this))
    , m_angle(new QComboBox(this))
    , m_mode(new QComboBox(this))
    , m_boot(new QComboBox(this))
    , m_incompatible(new QCheckBox(tr("Show Incompatible Parts"), this))
    , m_unverified(new QCheckBox(tr("Include other incomplete and held comparisons"), this))
    , m_search(new QLineEdit(this))
    , m_useRecommended(new QPushButton(tr("Use Recommended Boot"), this))
    , m_candidateDetails(new QLabel(this))
    , m_status(new QLabel(this))
{
    hide();
    auto *form = new QFormLayout(this);
    form->setContentsMargins(0, 0, 0, 0);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_variant->setAccessibleName(tr("Housing variant"));
    m_boot->setAccessibleName(tr("Connector boot"));
    m_boot->setMaxVisibleItems(12);
    m_boot->setStyleSheet(QStringLiteral("QComboBox { combobox-popup: 0; }"));
    m_boot->view()->setTextElideMode(Qt::ElideRight);
    m_search->setPlaceholderText(tr("Search boot designation or MPN"));
    m_search->setAccessibleName(tr("Search connector boots"));
    m_candidateDetails->setWordWrap(true);
    m_candidateDetails->setTextFormat(Qt::PlainText);
    m_candidateDetails->setAccessibleName(tr("Boot candidate details"));
    m_angle->setAccessibleName(tr("Boot exit angle"));
    m_angle->addItem(tr("All Angles"), QString());
    m_angle->addItem(tr("Straight"), u"straight"_s);
    m_angle->addItem(tr("45 degrees"), u"45-degree"_s);
    m_angle->addItem(tr("70 degrees"), u"70-degree"_s);
    m_angle->addItem(tr("90 degrees"), u"90-degree"_s);
    m_angle->addItem(tr("Other available angles"), u"other"_s);
    m_mode->setAccessibleName(tr("Boot selection mode"));
    m_mode->addItem(tr("Manual"), u"manual"_s);
    m_mode->addItem(tr("Locked"), u"locked"_s);
    m_mode->addItem(tr("Automatic recommendation"), u"automatic"_s);
    m_status->setAccessibleName(tr("Boot compatibility"));
    m_status->setTextFormat(Qt::PlainText);
    m_status->setWordWrap(true);
    for (auto *combo : {m_variant, m_angle, m_mode, m_boot}) {
        combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        combo->setMinimumContentsLength(12);
        combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        combo->setFocusPolicy(Qt::StrongFocus);
    }
    form->addRow(tr("Housing variant:"), m_variant);
    form->addRow(tr("Boot exit angle:"), m_angle);
    form->addRow(tr("Boot selection:"), m_mode);
    form->addRow(m_search);
    form->addRow(tr("Boot:"), m_boot);
    form->addRow(m_useRecommended);
    form->addRow(m_incompatible);
    form->addRow(m_unverified);
    auto *detailsArea = new QScrollArea(this);
    detailsArea->setWidgetResizable(true);
    detailsArea->setMaximumHeight(128);
    detailsArea->setFrameShape(QFrame::NoFrame);
    detailsArea->setWidget(m_candidateDetails);
    form->addRow(detailsArea);
    auto *measurements = new QPushButton(tr("Rear Seating Measurements…"), this);
    form->addRow(measurements);
    connect(measurements, &QPushButton::clicked, this, &HousingBootPanel::editMeasurements);
    form->addRow(m_status);
    connect(m_variant, &QComboBox::activated, this, [this](int row) {
        const QString pn = m_variant->itemData(row).toString();
        const QString id = m_id;
        // Let Qt finish closing the popup and restoring focus before opening a modal window.
        QTimer::singleShot(0, this, [this, id, pn] {
            if (id != m_id || m_confirmingVariant) return;
            const auto *current = m_document->model()->find<Connector>(id);
            if (current && current->partNumber != pn && !handleVariantChoice(pn))
                m_variantMessage = tr("Housing remains %1. The selected variant is no longer available. Check Update Library.")
                    .arg(current->partNumber);
            refresh();
        });
    });
    connect(m_boot, &QComboBox::activated, this, [this](int row) { chooseBoot(row); });
    connect(m_boot, &QComboBox::highlighted, this, [this](int row) {
        m_candidateDetails->setText(m_boot->itemData(row, Qt::ToolTipRole).toString());
    });
    connect(m_useRecommended, &QPushButton::clicked, this, [this] {
        for (int i = 1; i < m_boot->count(); ++i)
            if (m_boot->itemData(i, Qt::UserRole + 1).toInt() == int(calc::ConnectorBootCandidateState::Recommended)) {
                chooseBoot(i, true); return;
            }
    });
    connect(m_mode, &QComboBox::activated, this, [this](int row) {
        auto *model = m_document->model();
        const auto *current = model->find<Connector>(m_id);
        if (!current) return;
        Connector edited = *current;
        setConnectorBootMode(edited, bootSelectionMode(m_mode->itemData(row).toString()));
        if (edited != *current) m_document->undoStack()->push(new UpdateEntityCommand<Connector>(model, edited, tr("Change boot selection mode")));
    });
    connect(m_angle, &QComboBox::currentIndexChanged, this, &HousingBootPanel::refresh);
    connect(m_incompatible, &QCheckBox::toggled, this, &HousingBootPanel::refresh);
    connect(m_unverified, &QCheckBox::toggled, this, &HousingBootPanel::refresh);
    connect(m_search, &QLineEdit::textChanged, this, &HousingBootPanel::refresh);
    auto *model = m_document->model();
    for (auto signal : {&HarnessModel::entityChanged, &HarnessModel::entityRemoved, &HarnessModel::entityAdded})
        connect(model, signal, this, [this](EntityKind kind, const QString &id) {
            if (kind == EntityKind::Connector && id == m_id) {
                m_variantMessage.clear();
                refresh();
            } else if (!m_id.isEmpty() && (kind == EntityKind::Wire || kind == EntityKind::Cable
                       || kind == EntityKind::LayoutSegment || kind == EntityKind::LayoutNode)) {
                const auto *connector = m_document->model()->find<Connector>(m_id);
                if (connector) refresh();
            }
        });
    connect(model, &HarnessModel::libraryChanged, this, &HousingBootPanel::refresh);
    connect(model, &HarnessModel::settingsChanged, this, &HousingBootPanel::refresh);
    connect(model, &HarnessModel::harnessReset, this, [this] { setConnector({}); });
}

void HousingBootPanel::setConnector(const QString &id)
{
    if (m_id == id) return;
    m_id = id;
    m_variantMessage.clear();
    const QSignalBlocker a(m_angle), b(m_incompatible), c(m_unverified), d(m_search);
    m_angle->setCurrentIndex(0);
    m_incompatible->setChecked(false);
    m_unverified->setChecked(false);
    m_search->clear();
    refresh();
}

void HousingBootPanel::refresh()
{
    diagnostics::Span operation(u"boot.evaluate");
    auto *model = m_document->model();
    const auto *c = model->find<Connector>(m_id);
    const QSignalBlocker variantBlock(m_variant), bootBlock(m_boot), modeBlock(m_mode);
    m_variant->clear();
    m_boot->clear();
    m_candidateDetails->clear();
    m_useRecommended->setEnabled(false);
    m_status->clear();
    m_variant->setToolTip({});
    m_boot->setToolTip({});
    if (!c) { hide(); return; }
    const auto &library = model->library();
    const auto *record = catalogConnectorRecord(library, *c);
    // An unknown device port still has a cable-side installation to review.
    const QJsonObject devicePort{{u"type"_s, u"connector"_s}, {u"category"_s, u"connectors"_s}};
    if (!record && (c->extra.value(u"deviceOnlyPort").toBool() || c->deviceMember)
        && !c->extra.value(u"deviceBatteryStud").toBool() && (!c->deviceMember || c->deviceMember->extra.value(u"side").toString() != u"device"))
        record = &devicePort;
    const bool saved = hasBoot(*c);
    const auto assignment = connectorBootAssignment(*c);
    const auto mode = bootSelectionModeToken(assignment.mode);
    m_mode->setCurrentIndex(std::max(0, m_mode->findData(mode)));
    const auto &pn = assignment.partNumber;
    const auto &ref = assignment.catalogRef;
    m_boot->addItem(tr("None"), QString());
    m_boot->setItemData(0, tr("No Boot — no hardware is assigned or ordered."), Qt::ToolTipRole);
    int chosen = -1;
    const QJsonObject *selectedBoot = nullptr;
    if (record && record->value(u"type").toString() == u"connector"
        && !record->value(u"details").toObject().value(u"integralContact").toBool()) {
        const auto addHousing = [this](const QJsonObject &part) {
            const QString number = part.value(u"partNumber").toString();
            const auto modification = part.value(u"details").toObject().value(u"connectorModification").toString();
            m_variant->addItem(modification.isEmpty() ? tr("%1 — Standard").arg(number)
                                                         : tr("%1 — %2").arg(number, modification), number);
        };
        if (record != &devicePort) addHousing(*record);
        const ConnectorBootIndex index(library);
        for (const auto *part : index.variants(*record)) {
            if (targetRecord(library, *record, part->value(u"partNumber").toString()) == part)
                addHousing(*part);
        }
        const auto direct = index.assignable(*record, *c);
        const auto applications = index.applications(*record);
        const auto *adapter = catalogPartByReference(library, c->extra.value(u"backshellCatalogRef").toString());
        const auto &harness = model->harness();
        const auto outlets = calc::connectorBootOutlets(harness, library, *c);
        const auto housing = calc::connectorBootHousing(*record, *c, harness, library);
        using State = calc::ConnectorBootCandidateState;
        struct Candidate { const QJsonObject *part; calc::ConnectorBootCandidateFit evaluation; bool documented; };
        std::vector<Candidate> candidates;
        for (const auto *boot : index.candidates(*record)) {
            bool linked = std::find(direct.begin(), direct.end(), boot) != direct.end();
            bool applicationReference = linked;
            QStringList applicationNotes;
            for (const auto &application : applications) {
                if (application.boot != boot) continue;
                const auto evidence = application.evidence;
                const auto hardware = evidence.value(u"hardware").toString();
                const bool manufacturer = evidence.value(u"basis").toString() == u"manufacturer";
                linked |= manufacturer && evidence.value(u"hardware").toString().isEmpty()
                    && evidence.value(u"mount").toString() == u"direct";
                applicationReference |= manufacturer || evidence.value(u"basis").toString() == u"supplier";
                applicationNotes << (manufacturer ? tr("Manufacturer application reference.") : tr("Supplier application reference."));
                if (!hardware.isEmpty()) applicationNotes << tr("Required hardware: %1.").arg(hardware);
            }
            auto evaluation = calc::classifyConnectorBoot(housing, adapter, *boot, outlets,
                harness.settings.sleevingDiameterMarginPercent, applicationReference);
            applicationNotes.removeDuplicates();
            if (!applicationNotes.isEmpty()) evaluation.fit.condition += u' ' + applicationNotes.join(u' ');
            candidates.push_back({boot, std::move(evaluation), linked});
        }
        const auto angle = m_angle->currentData().toString();
        const auto angleMatches = [&](const QJsonObject &part) {
            const auto kind = part.value(u"bootKind").toString();
            return angle.isEmpty() || kind == angle || (angle == u"other" && !kind.isEmpty()
                && kind != u"straight" && kind != u"45-degree" && kind != u"70-degree" && kind != u"90-degree");
        };
        std::sort(candidates.begin(), candidates.end(), [](const auto &a, const auto &b) {
            const auto rank = [](const Candidate &item) {
                if (item.evaluation.state == State::Recommended) return 0;
                if (item.evaluation.state == State::DocumentedApplication) return 1;
                if (item.evaluation.supplierLead) return 2;
                if (item.evaluation.state == State::DimensionalCandidate) return 3;
                if (item.evaluation.estimatedFailure) return 4;
                if (item.evaluation.state == State::Incompatible) return 6;
                return 5;
            };
            if (rank(a) != rank(b)) return rank(a) < rank(b);
            if (a.documented != b.documented) return a.documented;
            if (a.evaluation.minimumRecoveryMarginMm != b.evaluation.minimumRecoveryMarginMm)
                return a.evaluation.minimumRecoveryMarginMm > b.evaluation.minimumRecoveryMarginMm;
            const auto identity = [](const QJsonObject &part) {
                return std::make_pair(part.value(u"manufacturer").toString(), part.value(u"partNumber").toString());
            };
            return identity(*a.part) < identity(*b.part);
        });
        bool recommended = false;
        for (auto &candidate : candidates) {
            if (candidate.evaluation.state != State::Recommended || !angleMatches(*candidate.part)) continue;
            if (recommended)
                candidate.evaluation.state = candidate.documented ? State::DocumentedApplication : State::DimensionalCandidate;
            else recommended = true;
        }
        int hidden = 0;
        for (const auto &[boot, evaluation, documented] : candidates) {
            const auto state = evaluation.state;
            const auto &fit = evaluation.fit;
            const auto number = boot->value(u"partNumber").toString();
            const auto identity = catalogReference(*boot);
            const auto kind = boot->value(u"bootKind").toString();
            const bool selected = ref == identity && pn == number;
            const auto displayNumber = catalogOrderingDisplay(*boot);
            const auto query = m_search->text().trimmed();
            const auto search = displayNumber + u' ' + number + u' ' + boot->value(u"manufacturer").toString()
                + u' ' + boot->value(u"family").toString() + u' ' + evaluation.routeEvidence;
            const auto terms = query.split(QRegularExpression(QStringLiteral("[,\\s]+")), Qt::SkipEmptyParts);
            const bool queryMatches = std::all_of(terms.begin(), terms.end(), [&](const auto &term) {
                return search.contains(term, Qt::CaseInsensitive);
            });
            if (!selected && (!angleMatches(*boot) || !queryMatches || (state == State::Incompatible && !m_incompatible->isChecked()) ||
                (((state == State::Held && !evaluation.supplierLead) || (state == State::AdditionalInformation && !evaluation.supplierLead
                    && !evaluation.estimatedFailure && !calc::hasRecoverableBootOpening(*boot))) && !m_unverified->isChecked()
                    && query.isEmpty()))) { ++hidden; continue; }
            QString status = state == State::Recommended ? tr("Recommended") : state == State::DocumentedApplication ? tr("Documented housing application")
                : state == State::DimensionalCandidate ? tr("Dimensional candidate") : state == State::AdditionalInformation ? tr("H / J review")
                : state == State::Held ? tr("Selection held") : tr("Incompatible");
            if (evaluation.supplierLead) status = state == State::Held ? tr("Supplier review · selection held") : tr("Supplier review");
            if (!evaluation.summary.isEmpty()) status += u' ' + evaluation.summary;
            if (evaluation.supplierLead) status += u' ' + evaluation.routeEvidence.section(u' ',0,0);
            m_boot->addItem(displayNumber, identity);
            if (ref == identity && pn == number) {
                chosen = m_boot->count() - 1;
                selectedBoot = boot;
            }
            m_boot->setItemText(m_boot->count() - 1, m_boot->itemText(m_boot->count() - 1) + QStringLiteral(" — ") + status);
            m_boot->setItemData(m_boot->count() - 1,
                tr("%1 · %2 · %3\n%4").arg(displayNumber, boot->value(u"manufacturer").toString(),
                    kind, installedBootFitText(fit)), Qt::ToolTipRole);
            m_boot->setItemData(m_boot->count() - 1, int(state), Qt::UserRole + 1);
            m_boot->setItemData(m_boot->count() - 1, evaluation.supplierLead, Qt::UserRole + 2);
            if (state == State::Recommended && mode != u"locked") m_useRecommended->setEnabled(true);
        }
        if (saved && chosen > 0) m_candidateDetails->setText(m_boot->itemData(chosen, Qt::ToolTipRole).toString());
        else if (m_boot->count() > 1 && !saved)
            m_candidateDetails->setText(m_boot->itemText(1) + u'\n' + m_boot->itemData(1, Qt::ToolTipRole).toString());
        else if (!saved) m_candidateDetails->setText(tr("No applicable candidate shown. %1 inventory comparisons are outside the current filters. Review measurements and application evidence.").arg(hidden));
    }
    if ((!record || record->value(u"type").toString() != u"connector"
         || record->value(u"details").toObject().value(u"integralContact").toBool()) && !saved) {
        m_variant->clear();
        m_boot->clear();
        hide();
        return;
    }
    if (!m_variant->count()) m_variant->addItem(c->partNumber, c->partNumber);
    m_variant->setEnabled(record && m_variant->count() > 1 && canSwitch(*c, *record));
    const bool unresolved = saved && chosen < 0;
    if (unresolved) {
        m_boot->addItem(tr("%1 — review existing boot").arg(pn), ref);
        chosen = m_boot->count() - 1;
    }
    m_boot->setCurrentIndex(saved ? chosen : 0);
    int popupWidth = m_boot->width();
    const QFontMetrics metrics(m_boot->font());
    for (int i = 0; i < m_boot->count(); ++i) popupWidth = std::max(popupWidth, metrics.horizontalAdvance(m_boot->itemText(i)) + 38);
    const int availableWidth = screen() ? screen()->availableGeometry().width() - 32 : 800;
    m_boot->view()->setMinimumWidth(std::min(popupWidth, availableWidth));
    m_boot->setEnabled(m_boot->count() > 1 && mode != u"locked");
    m_variant->setToolTip(m_variant->currentText());
    m_boot->setToolTip(m_boot->currentText());
    QStringList notes;
    if (unresolved)
        notes << tr("Boot compatibility unresolved. Select None to remove the saved boot.");
    else if (saved && selectedBoot && record) {
        const auto *adapter = catalogPartByReference(library, c->extra.value(u"backshellCatalogRef").toString());
        const auto &harness = model->harness();
        const auto outlets = calc::connectorBootOutlets(harness, library, *c);
        const auto evaluation = calc::classifyConnectorBoot(calc::connectorBootHousing(*record, *c, harness, library), adapter,
            *selectedBoot, outlets, harness.settings.sleevingDiameterMarginPercent, true);
        notes << tr("Booted with %1.").arg(catalogOrderingDisplay(*selectedBoot)) << installedBootFitText(evaluation.fit);
    }
    else if (record && !baseNumber(*record).isEmpty())
        notes << tr("The housing includes a boot adapter. Select a boot separately.");
    else
        notes << tr("A boot is optional. Check the installation fit before assembly.");
    if (m_variant->count() > 1 && !m_variant->isEnabled())
        notes << (saved ? tr("Select None before switching housing.")
                        : tr("Check pin labels, backshell and strain relief before switching housing."));
    if (c->factory) notes << tr("Factory connector and boot are excluded from the BOM.");
    const auto measured = c->extra.value(u"bootRearMeasurement").toObject();
    if (measured.contains(u"routeFingerprint") && measured.value(u"routeFingerprint").toString().toLatin1()
        != calc::bootRouteFingerprint(model->harness(),library,*c))
        notes << tr("Recheck rear and outlet measurements after installation changes.");
    if (!m_variantMessage.isEmpty()) notes << m_variantMessage;
    if (record) notes << tr("Every ordinary connector boot is screened. Unverified fit requires engineering review before ordering.");
    if (mode == u"locked") notes << tr("Locked selection is retained. Review the current installation fit before assembly.");
    if (mode == u"automatic" && !saved) notes << tr("No boot has been accepted. Use Recommended Boot when all checks pass. Selecting a conditional candidate accepts it for BOM planning; confirm installation.");
    m_status->setText(notes.join(u' '));
    show();
}

void HousingBootPanel::warnBootRetained()
{
    m_status->setText(tr("The housing is unchanged. Select None under Boot before changing its part number or manufacturer."));
}

void HousingBootPanel::focusBoot()
{
    if (isVisible()) m_boot->setFocus(Qt::OtherFocusReason);
}

void HousingBootPanel::editMeasurements()
{
    auto *model = m_document->model();
    const auto *connector = model->find<Connector>(m_id);
    if (!connector) return;
    const Connector before = *connector;
    auto previous = before.extra.value(u"bootRearMeasurement").toObject();
    if (previous.value(u"housingPartNumber").toString() != before.partNumber
        || previous.value(u"housingManufacturer").toString() != before.manufacturer
        || previous.value(u"backshellPartNumber").toString() != before.backshellPartNumber) previous = {};
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Rear Seating Measurements"));
    dialog.resize(620,670);
    auto *layout = new QVBoxLayout(&dialog);
    auto *scroll = new QScrollArea(&dialog);
    scroll->setWidgetResizable(true);
    auto *panel = new QWidget(scroll);
    auto *form = new QFormLayout(panel);
    scroll->setWidget(panel);
    layout->addWidget(scroll);
    auto *instructions = new QLabel(tr("Measure the actual boot seat perpendicular to the exit. Measure the worst-case assembly envelope, including any latch it must pass. All entered dimensions are in mm. Leave an unused measurement at zero."), &dialog);
    instructions->setWordWrap(true);
    form->addRow(instructions);
    const std::vector<std::pair<QString, QString>> fields{
        {u"seatDiameterMinMm"_s, tr("Round seat minimum OD (mm)")},
        {u"seatWidthMinMm"_s, tr("Seat minimum width (mm)")}, {u"seatHeightMinMm"_s, tr("Seat minimum height (mm)")},
        {u"seatRadiusMaxMm"_s, tr("Seat maximum corner radius (mm)")},
        {u"passOverWidthMaxMm"_s, tr("Pass-over maximum width (mm)")}, {u"passOverHeightMaxMm"_s, tr("Pass-over maximum height (mm)")},
        {u"passOverRadiusMinMm"_s, tr("Pass-over minimum corner radius (mm)")},
        {u"seatPerimeterMinMm"_s, tr("Measured minimum seat perimeter (mm)")},
        {u"passOverDiameterMaxMm"_s, tr("Measured rigid clearance diameter (mm)")},
        {u"engagementMinMm"_s, tr("Usable minimum seating length (mm)")},
        {u"finishedOdMm"_s, tr("Measured finished harness OD (mm)")},
        {u"finishedMinimumMm"_s,tr("Finished OD minimum (mm)")},
        {u"finishedMaximumMm"_s,tr("Finished OD maximum (mm)")}};
    std::vector<QDoubleSpinBox *> edits;
    for (const auto &[key, label] : fields) {
        auto *edit = new QDoubleSpinBox(&dialog);
        edit->setRange(0, 10000);
        edit->setDecimals(5);
        edit->setValue(previous.value(key).toDouble());
        edit->setAccessibleName(label);
        form->addRow(label, edit);
        edits.push_back(edit);
    }
    auto *source = new QLineEdit(previous.value(u"measurementSource").toString(), &dialog);
    source->setAccessibleName(tr("Measurement evidence"));
    form->addRow(tr("Measurement source / date"), source);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::Reset, &dialog);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons->button(QDialogButtonBox::Reset), &QPushButton::clicked, &dialog, [&] {
        source->clear();
        for (auto *edit : edits) edit->setValue(0);
    });
    while (dialog.exec() == QDialog::Accepted) {
        connector = model->find<Connector>(before.id);
        if (!connector || *connector != before) return;
        QJsonObject measurement;
        for (size_t i = 0; i < edits.size(); ++i)
            if (edits[i]->value() > 0 || fields[i].first.contains(u"Radius")) measurement[fields[i].first] = edits[i]->value();
        const bool any = std::any_of(edits.begin(), edits.end(), [](const auto *edit) { return edit->value() > 0; });
        const auto min=measurement.value(u"finishedMinimumMm").toDouble();
        const auto max=measurement.value(u"finishedMaximumMm").toDouble();
        if ((min>0 || max>0) && (min<=0 || min>max || measurement.contains(u"finishedOdMm"))) {
            QMessageBox::warning(&dialog,tr("Measurement evidence"),tr("Use a single OD or a complete minimum and maximum range."));
            continue;
        }
        if (any && source->text().trimmed().isEmpty()) {
            QMessageBox::warning(&dialog, tr("Measurement evidence"), tr("Enter the measurement source or inspection date."));
            continue;
        }
        Connector edited = before;
        if (any) {
            measurement[u"measurementSource"] = source->text().trimmed();
            measurement[u"housingPartNumber"] = before.partNumber;
            measurement[u"housingManufacturer"] = before.manufacturer;
            measurement[u"backshellPartNumber"] = before.backshellPartNumber;
            measurement[u"routeFingerprint"] = QString::fromLatin1(calc::bootRouteFingerprint(model->harness(),model->library(),before));
            if (measurement.contains(u"seatDiameterMinMm")) {
                measurement[u"profile"] = u"round"_s;
                measurement[u"seatPerimeterMinMm"] = measurement.value(u"seatDiameterMinMm").toDouble() * std::numbers::pi;
            }
            if (!previous.isEmpty()) {
                auto history = before.extra.value(u"bootMeasurementsHistory").toArray();
                history.append(previous);
                edited.extra[u"bootMeasurementsHistory"] = history;
            }
            edited.extra[u"bootRearMeasurement"] = measurement;
        } else edited.extra.remove(u"bootRearMeasurement");
        if (edited != before) m_document->undoStack()->push(new UpdateEntityCommand<Connector>(model, edited, tr("Record connector rear measurements")));
        return;
    }
}

void HousingBootPanel::chooseBoot(int row, bool acceptRecommendation)
{
    auto *model = m_document->model();
    const auto *c = model->find<Connector>(m_id);
    if (!c || row < 0 || row >= m_boot->count()) { refresh(); return; }
    Connector edited = *c;
    if (connectorBootAssignment(*c).mode == BootSelectionMode::Locked) { refresh(); return; }
    if (acceptRecommendation) setConnectorBootMode(edited, BootSelectionMode::Automatic);
    if (!acceptRecommendation && connectorBootAssignment(*c).mode == BootSelectionMode::Automatic) setConnectorBootMode(edited, BootSelectionMode::Manual);
    if (row == 0) {
        setConnectorBootPart(edited, {}, {});
    } else {
        const auto &library = model->library();
        const auto *record = catalogConnectorRecord(library, *c);
        const QJsonObject devicePort{{u"type"_s, u"connector"_s}, {u"category"_s, u"connectors"_s}};
        if (!record && (c->extra.value(u"deviceOnlyPort").toBool() || c->deviceMember)
            && !c->extra.value(u"deviceBatteryStud").toBool() && (!c->deviceMember || c->deviceMember->extra.value(u"side").toString() != u"device"))
            record = &devicePort;
        const auto ref = m_boot->itemData(row).toString();
        const auto *part = catalogPartByReference(library, ref);
        const auto state = calc::ConnectorBootCandidateState(m_boot->itemData(row, Qt::UserRole + 1).toInt());
        if (!record || !part || state == calc::ConnectorBootCandidateState::Incompatible ||
            state == calc::ConnectorBootCandidateState::Held || state == calc::ConnectorBootCandidateState::AdditionalInformation) { refresh(); return; }
        const auto options = ConnectorBootIndex(library).candidates(*record);
        if (std::find(options.begin(), options.end(), part) == options.end()) { refresh(); return; }
        setConnectorBootPart(edited, part->value(u"partNumber").toString(), ref);
        if (state == calc::ConnectorBootCandidateState::DocumentedApplication
            || state == calc::ConnectorBootCandidateState::DimensionalCandidate) {
            // Selecting a conditional row is explicit acceptance of that article
            // for this exact interface. BOM still rechecks fit after later edits.
            edited.extra[u"bootConditionalAcceptance"] = QJsonObject{
                {u"bootRef"_s, ref}, {u"housing"_s, edited.partNumber},
                {u"manufacturer"_s, edited.manufacturer}, {u"backshell"_s, edited.backshellPartNumber}};
        }
    }
    if (edited != *c)
        m_document->undoStack()->push(new UpdateEntityCommand<Connector>(model, edited, tr("Change connector boot")));
    else refresh();
}

bool HousingBootPanel::handleVariantChoice(const QString &partNumber)
{
    if (m_confirmingVariant) return true;
    const QScopedValueRollback guard(m_confirmingVariant, true);
    auto *model = m_document->model();
    const auto *c = model->find<Connector>(m_id);
    if (!c || partNumber == c->partNumber) return false;
    const auto &library = model->library();
    const auto *record = documentedConnector(library, *c);
    if (!record) return false;
    const auto *target = targetRecord(library, *record, partNumber);
    if (!target || !linkedConnectorHousings(*record, *target)) return false;
    const auto kept = [&](const QString &reason) {
        m_variantMessage = tr("Housing remains %1. %2").arg(model->find<Connector>(m_id)->partNumber, reason);
        refresh();
        return true;
    };
    if (!mappedConnectorHousings(*record, *target) || !canSwitch(*c, *record)) {
        return kept(tr("Check the verified cavity mapping, saved pin labels and assigned accessories before switching."));
    }
    const Connector before = *c;
    const QJsonObject original = *record, next = *target;
    QMessageBox confirm(QMessageBox::Question, tr("Switch housing variant?"),
        baseNumber(next).isEmpty()
        ? tr("Switch to the standard housing? Pin assignments and wires will stay in place. No boot will be assigned.")
        : tr("Switch to the housing with a shrink boot adapter? Pin assignments and wires will stay in place. Choose a boot separately."),
        QMessageBox::NoButton, this);
    auto *change = confirm.addButton(tr("Switch to %1").arg(partNumber), QMessageBox::AcceptRole);
    auto *stay = confirm.addButton(tr("Stay with %1").arg(before.partNumber), QMessageBox::RejectRole);
    confirm.setDefaultButton(stay);
    confirm.setEscapeButton(stay);
    confirm.exec();
    if (m_id != before.id) return true;
    c = model->find<Connector>(before.id);
    if (!c) return true;
    if (confirm.clickedButton() != change) return kept(tr("Switch canceled."));
    if (*c != before) return kept(tr("The connector changed during confirmation. Review it and try again."));
    record = documentedConnector(model->library(), *c);
    target = record ? targetRecord(model->library(), *record, partNumber) : nullptr;
    if (!record || *record != original || !target || *target != next)
        return kept(tr("The catalog records changed during confirmation. Review the library update and try again."));
    Connector edited = before;
    edited.partNumber = partNumber;
    edited.manufacturer = next.value(u"manufacturer").toString();
    edited.extra[u"catalogRef"] = catalogReference(next);
    edited.extra[u"catalogType"] = next.value(u"type");
    edited.extra.remove(u"cavityLabelsUnverified");
    const auto defaultDescription = [](const QJsonObject &p) {
        return p.value(u"family").toString() + u", "_s + p.value(u"description").toString();
    };
    if (edited.description.isEmpty() || edited.description == defaultDescription(original))
        edited.description = defaultDescription(next);
    m_document->undoStack()->push(new UpdateEntityCommand<Connector>(model, edited, tr("Switch housing to %1").arg(partNumber)));
    if (const auto *committed = model->find<Connector>(before.id); committed && m_id == before.id)
        return kept(committed->partNumber == partNumber ? tr("Switch applied.") : tr("The switch could not be committed."));
    return true;
}

} // namespace tbh::app
