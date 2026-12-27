# SPDX-License-Identifier: GPL-3.0-or-later
# tbh_core: model, calculations, BOM and file I/O. Links Qt6::Core ONLY.
add_library(tbh_core STATIC
    model/Harness.h model/Harness.cpp
    model/Fragment.h model/Fragment.cpp
    model/HarnessModel.h model/HarnessModel.cpp
    model/Library.h model/Library.cpp
    model/ConnectorCatalog.h model/ConnectorCatalog.cpp
    model/DrawingZones.h model/DrawingZones.cpp
    model/PinLabels.h model/PinLabels.cpp
    model/Queries.h model/Queries.cpp
    bom/Bom.h bom/Bom.cpp
    bom/BomCsv.h bom/BomCsv.cpp
    bom/BuildSheets.h bom/BuildSheets.cpp
    diagnostics/LocalDiagnostics.h diagnostics/LocalDiagnostics.cpp
    calc/Bundle.h calc/Bundle.cpp
    calc/Construction.h calc/Construction.cpp
    calc/Protection.h calc/Protection.cpp
    calc/LabelFit.h calc/LabelFit.cpp
    calc/Highlight.h calc/Highlight.cpp
    calc/LayoutGeometry.h calc/LayoutGeometry.cpp
    calc/PartFit.h calc/PartFit.cpp
    calc/CurrentReview.h calc/CurrentReview.cpp
    calc/Amperage.h calc/Amperage.cpp
    calc/Qualification.h calc/Qualification.cpp calc/CavityQualification.cpp
    io/Review151.h io/Review151.cpp io/ReviewDecisions.cpp
    io/Interchange.h io/Interchange.cpp
    calc/WireLength.h calc/WireLength.cpp
    io/PrivateResources.h io/PrivateResources.cpp
    io/ReleaseUpdate.h io/ReleaseUpdate.cpp
    io/FileFormat.h
    io/CatalogCsv.h io/CatalogCsv.cpp
    io/CatalogManifest.h io/CatalogManifest.cpp
    io/DeviceDefinition.h io/DeviceDefinition.cpp
    io/DeviceApplications.h io/DeviceApplications.cpp
    io/HarnessJson.h io/HarnessJson.cpp
    io/Migrations.h io/Migrations.cpp
    io/PartsCsv.h io/PartsCsv.cpp
    io/TbhFile.h io/TbhFile.cpp
    io/ZipArchive.h io/ZipArchive.cpp
)
if(NOT TBH_PRIVATE_LIBRARY_ONLY)
qt_add_resources(tbh_core "private_review"
    PREFIX "/catalog" BASE "${PROJECT_SOURCE_DIR}/resources/catalog"
    FILES "${PROJECT_SOURCE_DIR}/resources/catalog/review-1-51-private.json")
file(GLOB device_definitions CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/resources/device-library/*.json")
qt_add_resources(tbh_core "device_library"
    PREFIX "/device-library" BASE "${PROJECT_SOURCE_DIR}/resources/device-library"
    FILES ${device_definitions})
endif()
set(register_file "${PROJECT_SOURCE_DIR}/resources/catalog/distribution-register.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${register_file}")
file(READ "${register_file}" register_content)
string(REPLACE "\r\n" "\n" register_content "${register_content}")
string(SHA256 register_hash "${register_content}")
target_compile_definitions(tbh_core PRIVATE TBH_REGISTER_SHA256="${register_hash}"
    TBH_UPDATE_PUBLIC_KEY="${TBH_UPDATE_PUBLIC_KEY}")
target_include_directories(tbh_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(tbh_core PUBLIC Qt6::Core PRIVATE tbh_miniz tbh_signatures)
target_compile_definitions(tbh_core PUBLIC TBH_APP_VERSION="${PROJECT_VERSION}" TBH_CATALOG_REVISION="${TBH_CATALOG_REVISION}"
    TBH_BUILD_CHANNEL="$<IF:$<BOOL:${TBH_ACCEPTANCE_TEST_BUILD}>,Test Build,$<IF:$<BOOL:${TBH_DEVELOPMENT_PREVIEW}>,Development Preview,Application>>")
tbh_set_warnings(tbh_core)
