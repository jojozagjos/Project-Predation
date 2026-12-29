cmake_minimum_required(VERSION 3.28)

# The libraries are only looked through again when what is asked for has changed: that check takes a minute and says nothing
file(GLOB_RECURSE _pred_wanted "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ports/*")
set(_pred_libraries "${VCPKG_TARGET_TRIPLET}")
foreach(_file IN LISTS _pred_wanted ITEMS "${CMAKE_CURRENT_SOURCE_DIR}/vcpkg.json")
    file(SHA256 "${_file}" _hash)
    string(APPEND _pred_libraries " ${_hash}")
endforeach()
set(_pred_stamp "${VCPKG_INSTALLED_DIR}/.predation-${VCPKG_TARGET_TRIPLET}")
set(_pred_installed "")
if(DEFINED VCPKG_INSTALLED_DIR AND EXISTS "${_pred_stamp}" AND EXISTS "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share")
    file(READ "${_pred_stamp}" _pred_installed)
endif()
if(_pred_installed STREQUAL _pred_libraries)
    set(VCPKG_MANIFEST_INSTALL OFF CACHE BOOL "Install the libraries as part of configuring" FORCE)
else()
    set(VCPKG_MANIFEST_INSTALL ON CACHE BOOL "Install the libraries as part of configuring" FORCE)
endif()

project(ProjectPredation
    VERSION 0.11.0
    DESCRIPTION "Project Predation - first-person multiplayer horror extraction game"
    LANGUAGES C CXX)

if(DEFINED VCPKG_INSTALLED_DIR)
    file(WRITE "${_pred_stamp}" "${_pred_libraries}")
endif()

# ---------------------------------------------------------------------------
# Global options
# ---------------------------------------------------------------------------
option(PRED_BUILD_TESTS "Build unit tests" ON)
option(PRED_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(PRED_DEV_TOOLS "Build the in-game developer tools: the model editor and its console commands" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# No C++ modules here, so no pass over every file looking for them
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE "Debug" CACHE STRING "Build type" FORCE)
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(PredWarnings)
include(PredShaders)
include(PredPch)

if(MSVC)
    # Parallel compilation, UTF-8 sources, strict conformance.
    add_compile_options(/MP /utf-8 /permissive- /Zc:__cplusplus /Zc:preprocessor)
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
endif()

# Whether this build carries the developer tools. On for anything built here; the packaging script
# turns it off, so what somebody else is handed has no model editor in its menu, no editor commands
# in its console, and none of the raw model downloads those tools work on.
if(PRED_DEV_TOOLS)
    add_compile_definitions(PRED_DEV_TOOLS=1)
else()
    add_compile_definitions(PRED_DEV_TOOLS=0)
endif()

# All targets put their runtime output in one place so the game can find
# generated assets and so debugging from VS Code is predictable.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# Where build-time generated assets (compiled shaders) go. The runtime adds
# this directory as an asset search root in development builds.
set(PRED_GENERATED_ASSETS_DIR "${CMAKE_BINARY_DIR}/GeneratedAssets")

add_subdirectory(Engine)
add_subdirectory(Game)
add_subdirectory(Tools)

if(PRED_BUILD_TESTS)
    enable_testing()
    add_subdirectory(Tests)
endif()
