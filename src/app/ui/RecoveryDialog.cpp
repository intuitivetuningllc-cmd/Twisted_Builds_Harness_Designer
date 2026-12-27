// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/RecoveryDialog.h"

#include <QDialogButtonBox>
#include <QDir>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

namespace tbh::app {

RecoveryDialog::RecoveryDialog(QWidget *parent)
    : QDialog(parent)
    , m_list(new QListWidget(this))
{
    setWindowTitle(tr("Recover Unsaved Work"));
    resize(560, 320);
    auto *intro = new QLabel(tr("The application did not close normally last time. These harnesses had "
                                "changes that were not saved. Compare the saved and recovery timestamps before choosing an action."),
                             this);
    intro->setWordWrap(true);
    m_list->setAccessibleName(tr("Unsaved harnesses"));

    auto *buttons = new QDialogButtonBox(this);
    QPushButton *open = buttons->addButton(tr("Open recovered copy"), QDialogButtonBox::ActionRole);
    QPushButton *restore = buttons->addButton(tr("Restore with backup"), QDialogButtonBox::ActionRole);
    QPushButton *keep = buttons->addButton(tr("Keep existing project"), QDialogButtonBox::ActionRole);
    QPushButton *remove = buttons->addButton(tr("Delete"), QDialogButtonBox::DestructiveRole);
    buttons->addButton(QDialogButtonBox::Cancel);
    open->setDefault(true);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(intro);
    layout->addWidget(m_list, 1);
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    const auto select = [this](Choice choice) {
        const int row = m_list->currentRow();
        if (row < 0) return;
        m_chosen = m_entries[size_t(row)];
        if (choice != Choice::OpenCopy && !m_chosen.originalTimestamp.isValid()) return;
        m_choice = choice;
        accept();
    };
    connect(open, &QPushButton::clicked, this, [select] { select(Choice::OpenCopy); });
    connect(restore, &QPushButton::clicked, this, [select] { select(Choice::RestoreBackup); });
    connect(keep, &QPushButton::clicked, this, [select] { select(Choice::KeepExisting); });
    connect(m_list, &QListWidget::currentRowChanged, this, [this, restore, keep](int row) {
        const bool saved = row >= 0 && m_entries[size_t(row)].originalTimestamp.isValid();
        restore->setEnabled(saved);
        keep->setEnabled(saved);
    });
    connect(m_list, &QListWidget::itemActivated, open, &QPushButton::click);
    connect(remove, &QPushButton::clicked, this, [this] {
        const int row = m_list->currentRow();
        if (row < 0)
            return;
        if (QMessageBox::question(this, tr("Delete Unsaved Work"),
                                  tr("Delete these unsaved changes permanently?"))
            != QMessageBox::Yes)
            return;
        Autosave::removeRecovery(m_entries[size_t(row)]);
        reload();
    });
    reload();
}

void RecoveryDialog::reload()
{
    m_entries = Autosave::orphanedRecoveries();
    m_list->clear();
    for (const RecoveryInfo &info : m_entries) {
        const QString name = info.harnessName.isEmpty() ? tr("(unnamed harness)") : info.harnessName;
        const QString where = info.originalPath.isEmpty() ? tr("never saved")
                                                          : QDir::toNativeSeparators(info.originalPath);
        const QString when = QLocale().toString(info.savedAt.toLocalTime(), QLocale::ShortFormat);
        const QString original = info.originalTimestamp.isValid()
            ? QLocale().toString(info.originalTimestamp.toLocalTime(), QLocale::ShortFormat) : tr("No saved file");
        m_list->addItem(tr("%1\n%2\nSaved project: %3     Recovery: %4").arg(name, where, original, when));
    }
    if (!m_entries.empty())
        m_list->setCurrentRow(0);
}

} // namespace tbh::app
