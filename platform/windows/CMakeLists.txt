cmake_minimum_required(VERSION 3.21)
project(CrystuneWindows LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CRYSTUNE_CORE_LIB "" CACHE FILEPATH "Path to crystune_core.lib")
if(NOT EXISTS "${CRYSTUNE_CORE_LIB}")
    message(FATAL_ERROR "Set CRYSTUNE_CORE_LIB to the release Rust static library")
endif()

add_library(crystune_core STATIC IMPORTED)
set_target_properties(crystune_core PROPERTIES IMPORTED_LOCATION "${CRYSTUNE_CORE_LIB}")
# Rust's standard library uses WaitOnAddress and WakeByAddress* on Windows.
# Link the SDK import library for every consumer of the Rust static archive.
target_link_libraries(crystune_core INTERFACE synchronization)

set(CRYSTUNE_PLATFORM_LIBS
    crystune_core ole32 uuid avrt ksuser dwmapi shell32 comctl32
    d2d1 dwrite windowscodecs
    mf mfplat mfreadwrite mfuuid
    propsys runtimeobject ws2_32 ntdll userenv bcrypt advapi32)

function(configure_crystune_target target)
    set_property(TARGET ${target} PROPERTY
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    target_include_directories(${target} PRIVATE ../../core/include)
    target_compile_definitions(${target} PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_definitions(${target} PRIVATE $<$<CONFIG:Release>:WINRT_NO_SOURCE_LOCATION>)
    target_compile_options(${target} PRIVATE /utf-8)
    target_link_libraries(${target} PRIVATE ${CRYSTUNE_PLATFORM_LIBS})
endfunction()

add_executable(crystune WIN32 main.cpp UiPaint.cpp WasapiPlayer.cpp PlaybackOrder.h UiMetrics.h crystune.rc)
configure_crystune_target(crystune)

add_executable(crystune_smoke smoke_test.cpp WasapiPlayer.cpp)
configure_crystune_target(crystune_smoke)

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

include(CTest)
if(BUILD_TESTING)
    add_test(NAME wasapi_silent_playback COMMAND crystune_smoke)
    add_test(NAME playback_order COMMAND crystune_order_test)
    add_test(NAME cue_parser_roundtrip COMMAND crystune_cue_test)
    add_test(NAME cue_playback_and_cover COMMAND crystune_cue_test --playback)
    add_test(NAME playlist_load_nonblocking COMMAND crystune_playlist_test)
    add_test(NAME ui_metrics COMMAND crystune_ui_metrics_test)
    add_test(NAME player_lifetime COMMAND crystune_player_lifetime_test)
    add_test(NAME release_checks_reject_failure COMMAND crystune_test_checks_test)
    add_test(NAME ui_async_lifetime COMMAND crystune_ui_async_test)
    add_test(NAME ui_layout_and_backdrop COMMAND crystune_ui_layout_test)
    set_tests_properties(release_checks_reject_failure PROPERTIES WILL_FAIL TRUE)
    set_tests_properties(player_lifetime ui_async_lifetime PROPERTIES TIMEOUT 20)
    set_tests_properties(wasapi_silent_playback cue_playback_and_cover PROPERTIES
        SKIP_RETURN_CODE 77 TIMEOUT 20)
    set_tests_properties(playlist_load_nonblocking PROPERTIES TIMEOUT 60)
endif()
