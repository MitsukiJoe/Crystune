include_guard(GLOBAL)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>" CACHE STRING "" FORCE)
set(OPUS_STATIC_RUNTIME ON CACHE BOOL "Build bundled libopus with the static MSVC CRT" FORCE)

file(TO_NATIVE_PATH "${CMAKE_SOURCE_DIR}/" CRYSTUNE_NATIVE_SOURCE_PREFIX)
add_compile_options(
    # The Cargo CMake bridge can replace configuration flags with CRT options.
    # Keep the bundled Opus decoder optimized even in that case.
    "$<$<NOT:$<CONFIG:Debug>>:/O2>"
    "$<$<NOT:$<CONFIG:Debug>>:/FC>"
    "$<$<NOT:$<CONFIG:Debug>>:/d1trimfile:${CRYSTUNE_NATIVE_SOURCE_PREFIX}>")
