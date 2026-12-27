// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ui/DeviceBrowser.h"
#include "ui/CanvasView.h"
#include "SelectionModel.h"

namespace tbh::app {
class Document;

struct CatalogPlacementMatch {
    QString id; // logical connector ID or stable device instance ID
    QString label;
};
struct CatalogPlacementMember {
    Connector connector;
    bool existing=false;
    bool alreadyPlaced=false;
    QPointF offset;
    QRectF bounds;
};
struct CatalogPlacementPlan {
    CatalogPlacementRequest request;
    QString sheetId;
    std::vector<CatalogPlacementMember> members;
    QStringList matchedLabels;
    std::vector<CanvasView::PlacementGhost> ghosts() const;
};

Connector makeDeviceConnector(const io::DeviceDefinition &definition,const io::DeviceConnectorDefinition &port,
    const Library &library,const QString &instanceId,const QString &label,bool mate=false);
std::vector<CatalogPlacementMatch> catalogPlacementMatches(const Harness &harness,const CatalogPlacementRequest &request);
std::optional<CatalogPlacementPlan> prepareCatalogPlacement(const Harness &harness,const Library &library,
    const CatalogPlacementRequest &request,const QString &sheetId,const QString &existingId,QString *error);
bool commitCatalogPlacement(Document *document,const CatalogPlacementPlan &plan,QPointF origin,Selection *selected);
}
