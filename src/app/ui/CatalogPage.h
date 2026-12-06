// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "io/CatalogCsv.h"

#include <QWidget>

#include <functional>
#include <optional>

class QComboBox;
class QLineEdit;
class QTableWidget;
class QTextBrowser;
class QUndoStack;

namespace tbh::app {

QString catalogCategoryLabel(const QString &key);

class CatalogPage : public QWidget
{
    Q_OBJECT
public:
    using Read = std::function<std::optional<Library>()>;
    using Write = std::function<void(const Library &)>;
    CatalogPage(Read read, Write write, QWidget *parent);
    void reload();
    void restrictToCategory(const QString &category);
    void reviewImport(const QByteArray &data, bool pack = false, bool legacy = false);

private:
    void updateTable();
    void showDetails();
    void edit(bool copy, bool add);
    void remove();
    void change(Library before, Library after, const QString &label);
    void replace(const Library &library);
    void exportCsv();
    void downloadTemplates();
    void importFile();
    QString category() const;
    QJsonObject selected() const;

    Read m_read;
    Write m_write;
    Library m_library;
    std::vector<QJsonObject> m_rows;
    QUndoStack *m_history;
    QComboBox *m_categories;
    QComboBox *m_verification;
    QLineEdit *m_search;
    QLineEdit *m_manufacturer;
    QLineEdit *m_family;
    QLineEdit *m_temperature;
    QTableWidget *m_table;
    QTextBrowser *m_details;
};

} // namespace tbh::app
