# SPDX-License-Identifier: GPL-3.0-or-later
function(tbh_add_test name)
    cmake_parse_arguments(ARG "" "" "SOURCES;LIBS;ARGS" ${ARGN})
    qt_add_executable(${name} ${ARG_SOURCES})
    target_link_libraries(${name} PRIVATE ${ARG_LIBS} Qt6::Test)
    tbh_set_warnings(${name})
    if(WIN32 AND NOT ARG_ARGS)
        set(ARG_ARGS -o "${CMAKE_CURRENT_BINARY_DIR}/${name}-report.txt,txt")
    endif()
    add_test(NAME ${name} COMMAND ${name} ${ARG_ARGS})
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endfunction()

tbh_add_test(tst_tbhfile SOURCES core/tst_tbhfile.cpp LIBS tbh_core)
tbh_add_test(tst_releaseupdate SOURCES core/tst_releaseupdate.cpp LIBS tbh_core tbh_signatures)
tbh_add_test(tst_review150 SOURCES core/tst_review150.cpp LIBS tbh_core)
tbh_add_test(tst_review151 SOURCES core/tst_review151.cpp LIBS tbh_core)
tbh_add_test(tst_review151_ui SOURCES app/tst_review151_ui.cpp LIBS tbh_app_lib)
set_tests_properties(tst_review151_ui PROPERTIES RESOURCE_LOCK catalog_ui TIMEOUT 180)
if(WIN32)
    set_tests_properties(tst_review151_ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows")
endif()
tbh_add_test(tst_currentreview SOURCES core/tst_currentreview.cpp LIBS tbh_core)
tbh_add_test(tst_harnessmodel SOURCES core/tst_harnessmodel.cpp LIBS tbh_core)
tbh_add_test(tst_pinlabels SOURCES core/tst_pinlabels.cpp LIBS tbh_core)
tbh_add_test(tst_modelops SOURCES core/tst_modelops.cpp LIBS tbh_core)
tbh_add_test(tst_wirelength SOURCES core/tst_wirelength.cpp LIBS tbh_core)
tbh_add_test(tst_bundle SOURCES core/tst_bundle.cpp LIBS tbh_core)
tbh_add_test(tst_partfit SOURCES core/tst_partfit.cpp LIBS tbh_core)
tbh_add_test(tst_partscsv SOURCES core/tst_partscsv.cpp LIBS tbh_core)
tbh_add_test(tst_catalogcsv SOURCES core/tst_catalogcsv.cpp LIBS tbh_core)
tbh_add_test(tst_catalogmanifest SOURCES core/tst_catalogmanifest.cpp LIBS tbh_core)
tbh_add_test(tst_devicedefinition SOURCES core/tst_devicedefinition.cpp LIBS tbh_core)
tbh_add_test(tst_bom SOURCES core/tst_bom.cpp LIBS tbh_core)
tbh_add_test(tst_buildsheets SOURCES core/tst_buildsheets.cpp LIBS tbh_core)
tbh_add_test(tst_releasedownload SOURCES app/tst_releasedownload.cpp LIBS tbh_app_lib Qt6::Network)
tbh_add_test(tst_commands SOURCES app/tst_commands.cpp LIBS tbh_app_lib)
tbh_add_test(tst_schematic SOURCES app/tst_schematic.cpp LIBS tbh_app_lib)
tbh_add_test(tst_layout SOURCES app/tst_layout.cpp LIBS tbh_app_lib)
tbh_add_test(tst_highlight SOURCES app/tst_highlight.cpp LIBS tbh_app_lib)
tbh_add_test(tst_profile_storage SOURCES app/tst_profile_storage.cpp LIBS tbh_app_lib)
tbh_add_test(tst_connector_integrity SOURCES app/tst_connector_integrity.cpp LIBS tbh_app_lib)
set_tests_properties(tst_connector_integrity PROPERTIES RESOURCE_LOCK catalog_ui)
tbh_add_test(tst_bomview SOURCES app/tst_bomview.cpp LIBS tbh_app_lib)
# One binary for backwards-compatible native test invocation. Each CTest entry
# exercises a focused group with independent disposable settings and data.
qt_add_executable(tst_bootlibrary app/tst_bootlibrary.cpp app/BootLibraryTest.h app/BootLibraryTestHelpers.h
    app/bootlibrary_profiles.cpp
    app/bootlibrary_factory_updates.cpp
    app/bootlibrary_search.cpp
    app/bootlibrary_pinouts.cpp
    app/bootlibrary_boots.cpp
    app/bootlibrary_wires.cpp
    app/bootlibrary_sleeves.cpp
    app/bootlibrary_labels.cpp
    app/bootlibrary_protection.cpp
    app/bootlibrary_dialogs_persistence.cpp
)
target_link_libraries(tst_bootlibrary PRIVATE tbh_app_lib Qt6::Test)
tbh_set_warnings(tst_bootlibrary)
function(tbh_catalog_group group)
    set(test_name "tst_bootlibrary_${group}")
    if(WIN32)
        set(args -o "${CMAKE_CURRENT_BINARY_DIR}/${test_name}-report.txt,txt")
        set(platform windows)
    else()
        set(platform offscreen)
    endif()
    add_test(NAME ${test_name} COMMAND tst_bootlibrary ${ARGN} ${args})
    set_tests_properties(${test_name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=${platform}" TIMEOUT 780 RESOURCE_LOCK catalog_ui)
endfunction()
tbh_catalog_group(profiles
    developmentProfileUsesSeparatePaths
    failedSaveLeavesActiveCatalogAlone
    bundledCatalogAndExistingProfile
    unreadableLibraryCannotBeOverwritten
    catalogReview136ProfileUpgrade
    exactHousingEvidencePreservesAcceptedProfile
    catalogReview124LegacyProfileMatrix
    stageTwoWritesSeparateCatalog
    unchangedLegacyMeasurementsKeepFullPrecision)
tbh_catalog_group(factory_updates
    cleanReviewedCatalogVariantsAndRestore
    catalogReview134Inventory
    catalogReview130CompositionAndSelectors
    catalogReview128ManufacturerUpdate
    safeFactoryCatalogUpdates
    reviewedManufacturerCatalogRoundTrip
    reviewedManufacturerUpdateExistingProfile
    dtmKeyDOfflinePackCustomerWorkflow
    pro8BundledUpdateExplicitReview
    existingProfileUpdateActualUiTapeAndNativeConnector)
tbh_catalog_group(search
    catalogFiltersAndSourceDetails
    catalogCustomNameEditingAndProjectSnapshot
    documentedConnectorsAndAliases
    existingCatalogSelectionCoverage
    catalogPickerExactIdentityAndBackshell
    connectorPartNumberAliasSearch
    orderingNumberPrefixesAcrossCatalogInterfaces
    pro8AllMissingPlugSearchAndAssignment)
tbh_catalog_group(pinouts
    catalogImagesAndCategoryHeaderPersistence
    drawingLabelsRequireAnExplicitChoice
    catalogReview133MixedContactRendering
    catalogReview132PinoutCoverage
    countOnlyTwelvePositionPendingCancelAndAccept
    radlokFeedThroughCatalog
    exactMatePreviews)
tbh_catalog_group(boots
    catalogBootabilityAndPublicLinks
    catalogReview135BootsAndBreakout
    universalBootCandidateDiscovery
    catalogReview130InstalledDtpBoot
    linkedHousingAndBootProperties
    layoutDt4MouseSwitch)
tbh_catalog_group(wires
    catalogReview134Pro8WireProperties
    catalogReview134DeliberateArticle
    catalogReview133CatalogAndFixtures
    realWireAndHousingProjectRoundTrip)
tbh_catalog_group(sleeves
    sleevingFirstPlanningAndOptionalConstruction
    fractionalTapeUnderlayRecommendation
    dr25NominalCatalogRows
    dr25ExpandedReviewAndLegacy
    propertiesDockFullDr25Range)
tbh_catalog_group(labels
    labelSizingActualDialogRoundTrip
    labelSizingBoundedCorrections
    labelFontHardLines
    multilineLabelEditorAndOutputs
    labelCreationUnifiedDraftAndInitialVisibility
    labelMaterialsExistingProfile
    labelMaterialSearchAndConnectorGap
    positiveLabelCoverCustomerFixture)
tbh_catalog_group(protection
    projectUnitsLacingClearFixture
    optionalMaterialsCustomerFixture)
tbh_catalog_group(dialogs_persistence
    selectionsHeadersLabelsTiesRoundTrip
    offlineProductPhotoBatch
    catalogSpliceAndAdhesiveRoundTrip
    expandableCatalogProductPictures
    localProductPhotosRemainDormant
    importFilterRemoveAndUndo
    editBootClearsVerification)
tbh_add_test(tst_pro8placement SOURCES app/tst_pro8placement.cpp LIBS tbh_app_lib)
target_compile_definitions(tst_pro8placement PRIVATE TBH_PREVIEW_NAME="${TBH_PREVIEW_NAME}")
set_tests_properties(tst_pro8placement PROPERTIES TIMEOUT 60)
# Offline customer pack: only the test target embeds the delivered JSON.
qt_add_resources(tst_bootlibrary "dtm_key_d_test_pack"
    PREFIX "/test-catalog" BASE "${PROJECT_SOURCE_DIR}/resources/catalog/updates"
    FILES "${PROJECT_SOURCE_DIR}/resources/catalog/updates/te-dtm-12-key-d-2026-12.json")
qt_add_resources(tst_bootlibrary "catalog_review_134_original_project"
    PREFIX "/test-projects" BASE "${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    FILES "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/Pro8_Partly_Wired_Test.tbh")
# This suite now verifies installed Windows font resolution, glyph coverage
# and native text focus. Qt 6.8's Windows offscreen plugin reports no coverage
# even for ordinary Arial Latin glyphs; run the entire suite, without skips,
# on the same native platform used by the application. All other tests keep
# their established platform, including offscreen layout/PDF regressions.
if(WIN32)
    set_tests_properties(tst_pro8placement PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows" RESOURCE_LOCK catalog_ui)
endif()
tbh_add_test(tst_pdfexport SOURCES app/tst_pdfexport.cpp LIBS tbh_app_lib)
tbh_add_test(tst_autosave SOURCES app/tst_autosave.cpp LIBS tbh_app_lib)
tbh_add_test(tst_accessibility SOURCES app/tst_accessibility.cpp LIBS tbh_app_lib)
tbh_add_test(tst_canvasview SOURCES app/tst_canvasview.cpp LIBS tbh_app_lib)
tbh_add_test(tst_review141 SOURCES app/tst_review141.cpp LIBS tbh_app_lib)
set_tests_properties(tst_review141 PROPERTIES RESOURCE_LOCK catalog_ui TIMEOUT 240)
tbh_add_test(tst_review142 SOURCES app/tst_review142.cpp LIBS tbh_app_lib)
set_tests_properties(tst_review142 PROPERTIES RESOURCE_LOCK catalog_ui TIMEOUT 240)
if(WIN32)
    set_tests_properties(tst_review142 PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows")
endif()
tbh_add_test(tst_review144 SOURCES app/tst_review144.cpp LIBS tbh_app_lib)
set_tests_properties(tst_review144 PROPERTIES RESOURCE_LOCK catalog_ui TIMEOUT 180)
if(WIN32)
    set_tests_properties(tst_review144 PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows")
endif()
tbh_add_test(tst_review145 SOURCES app/tst_review145.cpp LIBS tbh_app_lib)
set_tests_properties(tst_review145 PROPERTIES RESOURCE_LOCK catalog_ui TIMEOUT 180)
if(WIN32)
    set_tests_properties(tst_review145 PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows")
endif()

tbh_add_test(tst_review146 SOURCES app/tst_review146.cpp LIBS tbh_app_lib)
set_tests_properties(tst_review146 PROPERTIES RESOURCE_LOCK catalog_ui TIMEOUT 240)
if(WIN32)
    set_tests_properties(tst_review146 PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows")
endif()

if(WIN32)
    tbh_add_test(tst_review146followup SOURCES app/tst_review146followup.cpp LIBS tbh_app_lib
        ARGS -o "${CMAKE_CURRENT_BINARY_DIR}/tst_review146followup-report.txt,txt")
    set_tests_properties(tst_review146followup PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows")
else()
    tbh_add_test(tst_review146followup SOURCES app/tst_review146followup.cpp LIBS tbh_app_lib)
endif()
set_tests_properties(tst_review146followup PROPERTIES RESOURCE_LOCK catalog_ui TIMEOUT 240)

# The external configuration has no embedded catalog. Load its validated
# snapshot before the first test can populate any catalog or device caches.
if(TBH_PRIVATE_LIBRARY_ONLY)
    get_property(test_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
    foreach(test_target IN LISTS test_targets)
        get_target_property(target_type ${test_target} TYPE)
        if(target_type STREQUAL "EXECUTABLE")
            target_sources(${test_target} PRIVATE TestPrivateResources.cpp)
        endif()
    endforeach()
endif()
