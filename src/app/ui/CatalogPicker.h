// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QJsonObject>
#include "model/Harness.h"
#include <QWidget>
#include <functional>
#include <optional>
#include <vector>

class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;

namespace tbh::app {

struct CatalogChoice {
    QString id; // exact catalogRef or existing native/missing library ID
    QString label;
    QJsonObject record; // search fields; never written back to the catalog
};

// Query and keyboard highlight are not an assignment. Only a clicked/activated
// row changes chosenId; a hidden or differently highlighted choice cannot apply.
class CatalogPicker : public QWidget {
    Q_OBJECT
public:
    explicit CatalogPicker(const QString &accessibleName, QWidget *parent = nullptr);
    void setChoices(std::vector<CatalogChoice> choices, const QString &initialId = {});
    QString chosenId() const { return m_chosenId; }
    const CatalogChoice *chosen() const;
    bool canApply() const;
signals:
    void choiceChanged();
    void stateChanged();
protected:
    bool eventFilter(QObject *object, QEvent *event) override;
private:
    void filter();
    void choose(QListWidgetItem *item);
    void updateState();
    std::vector<CatalogChoice> m_choices;
    QString m_chosenId;
    QLineEdit *m_search;
    QListWidget *m_results;
    QLabel *m_status;
};

QString catalogChoiceLabel(const QJsonObject &record);
QString catalogSourceLinks(const QJsonObject &record);
std::optional<QString> chooseCatalogPart(QWidget *parent, const QString &title, const QString &prompt,
    const QString &pickerName, const QString &detailsName, std::vector<CatalogChoice> choices,
    const QString &initialId, const std::function<QString(const CatalogChoice &)> &details);

std::optional<QString> chooseCrimpCandidate(QWidget *parent, const Library &library,
    const std::vector<const QJsonObject *> &parts, const std::vector<const Wire *> &wires,
    const QString &studSize, double currentA, const QString &initialRef, bool splice);
} // namespace tbh::app
