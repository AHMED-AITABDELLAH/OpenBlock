# OpenBlock Launcher — root build file
cmake_minimum_required(VERSION 3.21)

project(OpenBlock
    VERSION 1.0.0
    DESCRIPTION "Open-source Minecraft: Java Edition launcher"
    HOMEPAGE_URL "https://github.com/openblock/openblock-launcher"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ---- Renamable application name (single CMake variable) --------------------
set(OPENBLOCK_APP_NAME "OpenBlock Launcher" CACHE STRING "Display name of the application")
set(OPENBLOCK_BINARY_NAME "openblock" CACHE STRING "Executable name")
set(OPENBLOCK_UPDATES_REPO "openblock/openblock-launcher" CACHE STRING "GitHub repo checked for updates")
set(OPENBLOCK_BUILD_TESTS ON CACHE BOOL "Build unit tests")
set(OPENBLOCK_BUILD_UI ON CACHE BOOL "Build the Qt Widgets UI")
option(OPENBLOCK_COVERAGE "Build with gcov instrumentation" OFF)
if(OPENBLOCK_COVERAGE)
    add_compile_options(--coverage -fprofile-arcs -ftest-coverage)
    add_link_options(--coverage)
endif()

find_package(OpenGL REQUIRED COMPONENTS OpenGL)
# CMake 4 no longer creates the legacy OpenGL::GL target from a custom sysroot;
# Qt6's WrapOpenGL links against it, so alias it to the GLVND OpenGL target.
if(NOT TARGET OpenGL::GL)
    add_library(OpenGL::GL ALIAS OpenGL::OpenGL)
endif()
find_package(Qt6 6.4 REQUIRED COMPONENTS Core Network Concurrent)
if(OPENBLOCK_BUILD_UI)
    find_package(Qt6 REQUIRED COMPONENTS Widgets Svg LinguistTools)
endif()
find_package(ZLIB REQUIRED)

qt_standard_project_setup()  # automoc/i18n plumbing

# Generated app configuration header
configure_file(src/core/AppConfig.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/AppConfig.h @ONLY)

# ---------------------------------------------------------------------------
# openblock_core: core/ + net/  (no Qt Widgets allowed)
# ---------------------------------------------------------------------------
file(GLOB_RECURSE CORE_SOURCES CONFIGURE_DEPENDS
    src/core/*.cpp src/core/*.h
    src/net/*.cpp src/net/*.h)
add_library(openblock_core STATIC ${CORE_SOURCES})
target_include_directories(openblock_core PUBLIC src ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_link_libraries(openblock_core PUBLIC
    Qt6::Core Qt6::Network Qt6::Concurrent ZLIB::ZLIB)
# Strict Qt hygiene inside our libraries (not propagated to tests/exe).
target_compile_definitions(openblock_core PRIVATE QT_NO_CAST_FROM_ASCII QT_NO_KEYWORDS)
if(NOT MSVC)
    target_compile_options(openblock_core PRIVATE -Wall -Wextra -Wpedantic)
else()
    target_compile_options(openblock_core PRIVATE /W4)
endif()

# ---------------------------------------------------------------------------
# openblock_minecraft: minecraft/ + nbt/  (no Qt Widgets allowed)
# ---------------------------------------------------------------------------
file(GLOB_RECURSE MC_SOURCES CONFIGURE_DEPENDS
    src/minecraft/*.cpp src/minecraft/*.h
    src/nbt/*.cpp src/nbt/*.h)
add_library(openblock_minecraft STATIC ${MC_SOURCES})
target_link_libraries(openblock_minecraft PUBLIC openblock_core)
target_compile_definitions(openblock_minecraft PRIVATE QT_NO_CAST_FROM_ASCII QT_NO_KEYWORDS)

# ---------------------------------------------------------------------------
# openblock_launch: launch/ java/ accounts/ modplatform/ crash/ updater/ skin/
# ---------------------------------------------------------------------------
file(GLOB_RECURSE LAUNCH_SOURCES CONFIGURE_DEPENDS
    src/launch/*.cpp src/launch/*.h
    src/java/*.cpp src/java/*.h
    src/accounts/*.cpp src/accounts/*.h
    src/modplatform/*.cpp src/modplatform/*.h
    src/crash/*.cpp src/crash/*.h
    src/updater/*.cpp src/updater/*.h
    src/skin/*.cpp src/skin/*.h)
add_library(openblock_launch STATIC ${LAUNCH_SOURCES})
target_link_libraries(openblock_launch PUBLIC openblock_minecraft Qt6::Svg)
target_compile_definitions(openblock_launch PRIVATE QT_NO_CAST_FROM_ASCII QT_NO_KEYWORDS)

# ---------------------------------------------------------------------------
# openblock_ui + executable
# ---------------------------------------------------------------------------
if(OPENBLOCK_BUILD_UI)
    file(GLOB_RECURSE UI_SOURCES CONFIGURE_DEPENDS src/ui/*.cpp src/ui/*.h src/ui/*.qrc)
    add_library(openblock_ui STATIC ${UI_SOURCES})
    target_include_directories(openblock_ui PUBLIC src ${CMAKE_CURRENT_BINARY_DIR}/generated)
    target_link_libraries(openblock_ui PUBLIC openblock_launch Qt6::Widgets Qt6::Svg)
    target_compile_definitions(openblock_ui PRIVATE QT_NO_CAST_FROM_ASCII QT_NO_KEYWORDS)
endif()

qt_add_executable(${OPENBLOCK_BINARY_NAME} src/main.cpp)
target_link_libraries(${OPENBLOCK_BINARY_NAME} PRIVATE openblock_core openblock_minecraft openblock_launch)
if(OPENBLOCK_BUILD_UI)
    target_link_libraries(${OPENBLOCK_BINARY_NAME} PRIVATE openblock_ui)
    target_compile_definitions(${OPENBLOCK_BINARY_NAME} PRIVATE OPENBLOCK_WITH_UI=1)
endif()

# Translations (en, fr, ar, es)
set(OPENBLOCK_TS_FILES
    ${CMAKE_CURRENT_SOURCE_DIR}/translations/openblock_en.ts
    ${CMAKE_CURRENT_SOURCE_DIR}/translations/openblock_fr.ts
    ${CMAKE_CURRENT_SOURCE_DIR}/translations/openblock_ar.ts
    ${CMAKE_CURRENT_SOURCE_DIR}/translations/openblock_es.ts)
if(OPENBLOCK_BUILD_UI AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/translations/openblock_en.ts)
    qt_add_translations(${OPENBLOCK_BINARY_NAME} TS_FILES ${OPENBLOCK_TS_FILES})
endif()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(OPENBLOCK_BUILD_TESTS)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    enable_testing()
    add_subdirectory(tests)
endif()

# Install rules (used by packaging)
include(GNUInstallDirs)
install(TARGETS ${OPENBLOCK_BINARY_NAME} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# ---------------------------------------------------------------------------
# Acceptance smoke executables — network-enabled end-to-end runs against real
# Mojang/Forge/Fabric endpoints. Built with the tests; run manually (they are
# NOT registered with ctest by default — see docs/KNOWN_LIMITS.md):
#   ./build/<preset>/offline-launch-smoke | fabric-launch-smoke | forge-launch-smoke
# ---------------------------------------------------------------------------
if(OPENBLOCK_BUILD_TESTS)
    foreach(_smoke offline-launch-smoke fabric-launch-smoke forge-launch-smoke)
        if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/scripts/${_smoke}.cpp)
            add_executable(${_smoke} scripts/${_smoke}.cpp)
            target_link_libraries(${_smoke} PRIVATE openblock_core openblock_minecraft
                                  openblock_launch Qt6::Widgets)
            target_compile_definitions(${_smoke} PRIVATE OPENBLOCK_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
        endif()
    endforeach()
endif()
