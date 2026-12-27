// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/Harness.h"

#include <QWidget>

class QComboBox;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QUndoStack;

namespace tbh::app {

class BootPartsPage : public QWidget
{
    Q_OBJECT

public:
    explicit BootPartsPage(const std::vector<BootPart> &parts, QWidget *parent = nullptr);

    const std::vector<BootPart> &parts() const { return m_parts; }
    void replace(std::vector<BootPart> parts, const QString &action);

private:
    void refresh();
    int selectedPart() const;
    void editPart(int index);
    void removePart();

    std::vector<BootPart> m_parts;
    QUndoStack *m_undo;
    QLineEdit *m_search;
    QComboBox *m_kind;
    QComboBox *m_status;
    QTableWidget *m_table;
    QPushButton *m_edit;
    QPushButton *m_remove;
};

} // namespace tbh::app
