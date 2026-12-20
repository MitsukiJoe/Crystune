cmake_minimum_required(VERSION 3.21)
project(CrystuneWindows LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CRYSTUNE_VERSION "0.2.0" CACHE STRING "Release version without the v prefix")
# Validate before substitution into C++ and the Windows VERSIONINFO resource.
if(NOT CRYSTUNE_VERSION MATCHES "^([0-9]+)\\.([0-9]+)\\.([0-9]+)(-[0-9A-Za-z.-]+)?$")
    message(FATAL_ERROR "Expected X.Y.Z or X.Y.Z-suffix")
endif()
set(CRYSTUNE_VERSION_PARTS "${CMAKE_MATCH_1},${CMAKE_MATCH_2},${CMAKE_MATCH_3},0")
set(tag_suffix "${CMAKE_MATCH_4}")
string(LENGTH "${CRYSTUNE_VERSION}" version_length)
foreach(part IN ITEMS "${CMAKE_MATCH_1}" "${CMAKE_MATCH_2}" "${CMAKE_MATCH_3}")
    if(part GREATER 65535 OR part MATCHES "^0[0-9]")
        message(FATAL_ERROR "Invalid Windows version component: ${part}")
    endif()
endforeach()
if(version_length GREATER 64 OR tag_suffix MATCHES "(^-\\.|\\.\\.|[.-]$|(^-|\\.)0[0-9]+(\\.|$))")
    message(FATAL_ERROR "Invalid Windows release version: ${CRYSTUNE_VERSION}")
endif()
# Only the two public P-256 coordinates are embedded. Never load update trust
# material from the portable folder or from a downloaded release.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/UpdatePublicKey.hex")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/UpdatePublicKey.hex" CRYSTUNE_UPDATE_PIN)
string(STRIP "${CRYSTUNE_UPDATE_PIN}" CRYSTUNE_UPDATE_PIN)
string(LENGTH "${CRYSTUNE_UPDATE_PIN}" pin_length)
if(NOT pin_length EQUAL 128 OR NOT CRYSTUNE_UPDATE_PIN MATCHES "^[0-9a-f]+$")
    message(FATAL_ERROR "Invalid P-256 update public key")
endif()
configure_file(CrystuneVersion.h.in CrystuneVersion.h @ONLY)
set(CRYSTUNE_CORE_LIB "" CACHE FILEPATH "Path to crystune_core.lib")
if(NOT EXISTS "${CRYSTUNE_CORE_LIB}")
    message(FATAL_ERROR "Set CRYSTUNE_CORE_LIB to the release Rust static library")
endif()

add_library(crystune_core STATIC IMPORTED)
set_target_properties(crystune_core PROPERTIES IMPORTED_LOCATION "${CRYSTUNE_CORE_LIB}")
# Rust's standard library uses WaitOnAddress and WakeByAddress* on Windows.
# Link the SDK import library for every consumer of the Rust static archive.
target_link_libraries(crystune_core INTERFACE synchronization)

add_library(crystune_update STATIC Updater.cpp UpdateRelease.cpp UpdateNetwork.cpp UpdateInstall.cpp)
set_property(TARGET crystune_update PROPERTY
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
target_include_directories(crystune_update PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_definitions(crystune_update PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
    $<$<CONFIG:Release>:WINRT_NO_SOURCE_LOCATION>)
target_compile_options(crystune_update PRIVATE /utf-8)
target_link_libraries(crystune_update PUBLIC crystune_core winhttp bcrypt crypt32 version windowsapp)

set(CRYSTUNE_PLATFORM_LIBS
    crystune_update
    crystune_core ole32 uuid avrt ksuser dwmapi shell32 comctl32
    d2d1 dwrite windowscodecs
    mf mfplat mfreadwrite mfuuid
    propsys runtimeobject ws2_32 ntdll userenv bcrypt advapi32)

function(configure_crystune_target target)
    set_property(TARGET ${target} PROPERTY
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    target_include_directories(${target} PRIVATE ../../core/include "${CMAKE_CURRENT_BINARY_DIR}")
    target_compile_definitions(${target} PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_definitions(${target} PRIVATE $<$<CONFIG:Release>:WINRT_NO_SOURCE_LOCATION>)
    target_compile_options(${target} PRIVATE /utf-8)
    target_link_libraries(${target} PRIVATE ${CRYSTUNE_PLATFORM_LIBS})
endfunction()

add_executable(crystune WIN32 main.cpp UiPaint.cpp WasapiPlayer.cpp PlaybackOrder.h UiMetrics.h crystune.rc)
configure_crystune_target(crystune)

add_executable(crystune_smoke smoke_test.cpp WasapiPlayer.cpp)
configure_crystune_target(crystune_smoke)
target_compile_definitions(crystune_smoke PRIVATE CRYSTUNE_AUDIO_TEST)

add_executable(crystune_order_test playback_order_test.cpp PlaybackOrder.h)
set_property(TARGET crystune_order_test PROPERTY
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
target_compile_definitions(crystune_order_test PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(crystune_order_test PRIVATE /utf-8)

add_executable(crystune_cue_test cue_parser_test.cpp UiPaint.cpp WasapiPlayer.cpp PlaybackOrder.h)
configure_crystune_target(crystune_cue_test)

add_executable(crystune_playlist_test playlist_load_test.cpp UiPaint.cpp WasapiPlayer.cpp PlaybackOrder.h)
configure_crystune_target(crystune_playlist_test)

add_executable(crystune_ui_metrics_test ui_metrics_test.cpp UiMetrics.h)
set_property(TARGET crystune_ui_metrics_test PROPERTY
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
target_compile_options(crystune_ui_metrics_test PRIVATE /utf-8)

add_executable(crystune_player_lifetime_test player_lifetime_test.cpp WasapiPlayer.cpp)
set_property(TARGET crystune_player_lifetime_test PROPERTY
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
target_include_directories(crystune_player_lifetime_test PRIVATE ../../core/include)
target_compile_definitions(crystune_player_lifetime_test PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(crystune_player_lifetime_test PRIVATE /utf-8)
target_link_libraries(crystune_player_lifetime_test PRIVATE
    ole32 uuid avrt ksuser mf mfplat mfreadwrite mfuuid propsys)

add_executable(crystune_test_checks_test test_checks_test.cpp)
set_property(TARGET crystune_test_checks_test PROPERTY
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
target_compile_options(crystune_test_checks_test PRIVATE /utf-8)

add_executable(crystune_ui_async_test ui_async_test.cpp UiAsync.h TestChecks.h)
set_property(TARGET crystune_ui_async_test PROPERTY
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
target_compile_options(crystune_ui_async_test PRIVATE /utf-8)

add_executable(crystune_ui_layout_test ui_layout_test.cpp UiPaint.cpp WasapiPlayer.cpp PlaybackOrder.h)
configure_crystune_target(crystune_ui_layout_test)

add_executable(crystune_update_test update_test.cpp crystune.rc)
configure_crystune_target(crystune_update_test)

add_executable(crystune_default_player_test default_player_test.cpp)
configure_crystune_target(crystune_default_player_test)
target_link_libraries(crystune_default_player_test PRIVATE shlwapi)

include(CTest)
if(BUILD_TESTING)
    add_test(NAME wasapi_silent_playback COMMAND crystune_smoke)
    add_test(NAME bounded_preload COMMAND crystune_smoke --preload)
    add_test(NAME playback_before_shell_tags COMMAND crystune_smoke --metadata)
    add_test(NAME contiguous_pcm_playback COMMAND crystune_smoke --continuous)
    add_test(NAME transition_controls COMMAND crystune_smoke --pending)
    add_test(NAME playback_order COMMAND crystune_order_test)
    add_test(NAME cue_parser_roundtrip COMMAND crystune_cue_test)
    add_test(NAME cue_playback_and_cover COMMAND crystune_cue_test --playback)
    add_test(NAME playlist_load_nonblocking COMMAND crystune_playlist_test)
    add_test(NAME ui_metrics COMMAND crystune_ui_metrics_test)
    add_test(NAME player_lifetime COMMAND crystune_player_lifetime_test)
    add_test(NAME release_checks_reject_failure COMMAND crystune_test_checks_test)
    add_test(NAME ui_async_lifetime COMMAND crystune_ui_async_test)
    add_test(NAME ui_layout_and_backdrop COMMAND crystune_ui_layout_test)
    add_test(NAME portable_update COMMAND crystune_update_test)
    add_test(NAME default_player COMMAND crystune_default_player_test)
    set_tests_properties(release_checks_reject_failure PROPERTIES WILL_FAIL TRUE)
    set_tests_properties(player_lifetime ui_async_lifetime PROPERTIES TIMEOUT 20)
    set_tests_properties(wasapi_silent_playback playback_before_shell_tags contiguous_pcm_playback
                         transition_controls cue_playback_and_cover PROPERTIES
        SKIP_RETURN_CODE 77 TIMEOUT 20)
    set_tests_properties(playlist_load_nonblocking PROPERTIES TIMEOUT 60)
    set_tests_properties(portable_update PROPERTIES TIMEOUT 75)
endif()
