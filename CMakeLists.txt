# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.21)

project(TwistedHarnessDesigner
    VERSION 1.51.0
    DESCRIPTION "Twisted Builds Harness Designer"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Qt 6.8 LTS is the minimum supported version (CI pins 6.8.x).
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets Test LinguistTools Network)
option(TBH_DEVELOPMENT_PREVIEW "Use the isolated development application profile" OFF)
option(TBH_ACCEPTANCE_TEST_BUILD "Use a version-specific owner test profile" OFF)
set(TBH_ACCEPTANCE_PROFILE_SUFFIX "" CACHE STRING "Optional separate owner acceptance build profile suffix")
option(TBH_DISTRIBUTABLE_BUILD "Build a package with documented redistribution approval" OFF)
set(TBH_CATALOG_REVISION "1.51")
set(TBH_PREVIEW_NAME "CatalogReview${TBH_CATALOG_REVISION}" CACHE INTERNAL "Development preview name")
string(TIMESTAMP TBH_BUILD_DATE "%Y-%m-%d" UTC)
find_package(Git QUIET)
set(TBH_BUILD_GIT "local source snapshot")
if(Git_FOUND)
    execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse --short=12 HEAD WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
        OUTPUT_VARIABLE TBH_BUILD_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE TBH_GIT_RESULT)
    if(TBH_GIT_RESULT EQUAL 0)
        execute_process(COMMAND "${GIT_EXECUTABLE}" status --porcelain WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
            OUTPUT_VARIABLE TBH_BUILD_STATUS OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        set(TBH_BUILD_GIT "${TBH_BUILD_COMMIT}")
        if(NOT TBH_BUILD_STATUS STREQUAL "")
            string(APPEND TBH_BUILD_GIT " (local changes)")
        endif()
    endif()
endif()
option(TBH_PRIVATE_LIBRARY_ONLY "Local build requiring an external private library" OFF)
if(TBH_PRIVATE_LIBRARY_ONLY AND TBH_DISTRIBUTABLE_BUILD)
    message(FATAL_ERROR "Private-library builds are for local use only")
endif()
set(TBH_UPDATE_PUBLIC_KEY "" CACHE STRING "Trusted Ed25519 release public key (32 bytes, hex)")
string(LENGTH "${TBH_UPDATE_PUBLIC_KEY}" key_length)
if(TBH_UPDATE_PUBLIC_KEY AND (NOT key_length EQUAL 64 OR NOT TBH_UPDATE_PUBLIC_KEY MATCHES "^[0-9a-fA-F]+$"))
    message(FATAL_ERROR "Invalid release public key")
endif()
if(TBH_DISTRIBUTABLE_BUILD)
    if(TBH_DEVELOPMENT_PREVIEW OR TBH_ACCEPTANCE_TEST_BUILD)
        message(FATAL_ERROR "An isolated development preview is for local verification.")
    endif()
    set(SOURCE_ROOT "${PROJECT_SOURCE_DIR}")
    set(APPROVAL_MARKER "${CMAKE_BINARY_DIR}/DISTRIBUTION-APPROVED.txt")
    include(cmake/CheckCatalogDistribution.cmake)
    add_custom_target(check_catalog_distribution ALL
        COMMAND "${CMAKE_COMMAND}" "-DSOURCE_ROOT=${PROJECT_SOURCE_DIR}" "-DAPPROVAL_MARKER=${APPROVAL_MARKER}" -P "${PROJECT_SOURCE_DIR}/cmake/CheckCatalogDistribution.cmake")
    install(FILES "${CMAKE_BINARY_DIR}/DISTRIBUTION-APPROVED.txt" DESTINATION .)
else()
    file(REMOVE "${CMAKE_BINARY_DIR}/DISTRIBUTION-APPROVED.txt")
    file(WRITE "${CMAKE_BINARY_DIR}/DISTRIBUTION-STATUS.txt" "Local verification only. Catalog redistribution review pending.\n")
    install(FILES "${CMAKE_BINARY_DIR}/DISTRIBUTION-STATUS.txt" DESTINATION .)
endif()
# Source strings are English. To add a language, list it in I18N_TRANSLATED_LANGUAGES
# (e.g. "de fr") and run: cmake --build <build dir> --target update_translations
# (see translations/README.md).
qt_standard_project_setup(REQUIRES 6.8 I18N_SOURCE_LANGUAGE en)

# miniz (zip container for .tbh files). Downloaded at configure time only;
# the application itself never touches the network.
include(FetchContent)
FetchContent_Declare(miniz
    URL https://github.com/richgel999/miniz/releases/download/3.0.2/miniz-3.0.2.zip
    URL_HASH SHA256=ada38db0b703a56d3dd6d57bf84a9c5d664921d870d8fea4db153979fb5332c5
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(miniz)
add_library(tbh_miniz STATIC ${miniz_SOURCE_DIR}/miniz.c)
target_include_directories(tbh_miniz SYSTEM PUBLIC ${miniz_SOURCE_DIR})
set_target_properties(tbh_miniz PROPERTIES POSITION_INDEPENDENT_CODE ON)

FetchContent_Declare(monocypher
    URL https://monocypher.org/download/monocypher-4.0.3.tar.gz
    URL_HASH SHA256=8cc9bc341a66249016db9bd70e9142d8d0aef9945973744b1ac05dbc55d8ee66
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(monocypher)
add_library(tbh_signatures STATIC
    ${monocypher_SOURCE_DIR}/src/monocypher.c
    ${monocypher_SOURCE_DIR}/src/optional/monocypher-ed25519.c)
target_include_directories(tbh_signatures SYSTEM PUBLIC
    ${monocypher_SOURCE_DIR}/src ${monocypher_SOURCE_DIR}/src/optional)
set_target_properties(tbh_signatures PROPERTIES POSITION_INDEPENDENT_CODE ON)
install(FILES "${monocypher_SOURCE_DIR}/LICENCE.md" DESTINATION . RENAME Monocypher-LICENSE.md)

function(tbh_set_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

add_subdirectory(src/core)
add_subdirectory(src/app)

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
