# SPDX-License-Identifier: GPL-3.0-or-later
# Everything except main() lives in tbh_app_lib so tests can link it.
add_library(tbh_app_lib STATIC
    Autosave.h Autosave.cpp
    Document.h Document.cpp
    bom/BomView.h bom/BomView.cpp
    Highlighter.h Highlighter.cpp
    LibraryStore.h LibraryStore.cpp
    Preferences.h Preferences.cpp
    Translations.h Translations.cpp
    SelectionModel.h
    commands/EditOps.h commands/EditOps.cpp
    commands/EntityCommands.h
    commands/HarnessCommands.h commands/HarnessCommands.cpp
    layout/LayoutItems.h layout/LayoutItems.cpp
    layout/LayoutScene.h layout/LayoutScene.cpp
    layout/LayoutView.h layout/LayoutView.cpp
    print/PdfExport.h print/PdfExport.cpp
    schematic/SchematicItems.h schematic/SchematicItems.cpp
    schematic/WireRouting.h schematic/WireRouting.cpp
    schematic/SchematicScene.h schematic/SchematicScene.cpp
    schematic/SchematicView.h schematic/SchematicView.cpp
    schematic/SheetTabBar.h schematic/SheetTabBar.cpp
    ui/CanvasView.h ui/CanvasView.cpp
    ui/NoteItem.h ui/NoteItem.cpp
    ui/ConnectorEdits.h ui/ConnectorEdits.cpp
    ui/BootPartsPage.h ui/BootPartsPage.cpp
    ui/CatalogPage.h ui/CatalogPage.cpp
    ui/CatalogPicker.h ui/CatalogPicker.cpp
    ui/LabelSizingDialog.h ui/LabelSizingDialog.cpp
    ui/LabelText.h ui/LabelText.cpp
    ui/CatalogIllustration.h ui/CatalogIllustration.cpp
    ui/CatalogProductPicture.h ui/CatalogProductPicture.cpp
    ui/CatalogPhoto.h ui/CatalogPhoto.cpp ui/CatalogPhotoBatch.cpp
    ui/Format.h ui/Format.cpp
    ui/HelpDialog.h ui/HelpDialog.cpp
    ui/LibraryDialog.h ui/LibraryDialog.cpp
    ui/LibraryPartsPages.h ui/LibraryPartsPages.cpp
    ui/MainWindow.h ui/MainWindow.cpp
    ui/PinPatternDialog.h ui/PinPatternDialog.cpp
    ui/ProblemsPanel.h ui/ProblemsPanel.cpp
    ui/RecoveryDialog.h ui/RecoveryDialog.cpp
    ui/properties/CablePanel.h ui/properties/CablePanel.cpp
    ui/properties/ConnectorPanel.h ui/properties/ConnectorPanel.cpp
    ui/properties/HousingBootPanel.h ui/properties/HousingBootPanel.cpp
    ui/properties/HarnessPanel.h ui/properties/HarnessPanel.cpp
    ui/properties/LayoutPanels.h ui/properties/LayoutPanels.cpp
    ui/ProtectionDialog.h ui/ProtectionDialog.cpp
    ui/ConnectorPreview.h ui/ConnectorPreview.cpp
    ui/PinoutReference.h ui/PinoutReference.cpp
    ui/DrawingFrame.h ui/DrawingFrame.cpp
    ui/properties/PanelWidgets.h ui/properties/PanelWidgets.cpp
    ui/properties/PropertiesPanel.h ui/properties/PropertiesPanel.cpp
    ui/properties/WirePanel.h ui/properties/WirePanel.cpp
    ui/PreferencesDialog.h ui/PreferencesDialog.cpp
    ui/theme/Theme.h ui/theme/Theme.cpp
    ui/Twist.h ui/Twist.cpp
    ui/UnitsCombo.h ui/UnitsCombo.cpp
    ui/WireColors.h ui/WireColors.cpp
)
target_include_directories(tbh_app_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
qt_add_resources(tbh_app_lib "default_library"
    PREFIX "/"
    BASE "${PROJECT_SOURCE_DIR}/resources"
    FILES "${PROJECT_SOURCE_DIR}/resources/default-library/library.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/nomex-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/te-components-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/te-connectors-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/dtm04-12pd-accepted-1.6.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/pinout-references.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/tesa-tape-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/hardware-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/reviewed-starter-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/te-pro8-abc-termination-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/label-materials-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/dr25-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/dr25-expanded-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/lacing-materials-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/te-dtm-12-key-d-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/catalog-review-1-24-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/hd30-hdp20-reviewed-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/solid-jiffy-ecumaster-reviewed-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/dtm-boot-options-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/dt-family-variants-and-locks-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/superseal-autosport-hdp20-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/amphenol-radlok-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/dtm-product-references-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/te-dtp-boots-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/eaton-8sta-public-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/te-selector-boot-references-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/te-superseal-flange-backshells-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/prowire-superseal-references-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/deutsch-adapter-housings-and-rubber-boots-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/eaton-8sta-additional-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/te-autosport-identities-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/te-cut-length-materials-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/bmw-e30-connectors-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/verified-wires-cables-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/m22759-wire-designations-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/catalog-review-1-35-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/updates/catalog-review-1-36-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/catalog/supplier-references-2026-12.json"
          "${PROJECT_SOURCE_DIR}/resources/icons/twisted-harness-designer.png")
qt_add_resources(tbh_app_lib "help_diagnostics"
    PREFIX "/help"
    BASE "${PROJECT_SOURCE_DIR}/docs/help"
    FILES "${PROJECT_SOURCE_DIR}/docs/help/CatalogReview1.22-message-reference.json"
          "${PROJECT_SOURCE_DIR}/docs/help/CatalogReview1.24-message-additions.json")
qt_add_resources(tbh_app_lib "catalog_photos"
    PREFIX "/catalog-photos"
    BASE "${PROJECT_SOURCE_DIR}/resources/catalog-photos"
    FILES "${PROJECT_SOURCE_DIR}/resources/catalog-photos/index.json")
target_link_libraries(tbh_app_lib PUBLIC tbh_core Qt6::Widgets)
tbh_set_warnings(tbh_app_lib)

set(TBH_PACKAGING_DIR "${PROJECT_SOURCE_DIR}/packaging")
set(TBH_ICON_DIR "${PROJECT_SOURCE_DIR}/resources/icons")

qt_add_executable(twisted-harness-designer main.cpp DevelopmentProfile.h)
target_compile_definitions(twisted-harness-designer PRIVATE TBH_PREVIEW_NAME="${TBH_PREVIEW_NAME}")
target_link_libraries(twisted-harness-designer PRIVATE tbh_app_lib)
set_target_properties(twisted-harness-designer PROPERTIES
    WIN32_EXECUTABLE ON
    MACOSX_BUNDLE ON)
tbh_set_warnings(twisted-harness-designer)

if(WIN32)
    target_sources(twisted-harness-designer PRIVATE
        "${TBH_PACKAGING_DIR}/windows/twisted-harness-designer.rc")
elseif(APPLE)
    set(TBH_ICNS "${TBH_ICON_DIR}/twisted-harness-designer.icns")
    set_source_files_properties("${TBH_ICNS}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    target_sources(twisted-harness-designer PRIVATE "${TBH_ICNS}")
    # No OUTPUT_NAME with spaces: Qt 6.8's macdeployqt deploy step cannot handle them.
    # The release workflow renames the bundle to "Twisted Harness Designer.app" in the dmg.
    set_target_properties(twisted-harness-designer PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST "${TBH_PACKAGING_DIR}/macos/Info.plist.in"
        MACOSX_BUNDLE_BUNDLE_NAME "Harness Designer"
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.twistedbuilds.harnessdesigner"
        MACOSX_BUNDLE_ICON_FILE "twisted-harness-designer.icns"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_COPYRIGHT "Twisted Builds LLC. GPL-3.0-or-later.")
endif()

# Install layout used by the packages (see packaging/README.md).
install(TARGETS twisted-harness-designer
    BUNDLE DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

if(WIN32 OR APPLE)
    # Copies the Qt libraries and plugins next to the app (windeployqt/macdeployqt).
    # On Windows the MSVC runtime DLLs are installed below, so windeployqt does not
    # need to add the 25 MB vc_redist installer.
    set(tbh_deploy_options "")
    if(WIN32)
        set(tbh_deploy_options DEPLOY_TOOL_OPTIONS --no-compiler-runtime)
    endif()
    qt_generate_deploy_app_script(
        TARGET twisted-harness-designer
        OUTPUT_SCRIPT tbh_deploy_script
        ${tbh_deploy_options})
    install(SCRIPT "${tbh_deploy_script}")
endif()

if(WIN32)
    # MSVC runtime DLLs next to the .exe, so the app runs without a separate
    # Visual C++ redistributable install (also needed by the portable zip).
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ${CMAKE_INSTALL_BINDIR})
    include(InstallRequiredSystemLibraries)
elseif(UNIX AND NOT APPLE)
    install(FILES "${TBH_PACKAGING_DIR}/linux/twisted-harness-designer.desktop"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES "${TBH_PACKAGING_DIR}/linux/twisted-harness-designer.xml"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/mime/packages)
    install(FILES "${TBH_ICON_DIR}/twisted-harness-designer.png"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps)
endif()

# Translations (.qm embedded under :/i18n). The English file only holds plural forms
# ("1 wire" / "2 wires"); other languages are added in the top-level CMakeLists.txt.
qt_add_translations(TARGETS tbh_app_lib
    SOURCE_TARGETS tbh_core tbh_app_lib twisted-harness-designer
    TS_FILE_BASE twisted-harness-designer
    TS_FILE_DIR "${PROJECT_SOURCE_DIR}/translations"
    PLURALS_TS_FILE "${PROJECT_SOURCE_DIR}/translations/twisted-harness-designer_en.ts")
