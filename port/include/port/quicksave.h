/* From Citadel (github.com/verdite-project/citadel, MIT), the Shadow Tower Abyss port, after Holyland's. */
/* Quick saves (docs/QUICK_SAVES.md): the player's progress in the game's own save format, taken anywhere in play and
   loaded as a memory card's save is, so any build of the program reads them. The files, the requests and what the
   player is told are port/platform/quicksave.c; what is done to the game is port/game/quick_game.c. */
#ifndef PORT_QUICKSAVE_H
#define PORT_QUICKSAVE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PORT_QUICK_SLOTS 10
#define PORT_QUICK_PLACE 24

/* What a quick save says about itself: for the menu, the messages and the check after a load */
typedef struct {
    int64_t time; /* when it was written, seconds since 1970 */
    int32_t stage;
    float position[3];
    float rotation[2]; /* up and down, then the heading, in radians */
    int32_t level, hp, hp_max, mp, mp_max;
    uint32_t clock;               /* the game's clock: frames of play since the beginning */
    char place[PORT_QUICK_PLACE]; /* the stage's name as the game writes it */
} PortQuickInfo;

/* Asks for a quick save to `slot`, or a load from it. It is done at the next moment the game can, within a second;
   else the player is told why not. */
void port_quick_request_save(int slot);
void port_quick_request_load(int slot);
/* The same from a file (the history's); path is copied. */
void port_quick_request_load_file(const char *path);

/* A quick save to a file, for a problem report: not in the history, and the player is told nothing. _waits: 1 until it is
   done; then _refused says why there is none ("a menu is open"), or NULL when the file is written. */
void port_quick_request_save_file(const char *path);
int port_quick_file_waits(void);
const char *port_quick_file_refused(void);
#define PORT_QUICK_ONLY_IN_PLAY "only in play"

/* 1 and what the slot, or the file, holds; 0 when it is empty or not a quick save */
int port_quick_info(int slot, PortQuickInfo *info);
int port_quick_file_info(const char *path, PortQuickInfo *info);

/* ---- The port's side --------------------------------------------------------------------------------------------- */

/* --quick-save-at VBLANK[:SLOT],... and --quick-load [VBLANK:]SLOT|FILE,...: 0 when one is not understood. These wait
   until the game can, however long. */
int port_quick_options(const char *save_at, const char *load);
/* Each vblank: takes up the command line's requests, and drops those the game has not taken in time. */
void port_quick_vblank(void);

/* ---- The game's side (port/game/quick_game.c, on the game's thread) ------------------------------------------------ */

typedef enum { PORT_QUICK_NONE, PORT_QUICK_SAVE, PORT_QUICK_LOAD } PortQuickKind;

/* What is asked for now */
PortQuickKind port_quick_wanted(void);
/* The game cannot do it now: the player is told why, and the request is gone (the command line's waits). */
void port_quick_refuse(const char *why);
/* The game cannot at this moment, but may in a few frames: refused with this only when it stays so. */
void port_quick_wait(const char *why);
/* Writes the save image as what was asked for: 1 when written. The player is told either way. */
int port_quick_write(const uint8_t *image, size_t size, const PortQuickInfo *info);
/* Reads what was asked for into `image`, which must be its size exactly: 1, or 0 and the player is told why */
int port_quick_read(uint8_t *image, size_t size);
/* The first frame of play after a load: where the player is, checked against the file */
void port_quick_placed(const PortQuickInfo *now);

#ifdef __cplusplus
}
#endif

#endif
