// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "io/CatalogCsv.h"
#include "model/ConnectorCatalog.h"

#include <QHash>
#include <QWidget>

#include <functional>
#include <optional>

class QComboBox;
class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QTextBrowser;
class QUndoStack;

namespace tbh::app {

class PictureButton;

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
    void reviewImport(const QByteArray &data, bool pack = false, bool legacy = false, bool missingOnly = false);
    void reviewMissingPacks(const QStringList &paths, bool includeChanges = false);

private:
    void refreshRecords();
    void updateTable();
    void showDetails();
    void edit(bool copy, bool add);
    void remove();
    void change(Library before, Library after, const QString &label);
    void replace(const Library &library);
    void exportCsv();
    void downloadTemplates();
    void importFile();
    void reviewPreview(const Library &current, io::catalog::Preview preview, const QStringList &legacyProblems,
                       bool bundled, bool legacy, bool includeChanges = false);
    QString category() const;
    QJsonObject selected() const;

    Read m_read;
    Write m_write;
    Library m_library;
    std::optional<ConnectorBootIndex> m_bootIndex;
    std::vector<QJsonObject> m_rows;
    QHash<QString, QJsonArray> m_supplierMatches;
    std::vector<ConnectorBootStatus> m_bootStatuses;
    QUndoStack *m_history;
    QComboBox *m_categories;
    QComboBox *m_verification;
    QComboBox *m_bootability;
    QComboBox *m_pinoutFilter;
    QCheckBox *m_supplierReferences;
    std::vector<int> m_pinoutKinds;
    QLineEdit *m_search;
    QLineEdit *m_manufacturer;
    QLineEdit *m_family;
    QLineEdit *m_temperature;
    QLabel *m_matchCount;
    QPushButton *m_missingWires = nullptr;
    int m_missingWireCount = 0;
    QPushButton *m_relevance;
    QWidget *m_pinout = nullptr;
    QLabel *m_identityLabel = nullptr;
    QLabel *m_pinoutCaption = nullptr;
    PictureButton *m_pinoutPicture = nullptr;
    QTableWidget *m_table;
    QTextBrowser *m_details;
    int m_sortColumn = -1;
    Qt::SortOrder m_sortOrder = Qt::AscendingOrder;
};

} // namespace tbh::app
