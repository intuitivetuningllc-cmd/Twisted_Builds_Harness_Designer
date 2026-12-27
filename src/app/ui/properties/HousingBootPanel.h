// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QWidget>

class QComboBox;
class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;

namespace tbh::app {

class Document;

// Both property sheets edit the same connector, even when selected by its layout node.
class HousingBootPanel : public QWidget
{
    Q_OBJECT
public:
    explicit HousingBootPanel(Document *document, QWidget *parent = nullptr);
    void setConnector(const QString &id);
    // Route an explicit part-number pick through the same confirmation as a variant pick.
    // Returns true for a linked pair, including when the user stays with the original.
    bool handleVariantChoice(const QString &partNumber);
    void warnBootRetained();
    void focusBoot();

private:
    void refresh();
    void chooseBoot(int row, bool acceptRecommendation = false);
    void editMeasurements();
    Document *m_document;
    QString m_id;
    QString m_variantMessage;
    bool m_confirmingVariant = false;
    QComboBox *m_variant;
    QComboBox *m_angle;
    QComboBox *m_mode;
    QComboBox *m_boot;
    QCheckBox *m_incompatible;
    QCheckBox *m_unverified;
    QLineEdit *m_search;
    QPushButton *m_useRecommended;
    QLabel *m_candidateDetails;
    QLabel *m_status;
};

} // namespace tbh::app
