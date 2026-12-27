// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLineEdit;
class QSpinBox;

namespace tbh::app {

class Document;

// Edit > Preferences: current document and independent application defaults.
class PreferencesDialog : public QDialog
{
    Q_OBJECT

public:
    explicit PreferencesDialog(Document *document, QWidget *parent = nullptr);

    void accept() override;

private:
    Document *m_document;
    QComboBox *m_currentUnits;
    QComboBox *m_defaultUnits;
    QSpinBox *m_autosave;
    QComboBox *m_panInput;
    QCheckBox *m_wheelPans;
    QCheckBox *m_circuitSuggestions;
    QLineEdit *m_suggestionDefaults;
};

} // namespace tbh::app
