/* Card import (port/platform/card_import.c): Eternal Ring's saves from a PS2 emulator's memory card, as PCSX2 and
   RetroArch keep one, brought onto one of the port's cards (docs/SAVES.md). After Holyland's
   (github.com/verdite-project/holyland, MIT; first written by Solaire).

   A card is an image (Mcd001.ps2: 8 MB or more, with or without the 16 ECC bytes after each page) or a PCSX2 folder card
   (a folder Mcd001.ps2/ with the card's files as plain files). The game's saves on it are the folders BISLUS-2001500 to
   BISLUS-2001507, whose files are what the port's cards hold too: nothing is converted, but the number in the title.

   The card is only read. An import never replaces a save: it goes to the first of the port's eight that is free. Plain C
   on the C library: a card is a file from outside the program, and every number read from it is checked before it is used. */
#ifndef PORT_CARD_IMPORT_H
#define PORT_CARD_IMPORT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PORT_CARD_OK,         /* read: the game's saves on it are in PortCardSaves (perhaps none) */
    PORT_CARD_UNREADABLE, /* the file or folder cannot be read */
    PORT_CARD_NOT_CARD,   /* not a PS2 memory card, or one that was never formatted */
    PORT_CARD_DAMAGED     /* a card, whose list of saves cannot be read */
} PortCardResult;

#define PORT_CARD_SAVES 8            /* the lines of the game's list */
#define PORT_CARD_DATA_BYTES 0xE800  /* PORT_SAVE_BYTES */
#define PORT_CARD_TITLE_MOST 1024    /* icon.sys: 976 bytes as this game writes it, 964 as most do */
#define PORT_CARD_OTHERS 12          /* saves that are not this game's, by name */
#define PORT_CARD_NAME_BYTES 96

typedef struct {
    int number;     /* its line on that card, 0 to 7 */
    int whole;      /* 0: a file of it is missing, cut short or no save's */
    int level, area; /* of its title: the level, and the place's number (area_names) */
    uint8_t title[PORT_CARD_TITLE_MOST]; /* icon.sys, zeros after it */
    uint32_t title_bytes;
    uint8_t *icon;  /* ETERNAL.ICO, for the PS2's browser; NULL: none, which the game does not mind */
    uint32_t icon_bytes;
    uint8_t data[PORT_CARD_DATA_BYTES];
} PortCardSave;

typedef struct {
    int count;
    PortCardSave saves[PORT_CARD_SAVES];
    int others;                                          /* all of them */
    char other_names[PORT_CARD_OTHERS][PORT_CARD_NAME_BYTES]; /* the first: "Title (BESLES-12345)", or only the folder */
} PortCardSaves;

/* Whether the data and the icon.sys are a save that the game can load (port_save_whole, port/include/port/save_data.h) */
typedef int (*PortCardCheck)(const void *data, const void *icon_sys);

/* Reads the card at `path`, a file or a folder. port_card_free afterwards, whatever the answer. */
PortCardResult port_card_read(const char *path, PortCardCheck check, PortCardSaves *saves);
/* The same of an image in memory */
PortCardResult port_card_read_image(const uint8_t *image, size_t size, PortCardCheck check, PortCardSaves *saves);
void port_card_free(PortCardSaves *saves);
/* What an answer but PORT_CARD_OK means, for the player */
const char *port_card_problem(PortCardResult result);

/* In the card folder `card` (port_card_folder, port/include/port/mc_path.h): the line that already holds this save's data, or
   -1; the first free line, or -1. */
int port_card_held_in(const char *card, const PortCardSave *save);
int port_card_free_line(const char *card);
/* Writes the save there: the line, or -1 when none is free or it cannot be written. All of it or nothing. */
int port_card_import(const char *card, const PortCardSave *save);

#ifdef __cplusplus
}
#endif

#endif
