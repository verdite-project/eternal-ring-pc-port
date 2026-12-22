# The software reference renderer (docs/SOFT_RENDERER.md): er_gs_soft, its tests and its tools. The port adds this
# folder; it also builds on its own, without the game or the decomp:
#   cmake -S port/gs/soft -B out/soft -G Ninja && cmake --build out/soft && ctest --test-dir out/soft
cmake_minimum_required(VERSION 3.21)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "The build type" FORCE)
endif()
project(er_gs_soft C)
get_filename_component(ER_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../.. ABSOLUTE)

find_package(Threads REQUIRED)
# (-ffp-contract=off: texture coordinates are doubles, the same on every machine only without fused operations)
set(ER_SOFT_FLAGS -Wall -Wextra -Wshadow -ffp-contract=off)

add_library(er_gs_soft STATIC gs_soft_memory.c gs_soft_front.c gs_soft_draw.c gs_soft_pixel.c gs_soft_scanout.c
            port_gs_soft.c)
target_include_directories(er_gs_soft PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${ER_ROOT}/port/include)
target_compile_options(er_gs_soft PRIVATE ${ER_SOFT_FLAGS} -O2)
set_target_properties(er_gs_soft PROPERTIES C_STANDARD 11 C_EXTENSIONS ON)
target_link_libraries(er_gs_soft PUBLIC Threads::Threads)
if(NOT WIN32)
    target_link_libraries(er_gs_soft PUBLIC m)
endif()

if(NOT TARGET er_gs_stream) # (the port's)
    add_library(er_gs_stream STATIC ${ER_ROOT}/port/platform/gs_stream.c)
    target_include_directories(er_gs_stream PUBLIC ${ER_ROOT}/port/include)
endif()

add_executable(gs_replay tools/gs_replay.c ${ER_ROOT}/port/platform/png.c)
target_link_libraries(gs_replay PRIVATE er_gs_soft er_gs_stream)
target_compile_options(gs_replay PRIVATE ${ER_SOFT_FLAGS})
set_target_properties(gs_replay PROPERTIES C_STANDARD 11 C_EXTENSIONS ON)
add_executable(gs_compare tools/gs_compare.c tools/png_read.c ${ER_ROOT}/port/platform/png.c)
target_include_directories(gs_compare PRIVATE ${ER_ROOT}/port/include)
target_compile_options(gs_compare PRIVATE ${ER_SOFT_FLAGS})
set_target_properties(gs_compare PROPERTIES C_STANDARD 11 C_EXTENSIONS ON)

# paraLLEl-GS as gs_replay's second renderer (tools/gs_parallel.cpp says what it is): not fetched, not in CI
set(ER_GS_PARALLEL_DIR "" CACHE PATH "A checkout of paraLLEl-GS with its submodules, for gs_replay --compare gs")
if(ER_GS_PARALLEL_DIR)
    enable_language(CXX)
    set(PARALLEL_GS_STANDALONE ON CACHE BOOL "" FORCE)
    set(CMAKE_POLICY_VERSION_MINIMUM 3.10)
    add_subdirectory(${ER_GS_PARALLEL_DIR} ${CMAKE_CURRENT_BINARY_DIR}/parallel-gs EXCLUDE_FROM_ALL)
    unset(CMAKE_POLICY_VERSION_MINIMUM)
    add_library(er_replay_parallel STATIC tools/gs_parallel.cpp)
    target_include_directories(er_replay_parallel PRIVATE ${ER_ROOT}/port/include)
    target_link_libraries(er_replay_parallel PRIVATE parallel-gs)
    set_target_properties(er_replay_parallel PROPERTIES CXX_STANDARD 14)
    target_compile_definitions(gs_replay PRIVATE HAVE_PARALLEL)
    target_link_libraries(gs_replay PRIVATE er_replay_parallel)
endif()
