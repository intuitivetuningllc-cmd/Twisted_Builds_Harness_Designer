// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "io/CatalogCsv.h"
#include "model/ConnectorCatalog.h"
#include "ui/DeviceBrowser.h"

#include <QHash>
#include <QWidget>

#include <functional>
#include <optional>

class QComboBox;
class QCheckBox;
class QLabel;
class QLineEdit;
class QSpinBox;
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
    void saveView() const;
    QJsonObject selectedArticle() const { return selected(); }
    void restrictToCategory(const QString &category, const QString &viewId = {});
    void reviewImport(const QByteArray &data, bool pack = false, bool legacy = false, bool missingOnly = false);
    void reviewMissingPacks(const QStringList &paths, bool includeChanges = false);
    void reviewHistoricalLibrary(const QString &path);

signals:
    void placementRequested(const CatalogPlacementRequest &request);
    void deviceReferenceRequested(const QString &id,const QString &port,bool mate);
    void sensorReferenceRequested(const QString &id);

private:
    void requestPlacement(bool layout,bool complete);
    void refreshRecords();
    void restoreView();
    void clearFilters();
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
                       bool bundled, bool legacy, bool includeChanges = false, const QString &historicalPath = {});
    QString category() const;
    QJsonObject selected() const;

    Read m_read;
    Write m_write;
    Library m_library;
    std::optional<ConnectorBootIndex> m_bootIndex;
    std::vector<QJsonObject> m_rows;
    QHash<QString, const io::DeviceDefinition *> m_devices;
    QString m_scope;
    QString m_restrictedCategory;
    QString m_restoreSelection;
    bool m_restoring = false;
    std::vector<std::vector<io::DeviceApplication>> m_applications;
    QHash<QString, QJsonArray> m_supplierMatches;
    QHash<QString, QJsonArray> m_nativeAlternatives;
    std::vector<ConnectorBootStatus> m_bootStatuses;
    QUndoStack *m_history;
    QComboBox *m_categories;
    QComboBox *m_verification;
    QComboBox *m_bootability;
    QComboBox *m_pinoutFilter;
    QComboBox *m_deviceBrand,*m_deviceModel,*m_devicePort,*m_historyFilter;
    QCheckBox *m_supplierReferences;
    std::vector<int> m_pinoutKinds;
    QLineEdit *m_search;
    QLineEdit *m_manufacturer;
    QLineEdit *m_family;
    QLineEdit *m_temperature;
    QLineEdit *m_contactSize;
    QSpinBox *m_contactQuantity;
    QLabel *m_matchCount;
    QLabel *m_deviceMatches;
    QPushButton *m_missingWires = nullptr;
    int m_missingWireCount = 0;
    QPushButton *m_relevance;
    QWidget *m_pinout = nullptr;
    QLabel *m_identityLabel = nullptr;
    QLabel *m_pinoutCaption = nullptr;
    PictureButton *m_pinoutPicture = nullptr;
    QTableWidget *m_table;
    QTextBrowser *m_details;
    QPushButton *m_placeSensor;
    QPushButton *m_placeSchematic,*m_placeLayout,*m_placeComplete,*m_favorite,*m_clearHistory,*m_removeRecent,*m_applicationPreview;
    int m_sortColumn = -1;
    Qt::SortOrder m_sortOrder = Qt::AscendingOrder;
};

} // namespace tbh::app
