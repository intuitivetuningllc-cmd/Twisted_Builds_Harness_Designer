// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/Harness.h"
#include <QJsonArray>
#include <functional>

// The user's parts library file (per user, outside any harness).
namespace tbh::app::libraryStore {

QString userLibraryPath();
QString userLibraryBackupPath();
QStringList historicalLibraryPaths();
// Fresh profile defaults, including the reviewed-for-distribution manufacturer packs.
Library defaultLibrary(QString *warning = nullptr);
// Public supplier identifiers are searchable references, outside project articles and selectors.
const QJsonArray &bundledSupplierReferences();
QStringList bundledCatalogPaths();
// Cumulative, reviewed Pro8 update; separate from add-only starter packs.
QString bundledPro8UpdatePath();
QString bundledLabelMaterialsPath();
QString bundledDr25Path();
QString bundledDr25ExpandedPath();
QString bundledLacingPath();
QString bundledDtmKeyDPath();
QString bundledCatalogReview124Path();
QStringList bundledCatalogReview125Paths();
QString bundledDtmBootOptionsPath();
QStringList bundledCatalogReview128Paths();
QStringList bundledReviewPaths();
// Published definitions for exact comparisons, including definitions superseded
// by later bundled packs. These records are never applied as defaults.
QList<QJsonObject> factoryRecordHistory(const QJsonObject &record);
QJsonObject currentFactoryRecord(const QJsonObject &record);
// The user's library; the seed library if there is none yet. If the file exists but cannot
// be read, returns the seed library and explains why in `warning` (the file is left alone).
// CatalogReview1.7 retains the accepted CatalogReview1.6 profile and initializes only when absent.
Library loadUserLibrary(QString *warning);
// If expected is supplied, refuse a stale edit from another live application.
// The callback runs after the staged bytes and backup are written, before the atomic commit.
bool saveUserLibrary(const Library &library, QString *error, const Library *expected = nullptr,
                     const std::function<void()> &beforeCommit = {});

} // namespace tbh::app::libraryStore
