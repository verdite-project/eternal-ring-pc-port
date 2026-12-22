# The movies: the disc's PSS files decoded and played on the PC (docs/MOVIES.md).
add_library(er_movie_stream STATIC mpeg2.c movie_clock.c movie_picture.c movie_stream.c pss.c)
target_include_directories(er_movie_stream PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(er_movie_stream PRIVATE -Wall -Wextra -Wshadow)
# (a picture has to be made in a small part of its 33 ms: fast in every build but the sanitizers')
if(NOT ER_SANITIZE)
    target_compile_options(er_movie_stream PRIVATE -O3)
endif()

# For developers: a movie of the disc decoded from end to end
add_executable(movie_tool tools/movie_tool.c)
target_compile_options(movie_tool PRIVATE -Wall -Wextra)
target_link_libraries(movie_tool PRIVATE er_movie_stream er_port)
