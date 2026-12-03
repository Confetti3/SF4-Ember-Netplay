# SFV Ember's entry to the Ember library (cmake/ember-library): the library
# compiled as SFV Ember compiles its own, x64. SFV Ember adds this folder and
# links the targets under the names it has always used, with the _x64 suffix
# (aliases of the library's); scripts/probe-x64.ps1 configures it alone, builds
# it and runs ember_runtime_x64_test. SF4 Ember's build does not read this
# folder. The library is included, not added as a folder, so its targets
# belong to this directory as they did when this file held them.
cmake_minimum_required(VERSION 3.26)
project(ember_x64_probe LANGUAGES CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "The probe builds for x64 only (scripts/probe-x64.ps1)")
endif()

# The probe on its own ships nothing; SFV Ember sets both before it adds this folder.
if(NOT DEFINED EMBER_APP_VERSION)
    set(EMBER_APP_VERSION "0.0.0-x64-probe")
endif()
set(EMBER_SERVICE "https://sfv-bridge.embernetplay.link" CACHE STRING
    "Origin of the product's own Ember bridge (SFV Ember's by default)")

include("${CMAKE_CURRENT_LIST_DIR}/../ember-library/CMakeLists.txt")

add_library(ember_neutral_x64 ALIAS ember_neutral)
add_library(ember_runtime_x64 ALIAS ember_runtime)
add_library(ember_sdl_pads_x64 ALIAS ember_sdl_pads)
add_library(ember_launcher_x64 ALIAS ember_launcher)
add_library(ember_updater_x64 ALIAS ember_updater)
add_executable(ember_runtime_x64_test ALIAS ember_runtime_test)
