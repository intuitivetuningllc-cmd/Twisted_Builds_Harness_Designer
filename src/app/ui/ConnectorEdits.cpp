// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/ConnectorEdits.h"

#include "Document.h"
#include "commands/EditOps.h"
#include "commands/UndoBatch.h"
#include "model/Queries.h"
#include "model/ConnectorCatalog.h"

#include <QCoreApplication>
#include <QMessageBox>
#include <QPushButton>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QTableWidget>
#include <QHeaderView>
#include <QVBoxLayout>
#include <algorithm>

namespace tbh::app {

namespace {
// Translation context for this file (picked up by lupdate).
class Tr
{
    Q_DECLARE_TR_FUNCTIONS(tbh::app::ConnectorEdits)
};
} // namespace

namespace {

} // namespace

bool confirmWireRemoval(QWidget *parent, const Harness &harness, const std::vector<QString> &wireIds,
                        const QString &action)
{
    if (wireIds.empty())
        return true;
    constexpr size_t kShown = 25;
    QStringList lines;
    for (size_t i = 0; i < wireIds.size() && i < kShown; ++i) {
        for (const Wire &w : harness.wires) {
            if (w.id == wireIds[i])
                lines << QStringLiteral("• ") + describeWire(harness, w);
        }
    }
    if (wireIds.size() > kShown)
        lines << Tr::tr("...and %n more", nullptr, int(wireIds.size() - kShown));

    QMessageBox box(QMessageBox::Warning, Tr::tr("Delete wires?"),
                    Tr::tr("%1 also deletes %n wire(s):", nullptr, int(wireIds.size())).arg(action),
                    QMessageBox::Ok | QMessageBox::Cancel, parent);
    box.setInformativeText(lines.join(QLatin1Char('\n')));
    box.setDefaultButton(QMessageBox::Cancel);
    box.button(QMessageBox::Ok)->setText(Tr::tr("Delete"));
    return box.exec() == QMessageBox::Ok;
}

bool setPins(QWidget *parent, Document *document, const QString &connectorId, std::vector<Pin> pins,
             const QString &undoText)
{
    HarnessModel *model = document->model();
    const Connector *connector = model->find<Connector>(connectorId);
    if (!connector || fixedConnectorCavities(model->library(), *connector) || connector->pins == pins)
        return false;
    const auto lost = wiresLostByPinChange(model->harness(), *connector, pins);
    if (!confirmWireRemoval(parent, model->harness(), lost, Tr::tr("Removing these pins")))
        return false;
    document->undoStack()->push(setConnectorPins(model, connectorId, std::move(pins), undoText).release());
    return true;
}

std::optional<std::vector<Pin>> reviewHousingPins(QWidget *parent, const Harness &harness,
    const Connector &connector, const QStringList &labels, const QString &targetName)
{
    if (!validCavityLabels(labels)) return std::nullopt;
    std::vector<int> targets(connector.pins.size(), -1);
    std::vector<bool> required(connector.pins.size(), false);
    QStringList connections;
    bool review = false;
    for (size_t i = 0; i < connector.pins.size(); ++i) {
        const auto &pin = connector.pins[i];
        const auto matching = labels.indexOf(pin.label);
        if (matching >= 0 && std::count_if(connector.pins.begin(), connector.pins.end(), [&](const Pin &p) {
            return p.label == pin.label;
        }) == 1) targets[i] = int(matching);
        QStringList attached;
        for (const auto &wire : harness.wires) {
            const PinRef ref{connector.id, pin.id};
            if (wire.endA == WireEnd(ref) || wire.endB == WireEnd(ref)) attached << describeWire(harness, wire);
        }
        required[i] = !attached.isEmpty() || !pin.circuitText.isEmpty() || !pin.notes.isEmpty()
            || !pin.extra.isEmpty() || !pin.baseFunction.isEmpty() || !pin.terminalPartNumber.isEmpty()
            || !pin.sealPartNumber.isEmpty() || pin.isCavityPlug || !pin.plugPartNumber.isEmpty();
        connections << attached.join(u'\n');
        review |= required[i] && targets[i] < 0;
    }
    if (review) {
        QDialog dialog(parent);
        dialog.setWindowTitle(Tr::tr("Review cavity mapping"));
        auto *layout = new QVBoxLayout(&dialog);
        auto *instruction = new QLabel(Tr::tr("Review every existing cavity before applying %1. Select a distinct target for every wired or customized pin. Connections will remain on their existing internal pin IDs. Cancel keeps the entire original connector.").arg(targetName), &dialog);
        instruction->setWordWrap(true);
        layout->addWidget(instruction);
        auto *table = new QTableWidget(int(connector.pins.size()), 3, &dialog);
        table->setHorizontalHeaderLabels({Tr::tr("Existing cavity"), Tr::tr("Existing connections"), Tr::tr("Target cavity")});
        table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        std::vector<QComboBox *> choices;
        for (size_t i = 0; i < connector.pins.size(); ++i) {
            table->setItem(int(i), 0, new QTableWidgetItem(connector.pins[i].label));
            auto *wireItem = new QTableWidgetItem(connections[qsizetype(i)]);
            wireItem->setToolTip(connections[qsizetype(i)]);
            table->setItem(int(i), 1, wireItem);
            auto *choice = new QComboBox(table);
            choice->addItem(required[i] ? Tr::tr("Choose a cavity") : Tr::tr("Omit unused pin"), -1);
            for (int j = 0; j < labels.size(); ++j) choice->addItem(labels[j], j);
            choice->setCurrentIndex(targets[i] + 1);
            choice->setAccessibleName(Tr::tr("Target for cavity %1").arg(connector.pins[i].label));
            table->setCellWidget(int(i), 2, choice);
            choices.push_back(choice);
        }
        table->resizeRowsToContents();
        layout->addWidget(table);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        buttons->button(QDialogButtonBox::Cancel)->setDefault(true);
        buttons->button(QDialogButtonBox::Ok)->setText(Tr::tr("Apply mapping"));
        QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        const auto validate = [&] {
            QSet<int> used;
            bool valid = true;
            for (size_t i = 0; i < choices.size(); ++i) {
                const int target = choices[i]->currentData().toInt();
                if (target < 0) valid &= !required[i];
                else { valid &= !used.contains(target); used.insert(target); }
            }
            buttons->button(QDialogButtonBox::Ok)->setEnabled(valid);
        };
        for (auto *choice : choices) QObject::connect(choice, &QComboBox::currentIndexChanged, &dialog, validate);
        QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        layout->addWidget(buttons);
        validate();
        dialog.resize(720, 420);
        if (dialog.exec() != QDialog::Accepted) return std::nullopt;
        for (size_t i = 0; i < choices.size(); ++i) targets[i] = choices[i]->currentData().toInt();
    } else {
        // Unwired, otherwise untouched generic pins have no connection mapping
        // to review. Keep their IDs in the available rows in original order.
        QSet<int> used;
        for (const int target : targets) if (target >= 0) used.insert(target);
        for (size_t i = 0; i < targets.size(); ++i) {
            if (targets[i] >= 0 || required[i]) continue;
            for (int target = 0; target < labels.size(); ++target) {
                if (!used.contains(target)) { targets[i] = target; used.insert(target); break; }
            }
        }
    }
    std::vector<Pin> pins(size_t(labels.size()));
    for (size_t i = 0; i < targets.size(); ++i)
        if (targets[i] >= 0) pins[size_t(targets[i])] = connector.pins[i];
    for (size_t i = 0; i < pins.size(); ++i) {
        if (pins[i].id.isEmpty()) pins[i].id = newId();
        else if (review && pins[i].label != labels[qsizetype(i)] && !pins[i].extra.contains(u"previousCavityLabel"))
            pins[i].extra[u"previousCavityLabel"] = pins[i].label;
        pins[i].label = labels[qsizetype(i)];
    }
    if (!wiresLostByPinChange(harness, connector, pins).empty()) return std::nullopt;
    return pins;
}

bool changePinCount(QWidget *parent, Document *document, const QString &connectorId, int count)
{
    const Connector *connector = document->model()->find<Connector>(connectorId);
    if (!connector)
        return false;
    return setPins(parent, document, connectorId, resizedPins(connector->pins, count),
                   Tr::tr("Change pin count"));
}

bool deleteItems(QWidget *parent, Document *document, const Selection &selection)
{
    if (selection.isEmpty())
        return false;
    HarnessModel *model = document->model();
    // Explicitly selected wires need no confirmation; wires removed as a side effect do.
    std::vector<QString> implicit;
    for (const QString &id : wiresRemovedWith(model->harness(), selection.connectors, selection.splices, selection.freeEnds, {})) {
        if (!selection.wires.contains(id))
            implicit.push_back(id);
    }
    if (!confirmWireRemoval(parent, model->harness(), implicit, Tr::tr("Deleting the selection")))
        return false;
    document->undoStack()->push(
        removeItems(model, selection.connectors, selection.splices, selection.freeEnds, selection.wires, selection.notes,
                    selection.cables)
            .release());
    return true;
}

} // namespace tbh::app

namespace tbh::app {

bool checkPinConnections(QWidget *parent, Document *document, const PinConnections &connections,
                         QStringList *unknown)
{
    HarnessModel *model = document->model();
    QStringList missing;
    std::vector<QString> removed;
    for (const auto &[pin, text] : connections) {
        const PinConnectionPlan plan = planPinConnections(model->harness(), pin, text);
        missing << plan.unknown;
        removed.insert(removed.end(), plan.removals.begin(), plan.removals.end());
    }
    if (!missing.isEmpty()) {
        missing.removeDuplicates();
        if (unknown)
            *unknown = missing;
        return false;
    }
    return confirmWireRemoval(parent, model->harness(), removed, Tr::tr("Changing these connections"));
}

void applyPinConnections(Document *document, const PinConnections &connections, UndoBatch &batch)
{
    HarnessModel *model = document->model();
    for (const auto &[pin, text] : connections) {
        // Planned again on the current state: an earlier pin may have wired this one already.
        const PinConnectionPlan plan = planPinConnections(model->harness(), pin, text);
        for (const PinConnectionPlan::Move &move : plan.moves)
            batch.push(setWireEnd(model, move.wireId, move.endB, move.end));
        if (!plan.removals.empty()) {
            const QSet<QString> ids(plan.removals.begin(), plan.removals.end());
            batch.push(removeItems(model, {}, {}, {}, ids));
        }
        const SchematicPlacement *home = model->placement(pin.connectorId);
        for (const WireEnd &end : plan.adds) {
            const WireStyle &style = document->wireStyle();
            Wire wire;
            wire.id = newId();
            wire.endA = pin;
            wire.endB = end;
            wire.baseColor = style.baseColor;
            wire.stripeColor = style.stripeColor;
            wire.gauge = style.gauge;
            wire.wireTypeId = style.wireTypeId;
            if (!style.wireFamily.isEmpty())
                wire.extra[u"wireFamily"] = style.wireFamily;
            SchematicPlacement drawnOn;
            drawnOn.sheetId = home ? home->sheetId : QString();
            const QString sheetKey = Schematic::wireSheetKey(wire.id);
            batch.push(addWire(model, std::move(wire), {{sheetKey, drawnOn}}, Tr::tr("Add wire")));
        }
    }
}

} // namespace tbh::app
