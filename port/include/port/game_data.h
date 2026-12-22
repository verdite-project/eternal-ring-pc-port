/* The game's data that no C file of the decomp defines: tables, texts, VU1's programs, work memory (the C's
   `extern D_<address>` and the named ones like it). port/data/ gives it storage and fills it from the program on the
   player's own disc; the repository holds none of its values. docs/GAME_DATA_SYMBOLS.md says how. */
#ifndef PORT_GAME_DATA_H
#define PORT_GAME_DATA_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Reads whole sectors (2048 bytes) of the disc; 0 when it cannot. */
typedef int (*PortDataRead)(void *disc, uint32_t lsn, uint32_t sectors, void *buffer);

/* Fills the game's data from SLUS_200.15 on the disc. Call it once the disc is open and before any of the game's code
   runs; calling it again puts everything back as at the start. Returns 1, or 0 when the disc is not the US retail one
   or cannot be read: port_data_error() then has the words for the player. */
int port_data_init(PortDataRead read, void *disc);
const char *port_data_error(void);

/* How many pointers the last port_data_init filled in, by what they point at. (An unresolved one makes it fail.) */
typedef struct {
    uint32_t null, functions, data, scratchpad;
} PortDataPointers;
PortDataPointers port_data_pointers(void);

/* ---- PS2 addresses and offsets in the game's own data ------------------------------------------------------------
   The event scripts name variables by a table and a byte offset, and the offset is the PS2's: past a pointer, the PC's
   struct has the field somewhere else. These turn it into the PC's address.

   `size` is how many bytes will be read or written there. All of them must be in fields that lie together on the PC
   too. Padding, a pointer (it is not 4 bytes here) and anything outside the data give NULL, and a line in the log says
   which; what to do about it is the caller's choice. */

/* A struct type of the game that has pointers in it */
typedef struct PortRecord PortRecord;
extern const PortRecord port_record_ModelInstance;
extern const PortRecord port_record_ActorCtrl;
extern const PortRecord port_record_PlayerRenderWork;

/* The place `ps2_offset` bytes into the array of `count` records at `base`. count 0: length not known, not checked. */
void *port_record_address(const PortRecord *record, void *base, uint32_t count, int32_t ps2_offset, uint32_t size);

/* The place of a PS2 address of the game's data (0x001F0380 to 0x01B7BAA0) */
void *port_data_address(uint32_t ps2_address, uint32_t size);

/* The place `ps2_offset` bytes past `table`, one of the game's script_var_tables: a place in the game's data (the offset
   may lead into the symbols after it, as on the PS2) or one of the stage's arrays of ModelInstance. */
void *port_script_variable(void *table, int32_t ps2_offset, uint32_t size);

/* How many times these gave NULL (only the first few are logged) */
uint32_t port_data_bad_places(void);

#ifdef __cplusplus
}
#endif

#endif
