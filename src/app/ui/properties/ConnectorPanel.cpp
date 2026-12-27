// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/properties/ConnectorPanel.h"

#include "Document.h"
#include "Preferences.h"
#include "commands/EditOps.h"
#include "commands/EntityCommands.h"
#include "commands/UndoBatch.h"
#include "model/Queries.h"
#include "model/ConnectorCatalog.h"
#include "model/Library.h"
#include "io/CatalogCsv.h"
#include "ui/CatalogPicker.h"
#include "ui/ConnectorEdits.h"
#include "ui/ConnectorPreview.h"
#include "ui/PinoutReference.h"
#include "ui/PinPatternDialog.h"
#include "ui/properties/PanelWidgets.h"
#include "ui/properties/HousingBootPanel.h"

#include <QCheckBox>
#include <QClipboard>
#include <QAbstractItemView>
#include <QCompleter>
#include <QFile>
#include <QHash>
#include <QRegularExpression>
#include <QScreen>
#include <QStandardItemModel>
#include <QStringListModel>
#include <QJsonArray>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QInputDialog>
#include <QStyledItemDelegate>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTableView>
#include <QUndoStack>
#include <QVBoxLayout>

#include <algorithm>

namespace tbh::app {

using namespace Qt::StringLiterals;

namespace {
const std::optional<io::DeviceDefinition> &pro8Definition()
{
    static const auto definition = [] {
        QFile file(u":/device-library/ecumaster-emu-pro-8-v1.json"_s);
        if (!file.open(QIODevice::ReadOnly))
            return std::optional<io::DeviceDefinition>{};
        return io::readDeviceDefinition(file.readAll());
    }();
    return definition;
}

bool matchesPro8(const QString &query)
{
    static const QRegularExpression separators(uR"([\s,-]+)"_s);
    QString compact = query.toCaseFolded();
    compact.remove(separators);
    return compact.isEmpty() || QStringList{u"pro8"_s, u"emupro8"_s,
        u"ecumasterpro8"_s, u"ecumasteremupro8"_s}.contains(compact);
}
} // namespace

// ---- PinTableModel --------------------------------------------------------------

PinTableModel::PinTableModel(Document *document, QObject *parent)
    : QAbstractTableModel(parent)
    , m_document(document)
{
    connect(document->model(), &HarnessModel::entityChanged, this, [this](EntityKind kind, const QString &id) {
        if (kind == EntityKind::Connector)
            onConnectorChanged(id);
    });
    connect(document->model(), &HarnessModel::harnessReset, this, [this] { setConnector({}); });
    // The Wired column shows wires and the labels of what they go to.
    auto refreshWired = [this] {
        if (m_rows > 0)
            emit dataChanged(index(0, Wired), index(m_rows - 1, Wired));
    };
    connect(document->model(), &HarnessModel::entityAdded, this, refreshWired);
    connect(document->model(), &HarnessModel::entityRemoved, this, refreshWired);
    connect(document->model(), &HarnessModel::entityChanged, this, refreshWired);
}

void PinTableModel::setConnector(const QString &id)
{
    beginResetModel();
    m_connectorId = id;
    const Connector *c = m_document->model()->find<Connector>(id);
    m_rows = c ? int(c->pins.size()) : 0;
    endResetModel();
}

void PinTableModel::onConnectorChanged(const QString &id)
{
    if (id != m_connectorId)
        return;
    const Connector *c = m_document->model()->find<Connector>(id);
    const int rows = c ? int(c->pins.size()) : 0;
    if (rows != m_rows) {
        // Keep the view in place: append/remove rows at the end.
        if (rows > m_rows) {
            beginInsertRows({}, m_rows, rows - 1);
            m_rows = rows;
            endInsertRows();
        } else {
            beginRemoveRows({}, rows, m_rows - 1);
            m_rows = rows;
            endRemoveRows();
        }
    }
    if (m_rows > 0)
        emit dataChanged(index(0, 0), index(m_rows - 1, ColumnCount - 1));
}

int PinTableModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_rows;
}

int PinTableModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant PinTableModel::data(const QModelIndex &index, int role) const
{
    const Connector *c = m_document->model()->find<Connector>(m_connectorId);
    if (!c || index.row() >= int(c->pins.size()))
        return {};
    const Pin &pin = c->pins[size_t(index.row())];
    if (index.column() == Plug) {
        if (role == Qt::CheckStateRole)
            return pin.isCavityPlug ? Qt::Checked : Qt::Unchecked;
        return {};
    }
    if (role != Qt::DisplayRole && role != Qt::EditRole)
        return {};
    switch (index.column()) {
    case Label:
        return pin.label;
    case BaseFunction:
        return pin.baseFunction;
    case Circuit:
        return pin.circuitText;
    case Wired:
        return pinConnectionsText(m_document->model()->harness(), PinRef{c->id, pin.id});
    case Terminal:
        return pin.terminalPartNumber;
    case Seal:
        return pin.sealPartNumber;
    case PlugPart:
        return pin.plugPartNumber;
    case Notes:
        return pin.notes;
    default:
        return {};
    }
}

const Harness &PinTableModel::harness() const
{
    return m_document->model()->harness();
}

QString PinTableModel::cellText(const QModelIndex &index) const
{
    if (index.column() == Plug)
        return data(index, Qt::CheckStateRole) == Qt::Checked ? tr("Yes") : QString();
    return data(index, Qt::EditRole).toString();
}

void PinTableModel::applyText(Pin &pin, int column, const QString &text)
{
    switch (column) {
    case Label:
        pin.label = text;
        break;
    case Circuit:
        pin.circuitText = text;
        break;
    case Terminal:
        pin.terminalPartNumber = text;
        break;
    case Seal:
        pin.sealPartNumber = text;
        break;
    case Plug: {
        const QString t = text.trimmed().toLower();
        pin.isCavityPlug = !(t.isEmpty() || t == u"0" || t == u"no" || t == u"false"
                             || t == tr("No").toLower());
        if (!pin.isCavityPlug)
            pin.plugPartNumber.clear(); // an open cavity has no plug
        break;
    }
    case PlugPart:
        pin.plugPartNumber = text;
        if (!text.trimmed().isEmpty())
            pin.isCavityPlug = true; // a plug part number means the cavity is plugged
        break;
    case Notes:
        pin.notes = text;
        break;
    default:
        break;
    }
}

bool PinTableModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    const Connector *current = m_document->model()->find<Connector>(m_connectorId);
    if (!current || index.row() >= int(current->pins.size()))
        return false;
    if (role != (index.column() == Plug ? Qt::CheckStateRole : Qt::EditRole))
        return false;
    QString text = value.toString();
    if (index.column() == Plug)
        text = Qt::CheckState(value.toInt()) == Qt::Checked ? u"1"_s : QString();
    return setCellTexts({{index, text}});
}

bool PinTableModel::setCellTexts(const std::vector<std::pair<QModelIndex, QString>> &cells)
{
    const Connector *current = m_document->model()->find<Connector>(m_connectorId);
    if (!current)
        return false;
    Connector updated = *current;
    PinConnections connections;
    for (const auto &[index, text] : cells) {
        if (!index.isValid() || index.row() >= int(updated.pins.size()))
            continue;
        if (index.column() == BaseFunction || (index.column() == Label && current->deviceMember))
            continue;
        Pin &pin = updated.pins[size_t(index.row())];
        if (index.column() == Wired) {
            if (text != data(index, Qt::EditRole).toString())
                connections.emplace_back(PinRef{updated.id, pin.id}, text);
        } else {
            applyText(pin, index.column(), text);
        }
    }
    if (!connections.empty()) {
        QStringList unknown;
        if (!checkPinConnections(qobject_cast<QWidget *>(QObject::parent()), m_document, connections, &unknown)) {
            if (!unknown.isEmpty())
                emit connectionsNotFound(unknown);
            return false;
        }
    }
    UndoBatch batch(m_document->undoStack(), cells.size() == 1 ? tr("Edit pin") : tr("Edit pins"));
    // The connector first: new wires may then fill empty circuit text on its pins.
    batch.push(updateConnector(m_document->model(), updated, tr("Edit pin")));
    applyPinConnections(m_document, connections, batch);
    return batch.pushedAny();
}

QString PinTableModel::housingPartNumber() const
{
    const Connector *c = m_document->model()->find<Connector>(m_connectorId);
    return c ? c->partNumber : QString();
}

std::vector<PartChoice> PinTableModel::partChoices(int column) const
{
    PinPartKind kind;
    switch (column) {
    case Terminal:
        kind = PinPartKind::Terminal;
        break;
    case Seal:
        kind = PinPartKind::Seal;
        break;
    case PlugPart:
        kind = PinPartKind::Plug;
        break;
    default:
        return {};
    }
    const auto *model = m_document->model();
    const auto &library = model->library();
    const auto *c = model->find<Connector>(m_connectorId);
    auto choices = pinPartChoices(library, housingPartNumber(), kind, c ? c->extra.value(u"catalogRef").toString() : QString());
    const auto *record = c ? documentedConnector(library, *c) : nullptr;
    if (record) {
        const QStringView type = kind == PinPartKind::Terminal ? QStringView(u"contact") : kind == PinPartKind::Seal ? QStringView(u"connector-seal") : QStringView(u"cavity-plug");
        const auto exact = compatibleConnectorAccessories(library, *record, type);
        for (auto i = exact.rbegin(); i != exact.rend(); ++i) {
            const auto pn = (*i)->value(u"partNumber").toString();
            std::erase_if(choices, [&](const PartChoice &choice) { return choice.partNumber == pn; });
            choices.insert(choices.begin(), {pn, library.pinPart(kind, pn), true});
        }
    }
    return choices;
}

QStringList PinTableModel::wiredChoices(int row) const
{
    const Harness &harness = m_document->model()->harness();
    const Connector *c = m_document->model()->find<Connector>(m_connectorId);
    const WireEnd self = c && row >= 0 && row < int(c->pins.size())
                             ? WireEnd(PinRef{c->id, c->pins[size_t(row)].id})
                             : WireEnd(SpliceRef{});
    QStringList choices;
    for (const WireEndChoice &choice : wireEndChoices(harness)) {
        if (choice.end != self)
            choices << choice.text;
    }
    return choices;
}

Qt::ItemFlags PinTableModel::flags(const QModelIndex &index) const
{
    const auto *connector = m_document->model()->find<Connector>(m_connectorId);
    if (index.column() == BaseFunction || (index.column() == Label && connector && connector->deviceMember))
        return Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    if (index.column() == Plug)
        return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable;
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable;
}

QVariant PinTableModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (role == Qt::ToolTipRole && orientation == Qt::Horizontal && section == Wired)
        return tr("Where the pin's wires go, e.g. \"ECU : 12\" or a splice. Type a pin, splice or flying "
                  "lead to wire it there; separate several with commas. New wires are numbered and "
                  "use the current wire color and gauge.");
    if (role == Qt::ToolTipRole && orientation == Qt::Horizontal && section == Plug)
        return tr("Unused cavity fitted with a blind plug.");
    if (role == Qt::ToolTipRole && orientation == Qt::Horizontal && section == PlugPart)
        return tr("Cavity plug part number. Entering one marks the cavity as plugged.");
    if (role == Qt::ToolTipRole && orientation == Qt::Horizontal && section == BaseFunction)
        return tr("Manufacturer function from the saved device pinout. Enter your own text in Circuit / User Label.");
    if (role != Qt::DisplayRole)
        return {};
    if (orientation == Qt::Vertical)
        return section + 1;
    switch (section) {
    case Label:
        return tr("Pin");
    case BaseFunction:
        return tr("Base Function");
    case Circuit:
        return tr("Circuit / User Label");
    case Wired:
        return tr("Wired to");
    case Terminal:
        return tr("Terminal P/N");
    case Seal:
        return tr("Seal P/N");
    case Plug:
        return tr("Plug");
    case PlugPart:
        return tr("Plug P/N");
    case Notes:
        return tr("Notes");
    default:
        return {};
    }
}

// ---- PinTableView -----------------------------------------------------------------

namespace {

// Selected cells, top to bottom then left to right.
QModelIndexList sortedSelection(const QItemSelectionModel *selection)
{
    QModelIndexList cells = selection->selectedIndexes();
    std::sort(cells.begin(), cells.end(), [](const QModelIndex &a, const QModelIndex &b) {
        return a.row() != b.row() ? a.row() < b.row() : a.column() < b.column();
    });
    return cells;
}

// An item for a part completer: shown as "PN — description", completing to the part number
// (Qt::UserRole, see partCompleter()).
QStandardItem *partItem(const PartChoice &choice, const QString &housing)
{
    QStringList details;
    if (choice.part && !choice.part->description.isEmpty())
        details << choice.part->description;
    if (choice.madeForHousing)
        details << PinTableModel::tr("made for %1").arg(housing);
    QString text = choice.partNumber;
    if (!details.isEmpty())
        text += u" — "_s + details.join(u", "_s);
    if (choice.part && choice.part->approximate)
        text = PinTableModel::tr("%1 (approx.)").arg(text);
    auto *item = new QStandardItem(text);
    item->setData(choice.partNumber, Qt::UserRole);
    if (choice.madeForHousing) {
        QFont font = item->font();
        font.setBold(true);
        item->setFont(font);
    }
    return item;
}

// Opens the completer's list for `prefix`, wide enough for its text (lists are otherwise
// only as wide as the field, cutting off descriptions).
void showCompletions(QCompleter *completer, const QString &prefix)
{
    QAbstractItemView *popup = completer->popup();
    popup->setMinimumWidth(std::min(popup->sizeHintForColumn(0) + 40, 640));
    completer->setCompletionPrefix(prefix);
    completer->complete();
}

// Qt keeps a completer list on screen using the field's width, before the list's minimum
// width (set in showCompletions) makes it wider. Pull the widened list back onto the field's
// screen as it opens, so it does not run off the edge onto another monitor.
class KeepPopupOnScreen : public QObject
{
public:
    explicit KeepPopupOnScreen(QCompleter *completer)
        : QObject(completer)
        , m_completer(completer)
    {
    }

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::Show && m_completer->widget()) {
            auto *popup = static_cast<QWidget *>(watched);
            const QRect screen = m_completer->widget()->screen()->availableGeometry();
            QRect geometry = popup->geometry();
            geometry.setWidth(std::min(geometry.width(), screen.width()));
            if (geometry.right() > screen.right())
                geometry.moveRight(screen.right());
            if (geometry.left() < screen.left())
                geometry.moveLeft(screen.left());
            if (geometry != popup->geometry())
                popup->setGeometry(geometry);
        }
        return false;
    }

private:
    QCompleter *m_completer;
};

QCompleter *partCompleter(QStandardItemModel *items, QWidget *parent)
{
    auto *completer = new QCompleter(items, parent);
    completer->popup()->installEventFilter(new KeepPopupOnScreen(completer));
    completer->setCompletionRole(Qt::UserRole);
    completer->setCaseSensitivity(Qt::CaseInsensitive);
    completer->setFilterMode(Qt::MatchContains);
    completer->setMaxVisibleItems(15);
    return completer;
}

// Typing in a cell while several cells of its column are selected fills them all.
class PinCellDelegate : public QStyledItemDelegate
{
public:
    PinCellDelegate(QTableView *view, PinTableModel *pins)
        : QStyledItemDelegate(view)
        , m_view(view)
        , m_pins(pins)
    {
    }

    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &option,
                          const QModelIndex &index) const override
    {
        QWidget *editor = QStyledItemDelegate::createEditor(parent, option, index);
        auto *line = qobject_cast<QLineEdit *>(editor);
        if (line && index.column() == PinTableModel::Circuit) {
            const QStringList suggestions = preferences::circuitSuggestionsFor(m_pins->harness());
            if (!suggestions.isEmpty()) {
                auto *completer = new QCompleter(suggestions, line);
                completer->setCaseSensitivity(Qt::CaseInsensitive);
                completer->setFilterMode(Qt::MatchContains);
                line->setCompleter(completer);
            }
        }
        if (line && index.column() == PinTableModel::Wired) {
            auto *completer = new QCompleter(m_pins->wiredChoices(index.row()), line);
            completer->setCaseSensitivity(Qt::CaseInsensitive);
            completer->setFilterMode(Qt::MatchContains);
            line->setCompleter(completer);
        }
        const std::vector<PartChoice> parts = line ? m_pins->partChoices(index.column()) : std::vector<PartChoice>{};
        if (!parts.empty()) {
            // Library parts, those made for the housing first (in bold); the list opens with
            // the editor so they can be picked without typing.
            auto *items = new QStandardItemModel(line);
            const QString housing = m_pins->housingPartNumber();
            for (const PartChoice &choice : parts)
                items->appendRow(partItem(choice, housing));
            QCompleter *completer = partCompleter(items, line);
            line->setCompleter(completer);
            QTimer::singleShot(0, line, [line, completer] { showCompletions(completer, line->text()); });
        }
        return editor;
    }

    void setModelData(QWidget *editor, QAbstractItemModel *model, const QModelIndex &index) const override
    {
        auto *line = qobject_cast<QLineEdit *>(editor);
        if (!line) {
            QStyledItemDelegate::setModelData(editor, model, index);
            return;
        }
        std::vector<std::pair<QModelIndex, QString>> cells{{index, line->text()}};
        for (const QModelIndex &cell : m_view->selectionModel()->selectedIndexes()) {
            if (cell.column() == index.column() && cell != index)
                cells.emplace_back(cell, line->text());
        }
        m_pins->setCellTexts(cells);
    }

private:
    QTableView *m_view;
    PinTableModel *m_pins;
};

// Pin table with spreadsheet-style keys: Ctrl+C copies the selected cells (tab separated),
// Ctrl+V pastes (one value fills every selected cell, a block pastes from the top left
// selected cell), Delete clears the selected cells and Space toggles every selected Plug box.
class PinTableView : public QTableView
{
public:
    explicit PinTableView(QWidget *parent)
        : QTableView(parent)
    {
    }

    PinTableModel *pins() const { return static_cast<PinTableModel *>(model()); }

protected:
    bool event(QEvent *event) override
    {
        // Keep these keys from window shortcuts while the table has focus.
        if (event->type() == QEvent::ShortcutOverride && state() != EditingState) {
            auto *key = static_cast<QKeyEvent *>(event);
            if (key == QKeySequence::Copy || key == QKeySequence::Paste || key == QKeySequence::Delete
                || key->key() == Qt::Key_Backspace) {
                event->accept();
                return true;
            }
        }
        return QTableView::event(event);
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (state() != EditingState && selectionModel() && pins()) {
            if (event == QKeySequence::Copy) {
                copy();
                return;
            }
            if (event == QKeySequence::Paste) {
                paste();
                return;
            }
            if (event == QKeySequence::Delete || event->key() == Qt::Key_Backspace) {
                std::vector<std::pair<QModelIndex, QString>> cells;
                for (const QModelIndex &cell : selectionModel()->selectedIndexes())
                    cells.emplace_back(cell, QString());
                pins()->setCellTexts(cells);
                return;
            }
            if (event->key() == Qt::Key_Space && currentIndex().column() == PinTableModel::Plug) {
                const bool plug = pins()->cellText(currentIndex()).isEmpty();
                std::vector<std::pair<QModelIndex, QString>> cells;
                for (const QModelIndex &cell : selectionModel()->selectedIndexes()) {
                    if (cell.column() == PinTableModel::Plug)
                        cells.emplace_back(cell, plug ? u"1"_s : QString());
                }
                if (cells.empty())
                    cells.emplace_back(currentIndex(), plug ? u"1"_s : QString());
                pins()->setCellTexts(cells);
                return;
            }
        }
        QTableView::keyPressEvent(event);
    }

private:
    void copy()
    {
        const QModelIndexList cells = sortedSelection(selectionModel());
        if (cells.isEmpty())
            return;
        int top = cells.first().row(), bottom = cells.last().row();
        int left = cells.first().column(), right = left;
        for (const QModelIndex &cell : cells) {
            left = std::min(left, cell.column());
            right = std::max(right, cell.column());
        }
        QStringList rows;
        for (int row = top; row <= bottom; ++row) {
            QStringList values;
            for (int column = left; column <= right; ++column) {
                if (isColumnHidden(column))
                    continue;
                const QModelIndex cell = model()->index(row, column);
                values << (selectionModel()->isSelected(cell) ? pins()->cellText(cell) : QString());
            }
            rows << values.join(u'\t');
        }
        QGuiApplication::clipboard()->setText(rows.join(u'\n'));
    }

    void paste()
    {
        QString text = QGuiApplication::clipboard()->text();
        text.remove(u'\r');
        if (text.endsWith(u'\n'))
            text.chop(1);
        QList<QStringList> block;
        for (const QString &row : text.split(u'\n'))
            block << row.split(u'\t');
        std::vector<std::pair<QModelIndex, QString>> cells;
        const QModelIndexList selected = sortedSelection(selectionModel());
        if (block.size() == 1 && block.first().size() == 1) {
            for (const QModelIndex &cell : selected)
                cells.emplace_back(cell, block.first().first());
        } else {
            QModelIndex start = selected.isEmpty() ? currentIndex() : selected.first();
            for (const QModelIndex &cell : selected) {
                if (cell.column() < start.column())
                    start = model()->index(start.row(), cell.column());
            }
            if (!start.isValid())
                return;
            for (qsizetype r = 0; r < block.size(); ++r) {
                int column = start.column();
                for (const auto &text : block[r]) {
                    while (column < model()->columnCount() && isColumnHidden(column))
                        ++column;
                    const QModelIndex cell = model()->index(start.row() + int(r), column++);
                    if (cell.isValid())
                        cells.emplace_back(cell, text);
                }
            }
        }
        if (cells.empty())
            return;
        pins()->setCellTexts(cells);
        // Select what was pasted, so it can be pasted again or cleared.
        QItemSelection pasted;
        for (const auto &cell : cells)
            pasted.select(cell.first, cell.first);
        selectionModel()->select(pasted, QItemSelectionModel::ClearAndSelect);
    }
};

} // namespace

// ---- ConnectorPanel ---------------------------------------------------------------

ConnectorPanel::ConnectorPanel(Document *document, QWidget *parent)
    : QWidget(parent)
    , m_document(document)
    , m_label(new QLineEdit(this))
    , m_partNumber(new QLineEdit(this))
    , m_housings(partCompleter(new QStandardItemModel(this), m_partNumber))
    , m_browse(new QToolButton(this))
    , m_manual(new QToolButton(this))
    , m_manufacturer(new QLineEdit(this))
    , m_backshell(new QLineEdit(this))
    , m_backshellStatus(new QLabel(this))
    , m_strainRelief(new QLineEdit(this))
    , m_factory(new QCheckBox(tr("&Factory connector"), this))
    , m_description(new QLineEdit(this))
    , m_gender(new QComboBox(this))
    , m_notes(new CommitTextEdit(this))
    , m_pinCount(new QSpinBox(this))
    , m_pattern(new QPushButton(tr("Pin labels..."), this))
    , m_collapsed(new QCheckBox(tr("Collapsed"), this))
    , m_visibleRows(new QSpinBox(this))
    , m_pins(new PinTableModel(document, this))
    , m_table(new PinTableView(this))
    , m_wiredMessage(new QLabel(this))
    , m_physicalPreview(new QLabel(this))
    , m_mates(new QComboBox(this))
    , m_housingBoot(new HousingBootPanel(document, this))
{
    m_gender->addItem(tr("None"), int(Gender::None));
    m_gender->addItem(tr("Male"), int(Gender::Male));
    m_gender->addItem(tr("Female"), int(Gender::Female));
    m_pinCount->setRange(kMinPins, kMaxPins);
    m_pinCount->setKeyboardTracking(false);
    m_visibleRows->setRange(0, kMaxPins);
    m_visibleRows->setSpecialValueText(tr("All"));
    m_visibleRows->setKeyboardTracking(false);
    m_visibleRows->setToolTip(tr("Rows shown before the connector box scrolls. Useful for large connectors."));

    auto *pinsRow = new QHBoxLayout;
    pinsRow->addWidget(m_pinCount, 1);
    pinsRow->addWidget(m_pattern);
    auto *displayRow = new QHBoxLayout;
    displayRow->addWidget(m_collapsed);
    displayRow->addWidget(new QLabel(tr("Visible rows:"), this));
    displayRow->addWidget(m_visibleRows, 1);

    m_partNumber->setCompleter(m_housings);
    m_housings->setCompletionMode(QCompleter::UnfilteredPopupCompletion);
    m_partNumber->installEventFilter(this);
    m_housings->popup()->installEventFilter(this);
    m_partNumber->setAccessibleName(tr("Connector part number"));
    m_partNumber->setToolTip(tr("Search maker, family, part number or application aliases, then select an exact result. "
                                "Use Custom to enter a manual part number. An unselected search changes nothing."));
    m_browse->setArrowType(Qt::DownArrow);
    m_browse->setToolTip(tr("Show connector housings, headers and device groups"));
    m_browse->setAccessibleName(tr("Show library housings"));
    auto *partNumberRow = new QHBoxLayout;
    partNumberRow->addWidget(m_partNumber, 1);
    partNumberRow->addWidget(m_browse);
    m_manual->setText(tr("Custom…"));
    m_manual->setAccessibleName(tr("Enter custom connector part number"));
    partNumberRow->addWidget(m_manual);
    connect(m_manual, &QToolButton::clicked, this, [this] {
        const auto *current = m_document->model()->find<Connector>(m_id);
        if (!current) return;
        bool ok = false;
        const auto pn = QInputDialog::getText(this, tr("Custom connector part number"),
            tr("Manual part number (no library pin assignment):"), QLineEdit::Normal, current->partNumber, &ok);
        if (!ok) { refresh(); return; }
        m_partNumber->setText(pn);
        commitInfoFromFields(false, true);
        refresh();
    });
    connect(m_browse, &QToolButton::clicked, this, [this] {
        m_partNumber->setFocus();
        filterHousings({});
        showCompletions(m_housings, QString());
    });
    connect(m_partNumber, &QLineEdit::textEdited, this, [this](const QString &query) {
        filterHousings(query);
        if (m_housings->model()->rowCount() > 0)
            showCompletions(m_housings, QString());
    });
    connect(m_housings, qOverload<const QModelIndex &>(&QCompleter::activated), this, [this](const QModelIndex &choice) {
        if (choice.data(Qt::UserRole + 2).toBool()) {
            m_housings->popup()->hide();
            if (const auto &definition = pro8Definition(); definition)
                emit deviceGroupRequested(m_id, *definition);
            // Let the line edit finish handling completion before restoring the saved SKU.
            QTimer::singleShot(0, this, &ConnectorPanel::refresh);
            return;
        }
        const auto pn = choice.data(Qt::UserRole).toString();
        const auto ref = choice.data(Qt::UserRole + 1).toString();
        const auto *housing = m_document->model()->library().connectorPart(pn);
        if (!housing || housing->extra.value(u"catalogRef").toString() != ref) { refresh(); return; }
        m_partNumber->setText(pn);
        commitInfoFromFields(true);
        refresh();
    });
    connect(m_partNumber, &QLineEdit::editingFinished, this, [this] {
        // Qt may finish the line edit immediately before emitting activated on
        // a clicked popup result. Restore only after that explicit selection.
        QTimer::singleShot(0, this, [this] {
            if (!m_pendingHousing.isEmpty() || m_housings->popup()->isVisible()) return;
            if (const auto *current = m_document->model()->find<Connector>(m_id)) {
                const QSignalBlocker block(m_partNumber);
                m_partNumber->setText(current->partNumber);
            }
        });
    });
    connect(document->model(), &HarnessModel::libraryChanged, this, &ConnectorPanel::refreshHousings);
    connect(document->model(), &HarnessModel::harnessReset, this, &ConnectorPanel::refreshHousings);
    refreshHousings();

    auto *form = new QFormLayout;
    form->addRow(tr("&Label:"), m_label);
    // A row holding a layout gets no buddy, so the label is made here to keep its shortcut
    // (otherwise Qt shows the "&" itself).
    auto *partNumberLabel = new QLabel(tr("&Part number:"), this);
    partNumberLabel->setBuddy(m_partNumber);
    form->addRow(partNumberLabel, partNumberRow);
    form->addRow(tr("&Manufacturer:"), m_manufacturer);
    form->addRow(tr("&Description:"), m_description);
    form->addRow(tr("&Gender:"), m_gender);
    auto *physical = new QPushButton(tr("Physical Face / Compatible Parts…"), this);
    connect(physical, &QPushButton::clicked, this, [this] { showConnectorPreview(m_document, m_id, this); });
    m_physicalPreview->setAccessibleName(tr("Physical connector preview"));
    m_physicalPreview->setWordWrap(true);
    m_physicalPreview->setAlignment(Qt::AlignHCenter);
    m_physicalPreview->setTextFormat(Qt::RichText);
    m_physicalPreview->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
    connect(m_physicalPreview, &QLabel::linkActivated, this, [this](const QString &link) {
        if (link == u"show-face")
            showConnectorPreview(m_document, m_id, this);
    });
    form->addRow(m_physicalPreview);
    form->addRow(physical);
    m_mates->setAccessibleName(tr("Documented mating options"));
    m_mates->setToolTip(tr("Informational documented mating options. Choosing one here does not add a connector or purchase hardware."));
    form->addRow(tr("Mating options:"), m_mates);
    form->addRow(m_housingBoot);
    m_backshell->setAccessibleName(tr("Backshell part number"));
    m_backshell->setPlaceholderText(tr("none"));
    auto *backCompleter = new QCompleter(new QStringListModel(m_backshell), m_backshell);
    backCompleter->setCaseSensitivity(Qt::CaseInsensitive);
    m_backshell->setCompleter(backCompleter);
    m_backshell->setToolTip(tr("Documented compatible backshell part numbers are offered; selection is explicit."));
    m_strainRelief->setAccessibleName(tr("Strain relief part number"));
    m_strainRelief->setPlaceholderText(tr("none"));
    m_strainRelief->setToolTip(tr("Strain relief at the connector, e.g. the zip tie or clamp on its backshell. "
                                  "Counted in the BOM with the other ties."));
    auto *backBrowse=new QPushButton(tr("Catalog…"),this);
    backBrowse->setAccessibleName(tr("Choose Compatible Backshell from Catalog…"));
    backBrowse->setToolTip(tr("Browse documented compatible backshells for this exact connector. Manual entry remains available."));
    connect(backBrowse,&QPushButton::clicked,this,&ConnectorPanel::chooseBackshell);
    auto *backRow=new QHBoxLayout;
    backRow->addWidget(m_backshell,1);
    backRow->addWidget(backBrowse);
    auto *backLabel=new QLabel(tr("&Backshell:"),this);
    backLabel->setBuddy(m_backshell);
    form->addRow(backLabel,backRow);
    m_backshellStatus->setWordWrap(true);
    m_backshellStatus->setAccessibleName(tr("Backshell compatibility"));
    form->addRow(m_backshellStatus);
    form->addRow(tr("&Strain relief:"), m_strainRelief);
    m_factory->setToolTip(tr("Part of the existing (factory) harness: drawn dashed, and only the terminals "
                             "of add-on wires in it are counted in the BOM."));
    form->addRow(m_factory);
    form->addRow(tr("&Notes:"), m_notes);
    form->addRow(tr("Pins:"), pinsRow);
    form->addRow(tr("Display:"), displayRow);

    m_table->setModel(m_pins);
    m_table->setColumnWidth(PinTableModel::BaseFunction, 154);
    m_table->setColumnHidden(PinTableModel::BaseFunction, true);
    m_table->setColumnWidth(PinTableModel::Label, 50);
    m_table->setColumnWidth(PinTableModel::Circuit, 132);
    m_table->setItemDelegate(new PinCellDelegate(m_table, m_pins));
    m_table->setToolTip(tr("Select several cells to fill them at once: type a value, paste one with "
                           "Ctrl+V, or press Delete to clear them. Ctrl+C copies the selected cells."));
    m_wiredMessage->setWordWrap(true);
    m_wiredMessage->hide();
    connect(m_pins, &PinTableModel::connectionsNotFound, this, [this](const QStringList &names) {
        m_wiredMessage->setText(tr("Not wired: nothing is called %1. Use a pin as \"Connector : Pin\", "
                                   "a splice or a flying lead name.")
                                    .arg(names.join(tr(", "))));
        m_wiredMessage->show();
    });
    connect(m_document->undoStack(), &QUndoStack::indexChanged, m_wiredMessage, &QWidget::hide);
    m_table->setAccessibleName(tr("Pins"));
    m_pinCount->setAccessibleName(tr("Pin count"));
    m_pattern->setAccessibleDescription(tr("Fill pin labels from a pattern such as A1-A8, B1-B8"));
    m_collapsed->setAccessibleName(tr("Collapse connector box"));
    m_visibleRows->setAccessibleName(tr("Visible rows before the connector box scrolls"));
    m_table->verticalHeader()->setDefaultSectionSize(22);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed
                             | QAbstractItemView::AnyKeyPressed);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(m_table, 1);
    layout->addWidget(m_wiredMessage);

    for (QLineEdit *edit : {m_label, m_manufacturer, m_description, m_backshell, m_strainRelief})
        connect(edit, &QLineEdit::editingFinished, this, &ConnectorPanel::commitInfo);
    connect(m_gender, &QComboBox::activated, this, &ConnectorPanel::commitInfo);
    connect(m_factory, &QCheckBox::clicked, this, &ConnectorPanel::commitInfo);
    m_notes->onCommit = [this] { commitInfo(); };
    connect(m_pinCount, &QSpinBox::valueChanged, this, [this](int count) {
        if (!changePinCount(this, m_document, m_id, count))
            refresh();
    });
    connect(m_pattern, &QPushButton::clicked, this, &ConnectorPanel::openPatternDialog);
    connect(m_collapsed, &QCheckBox::clicked, this, [this](bool on) {
        emit displayChangeRequested(m_id, on, m_visibleRows->value());
    });
    connect(m_visibleRows, &QSpinBox::valueChanged, this, [this](int rows) {
        emit displayChangeRequested(m_id, m_collapsed->isChecked(), rows);
    });

    HarnessModel *model = document->model();
    connect(model, &HarnessModel::entityChanged, this, [this](EntityKind kind, const QString &id) {
        if (kind == EntityKind::Connector && id == m_id)
            refresh();
        else if (kind == EntityKind::Wire) refreshPreview();
    });
    connect(model, &HarnessModel::entityAdded, this, [this](EntityKind kind, const QString &) { if (kind == EntityKind::Wire) refreshPreview(); });
    connect(model, &HarnessModel::entityRemoved, this, [this](EntityKind kind, const QString &) { if (kind == EntityKind::Wire) refreshPreview(); });
    connect(model, &HarnessModel::libraryChanged, this, &ConnectorPanel::refreshPreview);
    connect(model, &HarnessModel::placementChanged, this, [this](const QString &key) {
        if (key == m_id)
            refresh();
    });
}

void ConnectorPanel::setConnector(const QString &id)
{
    m_id = id;
    m_pins->setConnector(id);
    m_housingBoot->setConnector(id);
    refresh();
}

void ConnectorPanel::refresh()
{
    const Connector *c = m_document->model()->find<Connector>(m_id);
    if (!c)
        return;
    const QSignalBlocker b0(m_backshell), b00(m_strainRelief), b1(m_label), b2(m_partNumber), b3(m_manufacturer), b4(m_description), b5(m_gender),
        b6(m_pinCount), b7(m_collapsed), b8(m_visibleRows), b9(m_factory);
    m_factory->setChecked(c->factory);
    m_label->setText(c->label);
    m_partNumber->setText(c->partNumber);
    m_manufacturer->setText(c->manufacturer);
    m_backshell->setText(c->backshellPartNumber);
    m_strainRelief->setText(c->strainReliefPartNumber);
    m_description->setText(c->description);
    m_gender->setCurrentIndex(m_gender->findData(int(c->gender)));
    m_notes->setTextIfDifferent(c->notes);
    m_pinCount->setValue(int(c->pins.size()));
    const bool mapped = c->deviceMember.has_value();
    m_partNumber->setReadOnly(mapped);
    m_manufacturer->setReadOnly(mapped);
    m_browse->setEnabled(!mapped);
    m_manual->setEnabled(!mapped);
    m_pinCount->setEnabled(!mapped);
    m_pattern->setEnabled(!mapped);
    m_table->setColumnHidden(PinTableModel::BaseFunction, !mapped);
    const SchematicPlacement *p = m_document->model()->placement(m_id);
    m_collapsed->setChecked(p && p->collapsed);
    m_visibleRows->setValue(p ? p->maxVisibleRows : 0);
    refreshPreview();
}

bool ConnectorPanel::eventFilter(QObject *watched, QEvent *event)
{
    if ((watched == m_partNumber || watched == m_housings->popup()) && event->type() == QEvent::KeyPress
        && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
        m_housings->popup()->hide();
        refresh();
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

void ConnectorPanel::refreshPreview()
{
    if (!m_pendingHousing.isEmpty()) {
        m_physicalPreview->setText(tr("Housing selection pending: %1. The current connector is unchanged until you confirm.")
            .arg(m_pendingHousing.toHtmlEscaped()));
        return;
    }
    const auto *model = m_document->model();
    const auto *c = model->find<Connector>(m_id);
    if (!c) { m_physicalPreview->clear(); m_mates->clear(); return; }
    m_physicalPreview->setText(connectorPreviewTooltip(m_document, m_id, 144));
    const auto *record = documentedConnector(model->library(), *c);
    const QString previous = m_mates->currentData().toString();
    m_mates->clear();
    m_mates->addItem(tr("Choose to review (not assigned)"), QString());
    QStringList backshells;
    std::vector<const QJsonObject *> compatible;
    if (record) {
        for (const auto &value : record->value(u"compatibleMates").toArray()) {
            const auto mate = value.toObject();
            const auto pn = mate.value(u"partNumber").toString();
            m_mates->addItem(mate.value(u"manufacturer").toString() + u' ' + pn, pn);
        }
        compatible=compatibleConnectorAccessories(model->library(), *record, u"backshell");
        for (const auto *part : compatible)
            backshells << part->value(u"partNumber").toString();
    }
    if (m_mates->count() == 1) m_mates->setItemText(0, tr("No documented mating options"));
    m_mates->setCurrentIndex(std::max(0, m_mates->findData(previous)));
    // The manual P/N completion cannot distinguish duplicate identities;
    // only offer unambiguous numbers there. Catalog browse uses exact IDs.
    QStringList unambiguous;
    for(const auto &pn:backshells)
        if(std::count_if(backshells.begin(),backshells.end(),[&](const QString &v){return v.compare(pn,Qt::CaseInsensitive)==0;})==1)
            unambiguous << pn;
    static_cast<QStringListModel *>(m_backshell->completer()->model())->setStringList(unambiguous);
    const auto ref=c->extra.value(u"backshellCatalogRef").toString();
    const auto matches=std::count_if(compatible.begin(),compatible.end(),[&](const auto *part){
        return part->value(u"partNumber").toString()==c->backshellPartNumber && (ref.isEmpty()||catalogReference(*part)==ref);
    });
    m_backshellStatus->setVisible(!c->backshellPartNumber.isEmpty());
    m_backshellStatus->setText(matches==1?tr("Documented compatible backshell; installation fit still requires review.")
        :tr("Backshell compatibility unknown or ambiguous for this housing. Existing assignment retained; review Catalog… or manual entry."));
}

void ConnectorPanel::chooseBackshell()
{
    auto *model=m_document->model();
    const auto *connector=model->find<Connector>(m_id);
    if(!connector)return;
    const auto *record=documentedConnector(model->library(),*connector);
    std::vector<CatalogChoice> rows;
    if(record) for(const auto *part:compatibleConnectorAccessories(model->library(),*record,u"backshell"))
        rows.push_back({catalogReference(*part),catalogChoiceLabel(*part),*part});
    if(rows.empty()) {
        QMessageBox::information(this,tr("Compatible backshells"),tr("No documented compatible backshell choices for this exact housing. Existing assignment and manual entry are retained."));
        return;
    }
    const auto id=connector->id;
    const auto ref=chooseCatalogPart(this,tr("Choose Compatible Backshell from Catalog"),
        tr("Documented choices for %1. Selecting a record does not establish installation clearance or fit.").arg(connector->partNumber),
        tr("Compatible backshell choices"),tr("Backshell source information"),std::move(rows),
        connector->extra.value(u"backshellCatalogRef").toString(),[&](const CatalogChoice &choice){
            return QStringLiteral("<h3>%1</h3><p>%2</p>").arg(choice.label.toHtmlEscaped(),tr("Documented compatibility; verify installation independently.").toHtmlEscaped())
                +catalogSourceLinks(choice.record);
        });
    if(!ref)return;
    connector=model->find<Connector>(id);
    if(!connector)return;
    record=documentedConnector(model->library(),*connector);
    if(!record)return;
    const auto candidates=compatibleConnectorAccessories(model->library(),*record,u"backshell");
    const auto *chosen=catalogPartByReference(model->library(),*ref);
    if(!chosen||std::find(candidates.begin(),candidates.end(),chosen)==candidates.end())return;
    Connector edited=*connector;
    edited.backshellPartNumber=chosen->value(u"partNumber").toString();
    edited.extra[u"backshellCatalogRef"]=*ref;
    if(edited!=*connector)
        m_document->undoStack()->push(new UpdateEntityCommand<Connector>(model,edited,tr("Assign compatible backshell")));
}

void ConnectorPanel::commitInfo()
{
    commitInfoFromFields(false);
}

void ConnectorPanel::commitInfoFromFields(bool explicitPick, bool manual)
{
    if (!m_pendingHousing.isEmpty()) return;
    const Connector *current = m_document->model()->find<Connector>(m_id);
    if (!current)
        return;
    if (current->deviceMember && (explicitPick || manual))
        return;
    Connector updated = *current;
    updated.label = m_label->text();
    updated.partNumber = explicitPick || manual ? m_partNumber->text() : current->partNumber;
    updated.manufacturer = m_manufacturer->text();
    updated.backshellPartNumber = m_backshell->text().trimmed();
    if(updated.backshellPartNumber!=current->backshellPartNumber) updated.extra.remove(u"backshellCatalogRef");
    updated.strainReliefPartNumber = m_strainRelief->text().trimmed();
    updated.description = m_description->text();
    updated.gender = Gender(m_gender->currentData().toInt());
    updated.factory = m_factory->isChecked();
    updated.notes = m_notes->toPlainText();
    // A free-text change must not silently detach a boot or move it to
    // an unrelated part. Removal remains an explicit, undoable Boot action.
    if ((manual || updated.partNumber != current->partNumber || updated.manufacturer != current->manufacturer)
        && (!current->extra.value(u"bootPartNumber").toString().isEmpty()
            || !current->extra.value(u"bootCatalogRef").toString().isEmpty())) {
        refresh();
        m_housingBoot->warnBootRetained();
        return;
    }
    if (explicitPick && m_housingBoot->handleVariantChoice(updated.partNumber)) return;
    if (const ConnectorPart *housing = explicitPick ? m_document->model()->library().connectorPart(updated.partNumber) : nullptr) {
        // A saved schematic-only housing may have gained a drawing since it was selected.
        const auto ref = housing->extra.value(u"catalogRef");
        const auto *record = current->extra.value(u"cavityLabelsUnverified").toBool()
            ? catalogPartByReference(m_document->model()->library(), ref.toString()) : nullptr;
        if (updated.partNumber.trimmed() != current->partNumber.trimmed()
            || ref != current->extra.value(u"catalogRef")
            || (record && pinoutReference(*record).kind == PinoutKind::Physical)) {
            applyHousing(updated, *housing);
            return;
        }
    }
    if (manual || updated.partNumber.trimmed() != current->partNumber.trimmed() || updated.manufacturer != current->manufacturer) {
        updated.extra.remove(u"catalogRef");
        updated.extra.remove(u"catalogType");
    }
    if (updated != *current)
        m_document->undoStack()->push(
            new UpdateEntityCommand<Connector>(m_document->model(), updated, tr("Edit connector")));
}

void ConnectorPanel::applyHousing(Connector edited, const ConnectorPart &housing)
{
    HarnessModel *model = m_document->model();
    const Connector *current = model->find<Connector>(m_id);
    if (!current)
        return;
    bool logicalOnly = housing.extra.value(u"cavityLabelsUnverified").toBool();
    auto cavityLabels = housing.cavityLabels;
    m_pendingHousing = housing.partNumber;
    refreshPreview();
    if (logicalOnly) {
        const bool single = housing.cavityLabels.size() == 1;
        const auto *part = catalogPartByReference(model->library(), housing.extra.value(u"catalogRef").toString());
        const auto ref = part && part->value(u"partNumber").toString() == housing.partNumber
            && part->value(u"manufacturer").toString() == housing.manufacturer ? pinoutReference(*part) : PinoutReference{};
        const bool offered = ref.kind == PinoutKind::Physical && ref.labels.size() == cavityLabels.size();
        auto message = single
            ? tr("1 position documented for %1. The physical cavity map is not yet available. "
                 "The molded cavity label and viewing direction have not been verified. "
                 "Using this part creates one logical schematic position and retains the existing pin label where possible. "
                 "Verify the label against the manufacturer's exact drawing before wiring or installation.")
                  .arg(housing.partNumber)
            : tr("%1: %2 positions documented; physical cavity map not yet available. "
                 "Exact molded cavity labels and viewing direction have not been verified. "
                 "Using this part creates logical schematic positions and retains existing pin labels where possible. "
                 "Verify the labels against the manufacturer's exact drawing before wiring or installation.")
                  .arg(housing.partNumber).arg(housing.cavityLabels.size());
        if (offered) {
            QStringList names;
            for (const auto &name : ref.labels) names << name.toString();
            message = tr("%1 · %2\nDrawing labels in schematic order\n%3\n\n"
                         "Use drawing labels replaces pin labels in order. Existing connections stay on their pin IDs. "
                         "Check every wired position before accepting. Use schematic positions keeps current labels where possible.")
                      .arg(housing.partNumber, catalogPinoutCaption(*part), names.join(QStringLiteral(", ")));
        } else if (ref.kind != PinoutKind::Unverified) {
            const auto countText = single ? tr("1 position documented")
                                          : tr("%1 positions documented").arg(cavityLabels.size());
            message = tr("%1 · %2\n%3\nOnly schematic positions will be assigned. Check the exact housing drawing before wiring.")
                      .arg(housing.partNumber, countText, catalogPinoutCaption(*part));
        }
        QMessageBox choice(QMessageBox::Question,
            single ? tr("Use documented schematic position?") : tr("Use documented schematic positions?"),
            message, QMessageBox::NoButton, this);
        choice.setTextFormat(Qt::PlainText);
        auto *mapped = offered ? choice.addButton(tr("Use drawing labels"), QMessageBox::AcceptRole) : nullptr;
        auto *use = choice.addButton(single ? tr("Use schematic position") : tr("Use schematic positions"),
                                     QMessageBox::AcceptRole);
        auto *cancel = choice.addButton(QMessageBox::Cancel);
        choice.setDefaultButton(cancel);
        choice.setEscapeButton(cancel);
        choice.exec();
        if (mapped && choice.clickedButton() == mapped) {
            logicalOnly = false;
            cavityLabels.clear();
            for (const auto &name : ref.labels) cavityLabels << name.toString();
        } else if (choice.clickedButton() != use) {
            m_pendingHousing.clear();
            refresh();
            return;
        }
    }
    edited.extra.remove(u"cavityLabelsUnverified");
    if (logicalOnly) edited.extra[u"cavityLabelsUnverified"] = true;
    edited.extra.remove(u"catalogRef");
    edited.extra.remove(u"catalogType");
    const auto ref = housing.extra.value(u"catalogRef").toString();
    if (!ref.isEmpty()) {
        edited.extra[u"catalogRef"] = ref;
        if (housing.extra.contains(u"catalogType"))
            edited.extra[u"catalogType"] = housing.extra.value(u"catalogType");
    }
    edited.partNumber = housing.partNumber;
    if (!housing.manufacturer.isEmpty())
        edited.manufacturer = housing.manufacturer;
    const QString description = QStringList{housing.family, housing.description}
                                    .filter(QRegularExpression(u"\\S"_s))
                                    .join(u", "_s);
    if (!description.isEmpty())
        edited.description = description;
    if (housing.gender != Gender::None)
        edited.gender = housing.gender;
    edited.pins = current->pins;
    std::vector<Pin> pins = resizedPins(current->pins, int(housing.cavityLabels.size()));
    if (!logicalOnly) {
        for (size_t i = 0; i < pins.size(); ++i)
            pins[i].label = cavityLabels[qsizetype(i)];
    }
    const auto lost = wiresLostByPinChange(model->harness(), *current, pins);
    if (!confirmWireRemoval(this, model->harness(), lost, tr("Using housing %1").arg(housing.partNumber))) {
        m_pendingHousing.clear();
        refresh(); // back to the connector as it is
        return;
    }
    m_pendingHousing.clear();
    UndoBatch batch(m_document->undoStack(), tr("Use housing %1").arg(housing.partNumber));
    if (edited != *current)
        batch.push(std::make_unique<UpdateEntityCommand<Connector>>(model, edited, tr("Edit connector")));
    if (pins != current->pins)
        batch.push(setConnectorPins(model, m_id, std::move(pins), tr("Use housing pins")));
}

void ConnectorPanel::refreshHousings()
{
    const auto *current=m_document->model()->find<Connector>(m_id);
    const bool inQuery=current&&m_partNumber->hasFocus()&&m_partNumber->text()!=current->partNumber;
    filterHousings(inQuery?m_partNumber->text():QString());
}

void ConnectorPanel::filterHousings(const QString &query)
{
    QToolTip::hideText();
    auto *items = static_cast<QStandardItemModel *>(m_housings->model());
    items->clear();
    if (matchesPro8(query)) {
        if (const auto &definition = pro8Definition(); definition) {
            auto *group = new QStandardItem(tr("%1 %2 — Complete ECU (A+B+C)")
                                               .arg(definition->manufacturer, definition->name));
            group->setData(true, Qt::UserRole + 2);
            items->appendRow(group);
        }
    }
    const auto &library = m_document->model()->library();
    QHash<QString, const QJsonObject *> catalogByReference;
    catalogByReference.reserve(qsizetype(library.catalogParts.size()));
    for (const auto &part : library.catalogParts) {
        const auto ref = catalogReference(part);
        // Like catalogPartByReference(), a duplicate reference is ambiguous.
        catalogByReference[ref] = catalogByReference.contains(ref) ? nullptr : &part;
    }
    struct Result {
        int score;
        const ConnectorPart *housing;
        const QJsonObject *record;
    };
    std::vector<Result> results;
    results.reserve(library.connectorParts.size());
    for (const auto &housing : library.connectorParts) {
        const auto ref = housing.extra.value(u"catalogRef").toString();
        const auto *record = catalogByReference.value(ref);
        const auto data = record ? *record : QJsonObject{
            {u"partNumber"_s, housing.partNumber}, {u"manufacturer"_s, housing.manufacturer},
            {u"family"_s, housing.family}, {u"description"_s, housing.description}, {u"category"_s, u"connectors"_s},
            {u"cavityCount"_s, int(housing.cavityLabels.size())},
            {u"contacts"_s, housing.gender == Gender::Male ? u"male"_s : housing.gender == Gender::Female ? u"female"_s : QString{}}};
        if (const auto score = io::catalog::searchRelevance(data, query))
            results.push_back({*score, &housing, record});
    }
    std::stable_sort(results.begin(), results.end(), [](const auto &a, const auto &b) { return a.score < b.score; });
    for (const auto &result : results) {
        const auto &housing = *result.housing;
        QString text = housing.partNumber;
        const QString detail = QStringList{housing.family, housing.description}
                                   .filter(QRegularExpression(u"\\S"_s))
                                   .join(u", "_s);
        if (!detail.isEmpty())
            text += u" — "_s + detail;
        if (!housing.manufacturer.isEmpty()) text += u" — "_s + housing.manufacturer;
        if (const auto *record = result.record) {
            QStringList aliases;
            for (const auto &value : record->value(u"applicationAliases").toArray()) aliases << value.toString();
            if (!aliases.isEmpty()) text += u" — "_s + aliases.join(u", "_s);
            const auto key = record->value(u"keyCode").toString();
            if (!key.isEmpty()) text += tr(" — Key %1").arg(key);
        }
        if (housing.extra.value(u"catalogType").toString() == u"header")
            text += tr(" — Board header");
        if (housing.extra.value(u"cavityLabelsUnverified").toBool()) {
            const auto kind = result.record ? pinoutReference(*result.record).kind : PinoutKind::Unverified;
            text += kind == PinoutKind::Unverified ? tr(" — documented positions only; cavity map unavailable")
                                                   : QStringLiteral(" — ") + pinoutFilterLabel(kind);
        }
        if (housing.approximate)
            text = tr("%1 (approx.)").arg(text);
        auto *item = new QStandardItem(text);
        item->setData(housing.partNumber, Qt::UserRole);
        item->setData(housing.extra.value(u"catalogRef").toString(), Qt::UserRole + 1);
        items->appendRow(item);
    }
    if (items->rowCount() == 0) m_housings->popup()->hide();
}

void ConnectorPanel::openPatternDialog()
{
    const Connector *c = m_document->model()->find<Connector>(m_id);
    if (!c)
        return;
    PinPatternDialog dialog(int(c->pins.size()), this);
    if (dialog.exec() != QDialog::Accepted)
        return;
    const QStringList labels = dialog.labels();
    std::vector<Pin> pins = c->pins;
    if (dialog.resizeToFit())
        pins = resizedPins(pins, int(labels.size()));
    for (qsizetype i = 0; i < labels.size() && i < qsizetype(pins.size()); ++i)
        pins[size_t(i)].label = labels[i];
    setPins(this, m_document, m_id, std::move(pins), tr("Apply pin labels"));
}

} // namespace tbh::app
