/* The movies (PSS files: MPEG-2 video and ADPCM sound). The game's player (gfx/movie_*.c, save/save_ops6.c, 7, 8) drives
   the IPU and the IOP's sound with threads of its own; CMakeLists.txt leaves it out. This stands in for its one entry
   until a host player takes its place: every movie ends at once. */
#include "port/host.h"
#include "port/platform.h"

/* From the game's game/save.h: `buffer` is `size` bytes of work memory (an EE address), `allow_skip` lets a button end
   the movie. The result is not read. */
int Movie_PlayFile(const signed char *name, EEWord buffer, uint32_t size, int allow_skip);

int Movie_PlayFile(const signed char *name, EEWord buffer, uint32_t size, int allow_skip) {
    (void)buffer;
    (void)size;
    (void)allow_skip;
    port_log("movie %s: skipped (no movie player yet)", (const char *)name);
    return 0;
}
