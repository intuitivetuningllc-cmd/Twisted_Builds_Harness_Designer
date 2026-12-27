// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "io/DeviceApplications.h"
#include <QWidget>
#include <functional>

class QComboBox;
class QLineEdit;
class QLabel;
class QPushButton;
class QTableWidget;
class QTextBrowser;

namespace tbh::app {
struct CatalogPlacementRequest {
    QJsonObject part;
    std::optional<io::DeviceDefinition> device;
    bool mate = false;
    bool layout = false;
};

QString catalogPlacementKey(const CatalogPlacementRequest &request);
QString partHistoryKey(const QJsonObject &record);
QStringList catalogFavorites();
QStringList catalogRecents();
void toggleCatalogFavorite(const QString &key);
void recordCatalogUse(const QString &key);
void removeCatalogHistory(bool favorites,const QString &key);
void clearCatalogHistory(bool favorites,const QString &prefix);

// Shared native browser. A device's variant and chosen port are independent.
class DeviceBrowser : public QWidget {
    Q_OBJECT
public:
    explicit DeviceBrowser(QWidget *parent=nullptr);
    void setLibrary(const Library &library);
    void saveView() const;
    void restoreView();
    void restrictToDevice(const QString &id);
    void showDevice(const QString &id,const QString &port = {},bool mate = false);
    CatalogPlacementRequest selection(bool layout=false) const;
signals:
    void placementRequested(const CatalogPlacementRequest &request);
    void selectionChanged();
private:
    void populate();
    void selectDevice();
    void updatePorts();
    void updatePreview();
    Library m_library;
    QString m_restrictedId;
    QLineEdit *m_search;
    QComboBox *m_brand,*m_model,*m_portFilter,*m_history,*m_variant,*m_placement,*m_previewPort;
    QTableWidget *m_results;
    QLabel *m_count,*m_coverage;
    QTextBrowser *m_preview;
    QPushButton *m_schematic,*m_layout,*m_complete,*m_favorite,*m_face,*m_removeRecent;
    std::vector<std::vector<const io::DeviceDefinition *>> m_groups;
    std::vector<const io::DeviceDefinition *> m_selectedVariants;
    QStringList m_groupHistory;
    QString m_restoredConfiguration;
};

std::optional<io::DeviceDefinition> chooseDeviceConfiguration(QWidget *parent,const Library &library,
    const QString &id);
QString devicePinoutHtml(const io::DeviceDefinition &device,const io::DeviceConnectorDefinition &port,
    const Library &library,bool mate=false);
}
