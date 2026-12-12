// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/properties/HousingBootPanel.h"

#include "Document.h"
#include "commands/EntityCommands.h"
#include "model/ConnectorCatalog.h"
#include "model/Library.h"

#include <QComboBox>
#include <QFormLayout>
#include <QJsonArray>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QSet>
#include <QSignalBlocker>
#include <QTimer>
#include <QUndoStack>

#include <algorithm>

namespace tbh::app {
using namespace Qt::StringLiterals;

namespace {
QString baseNumber(const QJsonObject &record)
{
    return record.value(u"details").toObject().value(u"basePartNumber").toString();
}

bool linked(const QJsonObject &a, const QJsonObject &b)
{
    // Require a direct manufacturer-specific relationship. An ordering suffix
    // or matching position count never implies an interchangeable housing.
    return a.value(u"manufacturer") == b.value(u"manufacturer")
        && a.value(u"type").toString() == u"connector" && b.value(u"type").toString() == u"connector"
        && (baseNumber(a) == b.value(u"partNumber").toString()
            || baseNumber(b) == a.value(u"partNumber").toString());
}

bool hasWireEntry(const QJsonObject &record)
{
    if (!connectorCatalogError(record).isEmpty() || record.value(u"cavities").toArray().isEmpty())
        return false;
    for (const auto &view : record.value(u"physicalFaces").toArray())
        if (view.toObject().value(u"view").toString() == u"wire-entry") return true;
    return false;
}

bool mappedPair(const QJsonObject &a, const QJsonObject &b)
{
    if (!linked(a, b) || !hasWireEntry(a) || !hasWireEntry(b)
        || a.value(u"cavities") != b.value(u"cavities")
        || a.value(u"keyCode") != b.value(u"keyCode")
        || a.value(u"contacts") != b.value(u"contacts")
        || a.value(u"family") != b.value(u"family")) return false;
    const auto lock = a.value(u"details").toObject().value(u"secondaryLock").toString();
    if (lock.isEmpty() || lock != b.value(u"details").toObject().value(u"secondaryLock").toString())
        return false;
    for (const auto &left : a.value(u"compatibleMates").toArray()) {
        const auto mate = left.toObject();
        for (const auto &right : b.value(u"compatibleMates").toArray()) {
            const auto candidate = right.toObject();
            if (mate.value(u"manufacturer") == candidate.value(u"manufacturer")
                && mate.value(u"partNumber") == candidate.value(u"partNumber")
                && mate.value(u"kind") == candidate.value(u"kind")) return true;
        }
    }
    return false;
}

bool hasBoot(const Connector &c)
{
    return !c.extra.value(u"bootPartNumber").toString().isEmpty()
        || !c.extra.value(u"bootCatalogRef").toString().isEmpty();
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
    , m_boot(new QComboBox(this))
    , m_status(new QLabel(this))
{
    hide();
    auto *form = new QFormLayout(this);
    form->setContentsMargins(0, 0, 0, 0);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_variant->setAccessibleName(tr("Housing variant"));
    m_boot->setAccessibleName(tr("Connector boot"));
    m_status->setAccessibleName(tr("Boot compatibility"));
    m_status->setTextFormat(Qt::PlainText);
    m_status->setWordWrap(true);
    for (auto *combo : {m_variant, m_boot}) {
        combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        combo->setMinimumContentsLength(12);
        combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        combo->setFocusPolicy(Qt::StrongFocus);
    }
    form->addRow(tr("Housing variant:"), m_variant);
    form->addRow(tr("Boot:"), m_boot);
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
    connect(m_boot, &QComboBox::activated, this, &HousingBootPanel::chooseBoot);
    auto *model = m_document->model();
    for (auto signal : {&HarnessModel::entityChanged, &HarnessModel::entityRemoved, &HarnessModel::entityAdded})
        connect(model, signal, this, [this](EntityKind kind, const QString &id) {
            if (kind == EntityKind::Connector && id == m_id) {
                m_variantMessage.clear();
                refresh();
            }
        });
    connect(model, &HarnessModel::libraryChanged, this, &HousingBootPanel::refresh);
    connect(model, &HarnessModel::harnessReset, this, [this] { setConnector({}); });
}

void HousingBootPanel::setConnector(const QString &id)
{
    if (m_id == id) return;
    m_id = id;
    m_variantMessage.clear();
    refresh();
}

void HousingBootPanel::refresh()
{
    auto *model = m_document->model();
    const auto *c = model->find<Connector>(m_id);
    const QSignalBlocker variantBlock(m_variant), bootBlock(m_boot);
    m_variant->clear();
    m_boot->clear();
    m_status->clear();
    m_variant->setToolTip({});
    m_boot->setToolTip({});
    if (!c) { hide(); return; }
    const auto &library = model->library();
    const auto *record = documentedConnector(library, *c);
    const bool saved = hasBoot(*c);
    const auto pn = c->extra.value(u"bootPartNumber").toString();
    const auto ref = c->extra.value(u"bootCatalogRef").toString();
    m_boot->addItem(tr("None"), QString());
    int chosen = -1;
    if (record && !c->deviceMember) {
        const auto addHousing = [this](const QJsonObject &part) {
            const QString number = part.value(u"partNumber").toString();
            const auto modification = part.value(u"details").toObject().value(u"connectorModification").toString();
            m_variant->addItem(modification.isEmpty() ? tr("%1 — Standard").arg(number)
                                                         : tr("%1 — %2").arg(number, modification), number);
        };
        addHousing(*record);
        for (const auto &part : library.catalogParts) {
            if (linked(*record, part)
                && targetRecord(library, *record, part.value(u"partNumber").toString()) == &part
                && mappedPair(*record, part))
                addHousing(part);
        }
        for (const auto *boot : assignableConnectorBoots(library, *record)) {
            const auto number = boot->value(u"partNumber").toString();
            const auto identity = catalogReference(*boot);
            m_boot->addItem(tr("%1 — %2 (%3)").arg(number, boot->value(u"manufacturer").toString(),
                boot->value(u"bootKind").toString()), identity);
            if (ref == identity && pn == number) chosen = m_boot->count() - 1;
        }
    }
    if (m_variant->count() <= 1 && m_boot->count() <= 1 && !saved) {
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
    m_boot->setEnabled(m_boot->count() > 1);
    m_variant->setToolTip(m_variant->currentText());
    m_boot->setToolTip(m_boot->currentText());
    QStringList notes;
    if (unresolved)
        notes << tr("Boot compatibility unresolved. Select None to remove the saved boot.");
    else if (saved)
        notes << tr("Booted with %1. Verify harness diameter, clearance and sealing.").arg(pn);
    else if (record && !baseNumber(*record).isEmpty())
        notes << tr("The housing includes a boot adapter. Select a boot separately.");
    else
        notes << tr("A boot is optional. Check the installation fit before assembly.");
    if (m_variant->count() > 1 && !m_variant->isEnabled())
        notes << (saved ? tr("Select None before switching housing.")
                        : tr("Check pin labels, backshell and strain relief before switching housing."));
    if (c->factory) notes << tr("Factory connector and boot are excluded from the BOM.");
    if (!m_variantMessage.isEmpty()) notes << m_variantMessage;
    m_status->setText(notes.join(u' '));
    show();
}

void HousingBootPanel::warnBootRetained()
{
    m_status->setText(tr("The housing is unchanged. Select None under Boot before changing its part number or manufacturer."));
}

void HousingBootPanel::chooseBoot(int row)
{
    auto *model = m_document->model();
    const auto *c = model->find<Connector>(m_id);
    if (!c || row < 0 || row >= m_boot->count()) { refresh(); return; }
    Connector edited = *c;
    if (row == 0) {
        edited.extra.remove(u"bootPartNumber");
        edited.extra.remove(u"bootCatalogRef");
    } else {
        const auto &library = model->library();
        const auto *record = documentedConnector(library, *c);
        const auto ref = m_boot->itemData(row).toString();
        const auto *part = catalogPartByReference(library, ref);
        if (!record || !part || c->deviceMember) { refresh(); return; }
        const auto options = assignableConnectorBoots(library, *record);
        if (std::find(options.begin(), options.end(), part) == options.end()) { refresh(); return; }
        edited.extra[u"bootPartNumber"] = part->value(u"partNumber");
        edited.extra[u"bootCatalogRef"] = ref;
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
    if (!target || !linked(*record, *target)) return false;
    const auto kept = [&](const QString &reason) {
        m_variantMessage = tr("Housing remains %1. %2").arg(model->find<Connector>(m_id)->partNumber, reason);
        refresh();
        return true;
    };
    if (!mappedPair(*record, *target) || !canSwitch(*c, *record)) {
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
