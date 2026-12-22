# The native renderer (docs/render/DESIGN.md). Builds alone, with its tests, or as part of the port:
#   cmake -S port/render -B build/render -G Ninja && cmake --build build/render && ctest --test-dir build/render
cmake_minimum_required(VERSION 3.20)
project(er_render C CXX)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(ER_RENDER_ALONE ON)
    if(NOT CMAKE_BUILD_TYPE)
        set(CMAKE_BUILD_TYPE RelWithDebInfo)
    endif()
    enable_testing()
endif()
option(ER_RENDER_WINDOW "Draw to an SDL3 window, if SDL3 is there" ON)
option(ER_RENDER_TESTS "Build the renderer's tests" ${ER_RENDER_ALONE})

find_program(ER_GLSLANG NAMES glslangValidator glslang)
if(NOT ER_GLSLANG)
    message(FATAL_ERROR "the renderer's shaders need glslangValidator (Fedora: glslang; Ubuntu: glslang-tools; Windows: "
                        "the Vulkan SDK), or pass -DER_GLSLANG=PATH")
endif()

set(shader_dir ${CMAKE_CURRENT_SOURCE_DIR}/shaders)
set(header_dir ${CMAKE_CURRENT_BINARY_DIR}/shaders)
file(MAKE_DIRECTORY ${header_dir})
function(er_render_shader file name strict)
    add_custom_command(
        OUTPUT ${header_dir}/${name}.h
        COMMAND ${ER_GLSLANG} -V --target-env vulkan1.3 -DSTRICT=${strict} --vn ${name} -o ${header_dir}/${name}.h
                ${shader_dir}/${file}
        DEPENDS ${shader_dir}/${file} ${ARGN}
        VERBATIM)
    set(shader_headers ${shader_headers} ${header_dir}/${name}.h PARENT_SCOPE)
endfunction()
er_render_shader(mesh.vert mesh_vert 0 ${shader_dir}/scene.glsl)
er_render_shader(mesh.vert mesh_vert_strict 1 ${shader_dir}/scene.glsl)
er_render_shader(flat.vert flat_vert 0 ${shader_dir}/scene.glsl)
er_render_shader(draw.frag draw_frag 0 ${shader_dir}/scene.glsl)
er_render_shader(draw.frag draw_frag_strict 1 ${shader_dir}/scene.glsl)
er_render_shader(ui.vert ui_vert 0)
er_render_shader(ui.frag ui_frag 0)
er_render_shader(fullscreen.vert fullscreen_vert 0)
foreach(name scanlines crt crt_curved hyllian hyllian_lines retro sharpen)
    er_render_shader(screen_${name}.frag screen_${name}_frag 0 ${shader_dir}/screen.glsl ${shader_dir}/crt_lottes.glsl
                     ${shader_dir}/hyllian.glsl)
endforeach()

add_library(er_render STATIC renderer.cpp between.cpp frame_clock.cpp layers.cpp gpu.cpp texmem.cpp ui.cpp window.cpp flat_pipeline.cpp screen.cpp third_party/volk/volk.c
                             ${shader_headers})
target_include_directories(er_render PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} PRIVATE ${header_dir})
target_include_directories(er_render SYSTEM PUBLIC third_party/volk third_party/vulkan-headers/include)
target_compile_features(er_render PUBLIC cxx_std_17)
target_compile_options(er_render PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra>)
target_link_libraries(er_render PRIVATE ${CMAKE_DL_LIBS})
if(ER_RENDER_WINDOW)
    if(NOT TARGET SDL3::SDL3)
        find_package(SDL3 CONFIG QUIET)
    endif()
    if(NOT TARGET SDL3::SDL3)
        message(STATUS "SDL3 not found: the renderer draws headless only")
    endif()
endif()
if(ER_RENDER_WINDOW AND TARGET SDL3::SDL3)
    target_compile_definitions(er_render PRIVATE RENDER_SDL)
    target_link_libraries(er_render PRIVATE SDL3::SDL3)
endif()

if(ER_RENDER_TESTS)
    add_executable(er_render_test tests/render_test.cpp)
    target_link_libraries(er_render_test PRIVATE er_render)
    if(ER_RENDER_WINDOW AND TARGET SDL3::SDL3)
        target_compile_definitions(er_render_test PRIVATE RENDER_SDL)
        target_link_libraries(er_render_test PRIVATE SDL3::SDL3)
        if(WIN32 AND ER_RENDER_ALONE) # (the port copies it for all its programs)
            add_custom_command(TARGET er_render_test POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:SDL3::SDL3> $<TARGET_FILE_DIR:er_render_test>)
        endif()
    endif()
    # Split so that they run side by side; the GPU ones say "skipped" (77) where there is no Vulkan 1.3.
    foreach(group memory between view clock threads meshes blends cut_outs flat frames layers movie menu screen window)
        add_test(NAME render_${group} COMMAND er_render_test ${group})
        set_tests_properties(render_${group} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 300)
    endforeach()
    set_tests_properties(render_memory render_between render_view render_clock PROPERTIES TIMEOUT 60) # (no GPU: a second or so)
endif()
