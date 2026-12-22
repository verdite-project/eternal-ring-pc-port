/* The game's own data that no C file of the decomp defines (tables, texts, VU1's programs, zeroed work memory: the
   decomp's D_<address> symbols and the named ones like them). port/data gives them storage and fills them from the
   program file on the player's disc; without it port/standin gives them zeroed storage. */
#ifndef PORT_GAME_DATA_H
#define PORT_GAME_DATA_H

#include <stdint.h>

/* Reads whole sectors of the disc; 0 when it cannot. */
typedef int (*PortDataRead)(void *disc, uint32_t lsn, uint32_t sectors, void *buffer);

/* Fills the data. Called once, after the disc is open and before anything of the game runs. 0 when it cannot (no
   program on the disc, or not the one the port was made for): port_data_error says why. */
int port_data_init(PortDataRead read, void *disc);
const char *port_data_error(void);

#endif
