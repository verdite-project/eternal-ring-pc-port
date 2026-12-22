# The player menu and the notices (port/ui, docs/PLAYER_MENU.md): RmlUi with FreeType, and the menu's files (port/ui/res)
# carried inside the program
include(cmake/rmlui.cmake)
set(ER_UI_RES ${CMAKE_SOURCE_DIR}/port/ui/res)
file(GLOB_RECURSE ER_UI_FILES RELATIVE ${ER_UI_RES} CONFIGURE_DEPENDS ${ER_UI_RES}/*.rml ${ER_UI_RES}/*.rcss
    ${ER_UI_RES}/*.ttf)
list(TRANSFORM ER_UI_FILES PREPEND ${ER_UI_RES}/ OUTPUT_VARIABLE ER_UI_FILE_PATHS)
add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/ui_assets.cpp
    COMMAND ${CMAKE_COMMAND} -DROOT=${ER_UI_RES} "-DFILES=${ER_UI_FILES}" -DOUT=${CMAKE_BINARY_DIR}/ui_assets.cpp
            -P ${CMAKE_SOURCE_DIR}/cmake/ui_assets.cmake
    DEPENDS ${ER_UI_FILE_PATHS} ${CMAKE_SOURCE_DIR}/cmake/ui_assets.cmake
    COMMENT "The menu's files (port/ui/res)" VERBATIM)

# the keyboard's keys and the mouse's buttons as pictures, and the menu's rings
add_library(er_ui_pictures STATIC port/ui/key_pictures.cpp port/ui/key_letters.cpp port/ui/key_glyphs.cpp
    port/ui/ring_pictures.cpp)
target_include_directories(er_ui_pictures PUBLIC port/ui port/render)

add_library(er_ui STATIC port/ui/ui.cpp port/ui/ui_render.cpp port/ui/ui_ties.cpp port/ui/ui_pixels.cpp
    port/ui/ui_sdl.cpp port/ui/page.cpp port/ui/disc_page.cpp port/ui/stopped_page.cpp
    port/ui/player_menu.cpp port/ui/menu_model.cpp port/ui/menu_hint.cpp port/ui/settings_rows.cpp port/ui/card_saves.cpp
    port/ui/setting_row.cpp port/ui/rows_rml.cpp port/ui/pad_glyphs.cpp ${CMAKE_BINARY_DIR}/ui_assets.cpp)
target_include_directories(er_ui PRIVATE port/include)
target_link_libraries(er_ui PRIVATE er_ui_pictures er_rmlui SDL3::SDL3 er_port)
target_link_libraries(er_port PUBLIC er_ui)
foreach(target er_ui er_ui_pictures)
    set_target_properties(${target} PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wshadow)
endforeach()
