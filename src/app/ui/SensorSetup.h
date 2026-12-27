// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "commands/SensorCommands.h"
#include <QDialog>
#include <QPointer>

class QComboBox;
class QCheckBox;
class QLineEdit;
class QLabel;
class QPushButton;
class QDoubleSpinBox;
class QTableWidget;
class QStackedWidget;
class QTextBrowser;

namespace tbh::app {
class Document;
class SensorBrowser;
class SchematicView;

class SensorSetup final : public QDialog
{
public:
    SensorSetup(Document *document, QWidget *parent, const QString &partId = {},
                const QString &railKey = {}, const QString &instance = {}, bool duplicate = false);
    SensorPlan plan() const;
private:
    void selectPart();
    void choosePlug();
    void updatePreview();
    void changePage(int page);
    void restore(const SensorDevice &device, bool duplicate);
    Document *m_document;
    SensorPlan m_plan;
    SensorBrowser *m_browser;
    QStackedWidget *m_pages;
    QComboBox *m_link, *m_source, *m_style, *m_plug, *m_units, *m_biasSource, *m_heaterSource;
    QLineEdit *m_name, *m_samples, *m_reference;
    QCheckBox *m_manual, *m_confirm, *m_isolated, *m_map, *m_external, *m_separate, *m_cherry, *m_equal;
    QDoubleSpinBox *m_voltage, *m_maximum, *m_resistor, *m_minimum, *m_bias, *m_biasMax, *m_running,
        *m_average, *m_startup, *m_duration, *m_heater;
    QTableWidget *m_paths;
    QTextBrowser *m_review;
    QLabel *m_step, *m_result, *m_evidence;
    QPushButton *m_next, *m_back, *m_save;
    bool m_loading = false;
};
}
