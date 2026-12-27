// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/Harness.h"
#include <QDialog>
#include "calc/Amperage.h"

class QLineEdit;
class QTableWidget;
class QComboBox;
class QHBoxLayout;
class QLabel;
class QListWidget;
class QTextBrowser;

namespace tbh::app {
class Document;
class SchematicView;
QString sensorDetailsHtml(const QJsonObject &sensor);

class SensorBrowser : public QWidget
{
    Q_OBJECT
public:
    explicit SensorBrowser(const Library &library, QWidget *parent = nullptr);
    QString selectedId() const;
    QJsonObject record() const;
    void select(const QString &id);
    void showSensor(const QString &id);
    void setLibrary(const Library &library);
    void saveView() const;
    void restoreView();
signals:
    void selected(const QString &id);
private:
    void refresh();
    void showRecord();
    void rebuild(const QString &id, int listOffset, int detailsOffset);
    Library m_library;
    QLineEdit *m_filter;
    QListWidget *m_results;
    QTextBrowser *m_details;
};

class AmperageDialog : public QDialog
{
    Q_OBJECT
public:
    explicit AmperageDialog(Document *document, QWidget *parent = nullptr, const QString &connectorId = {},
                             SchematicView *view = nullptr, const QString &railKey = {});
    static QWidget *tpsWorksheet(Document *document, QWidget *parent);
private:
    void refresh();
    void showLoads();
    SchematicView *m_view;
    QString m_railKey;
    std::vector<calc::Rail> m_rails;
    QHBoxLayout *m_cards;
    QTableWidget *m_loads;
    QLineEdit *m_filter;
    QLabel *m_details;
    Document *m_document;
    QTextBrowser *m_report;
    QString m_connectorId;
};

void editSensorProperties(Document *document, const QString &connectorId, QWidget *parent);

} // namespace tbh::app
