// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/BootPartsPage.h"

#include "model/Library.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QTableWidget>
#include <QUndoCommand>
#include <QUndoStack>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>
#include <utility>

namespace tbh::app {
namespace {

class Tr
{
    Q_DECLARE_TR_FUNCTIONS(tbh::app::BootPartsPage)
};

void addKinds(QComboBox *combo)
{
    combo->addItem(Tr::tr("Straight connector boot"), int(BootKind::Straight));
    combo->addItem(Tr::tr("45-degree connector boot"), int(BootKind::Angle45));
    combo->addItem(Tr::tr("90-degree connector boot"), int(BootKind::Angle90));
    combo->addItem(Tr::tr("T breakout"), int(BootKind::TBreakout));
    combo->addItem(Tr::tr("Y breakout"), int(BootKind::YBreakout));
    combo->addItem(Tr::tr("Multi-leg breakout"), int(BootKind::MultiLeg));
    combo->addItem(Tr::tr("Inline transition"), int(BootKind::InlineTransition));
}

QString number(const std::optional<double> &value)
{
    QLocale locale = QLocale::c();
    locale.setNumberOptions(QLocale::OmitGroupSeparator);
    return value ? locale.toString(*value, 'g', QLocale::FloatingPointShortest) : QString();
}

QStringList lines(const QString &text)
{
    QStringList result;
    for (const QString &line : text.split(u'\n')) {
        if (!line.trimmed().isEmpty())
            result << line.trimmed();
    }
    return result;
}

bool readNumber(const QString &text, std::optional<double> &value)
{
    value.reset();
    if (text.trimmed().isEmpty())
        return true;
    bool ok = false;
    const double parsed = text.trimmed().toDouble(&ok);
    if (ok)
        value = parsed;
    return ok;
}

// Catalog actions undo within the modal library dialog, independently of harness edits.
class ChangeBootParts : public QUndoCommand
{
public:
    using Apply = std::function<void(const std::vector<BootPart> &)>;

    ChangeBootParts(const std::vector<BootPart> &before, std::vector<BootPart> after,
                    Apply apply, const QString &action)
        : QUndoCommand(action), m_before(before), m_after(std::move(after)), m_apply(std::move(apply))
    {
    }

    void redo() override { m_apply(m_after); }
    void undo() override { m_apply(m_before); }

private:
    std::vector<BootPart> m_before;
    std::vector<BootPart> m_after;
    Apply m_apply;
};

std::optional<BootPart> editBoot(QWidget *parent, BootPart original, const std::vector<BootPart> &catalog, int index)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(index < 0 ? Tr::tr("Add Boot") : Tr::tr("Edit Boot"));
    dialog.resize(570, 690);
    auto *layout = new QVBoxLayout(&dialog);
    auto *scroll = new QScrollArea(&dialog);
    scroll->setWidgetResizable(true);
    auto *body = new QWidget(scroll);
    scroll->setWidget(body);
    layout->addWidget(scroll, 1);
    auto *form = new QFormLayout(body);

    auto *kind = new QComboBox(body);
    addKinds(kind);
    kind->setCurrentIndex(kind->findData(int(original.kind)));
    form->addRow(Tr::tr("Boot &kind"), kind);
    auto field = [&](const QString &label, const QString &value) {
        auto *edit = new QLineEdit(value, body);
        form->addRow(label, edit);
        return edit;
    };
    auto multiline = [&](const QString &label, const QString &value, const QString &placeholder) {
        auto *edit = new QPlainTextEdit(value, body);
        edit->setPlaceholderText(placeholder);
        edit->setMaximumHeight(edit->fontMetrics().lineSpacing() * 4);
        form->addRow(label, edit);
        return edit;
    };
    auto *manufacturer = field(Tr::tr("&Manufacturer"), original.manufacturer);
    auto *partNumber = field(Tr::tr("Manufacturer &part number"), original.partNumber);
    auto *family = field(Tr::tr("Product &family"), original.family);
    auto *description = multiline(Tr::tr("&Description"), original.description, {});
    auto *material = field(Tr::tr("M&aterial"), original.material);
    auto *adhesive = field(Tr::tr("Ad&hesive type"), original.adhesive);
    auto *minTemp = field(Tr::tr("Minimum temperature (°C)"), number(original.minTemperatureC));
    auto *maxTemp = field(Tr::tr("Maximum temperature (°C)"), number(original.maxTemperatureC));
    auto *length = field(Tr::tr("Overall length (mm)"), number(original.lengthMm));
    auto *width = field(Tr::tr("Overall width (mm)"), number(original.widthMm));
    auto *height = field(Tr::tr("Overall height (mm)"), number(original.heightMm));
    auto *datasheets = multiline(Tr::tr("Datasheet references"), original.datasheets.join(u'\n'),
                                 Tr::tr("One URL or drawing reference per line"));
    auto *compatibility = multiline(Tr::tr("Compatible connectors"), original.compatibleConnectors.join(u'\n'),
                                    Tr::tr("One housing part number per line"));
    auto *verified = new QCheckBox(Tr::tr("Verified against the cited datasheet or drawing"), body);
    verified->setChecked(original.verified);
    form->addRow(verified);

    auto *openings = new QTableWidget(0, 3, body);
    openings->setAccessibleName(Tr::tr("Boot openings"));
    openings->setHorizontalHeaderLabels({Tr::tr("Drawing label"), Tr::tr("Expanded ID (mm)"), Tr::tr("Recovered ID (mm)")});
    openings->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    openings->setMinimumHeight(openings->horizontalHeader()->sizeHint().height()
                               + 5 * openings->verticalHeader()->defaultSectionSize());
    openings->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    form->addRow(Tr::tr("Openings"), openings);
    auto *help = new QLabel(Tr::tr("Use the drawing’s opening labels. Leave unknown measurements blank. Use a decimal point."), body);
    help->setWordWrap(true);
    form->addRow(help);
    auto addOpening = [openings](const BootOpening &opening, int originalIndex) {
        const int row = openings->rowCount();
        openings->insertRow(row);
        auto *label = new QTableWidgetItem(opening.label);
        label->setData(Qt::UserRole, originalIndex);
        openings->setItem(row, 0, label);
        openings->setItem(row, 1, new QTableWidgetItem(number(opening.expandedIdMm)));
        openings->setItem(row, 2, new QTableWidgetItem(number(opening.recoveredIdMm)));
    };
    if (index < 0) {
        for (size_t i = 0; i < minimumBootOpenings(original.kind); ++i)
            addOpening({}, -1);
    }
    for (size_t i = 0; i < original.openings.size(); ++i)
        addOpening(original.openings[i], int(i));
    auto *openingButtons = new QHBoxLayout;
    auto *add = new QPushButton(Tr::tr("Add Opening"), body);
    auto *remove = new QPushButton(Tr::tr("Remove Opening"), body);
    add->setAutoDefault(false);
    remove->setAutoDefault(false);
    openingButtons->addWidget(add);
    openingButtons->addWidget(remove);
    form->addRow(openingButtons);
    QObject::connect(add, &QPushButton::clicked, &dialog, [=] {
        addOpening({}, -1);
        openings->setCurrentCell(openings->rowCount() - 1, 0);
    });
    QObject::connect(remove, &QPushButton::clicked, &dialog, [=] {
        if (openings->currentRow() >= 0)
            openings->removeRow(openings->currentRow());
    });

    // Changes to catalog data require an explicit re-confirmation of verification.
    const auto unverify = [verified] { verified->setChecked(false); };
    for (auto *edit : {manufacturer, partNumber, family, material, adhesive,
                       minTemp, maxTemp, length, width, height})
        QObject::connect(edit, &QLineEdit::textEdited, &dialog, unverify);
    QObject::connect(kind, &QComboBox::currentIndexChanged, &dialog, unverify);
    QObject::connect(description, &QPlainTextEdit::textChanged, &dialog, unverify);
    QObject::connect(datasheets, &QPlainTextEdit::textChanged, &dialog, unverify);
    QObject::connect(compatibility, &QPlainTextEdit::textChanged, &dialog, unverify);
    QObject::connect(openings, &QTableWidget::itemChanged, &dialog, unverify);
    QObject::connect(remove, &QPushButton::clicked, &dialog, unverify);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    std::optional<BootPart> result;
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        BootPart part = original;
        part.kind = BootKind(kind->currentData().toInt());
        part.manufacturer = manufacturer->text().trimmed();
        part.partNumber = partNumber->text().trimmed();
        part.family = family->text().trimmed();
        part.description = description->toPlainText().trimmed();
        part.material = material->text().trimmed();
        part.adhesive = adhesive->text().trimmed();
        part.datasheets = lines(datasheets->toPlainText());
        part.compatibleConnectors = lines(compatibility->toPlainText());
        part.verified = verified->isChecked();
        const auto warn = [&](const QString &error) { QMessageBox::warning(&dialog, dialog.windowTitle(), error); };
        const std::pair<QLineEdit *, std::optional<double> *> numbers[] = {
            {minTemp, &part.minTemperatureC}, {maxTemp, &part.maxTemperatureC}, {length, &part.lengthMm},
            {width, &part.widthMm}, {height, &part.heightMm}};
        for (const auto &[edit, value] : numbers) {
            if (!readNumber(edit->text(), *value)) {
                warn(Tr::tr("Enter valid numbers in the temperature and dimension fields, or leave them blank."));
                edit->setFocus();
                return;
            }
        }
        part.openings.clear();
        for (int i = 0; i < openings->rowCount(); ++i) {
            const QTableWidgetItem *label = openings->item(i, 0);
            const int originalIndex = label->data(Qt::UserRole).toInt();
            BootOpening opening = originalIndex >= 0 ? original.openings[size_t(originalIndex)] : BootOpening{};
            opening.label = label->text().trimmed();
            if (!readNumber(openings->item(i, 1)->text(), opening.expandedIdMm)
                || !readNumber(openings->item(i, 2)->text(), opening.recoveredIdMm)) {
                warn(Tr::tr("Enter valid opening diameters or leave them blank."));
                return;
            }
            part.openings.push_back(std::move(opening));
        }
        const QString error = bootPartError(part);
        if (!error.isEmpty()) {
            warn(error);
            return;
        }
        for (size_t i = 0; i < catalog.size(); ++i) {
            if (int(i) != index && sameBootPart(catalog[i], part)) {
                warn(Tr::tr("That manufacturer and part number are already in the boot library."));
                return;
            }
        }
        result = std::move(part);
        dialog.accept();
    });
    manufacturer->setFocus();
    dialog.exec();
    return result;
}

} // namespace

BootPartsPage::BootPartsPage(const std::vector<BootPart> &parts, QWidget *parent)
    : QWidget(parent)
    , m_parts(parts)
    , m_undo(new QUndoStack(this))
    , m_search(new QLineEdit(this))
    , m_kind(new QComboBox(this))
    , m_status(new QComboBox(this))
    , m_table(new QTableWidget(0, 5, this))
    , m_edit(new QPushButton(tr("Edit Boot"), this))
    , m_remove(new QPushButton(tr("Remove Boot"), this))
{
    m_search->setPlaceholderText(tr("Search boots"));
    m_search->setAccessibleName(tr("Search boots"));
    m_kind->setAccessibleName(tr("Filter boots by kind"));
    m_kind->addItem(tr("All boot kinds"), -1);
    addKinds(m_kind);
    m_status->setAccessibleName(tr("Filter boots by verification"));
    m_status->addItem(tr("All verification statuses"), -1);
    m_status->addItem(tr("Unverified"), 0);
    m_status->addItem(tr("Verified"), 1);
    auto *filters = new QHBoxLayout;
    filters->addWidget(m_search, 1);
    filters->addWidget(m_kind);
    filters->addWidget(m_status);

    m_table->setAccessibleName(tr("Boot catalog"));
    m_table->setHorizontalHeaderLabels({tr("Manufacturer"), tr("Part Number"), tr("Product Family"),
                                        tr("Boot Kind"), tr("Verification")});
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->verticalHeader()->hide();

    auto *add = new QPushButton(tr("Add Boot"), this);
    auto *undo = new QPushButton(tr("Undo"), this);
    auto *redo = new QPushButton(tr("Redo"), this);
    undo->setAccessibleName(tr("Undo boot catalog edit"));
    redo->setAccessibleName(tr("Redo boot catalog edit"));
    undo->setEnabled(false);
    redo->setEnabled(false);
    auto *buttons = new QHBoxLayout;
    for (auto *button : {add, m_edit, m_remove, undo, redo}) {
        button->setAutoDefault(false);
        buttons->addWidget(button);
    }
    buttons->addStretch();
    auto *layout = new QVBoxLayout(this);
    layout->addLayout(filters);
    layout->addWidget(m_table, 1);
    layout->addLayout(buttons);

    connect(m_search, &QLineEdit::textChanged, this, &BootPartsPage::refresh);
    connect(m_kind, &QComboBox::currentIndexChanged, this, &BootPartsPage::refresh);
    connect(m_status, &QComboBox::currentIndexChanged, this, &BootPartsPage::refresh);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] {
        const bool selected = selectedPart() >= 0;
        m_edit->setEnabled(selected);
        m_remove->setEnabled(selected);
    });
    connect(m_table, &QTableWidget::cellDoubleClicked, this, [this] { editPart(selectedPart()); });
    connect(add, &QPushButton::clicked, this, [this] { editPart(-1); });
    connect(m_edit, &QPushButton::clicked, this, [this] { editPart(selectedPart()); });
    connect(m_remove, &QPushButton::clicked, this, &BootPartsPage::removePart);
    connect(undo, &QPushButton::clicked, m_undo, &QUndoStack::undo);
    connect(redo, &QPushButton::clicked, m_undo, &QUndoStack::redo);
    connect(m_undo, &QUndoStack::canUndoChanged, undo, &QPushButton::setEnabled);
    connect(m_undo, &QUndoStack::canRedoChanged, redo, &QPushButton::setEnabled);
    refresh();
}

int BootPartsPage::selectedPart() const
{
    const auto selected = m_table->selectedItems();
    return selected.isEmpty() ? -1 : m_table->item(selected.first()->row(), 0)->data(Qt::UserRole).toInt();
}

void BootPartsPage::refresh()
{
    m_table->setRowCount(0);
    const int kind = m_kind->currentData().toInt();
    const int status = m_status->currentData().toInt();
    const QString search = m_search->text().trimmed();
    for (size_t i = 0; i < m_parts.size(); ++i) {
        const BootPart &part = m_parts[i];
        if ((kind >= 0 && kind != int(part.kind)) || (status >= 0 && status != int(part.verified)))
            continue;
        const QString kindLabel = m_kind->itemText(m_kind->findData(int(part.kind)));
        const QStringList fields{part.manufacturer, part.partNumber, part.family, part.description, part.material,
                                 part.adhesive, kindLabel, part.compatibleConnectors.join(u' '), part.datasheets.join(u' ')};
        if (!search.isEmpty() && std::none_of(fields.begin(), fields.end(), [&](const QString &field) {
                return field.contains(search, Qt::CaseInsensitive);
            }))
            continue;
        const int row = m_table->rowCount();
        m_table->insertRow(row);
        const QStringList cells{part.manufacturer, part.partNumber, part.family, kindLabel,
                                part.verified ? tr("Verified") : tr("Unverified")};
        for (int column = 0; column < cells.size(); ++column)
            m_table->setItem(row, column, new QTableWidgetItem(cells[column]));
        m_table->item(row, 0)->setData(Qt::UserRole, int(i));
    }
    m_edit->setEnabled(false);
    m_remove->setEnabled(false);
}

void BootPartsPage::editPart(int index)
{
    BootPart original;
    if (index >= 0)
        original = m_parts[size_t(index)];
    else if (m_kind->currentData().toInt() >= 0)
        original.kind = BootKind(m_kind->currentData().toInt());
    const auto part = editBoot(this, original, m_parts, index);
    if (!part)
        return;
    auto updated = m_parts;
    if (index < 0)
        updated.push_back(*part);
    else
        updated[size_t(index)] = *part;
    replace(std::move(updated), index < 0 ? tr("Add Boot") : tr("Edit Boot"));
}

void BootPartsPage::removePart()
{
    const int index = selectedPart();
    if (index < 0)
        return;
    auto updated = m_parts;
    updated.erase(updated.begin() + index);
    replace(std::move(updated), tr("Remove Boot"));
}

void BootPartsPage::replace(std::vector<BootPart> parts, const QString &action)
{
    if (parts == m_parts)
        return;
    m_undo->push(new ChangeBootParts(m_parts, std::move(parts), [this](const std::vector<BootPart> &updated) {
        m_parts = updated;
        refresh();
    }, action));
}

} // namespace tbh::app
