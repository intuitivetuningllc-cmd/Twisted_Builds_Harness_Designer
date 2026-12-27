// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QObject>
#include <QTemporaryDir>
#include <QUrl>
#include <QList>

class CatalogLinkRecorder : public QObject
{
    Q_OBJECT
public:
    QList<QUrl> opened;
public slots:
    void open(const QUrl &url) { opened.append(url); }
};

class TestBootLibrary : public QObject
{
    Q_OBJECT
    QTemporaryDir m_settingsDirectory;
private slots:
    void initTestCase();
    void init();
    void developmentProfileUsesSeparatePaths();
    void failedSaveLeavesActiveCatalogAlone();
    void catalogFiltersAndSourceDetails();
    void bundledCatalogAndExistingProfile();
    void unreadableLibraryCannotBeOverwritten();
    void cleanReviewedCatalogVariantsAndRestore();
    void catalogImagesAndCategoryHeaderPersistence();
    void catalogBootabilityAndPublicLinks();
    void drawingLabelsRequireAnExplicitChoice();
    void catalogCustomNameEditingAndProjectSnapshot();
    void catalogReview134Inventory();
    void catalogReview136ProfileUpgrade();
    void catalogReview135BootsAndBreakout();
    void catalogReview134Pro8WireProperties();
    void catalogReview134DeliberateArticle();
    void catalogReview133CatalogAndFixtures();
    void catalogReview133MixedContactRendering();
    void catalogReview132PinoutCoverage();
    void universalBootCandidateDiscovery();
    void catalogReview130CompositionAndSelectors();
    void catalogReview130InstalledDtpBoot();
    void exactHousingEvidencePreservesAcceptedProfile();
    void countOnlyTwelvePositionPendingCancelAndAccept();
    void documentedConnectorsAndAliases();
    void existingCatalogSelectionCoverage();
    void selectionsHeadersLabelsTiesRoundTrip();
    void radlokFeedThroughCatalog();
    void catalogReview128ManufacturerUpdate();
    void linkedHousingAndBootProperties_data();
    void linkedHousingAndBootProperties();
    void layoutDt4MouseSwitch_data();
    void layoutDt4MouseSwitch();
    void safeFactoryCatalogUpdates();
    void offlineProductPhotoBatch();
    void exactMatePreviews();
    void catalogPickerExactIdentityAndBackshell();
    void labelSizingActualDialogRoundTrip();
    void labelSizingBoundedCorrections();
    void labelFontHardLines();
    void multilineLabelEditorAndOutputs();
    void labelCreationUnifiedDraftAndInitialVisibility();
    void labelMaterialsExistingProfile();
    void sleevingFirstPlanningAndOptionalConstruction();
    void fractionalTapeUnderlayRecommendation();
    void dr25NominalCatalogRows();
    void dr25ExpandedReviewAndLegacy();
    void propertiesDockFullDr25Range();
    void labelMaterialSearchAndConnectorGap();
    void projectUnitsLacingClearFixture();
    void optionalMaterialsCustomerFixture();
    void positiveLabelCoverCustomerFixture();
    void connectorPartNumberAliasSearch();
    void orderingNumberPrefixesAcrossCatalogInterfaces();
    void pro8AllMissingPlugSearchAndAssignment();
    void catalogReview124LegacyProfileMatrix();
    void catalogSpliceAndAdhesiveRoundTrip();
    void expandableCatalogProductPictures();
    void localProductPhotosRemainDormant();
    void reviewedManufacturerCatalogRoundTrip();
    void reviewedManufacturerUpdateExistingProfile();
    void dtmKeyDOfflinePackCustomerWorkflow();
    void pro8BundledUpdateExplicitReview();
    void existingProfileUpdateActualUiTapeAndNativeConnector();
    void realWireAndHousingProjectRoundTrip();
    void stageTwoWritesSeparateCatalog();
    void unchangedLegacyMeasurementsKeepFullPrecision();
    void importFilterRemoveAndUndo();
    void editBootClearsVerification();
};
