# skate2 - ReXGlue Recompiled Project
#
# SDK boilerplate lives in generated/rexglue.cmake.

cmake_minimum_required(VERSION 3.25)
project(skate2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(generated/rexglue.cmake)

# Sources
set(SKATE2_SOURCES
    src/main.cpp
    src/crash_diagnostics.cpp
    src/automatic_gpu_selection.cpp
    src/frame_rate.cpp
    src/multiplayer/mp_service.cpp
)

if(WIN32)
    add_executable(skate2 WIN32 ${SKATE2_SOURCES})
    # ws2_32 backs the multiplayer session transport (src/multiplayer).
    target_link_libraries(skate2 PRIVATE dbghelp dxgi d3d12 ws2_32)
else()
    add_executable(skate2 ${SKATE2_SOURCES})
endif()

rexglue_setup_target(skate2 GPU_PLUGINS xenos)

# Standalone loopback test for the multiplayer session layer. It exercises the
# crypto primitives, encrypted+authenticated handshake, pose exchange, wrong
# key/room rejection and leave handling over real UDP sockets. No game files,
# SDK runtime or window required.
add_executable(skate2_mp_tests tests/test_mp.cpp)
target_include_directories(skate2_mp_tests PRIVATE src)
if(WIN32)
  target_link_libraries(skate2_mp_tests PRIVATE ws2_32)
endif()
if(WIN32 AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  target_compile_options(skate2_mp_tests PRIVATE -gline-tables-only)
endif()

# Keep source locations for diagnosing native crashes while retaining release
# optimization. Generated guest sources already use line-tables-only debug info.
if(WIN32 AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(skate2 PRIVATE -gline-tables-only)
    target_link_options(skate2 PRIVATE "LINKER:/DEBUG:FULL" "LINKER:/OPT:REF" "LINKER:/OPT:ICF")
endif()
