# SPDX-License-Identifier: GPL-3.0-or-later
function(tbh_add_test name)
    cmake_parse_arguments(ARG "" "" "SOURCES;LIBS;ARGS" ${ARGN})
    qt_add_executable(${name} ${ARG_SOURCES})
    target_link_libraries(${name} PRIVATE ${ARG_LIBS} Qt6::Test)
    tbh_set_warnings(${name})
    add_test(NAME ${name} COMMAND ${name} ${ARG_ARGS})
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endfunction()

tbh_add_test(tst_tbhfile SOURCES core/tst_tbhfile.cpp LIBS tbh_core)
tbh_add_test(tst_harnessmodel SOURCES core/tst_harnessmodel.cpp LIBS tbh_core)
tbh_add_test(tst_pinlabels SOURCES core/tst_pinlabels.cpp LIBS tbh_core)
tbh_add_test(tst_modelops SOURCES core/tst_modelops.cpp LIBS tbh_core)
tbh_add_test(tst_wirelength SOURCES core/tst_wirelength.cpp LIBS tbh_core)
tbh_add_test(tst_bundle SOURCES core/tst_bundle.cpp LIBS tbh_core)
tbh_add_test(tst_partfit SOURCES core/tst_partfit.cpp LIBS tbh_core)
tbh_add_test(tst_partscsv SOURCES core/tst_partscsv.cpp LIBS tbh_core)
tbh_add_test(tst_catalogcsv SOURCES core/tst_catalogcsv.cpp LIBS tbh_core)
tbh_add_test(tst_devicedefinition SOURCES core/tst_devicedefinition.cpp LIBS tbh_core)
tbh_add_test(tst_bom SOURCES core/tst_bom.cpp LIBS tbh_core)
tbh_add_test(tst_buildsheets SOURCES core/tst_buildsheets.cpp LIBS tbh_core)
tbh_add_test(tst_commands SOURCES app/tst_commands.cpp LIBS tbh_app_lib)
tbh_add_test(tst_schematic SOURCES app/tst_schematic.cpp LIBS tbh_app_lib)
tbh_add_test(tst_layout SOURCES app/tst_layout.cpp LIBS tbh_app_lib)
tbh_add_test(tst_highlight SOURCES app/tst_highlight.cpp LIBS tbh_app_lib)
tbh_add_test(tst_bomview SOURCES app/tst_bomview.cpp LIBS tbh_app_lib)
if(WIN32)
    # QtTest does not reliably send its native Windows results to CTest's stdout.
    set(bootlibrary_test_args -o "${CMAKE_CURRENT_BINARY_DIR}/tst_bootlibrary-report.txt,txt")
endif()
tbh_add_test(tst_bootlibrary SOURCES app/tst_bootlibrary.cpp LIBS tbh_app_lib ARGS ${bootlibrary_test_args})
# The offline dialogs and profile-upgrade matrix exercise the full catalog.
set_tests_properties(tst_bootlibrary PROPERTIES TIMEOUT 780)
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
    set_tests_properties(tst_bootlibrary tst_pro8placement PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows")
endif()
tbh_add_test(tst_pdfexport SOURCES app/tst_pdfexport.cpp LIBS tbh_app_lib)
tbh_add_test(tst_autosave SOURCES app/tst_autosave.cpp LIBS tbh_app_lib)
tbh_add_test(tst_accessibility SOURCES app/tst_accessibility.cpp LIBS tbh_app_lib)
tbh_add_test(tst_canvasview SOURCES app/tst_canvasview.cpp LIBS tbh_app_lib)
