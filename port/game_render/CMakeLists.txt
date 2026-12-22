# What the game draws, said to the native renderer (port/render) instead of to the GS.
add_library(er_game_render STATIC movie.c native.c)
target_include_directories(er_game_render PUBLIC ${CMAKE_SOURCE_DIR}/port/include)
target_compile_options(er_game_render PRIVATE -Wall -Wextra -Wshadow)
target_link_libraries(er_game_render PUBLIC er_render)
