// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/Harness.h"
#include "ui/DeviceBrowser.h"

#include <QDialog>

class QLineEdit;
class QListWidget;
class QTableWidget;
class QLabel;

namespace tbh::app {

class BootPartsPage;
class CatalogPage;
class SensorBrowser;
class ConnectorPartsPage;
class PinPartsPage;

// Edits the user's parts library: wire types with outer diameter per gauge, the sleeving
// catalog, connector housings, and terminals, seals and plugs. Edited entries lose their
// "approximate" flag.
class LibraryDialog : public QDialog
{
    Q_OBJECT

public:
    LibraryDialog(const Library &library, QWidget *parent = nullptr);

    // Valid after accept().
    const Library &library() const { return m_library; }

    void accept() override;
    static constexpr int PlacementResult=100;
    std::optional<CatalogPlacementRequest> takePlacementRequest();
    void markLibrarySaved(){m_savedLibrary=m_library;}

    // Adds the parts in CSV `data` (io::readPartsCsv) to the dialog's library and
    // shows them. Returns a summary for the user (what was added, replaced and skipped), or
    // false with the reason in `summary` when nothing could be imported.
    bool importPartsCsv(const QByteArray &data, QString *summary);

private:
    void requestPlacement(const CatalogPlacementRequest &request);
    void editCustomSensor(bool create);
    void resolveSensorConflicts();
    void reviewSupplement(bool sensor,bool device);
    void reviewCarryover();
    void reviewFields(const QString &section,const QString &identity);
    void importPartsCsvFile();
    void saveCsvTemplate();
    void exportBootsCsv();
    void loadTypes();
    void showType(int index);
    bool storeType(int index, QString *error);
    void loadSleevings();
    bool storeSleevings(QString *error);
    std::optional<Library> collectCatalog();
    void replaceCatalog(const Library &library);
    void updateInventorySummary();
    void done(int result) override;
    void addOdRow(const WireOuterDiameter &od);
    void addSleevingRow(const Sleeving &sleeving);

    Library m_savedLibrary;
    Library m_original;
    Library m_library;
    int m_currentType = -1;
    QListWidget *m_types;
    QLineEdit *m_typeName;
    QTableWidget *m_ods;
    QTableWidget *m_sleevings;
    ConnectorPartsPage *m_connectorParts;
    PinPartsPage *m_pinParts;
    BootPartsPage *m_bootParts;
    CatalogPage *m_catalog;
    DeviceBrowser *m_devices;
    SensorBrowser *m_sensors;
    std::optional<CatalogPlacementRequest> m_pendingPlacement;
    QLabel *m_inventorySummary;
};

} // namespace tbh::app
