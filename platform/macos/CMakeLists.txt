cmake_minimum_required(VERSION 3.28)
project(CrystuneMacOS LANGUAGES CXX OBJCXX Swift)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OBJCXX_STANDARD 20)
set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "Minimum supported macOS version")
set(CRYSTUNE_CORE_LIB "" CACHE FILEPATH "Path to libcrystune_core.a")

if(NOT EXISTS "${CRYSTUNE_CORE_LIB}")
    message(FATAL_ERROR "Set CRYSTUNE_CORE_LIB to the release Rust static library")
endif()

add_library(crystune_core STATIC IMPORTED)
set_target_properties(crystune_core PROPERTIES IMPORTED_LOCATION "${CRYSTUNE_CORE_LIB}")

set_source_files_properties(assets/Crystune.icns PROPERTIES
    MACOSX_PACKAGE_LOCATION "Resources")

add_executable(Crystune MACOSX_BUNDLE
    CrystuneApp.swift
    ContentView.swift
    PlaybackController.swift
    NativeAudioPlayer.mm
    NativeAudioPlayer.h
    Crystune-Bridging-Header.h
    assets/Crystune.icns)

target_include_directories(Crystune PRIVATE ../../core/include ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(Crystune PRIVATE crystune_core
    "-framework AudioToolbox"
    "-framework AudioUnit"
    "-framework CoreAudio"
    "-framework AppKit"
    "-framework Foundation"
    "-framework ImageIO"
    "-framework Security")

set_target_properties(Crystune PROPERTIES
    MACOSX_BUNDLE_BUNDLE_NAME "Crystune"
    MACOSX_BUNDLE_ICON_FILE "Crystune.icns"
    MACOSX_BUNDLE_GUI_IDENTIFIER "io.crystune.player"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "0.1.0"
    MACOSX_BUNDLE_BUNDLE_VERSION "1"
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "io.crystune.player"
    XCODE_ATTRIBUTE_SWIFT_OBJC_BRIDGING_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/Crystune-Bridging-Header.h"
    XCODE_ATTRIBUTE_SWIFT_VERSION "5.0"
    XCODE_ATTRIBUTE_CLANG_ENABLE_OBJC_ARC "YES"
    XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED "NO"
    XCODE_ATTRIBUTE_MACOSX_DEPLOYMENT_TARGET "13.0")

include(CTest)
if(BUILD_TESTING)
    add_executable(crystune_native_control_test native_control_test.cpp NativeAudioPlayer.mm)
    target_include_directories(crystune_native_control_test PRIVATE ../../core/include)
    target_link_libraries(crystune_native_control_test PRIVATE
        "-framework AudioToolbox" "-framework AudioUnit" "-framework CoreAudio")
    set_target_properties(crystune_native_control_test PROPERTIES
        XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED "NO")
    add_test(NAME native_control_cancellation COMMAND crystune_native_control_test)
    set_tests_properties(native_control_cancellation PROPERTIES TIMEOUT 20)

    add_executable(crystune_playback_controller_test
        PlaybackController.swift playback_controller_test.swift)
    set_target_properties(crystune_playback_controller_test PROPERTIES
        XCODE_ATTRIBUTE_SWIFT_VERSION "5.0"
        XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED "NO")
    add_test(NAME playback_controller_responsiveness COMMAND crystune_playback_controller_test)
    set_tests_properties(playback_controller_responsiveness PROPERTIES TIMEOUT 20)
endif()
