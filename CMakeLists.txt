# The PC port of Eternal Ring: the eternal-ring-decomp game code compiled for the PC with the PS2 side (port/) under
# it. After Citadel's CMakeLists.txt (the Shadow Tower Abyss port), itself modelled on Holyland's (King's Field IV).
#
# Layout:
#   decomp/          git submodule of eternal-ring-decomp, pinned to one commit. Never edited here.
#   patches/         the PC edits to the decomp, as git diffs with paths relative to the decomp root
#                    (patches/game/<folder>.patch, patches/include.patch, patches/sce/<lib>.patch).
#   port/            the PS2 side: the platform layer, the SDK stand-ins and the host's main.
# At configure time the decomp's src/game and include/ are copied, the patches are applied to the copy, and the copy
# (out/<preset>/decomp_src/) is compiled.
#
# Parts that come in a folder of their own are added when the folder is there, each with a CMakeLists.txt that makes
# the library named here:
#   port/gs/soft      er_gs_soft      exports port_gs_soft (port/include/port/gs_backend.h)
#   port/gs/parallel  er_gs_parallel  exports port_gs_parallel
#   port/audio        er_audio        port/include/port/sound_iop.h; without it port/standin/sound_none.c
#   port/data         er_data         port/include/port/game_data.h and the game's data symbols; without it
#                                     port/standin's zeroed ones
cmake_minimum_required(VERSION 3.21)
if(NOT DEFINED CMAKE_C_COMPILER AND NOT DEFINED ENV{CC})
    find_program(ER_DEFAULT_CC clang)
    if(ER_DEFAULT_CC)
        set(CMAKE_C_COMPILER ${ER_DEFAULT_CC})
    endif()
endif()
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "The build type (the presets': RelWithDebInfo)" FORCE)
endif()
project(eternal-ring C CXX)
if(WIN32)
    # Every program goes in one folder, beside the SDL3.dll copied there, and has the compiler's runtime (libc++,
    # winpthread) in itself: it starts where neither is on the PATH.
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
    if(MINGW)
        add_link_options(-static)
    endif()
endif()

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "The PC port is 64-bit only")
endif()
if(MSVC AND NOT CMAKE_C_COMPILER_ID STREQUAL "Clang")
    message(FATAL_ERROR "The game code is GNU C: build it with clang or gcc")
endif()

# ---- How the game code is compiled ---------------------------------------------------------------
# What the PS2 compiler (ee-gcc) did that the game may depend on: no
# type-based alias analysis, wrapping signed overflow, no fused multiply-add, signed char, GCC's bit-field
# layout (also on Windows). No stack protector: a save state puts back EE thread stacks from another process.
set(ER_GAME_FLAGS
    -fno-strict-aliasing -fwrapv -ffp-contract=off -fno-fast-math -fsigned-char -fno-common
    -fgnu89-inline -fno-delete-null-pointer-checks -fno-stack-protector)
if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    list(APPEND ER_GAME_FLAGS -fno-aggressive-loop-optimizations -fno-toplevel-reorder)
endif()
if(WIN32)
    list(APPEND ER_GAME_FLAGS -mno-ms-bitfields)
endif()
# The 64-bit rules as errors: nothing may squeeze a 64-bit pointer into 32 bits or call a function it has
# not declared (tools/decl_check.py checks what the compiler cannot: declarations against definitions).
set(ER_GAME_ERRORS
    -Werror=pointer-to-int-cast -Werror=int-to-pointer-cast -Werror=implicit-function-declaration
    -Werror=implicit-int -Werror=int-conversion -Werror=return-type)
if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
    list(APPEND ER_GAME_ERRORS -Werror=incompatible-function-pointer-types -Werror=shorten-64-to-32
         -Wno-unused-but-set-variable -Wno-unused-variable -Wno-unused-function
         -Wno-missing-braces -Wno-parentheses-equality -Wno-format-security -Wno-pointer-sign -Wno-comment
         -Wno-array-bounds -Wno-pointer-bool-conversion -Wno-tautological-pointer-compare -Wno-unused-value)
endif()

# ---- Sanitizers ----------------------------------------------------------------------------------
# -DER_SANITIZE=address,undefined builds everything with those sanitizers (the linux-clang-asan preset).
set(ER_SANITIZE "" CACHE STRING "Build with these sanitizers (-fsanitize=...), e.g. address,undefined")
if(ER_SANITIZE)
    add_compile_options(-fsanitize=${ER_SANITIZE} -fsanitize-recover=all -fno-omit-frame-pointer -g)
    add_link_options(-fsanitize=${ER_SANITIZE})
    message(STATUS "Sanitizers: ${ER_SANITIZE}")
    # (the game's C calls through casts of a function's type everywhere, as the decomp needs it to match: not reported)
    if(ER_SANITIZE MATCHES "undefined" AND CMAKE_C_COMPILER_ID STREQUAL "Clang")
        list(APPEND ER_GAME_FLAGS -fno-sanitize=function)
    endif()
endif()

# ---- Frame pointers --------------------------------------------------------------------------------
# For profilers that walk the stacks by them (perf --call-graph fp).
option(ER_FRAME_POINTERS "Keep frame pointers everywhere" OFF)
if(ER_FRAME_POINTERS)
    add_compile_options(-fno-omit-frame-pointer -mno-omit-leaf-frame-pointer)
endif()

# ---- The decomp's game code, patched --------------------------------------------------------------
# Everything below compiles the copy in decomp_src/, never decomp/ itself. Each configure builds the patched
# decomp in a staging directory, then copies into decomp_src/ only the files whose content changed.
set(ER_DECOMP ${CMAKE_SOURCE_DIR}/decomp)
set(ER_STAGE ${CMAKE_BINARY_DIR}/decomp_stage)
set(ER_SRC ${CMAKE_BINARY_DIR}/decomp_src)
# (tools/patches.py's COPIED: the game, the headers, and the SDK libraries built from the decomp's C)
set(ER_SCE_LIBS libdma libgraph)
set(ER_COPIED src/game include src/sce/libdma src/sce/libgraph)
if(NOT EXISTS ${ER_DECOMP}/src/game)
    message(FATAL_ERROR "decomp/src/game is missing: run git submodule update --init")
endif()
find_package(Git REQUIRED)
file(GLOB_RECURSE ER_PATCHES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/patches/*.patch)
list(SORT ER_PATCHES)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${ER_PATCHES})
# moving the decomp pin re-runs configure: git's HEAD file of the submodule changes with it
execute_process(COMMAND ${GIT_EXECUTABLE} -C ${ER_DECOMP} rev-parse --git-path HEAD
    OUTPUT_VARIABLE ER_DECOMP_HEAD OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE rc)
if(rc EQUAL 0)
    get_filename_component(ER_DECOMP_HEAD ${ER_DECOMP_HEAD} ABSOLUTE BASE_DIR ${ER_DECOMP})
    if(EXISTS ${ER_DECOMP_HEAD})
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${ER_DECOMP_HEAD})
    endif()
endif()
# decomp/ must be at its pin, unedited: an edit there would be compiled without being in a patch
execute_process(COMMAND ${GIT_EXECUTABLE} -C ${ER_DECOMP} status --porcelain -- ${ER_COPIED}
    OUTPUT_VARIABLE ER_DECOMP_EDITS OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_VARIABLE out RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "git status failed in ${ER_DECOMP}:\n${out}")
endif()
if(NOT "${ER_DECOMP_EDITS}" STREQUAL "")
    message(FATAL_ERROR "decomp/ has local changes:\n${ER_DECOMP_EDITS}\n"
        "decomp/ must stay at its pin, unedited. PC edits go in patches/ (tools/patches.py).")
endif()
file(REMOVE_RECURSE ${ER_STAGE})
file(MAKE_DIRECTORY ${ER_STAGE}/src)
foreach(dir ${ER_COPIED})
    get_filename_component(parent ${ER_STAGE}/${dir} DIRECTORY)
    file(MAKE_DIRECTORY ${parent})
    file(COPY ${ER_DECOMP}/${dir} DESTINATION ${parent} NO_SOURCE_PERMISSIONS)
endforeach()
execute_process(COMMAND ${GIT_EXECUTABLE} init -q WORKING_DIRECTORY ${ER_STAGE} RESULT_VARIABLE rc
    OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "git init failed in ${ER_STAGE}:\n${out}")
endif()
foreach(patch ${ER_PATCHES})
    execute_process(COMMAND ${GIT_EXECUTABLE} apply --whitespace=nowarn ${patch}
        WORKING_DIRECTORY ${ER_STAGE} RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE out)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "patch ${patch} does not apply to decomp/ at its pin:\n${out}")
    endif()
endforeach()
# sync the staging copy into decomp_src/, leaving unchanged files (and their objects) alone
foreach(dir ${ER_COPIED})
    if(EXISTS ${ER_SRC}/${dir})
        file(CHMOD_RECURSE ${ER_SRC}/${dir}
            FILE_PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ
            DIRECTORY_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
    endif()
endforeach()
file(GLOB_RECURSE ER_STAGED LIST_DIRECTORIES false RELATIVE ${ER_STAGE} ${ER_STAGE}/src/* ${ER_STAGE}/include/*)
foreach(rel ${ER_STAGED})
    get_filename_component(dir ${ER_SRC}/${rel} DIRECTORY)
    file(MAKE_DIRECTORY ${dir})
    file(COPY_FILE ${ER_STAGE}/${rel} ${ER_SRC}/${rel} ONLY_IF_DIFFERENT)
endforeach()
file(GLOB_RECURSE ER_OLD LIST_DIRECTORIES true RELATIVE ${ER_SRC} ${ER_SRC}/src/* ${ER_SRC}/include/*)
foreach(rel ${ER_OLD})
    if(NOT EXISTS ${ER_STAGE}/${rel})
        file(REMOVE_RECURSE ${ER_SRC}/${rel})
    endif()
endforeach()
file(REMOVE_RECURSE ${ER_STAGE})
# decomp_src/ is generated: an edit there is lost at the next configure, so its files are read-only.
# Edit work/ instead (tools/patches.py).
foreach(dir ${ER_COPIED})
    file(CHMOD_RECURSE ${ER_SRC}/${dir}
        FILE_PERMISSIONS OWNER_READ GROUP_READ WORLD_READ
        DIRECTORY_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
endforeach()

# ---- The game, one object library per folder of src/game ------------------------------------------
# Off: the program without the game's code (port/standin/no_game.c), for work on the platform alone.
option(ER_BUILD_GAME "Compile and link the game's code" ON)
# The game's movie player below Movie_PlayFile (save/save_ops6.c, whose patch calls port/movie instead): it drives the
# IPU and the IOP with threads of its own. port/movie takes its place.
set(ER_MOVIE_FILES "/(gfx/movie_[a-z0-9_]+|save/save_ops[78])\\.c$")
set(ER_GAME_TARGETS)
set(ER_SDK_TARGETS)
if(ER_BUILD_GAME)
    # port/include comes first: a header there stands in for the decomp's of the same name.
    file(GLOB ER_GAME_FOLDERS LIST_DIRECTORIES true RELATIVE ${ER_SRC}/src/game ${ER_SRC}/src/game/*)
    foreach(folder ${ER_GAME_FOLDERS})
        if(IS_DIRECTORY ${ER_SRC}/src/game/${folder})
            file(GLOB sources CONFIGURE_DEPENDS ${ER_SRC}/src/game/${folder}/*.c)
            list(FILTER sources EXCLUDE REGEX ${ER_MOVIE_FILES})
            if(sources)
                add_library(game_${folder} OBJECT ${sources})
                list(APPEND ER_GAME_TARGETS game_${folder})
            endif()
        endif()
    endforeach()
    foreach(target ${ER_GAME_TARGETS})
        target_compile_options(${target} PRIVATE ${ER_GAME_FLAGS} ${ER_GAME_ERRORS})
        target_include_directories(${target} PRIVATE ${CMAKE_SOURCE_DIR}/port/include ${ER_SRC}/include
            ${ER_SRC}/src/game)
        # the PS2 runtime's names, pointed at the port's (port/include/port/game_names.h)
        target_compile_options(${target} PRIVATE -include ${CMAKE_SOURCE_DIR}/port/include/port/game_names.h)
    endforeach()
    # what the developers' options (port/include/port/dev_options.h) and quick saves do to the game, and the
    # checks of its save data (port/include/port/save_data.h): the port's, on the game's headers
    add_library(game_dev OBJECT port/dev/dev_game.c port/dev/cheats.c port/dev/dev_sound.c port/dev/stage_list.c port/dev/survey.c
        port/dev/route.c port/dev/story.c port/dev/console.c port/dev/watch.c port/game/quick_game.c port/game/save_data.c
        port/game/menu_sounds.c port/game/wide_view.c port/game/hud_watch.c)
    target_compile_options(game_dev PRIVATE ${ER_GAME_FLAGS} ${ER_GAME_ERRORS} -std=gnu11
        -include ${CMAKE_SOURCE_DIR}/port/include/port/game_names.h)
    target_include_directories(game_dev PRIVATE ${CMAKE_SOURCE_DIR}/port/include ${ER_SRC}/include ${ER_SRC}/src/game)
    list(APPEND ER_GAME_TARGETS game_dev)
    add_custom_target(game_code DEPENDS ${ER_GAME_TARGETS})

    # static asserts on the records the game lays over one another (docs/MEMORY_LAYOUT.md)
    add_library(record_views OBJECT ${CMAKE_SOURCE_DIR}/tests/record_views.c)
    target_compile_options(record_views PRIVATE ${ER_GAME_FLAGS}
        -include ${CMAKE_SOURCE_DIR}/port/include/port/game_names.h)
    target_include_directories(record_views PRIVATE ${CMAKE_SOURCE_DIR}/port/include ${ER_SRC}/include
        ${ER_SRC}/src/game)

    # ---- The SDK libraries built from the decomp's own C (patches/sce/) -----------------------------
    foreach(lib ${ER_SCE_LIBS})
        file(GLOB sources CONFIGURE_DEPENDS ${ER_SRC}/src/sce/${lib}/*.c)
        add_library(sdk_${lib} OBJECT ${sources})
        target_compile_options(sdk_${lib} PRIVATE ${ER_GAME_FLAGS} ${ER_GAME_ERRORS})
        target_include_directories(sdk_${lib} PRIVATE ${CMAKE_SOURCE_DIR}/port/include ${ER_SRC}/include)
        list(APPEND ER_SDK_TARGETS sdk_${lib})
    endforeach()
endif()

# ---- The PS2 side (port/) -------------------------------------------------------------------------
# VU1's arithmetic rounds as the mode it sets says (vu1_internal.h)
set_source_files_properties(port/platform/vu1.c PROPERTIES COMPILE_OPTIONS "-frounding-math")
add_library(er_port STATIC
    port/dev/dev_options.c
    port/dev/float_check.c
    port/dev/state_dump.c
    port/platform/crash_note.c
    port/platform/card_import.c
    port/platform/copies.c
    port/platform/crash.c
    port/platform/crash_exception.cpp
    port/platform/data_dir.c
    port/platform/data_folder.c
    port/platform/disc.c
    port/platform/disc_check.c
    port/platform/disc_image.c
    port/platform/dmac.c
    port/platform/ee_address.c
    port/platform/fiber.c
    port/platform/file_replace.c
    port/platform/gs.c
    port/platform/hold.c
    port/platform/host_keys.c
    port/platform/fps.c
    port/platform/cheats.c
    port/platform/game_speed.c
    port/platform/hud.c
    port/platform/host_time.c
    port/platform/input.c
    port/platform/int_divide.c
    port/platform/iso9660.c
    port/platform/kernel.c
    port/platform/log_ring.c
    port/platform/lz4_block.c
    port/platform/memory.c
    port/platform/mouse_hand.c
    port/platform/notice.c
    port/platform/pacing.c
    port/platform/play_input.c
    port/platform/play_priority.c
    port/platform/menu_mouse.c
    port/platform/refresh_clock.c
    port/platform/screen_vblank.c
    port/platform/window_size.c
    port/platform/png.c
    port/platform/quick_history.c
    port/platform/quick_history_rules.c
    port/platform/quick_info.c
    port/platform/quicksave.c
    port/platform/savestate.c
    port/platform/settings.c
    port/platform/settings_apply.c
    port/platform/settings_table.c
    port/platform/shots.c
    port/platform/state_file.c
    port/platform/vblank_list.c
    port/platform/vif1.c
    port/platform/vu1.c
    port/report/log_file.cpp
    port/report/pc_facts.cpp
    port/report/problem_report.cpp
    port/report/redact.cpp
    port/report/report_bundle.cpp
    port/report/report_link.cpp
    port/report/zip_archive.cpp
    port/math/libvu0.c
    port/sdk/libc_ps2.c
    port/sdk/libcdvd.c
    port/sdk/libmc.c
    port/sdk/libpad.c
    port/sdk/libsdr.c
    port/sdk/mc_fault.c
    port/sdk/mc_path.c
    port/sdk/sif.c
    port/sdk/sifdev.c
    port/sdk/stubs.c
    port/standin/save_none.c
    port/standin/state_none.c
    ${CMAKE_BINARY_DIR}/version.c)
target_include_directories(er_port PUBLIC port/include)
# the port's SDK stand-ins implement the decomp's SDK headers (sdk/libcdvd.h and the rest)
target_include_directories(er_port PRIVATE ${ER_SRC}/include)
target_include_directories(er_port SYSTEM PRIVATE third_party/libchdr) # its miniz (port/report/zip_archive.cpp)
target_compile_options(er_port PRIVATE -Wall -Wextra -Wshadow)
find_package(Threads REQUIRED)

# The build's version (port/include/port/version.h): the release's from ER_VERSION, and the source's git commit
# written into build_rev.h at every build (tools/build_rev.cmake)
set(ER_VERSION "" CACHE STRING "The release's version (0.1.0); empty for a developer's build")
if(NOT ER_VERSION MATCHES "^([0-9]+(\\.[0-9]+)*)?$")
    message(FATAL_ERROR "ER_VERSION must be dotted numbers (0.1.0), not '${ER_VERSION}'")
endif()
configure_file(port/platform/version.c.in ${CMAKE_BINARY_DIR}/version.c @ONLY)
add_custom_target(er_build_rev
    COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DOUT=${CMAKE_BINARY_DIR}/build_rev.h -DVERSION=${ER_VERSION}
        -P ${CMAKE_SOURCE_DIR}/tools/build_rev.cmake
    BYPRODUCTS ${CMAKE_BINARY_DIR}/build_rev.h)
add_dependencies(er_port er_build_rev)
target_include_directories(er_port PRIVATE ${CMAKE_BINARY_DIR})

# The profiler's counters and zones (port/include/port/profile.h, zones.h): a library of their own, which a renderer
# adds to as well
add_library(er_profile STATIC port/platform/profile.c port/platform/zones.c port/platform/thread_name.c)
target_include_directories(er_profile PUBLIC port/include)
target_compile_options(er_profile PRIVATE -Wall -Wextra -Wshadow)
target_link_libraries(er_profile PUBLIC Threads::Threads)

# the GS stream's recordings (port/include/port/gs_stream.h): --record-gs, and the tools that read them
add_library(er_gs_stream STATIC port/platform/gs_stream.c)
target_include_directories(er_gs_stream PUBLIC port/include)
target_compile_options(er_gs_stream PRIVATE -Wall -Wextra -Wshadow)

include(cmake/libchdr.cmake) # CHD disc images (port/platform/disc_image.c)
er_add_libchdr(${CMAKE_CURRENT_SOURCE_DIR})

# settings.json's text (third_party/cjson)
add_library(er_cjson STATIC third_party/cjson/cJSON.c)
target_include_directories(er_cjson SYSTEM PUBLIC third_party/cjson)
target_compile_options(er_cjson PRIVATE -w)

target_link_libraries(er_port PUBLIC er_profile er_cjson PRIVATE er_gs_stream er_chdr m)
if(WIN32)
    target_link_libraries(er_port PRIVATE winmm dwmapi) # timeBeginPeriod (host_time.c), the screen's (screen_vblank.c)
else()
    # when the screen refreshes (port/platform/screen_vblank.c), from the kernel, by libdrm, which is loaded when the
    # program runs: only its headers are needed. Without it the pictures go by the screen's rate alone
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(LIBDRM QUIET libdrm)
    endif()
    if(LIBDRM_FOUND)
        target_compile_definitions(er_port PRIVATE ER_HAVE_LIBDRM)
        target_include_directories(er_port SYSTEM PRIVATE ${LIBDRM_INCLUDE_DIRS})
        target_link_libraries(er_port PRIVATE ${CMAKE_DL_LIBS})
    else()
        message(STATUS "libdrm not found: pictures are timed by the screen's rate, not by its refreshes")
    endif()
endif()

# the controls' table (port/include/port/controls.h) and its part of settings.json
target_sources(er_port PRIVATE port/platform/controls_json.c port/platform/play_controls.c)

# the window, keyboard and gamepad on SDL3 (without it: headless only)
find_package(SDL3 CONFIG)
if(SDL3_FOUND)
    target_sources(er_port PRIVATE port/platform/window_sdl.c port/platform/window_facts.c
        port/platform/controls_sdl.c)
    target_link_libraries(er_port PRIVATE SDL3::SDL3)
    include(cmake/ui.cmake) # the player menu (port/ui)
else()
    message(STATUS "SDL3 not found: no window (headless only)")
    target_sources(er_port PRIVATE port/platform/window_none.c port/platform/controls_none.c
        port/ui/ui_none.c)
endif()

# ---- The parts in folders of their own (the list at the top) ----------------------------------------
enable_testing()
# the player's renderer (docs/render/DESIGN.md) and what tells it the game's drawing (port/include/port/native.h)
set(ER_RENDER_TESTS ON CACHE BOOL "Build the renderer's tests")
add_subdirectory(port/render)
add_subdirectory(port/game_render)
target_link_libraries(er_port PUBLIC er_game_render)
target_link_libraries(er_game_render PRIVATE er_port)
foreach(renderer soft parallel)
    if(EXISTS ${CMAKE_SOURCE_DIR}/port/gs/${renderer}/CMakeLists.txt)
        add_subdirectory(port/gs/${renderer})
        string(TOUPPER ${renderer} name)
        target_compile_definitions(er_port PRIVATE ER_HAVE_${name})
        target_link_libraries(er_port PUBLIC er_gs_${renderer})
        message(STATUS "Renderer: ${renderer}")
    endif()
endforeach()
if(EXISTS ${CMAKE_SOURCE_DIR}/port/audio/CMakeLists.txt)
    add_subdirectory(port/audio)
else()
    message(STATUS "STAND-IN: no sound (port/audio is not here)")
    add_library(er_audio STATIC port/standin/sound_none.c)
    target_include_directories(er_audio PRIVATE port/include)
endif()
if(EXISTS ${CMAKE_SOURCE_DIR}/port/data/CMakeLists.txt)
    add_subdirectory(port/data)
else()
    message(STATUS "STAND-IN: the game's data tables are zeros (port/data is not here)")
    add_library(er_data STATIC port/standin/data_none.c)
    target_include_directories(er_data PRIVATE port/include)
endif()
# (they call back into the port, the log and the IOP's memory: CMake repeats the static libraries)
target_link_libraries(er_audio PUBLIC er_port)
target_link_libraries(er_data PUBLIC er_port)
target_link_libraries(er_port PUBLIC er_audio er_data)
# (round the circle once more than CMake's twice: GNU ld takes from each only what is wanted when it comes by)
set_target_properties(er_port PROPERTIES LINK_INTERFACE_MULTIPLICITY 3)

# the movies (port/include/port/movie.h), which the game's code calls
add_subdirectory(port/movie)
target_link_libraries(er_port PUBLIC er_movie)

# ---- The program --------------------------------------------------------------------------------
set(ER_OBJECTS)
if(ER_BUILD_GAME)
    # the game's main is the EE main thread's entry (port/platform/main_host.c runs it)
    set_source_files_properties(${ER_SRC}/src/game/core/main.c PROPERTIES COMPILE_DEFINITIONS "main=er_game_main")
    foreach(target ${ER_GAME_TARGETS} ${ER_SDK_TARGETS})
        list(APPEND ER_OBJECTS $<TARGET_OBJECTS:${target}>)
    endforeach()
else()
    set(ER_OBJECTS port/standin/no_game.c)
endif()
# Save states copy the game's data as one block of the program's image: the objects that hold it are linked between two
# markers, and the linker keeps that order (tools/state_check.py checks it). The game's data is named here as well as in
# er_data, whose copy of these objects then has nothing left to give and is not linked.
add_library(er_state_begin OBJECT port/platform/state_begin.c)
add_library(er_state_end OBJECT port/platform/state_end.c)
add_executable(eternal-ring port/platform/main_host.c $<TARGET_OBJECTS:er_state_begin> ${ER_OBJECTS}
    $<TARGET_OBJECTS:er_data_storage> $<TARGET_OBJECTS:er_state_end>)
# At a fixed address (no ASLR): the same build puts the game's code and data at the same place every run, which save
# states and comparing two runs' memory need.
if(WIN32)
    target_link_options(eternal-ring PRIVATE -Wl,--disable-dynamicbase)
    enable_language(RC)
    set(ER_MANIFEST ${CMAKE_SOURCE_DIR}/packaging/windows/eternal-ring.manifest)
    configure_file(packaging/windows/eternal-ring.rc.in ${CMAKE_BINARY_DIR}/eternal-ring.rc @ONLY)
    target_sources(eternal-ring PRIVATE ${CMAKE_BINARY_DIR}/eternal-ring.rc)
    set_source_files_properties(${CMAKE_BINARY_DIR}/eternal-ring.rc PROPERTIES OBJECT_DEPENDS ${ER_MANIFEST})
else()
    target_link_options(eternal-ring PRIVATE -no-pie)
endif()
target_link_libraries(eternal-ring PRIVATE er_port m)
if(SDL3_FOUND AND WIN32)
    # the SDL3.dll of the MinGW package beside the program, so that it starts without it on the PATH
    add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/SDL3.dll
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL3::SDL3> ${CMAKE_BINARY_DIR}/SDL3.dll
        DEPENDS $<TARGET_FILE:SDL3::SDL3>
        COMMENT "Copying SDL3.dll")
    add_custom_target(er_sdl3_dll ALL DEPENDS ${CMAKE_BINARY_DIR}/SDL3.dll)
    add_dependencies(eternal-ring er_sdl3_dll)
endif()

# ---- Tests ------------------------------------------------------------------------------------------
if(WIN32)
    set(ER_CLOCK_LIBS winmm) # (what port/platform/host_time.c needs)
endif()
# er_test(NAME SOURCES... [LIBS ...] [ARGS ...]): tests/NAME_test.c with the sources it checks
function(er_test name)
    cmake_parse_arguments(T "" "" "LIBS;ARGS" ${ARGN})
    add_executable(${name}_test ${CMAKE_SOURCE_DIR}/tests/${name}_test.c ${T_UNPARSED_ARGUMENTS})
    target_include_directories(${name}_test PRIVATE ${CMAKE_SOURCE_DIR}/port/include)
    target_link_libraries(${name}_test PRIVATE ${T_LIBS})
    add_test(NAME ${name} COMMAND ${name}_test ${T_ARGS})
endfunction()
if(SDL3_FOUND)
    er_test(controls port/platform/controls_sdl.c port/platform/controls_json.c port/platform/play_controls.c
        port/platform/menu_mouse.c LIBS er_cjson SDL3::SDL3 m)
    er_test(window port/platform/window_sdl.c port/platform/controls_sdl.c port/platform/play_controls.c
        port/platform/play_input.c port/platform/mouse_hand.c port/platform/host_time.c port/platform/input.c port/platform/window_size.c port/platform/fps.c
        port/platform/menu_mouse.c LIBS SDL3::SDL3 er_cjson ${ER_CLOCK_LIBS} m)
    set_tests_properties(window PROPERTIES ENVIRONMENT "SDL_VIDEO_DRIVER=dummy;SDL_VIDEODRIVER=dummy")
endif()
er_test(window_size port/platform/window_size.c LIBS er_cjson)
er_test(card_import port/platform/card_import.c port/platform/file_replace.c ARGS ${CMAKE_BINARY_DIR}/card_import_test_files)
er_test(copies port/platform/copies.c port/platform/data_dir.c port/platform/file_replace.c
    ARGS ${CMAKE_BINARY_DIR}/copies_test_files)
er_test(data_dir port/platform/data_dir.c)
er_test(dev_options port/dev/dev_options.c)
er_test(disc_check port/platform/disc_check.c port/platform/disc_image.c port/platform/iso9660.c LIBS er_chdr
    ARGS ${CMAKE_BINARY_DIR}/disc_check_test.iso)
er_test(disc port/platform/disc.c port/platform/disc_image.c port/platform/iso9660.c LIBS er_chdr
    ARGS ${CMAKE_BINARY_DIR}/disc_test.iso)
er_test(ee_address LIBS er_port)
er_test(file_replace port/platform/file_replace.c)
er_test(fps port/platform/fps.c)
er_test(hud port/platform/hud.c)
er_test(input port/platform/input.c)
er_test(libc_ps2 LIBS er_port m)
er_test(log_ring port/platform/log_ring.c)
# the log's files and what is taken out of them, and a crash that starts its page (port/report, port/platform/crash.c)
foreach(name report crash)
    add_executable(${name}_test tests/${name}_test.cpp port/report/log_file.cpp port/report/redact.cpp
        port/platform/file_replace.c port/platform/crash.c port/platform/crash_exception.cpp port/platform/crash_note.c)
    target_include_directories(${name}_test PRIVATE port/include port/report)
    target_compile_options(${name}_test PRIVATE -Wall -Wextra -Wshadow)
    set_target_properties(${name}_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
    target_link_libraries(${name}_test PRIVATE Threads::Threads)
    add_test(NAME ${name} COMMAND ${name}_test ${CMAKE_BINARY_DIR}/${name}_test_files)
endforeach()
target_sources(crash_test PRIVATE port/platform/fiber.c)
# the problem report's link, zip and files
add_executable(problem_report_test tests/problem_report_test.cpp port/report/redact.cpp port/report/report_bundle.cpp
    port/report/report_link.cpp port/report/zip_archive.cpp)
target_include_directories(problem_report_test PRIVATE port/report)
target_include_directories(problem_report_test SYSTEM PRIVATE third_party/libchdr)
target_compile_options(problem_report_test PRIVATE -Wall -Wextra -Wshadow)
set_target_properties(problem_report_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_link_libraries(problem_report_test PRIVATE er_chdr m)
add_test(NAME problem_report COMMAND problem_report_test ${CMAKE_BINARY_DIR}/problem_report_test_files)
er_test(mc_path port/sdk/mc_path.c)
er_test(memcard port/sdk/libmc.c port/sdk/mc_fault.c port/sdk/mc_path.c port/platform/file_replace.c
    ARGS ${CMAKE_BINARY_DIR}/memcard_test.cards)
target_include_directories(memcard_test PRIVATE ${ER_SRC}/include)
er_test(movie LIBS er_movie_stream)
er_test(movie_player port/movie/movie_gs.c port/movie/movie_player.c port/movie/movie_sound.c LIBS er_movie_stream)
er_test(pacing port/platform/pacing.c LIBS m)
er_test(cheats port/platform/cheats.c)
er_test(game_speed port/platform/game_speed.c)
er_test(play_input port/platform/play_input.c port/platform/mouse_hand.c port/platform/host_time.c
    LIBS ${ER_CLOCK_LIBS} m)
er_test(png port/platform/png.c ARGS ${CMAKE_BINARY_DIR}/png_test.png)
er_test(profile LIBS er_profile)
er_test(quick_history port/platform/quick_history_rules.c)
er_test(quick_info port/platform/quick_info.c)
er_test(refresh_clock port/platform/refresh_clock.c LIBS m)
er_test(menu_mouse port/platform/menu_mouse.c)
er_test(settings port/platform/settings.c port/platform/settings_table.c port/platform/data_dir.c
    port/platform/file_replace.c LIBS er_cjson ARGS ${CMAKE_BINARY_DIR}/settings_test_files)
er_test(state_file port/platform/state_file.c port/platform/lz4_block.c port/platform/file_replace.c
    ARGS ${CMAKE_BINARY_DIR}/state_file_test.erstate)
# the game's data lies between save states' markers in the linked program (tools/state_check.py)
find_package(Python3 COMPONENTS Interpreter)
if(ER_BUILD_GAME AND Python3_FOUND AND CMAKE_NM)
    file(GENERATE OUTPUT ${CMAKE_BINARY_DIR}/state_objects.txt
        CONTENT "$<JOIN:${ER_OBJECTS};$<TARGET_OBJECTS:er_data_storage>,\n>\n")
    add_test(NAME state_check COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/state_check.py --nm ${CMAKE_NM}
        --exe $<TARGET_FILE:eternal-ring> --objects ${CMAKE_BINARY_DIR}/state_objects.txt)
endif()
# the player menu's parts (port/ui): tests/ui_NAME_test.cpp
function(er_ui_test name)
    cmake_parse_arguments(T "" "" "LIBS" ${ARGN})
    add_executable(ui_${name}_test ${CMAKE_SOURCE_DIR}/tests/ui_${name}_test.cpp ${T_UNPARSED_ARGUMENTS})
    target_include_directories(ui_${name}_test PRIVATE port/ui port/render port/include)
    target_link_libraries(ui_${name}_test PRIVATE ${T_LIBS})
    set_target_properties(ui_${name}_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
    target_compile_options(ui_${name}_test PRIVATE -Wall -Wextra -Wshadow)
    add_test(NAME ui_${name} COMMAND ui_${name}_test)
endfunction()
er_ui_test(menu port/ui/menu_model.cpp)
er_ui_test(rows port/ui/menu_model.cpp port/ui/setting_row.cpp port/ui/rows_rml.cpp port/platform/controls_none.c
    port/platform/play_controls.c)
if(SDL3_FOUND) # (SDL's controller types and labels)
    er_ui_test(pad_glyphs port/ui/pad_glyphs.cpp LIBS SDL3::SDL3)
    er_ui_test(menu_hint port/ui/menu_hint.cpp port/ui/pad_glyphs.cpp LIBS SDL3::SDL3)
    er_ui_test(key_glyphs LIBS er_ui_pictures)
    er_ui_test(disc_page LIBS er_port SDL3::SDL3 m) # the first start's page
    er_ui_test(stopped_page LIBS er_port SDL3::SDL3 m) # the page after a crash
    er_ui_test(open LIBS er_port SDL3::SDL3 m) # the whole menu, by SDL's events
endif()
er_test(vblank_list port/platform/vblank_list.c)
er_test(vu0_macro LIBS er_port m)
er_test(vu1 port/platform/vu1.c port/platform/vif1.c LIBS er_profile m)
# the game's own VU1 programs: skipped without a disc, as game_data_disc (port/data)
er_test(vu1_disc port/platform/vu1.c port/platform/vif1.c port/platform/dmac.c port/data/sha1.c
    LIBS er_profile m ARGS ${ER_TEST_DISC})
set_tests_properties(vu1_disc PROPERTIES SKIP_RETURN_CODE 77)
if(ER_BUILD_GAME)
    # the whole game with the test's main: its functions from the decomp's drafts, in a world of the test's own
    add_executable(drafts_test tests/drafts_test.c ${ER_OBJECTS})
    target_compile_options(drafts_test PRIVATE ${ER_GAME_FLAGS}
        -include ${CMAKE_SOURCE_DIR}/port/include/port/game_names.h)
    target_include_directories(drafts_test PRIVATE port/include ${ER_SRC}/include ${ER_SRC}/src/game)
    target_link_options(drafts_test PRIVATE $<IF:$<BOOL:${WIN32}>,-Wl$<COMMA>--disable-dynamicbase,-no-pie>)
    target_link_libraries(drafts_test PRIVATE er_port m)
    add_test(NAME drafts COMMAND drafts_test)
    add_executable(game_sound_test tests/game_sound_test.c ${ER_OBJECTS})
    target_compile_options(game_sound_test PRIVATE ${ER_GAME_FLAGS}
        -include ${CMAKE_SOURCE_DIR}/port/include/port/game_names.h)
    target_include_directories(game_sound_test PRIVATE port/include ${ER_SRC}/include ${ER_SRC}/src/game)
    target_link_options(game_sound_test PRIVATE $<IF:$<BOOL:${WIN32}>,-Wl$<COMMA>--disable-dynamicbase,-no-pie>)
    target_link_libraries(game_sound_test PRIVATE er_port m)
    add_test(NAME game_sound COMMAND game_sound_test)
endif()

# ---- No error boxes on Windows (port/platform/no_error_boxes.c) ---------------------------------------
function(er_no_error_boxes folder)
    get_property(targets DIRECTORY ${folder} PROPERTY BUILDSYSTEM_TARGETS)
    foreach(target ${targets})
        get_target_property(type ${target} TYPE)
        if(type STREQUAL "EXECUTABLE" AND NOT target STREQUAL "eternal-ring")
            target_sources(${target} PRIVATE $<TARGET_OBJECTS:er_no_error_boxes>)
        endif()
    endforeach()
    get_property(folders DIRECTORY ${folder} PROPERTY SUBDIRECTORIES)
    foreach(sub ${folders})
        er_no_error_boxes(${sub})
    endforeach()
endfunction()
if(WIN32)
    add_library(er_no_error_boxes OBJECT port/platform/no_error_boxes.c)
    er_no_error_boxes(${CMAKE_CURRENT_SOURCE_DIR})
endif()
