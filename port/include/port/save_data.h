/* Checks on the game's save data (port/game/save_data.c), for the game's save code (patches/game/save.patch). The image
   is what a memory card save holds, and the port's quick saves too (port/game/quick_game.c). */
#ifndef PORT_SAVE_DATA_H
#define PORT_SAVE_DATA_H

#ifdef __cplusplus
extern "C" {
#endif

/* The image's size: the file /BISLUS-20015NN/BISLUS-20015NN on the card, byte for byte as the PS2 game's, with a
   checksum of ours in bytes the game leaves zero */
#define PORT_SAVE_BYTES 0xE800

/* Writes the checksum into a full image */
void port_save_seal(void *image);
/* 0 when the image cannot be a save: its checksum is wrong, or it names a stage that there is none of. An image without
   a checksum (made on a PS2) passes if the rest is well. */
int port_save_intact(const void *image);
/* Whether a slot's title, `bytes` bytes of icon.sys read, gives a number, a level and a place that the list can show */
int port_save_title_good(const char *title, int bytes);
/* Both, for a save from outside: its image and its whole icon.sys (port/include/port/card_import.h) */
int port_save_whole(const void *image, const void *icon_sys);
/* The name of the place whose number is in a title */
const char *port_save_place(int area);

#ifdef __cplusplus
}
#endif

#endif
