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
    calc/Bundle.h calc/Bundle.cpp
    calc/Protection.h calc/Protection.cpp
    calc/LabelFit.h calc/LabelFit.cpp
    calc/Highlight.h calc/Highlight.cpp
    calc/PartFit.h calc/PartFit.cpp
    calc/WireLength.h calc/WireLength.cpp
    io/FileFormat.h
    io/CatalogCsv.h io/CatalogCsv.cpp
    io/DeviceDefinition.h io/DeviceDefinition.cpp
    io/HarnessJson.h io/HarnessJson.cpp
    io/Migrations.h io/Migrations.cpp
    io/PartsCsv.h io/PartsCsv.cpp
    io/TbhFile.h io/TbhFile.cpp
    io/ZipArchive.h io/ZipArchive.cpp
)
qt_add_resources(tbh_core "device_library"
    PREFIX "/device-library" BASE "${PROJECT_SOURCE_DIR}/resources/device-library"
    FILES "${PROJECT_SOURCE_DIR}/resources/device-library/ecumaster-emu-pro-8-v1.json"
          "${PROJECT_SOURCE_DIR}/resources/device-library/ecumaster.keypad15-a.json"
          "${PROJECT_SOURCE_DIR}/resources/device-library/ecumaster.keypad15-b.json"
          "${PROJECT_SOURCE_DIR}/resources/device-library/ecumaster.keypad15-amphenol.json"
          "${PROJECT_SOURCE_DIR}/resources/device-library/ecumaster.dual-h-bridge.json"
          "${PROJECT_SOURCE_DIR}/resources/device-library/ecumaster.egt8.json"
          "${PROJECT_SOURCE_DIR}/resources/device-library/ecumaster.usb-to-can.json")
target_include_directories(tbh_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(tbh_core PUBLIC Qt6::Core PRIVATE tbh_miniz)
target_compile_definitions(tbh_core PUBLIC TBH_APP_VERSION="${PROJECT_VERSION}")
tbh_set_warnings(tbh_core)
