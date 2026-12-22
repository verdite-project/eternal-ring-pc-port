# The movies: the disc's PSS files decoded and played on the PC (docs/MOVIES.md). er_movie_stream is the files alone;
# er_movie is the player the game calls (port/include/port/movie.h).
add_library(er_movie_stream STATIC mpeg2.c movie_clock.c movie_picture.c movie_stream.c pss.c)
target_include_directories(er_movie_stream PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(er_movie_stream PRIVATE -Wall -Wextra -Wshadow)
# (a picture has to be made in a small part of its 33 ms: fast in every build but the sanitizers')
if(NOT ER_SANITIZE)
    target_compile_options(er_movie_stream PRIVATE -O3)
endif()

add_library(er_movie STATIC movie_gs.c movie_player.c movie_sound.c)
target_include_directories(er_movie PUBLIC ${CMAKE_SOURCE_DIR}/port/include)
target_compile_options(er_movie PRIVATE -Wall -Wextra -Wshadow)
target_link_libraries(er_movie PRIVATE er_movie_stream er_port)

# For developers: a movie of the disc decoded from end to end
add_executable(movie_tool tools/movie_tool.c)
target_compile_options(movie_tool PRIVATE -Wall -Wextra)
target_link_libraries(movie_tool PRIVATE er_movie_stream er_port)
