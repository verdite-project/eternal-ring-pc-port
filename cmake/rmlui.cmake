# RmlUi (third_party/rmlui, MIT) with its FreeType font engine (third_party/freetype, FTL): the player menu and the
# notices over the game's picture (port/ui). Both are copied into the repository, as libchdr is, so a build needs no
# network. Third-party code: no warnings, optimised in every build type. From Citadel's cmake/rmlui.cmake.
set(ER_FREETYPE ${CMAKE_CURRENT_LIST_DIR}/../third_party/freetype)
add_library(er_freetype STATIC
    ${ER_FREETYPE}/src/base/ftbase.c
    ${ER_FREETYPE}/src/base/ftinit.c
    ${ER_FREETYPE}/src/base/ftsystem.c
    ${ER_FREETYPE}/src/base/ftdebug.c
    ${ER_FREETYPE}/src/base/ftbitmap.c
    ${ER_FREETYPE}/src/base/ftglyph.c
    ${ER_FREETYPE}/src/base/ftmm.c
    ${ER_FREETYPE}/src/base/ftstroke.c
    ${ER_FREETYPE}/src/base/ftsynth.c
    ${ER_FREETYPE}/src/truetype/truetype.c
    ${ER_FREETYPE}/src/sfnt/sfnt.c
    ${ER_FREETYPE}/src/smooth/smooth.c
    ${ER_FREETYPE}/src/autofit/autofit.c
    ${ER_FREETYPE}/src/psnames/psnames.c
    ${ER_FREETYPE}/src/cff/cff.c
    ${ER_FREETYPE}/src/psaux/psaux.c
    ${ER_FREETYPE}/src/pshinter/pshinter.c)
target_include_directories(er_freetype SYSTEM PUBLIC ${ER_FREETYPE}/include PRIVATE ${ER_FREETYPE})
target_compile_definitions(er_freetype PRIVATE FT2_BUILD_LIBRARY
    "FT_CONFIG_MODULES_H=<port/ftmodule.h>" "FT_CONFIG_OPTIONS_H=<port/ftoption.h>")
target_compile_options(er_freetype PRIVATE -w -O2)
set_target_properties(er_freetype PROPERTIES POSITION_INDEPENDENT_CODE ON)

set(ER_RMLUI ${CMAKE_CURRENT_LIST_DIR}/../third_party/rmlui)
file(GLOB_RECURSE ER_RMLUI_SOURCES CONFIGURE_DEPENDS ${ER_RMLUI}/Source/Core/*.cpp)
add_library(er_rmlui STATIC ${ER_RMLUI_SOURCES})
target_include_directories(er_rmlui SYSTEM PUBLIC ${ER_RMLUI}/Include)
target_compile_definitions(er_rmlui PUBLIC RMLUI_STATIC_LIB PRIVATE RMLUI_FONT_ENGINE_FREETYPE "RMLUI_VERSION=\"6.3\"")
target_link_libraries(er_rmlui PRIVATE er_freetype)
target_compile_options(er_rmlui PRIVATE -w -O2)
set_target_properties(er_rmlui PROPERTIES CXX_STANDARD 17 POSITION_INDEPENDENT_CODE ON)
