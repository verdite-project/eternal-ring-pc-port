# The game's data symbols and what fills them from the disc (docs/GAME_DATA_SYMBOLS.md).
enable_language(ASM)

# generated/ is tools/game_data.py's. records.c has the game's structs, so it is compiled as the game's code is.
# (-w: the game's headers declare a few C library functions their own way)
set(ER_DATA_GENERATED
    ${CMAKE_CURRENT_SOURCE_DIR}/generated/image.S
    ${CMAKE_CURRENT_SOURCE_DIR}/generated/records.c
    ${CMAKE_CURRENT_SOURCE_DIR}/generated/tables.c)
add_library(er_data_storage OBJECT ${ER_DATA_GENERATED})
target_compile_options(er_data_storage PRIVATE
    $<$<COMPILE_LANGUAGE:C>:${ER_GAME_FLAGS}>
    $<$<COMPILE_LANGUAGE:C>:-w>
    "$<$<COMPILE_LANGUAGE:C>:SHELL:-include ${CMAKE_SOURCE_DIR}/port/include/port/game_names.h>")
target_include_directories(er_data_storage PRIVATE ${CMAKE_SOURCE_DIR}/port/include ${ER_SRC}/include
    ${ER_SRC}/src/game)

add_library(er_data STATIC game_data.c sha1.c $<TARGET_OBJECTS:er_data_storage>)
target_include_directories(er_data PRIVATE ${CMAKE_SOURCE_DIR}/port/include)
target_compile_options(er_data PRIVATE $<$<COMPILE_LANGUAGE:C>:-Wall -Wextra -Wshadow>)
if(NOT ER_BUILD_GAME)
    target_sources(er_data PRIVATE no_game_functions.c)
endif()

# The loader against small tables and a program made up for the test
add_executable(game_data_test ${CMAKE_SOURCE_DIR}/tests/game_data_test.c game_data.c sha1.c)
target_include_directories(game_data_test PRIVATE ${CMAKE_SOURCE_DIR}/port/include ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(game_data_test PRIVATE -Wall -Wextra)
add_test(NAME game_data COMMAND game_data_test)

# The game's own tables against the program on a disc: skipped without one (-DER_TEST_DISC=, or ER_TEST_DISC in the
# environment)
set(ER_TEST_DISC "" CACHE FILEPATH "A disc image (.iso) for the tests that need the game's disc")
add_executable(game_data_disc_test ${CMAKE_SOURCE_DIR}/tests/game_data_disc_test.c game_data.c sha1.c
    no_game_functions.c $<TARGET_OBJECTS:er_data_storage>)
target_compile_options(game_data_disc_test PRIVATE ${ER_GAME_FLAGS})
target_include_directories(game_data_disc_test PRIVATE ${CMAKE_SOURCE_DIR}/port/include ${CMAKE_CURRENT_SOURCE_DIR}
    ${ER_SRC}/include ${ER_SRC}/src/game)
add_test(NAME game_data_disc COMMAND game_data_disc_test ${ER_TEST_DISC})
set_tests_properties(game_data_disc PROPERTIES SKIP_RETURN_CODE 77)
