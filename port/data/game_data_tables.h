/* The tables behind the game's data: which PS2 address is which storage on the PC, and what is in it. The port's are
   written by tools/game_data.py (port/data/generated/); tests/data/ has small ones of its own. */
#ifndef PORT_DATA_GAME_DATA_TABLES_H
#define PORT_DATA_GAME_DATA_TABLES_H

#include <stddef.h>
#include <stdint.h>

#include "port/game_data.h"

typedef struct {
    uint32_t ps2_offset;
    uint32_t host_offset;
    uint32_t size;     /* on the PS2 */
    uint32_t pointers; /* 1: the field is a pointer or an array of them, 4 bytes each on the PS2 */
} PortField;

/* A struct type that holds pointers. The fields are in the order of their offsets; padding is not listed. */
struct PortRecord {
    const char *name;
    uint32_t ps2_size;
    uint32_t host_size;
    const PortField *fields;
    size_t field_count;
};

typedef enum {
    PORT_REGION_BYTES,    /* the PS2's bytes, elsewhere than in the image */
    PORT_REGION_POINTERS, /* pointers only, each 4 bytes on the PS2 */
    PORT_REGION_RECORDS,  /* an array of records */
} PortRegionKind;

typedef struct {
    uint32_t address; /* on the PS2 */
    uint32_t size;    /* on the PS2 */
    PortRegionKind kind;
    void *host;
    const PortRecord *record; /* PORT_REGION_RECORDS */
    const char *name;
} PortRegion;

typedef struct {
    uint32_t address;
    void (*function)(void);
} PortFunction;

/* A variable the game's C defines itself */
typedef struct {
    uint32_t address;
    uint32_t size;
    const char *name;
} PortOwned;

/* Each table is sorted by address and nothing in it overlaps. */
typedef struct {
    unsigned char *image; /* PS2 memory from image_address on, byte for byte, but for the regions */
    uint32_t image_address;
    uint32_t image_size;
    const PortRegion *regions;
    size_t region_count;
    const PortFunction *functions;
    size_t function_count;
    const PortOwned *owned;
    size_t owned_count;
} PortDataTables;

/* the game's */
extern const PortDataTables port_game_data_tables;

/* Fills the storage `tables` describes from a PS2 program (an ELF file's bytes, not kept). 1, or 0 with the reason in
   port_data_error(). The tables stay in use for the functions of port/game_data.h. */
int port_data_load_program(const PortDataTables *tables, const void *elf, size_t size);

/* The bytes of `size` at a PS2 address as the program file has them; NULL when it has not all of them. */
const void *port_data_program_bytes(const void *elf, size_t elf_size, uint32_t address, uint32_t size);

#endif
