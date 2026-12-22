/* Fills the game's data (port/include/port/game_data.h) from the PS2 program on the disc.

   Most of it is copied as it is, into one block that keeps the PS2's distances: image_address on is image[0] on. What
   holds pointers has storage of its own, twice as wide for a table of pointers, or the PC's layout of the struct; the
   tables (game_data_tables.h) say which. A pointer in the program is a PS2 address: it becomes the PC address of the
   same function or the same byte of data. One that leads nowhere stops the load.

   With AddressSanitizer, the places in the block that have storage elsewhere are poisoned: code that reaches one of
   them (by running off the end of the symbol before it, say) is reported and does not read stale bytes. */
#include "game_data_tables.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/host.h"
#include "port/platform.h"
#include "port/sanitize.h"
#include "sha1.h"

#if PORT_ASAN
#define POISON(start, size) ASAN_POISON_MEMORY_REGION(start, size)
#else
#define POISON(start, size) ((void)(start), (void)(size))
#endif

#define SECTOR_SIZE 2048
#define PROGRAM_NAME "SLUS_200.15"
#define PROGRAM_SIZE 2485924u
static const char program_sha1[] = "6087a8cadb7538a849a4f5760502a39daa6a12af";

#define SHOWN_BAD_PLACES 16

static const PortDataTables *data; /* what was loaded last */
static PortDataPointers pointers;
static uint32_t bad_places;
static char error_text[256];

static int fail(const char *format, ...) __attribute__((format(printf, 1, 2)));
static int fail(const char *format, ...) {
    va_list args;

    va_start(args, format);
    vsnprintf(error_text, sizeof(error_text), format, args);
    va_end(args);
    return 0;
}

const char *port_data_error(void) {
    return error_text;
}

PortDataPointers port_data_pointers(void) {
    return pointers;
}

uint32_t port_data_bad_places(void) {
    return bad_places;
}

static uint32_t word_at(const void *bytes) {
    const unsigned char *b = bytes;

    return b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

/* ---- PS2 addresses ---------------------------------------------------------------------------------------------- */

/* The place `offset` bytes into one record, with `size` bytes in reach; size 0 asks for the place alone, which may be a
   pointer. NULL when there is none. */
static void *place_in_record(const PortRecord *record, unsigned char *base, uint32_t offset, uint32_t size) {
    const PortField *fields = record->fields;
    size_t low = 0;
    size_t high = record->field_count;
    const PortField *field;
    uint32_t end;

    if (offset == 0 && size == 0) {
        return base; /* the record itself: its first field may have moved (docs/MEMORY_LAYOUT.md) */
    }
    while (low < high) { /* the first field that starts past the offset */
        size_t middle = low + (high - low) / 2;

        if (fields[middle].ps2_offset <= offset) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    if (low == 0) {
        return NULL;
    }
    field = &fields[low - 1];
    if (offset - field->ps2_offset >= field->size) {
        return NULL; /* padding */
    }
    if (field->pointers) {
        uint32_t into = offset - field->ps2_offset;

        return size == 0 && into % 4 == 0 ? base + field->host_offset + into / 4 * sizeof(void *) : NULL;
    }
    /* the rest of the bytes may be in the fields after it, when nothing on the PC comes between */
    for (end = field->ps2_offset + field->size; offset + size > end; end = field->ps2_offset + field->size) {
        const PortField *next = field + 1;

        if (next == fields + record->field_count || next->pointers || next->ps2_offset != end ||
            next->host_offset != field->host_offset + field->size) {
            return NULL;
        }
        field = next;
    }
    field = &fields[low - 1];
    return base + field->host_offset + (offset - field->ps2_offset);
}

/* The last region that starts at or before the address, or NULL */
static const PortRegion *region_before(const PortDataTables *tables, uint32_t address) {
    size_t low = 0;
    size_t high = tables->region_count;

    while (low < high) {
        size_t middle = low + (high - low) / 2;

        if (tables->regions[middle].address <= address) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    return low > 0 ? &tables->regions[low - 1] : NULL;
}

/* The PC's address for a PS2 address of data, as in place_in_record */
static void *place(const PortDataTables *tables, uint32_t address, uint32_t size) {
    const PortRegion *region = region_before(tables, address);
    uint32_t into = address - tables->image_address;
    size_t i;

    if (region != NULL && address - region->address < region->size) {
        into = address - region->address;
        if (size > region->size - into) {
            return NULL;
        }
        switch (region->kind) {
        case PORT_REGION_BYTES:
            return (unsigned char *)region->host + into;
        case PORT_REGION_POINTERS:
            return size == 0 && into % 4 == 0 ? (unsigned char *)region->host + into / 4 * sizeof(void *) : NULL;
        case PORT_REGION_RECORDS:
            return place_in_record(region->record,
                                   (unsigned char *)region->host + into / region->record->ps2_size * region->record->host_size,
                                   into % region->record->ps2_size, size);
        }
        return NULL;
    }
    if (address < tables->image_address || into >= tables->image_size || size > tables->image_size - into) {
        return NULL;
    }
    /* reaching from the block into something kept elsewhere */
    region = region == NULL ? tables->regions : region + 1;
    if (region < tables->regions + tables->region_count && address + size > region->address) {
        return NULL;
    }
    for (i = 0; i < tables->owned_count; i++) {
        const PortOwned *owned = &tables->owned[i];

        if (address < owned->address + owned->size && address + (size ? size : 1) > owned->address) {
            return NULL;
        }
    }
    return tables->image + into;
}

static void *bad_place(const char *in, int64_t offset, uint32_t size) {
    bad_places++;
    if (bad_places <= SHOWN_BAD_PLACES) {
        port_log("game data: %u bytes at PS2 offset 0x%llX of %s are not a field on the PC%s", (unsigned)size,
                 (unsigned long long)offset, in,
                 bad_places == SHOWN_BAD_PLACES ? " (further ones are counted, not shown)" : "");
    }
    return NULL;
}

void *port_record_address(const PortRecord *record, void *base, uint32_t count, int32_t ps2_offset, uint32_t size) {
    uint32_t index = (uint32_t)ps2_offset / record->ps2_size;
    void *found = NULL;

    if (base != NULL && ps2_offset >= 0 && (count == 0 || index < count)) {
        found = place_in_record(record, (unsigned char *)base + (size_t)index * record->host_size,
                                (uint32_t)ps2_offset % record->ps2_size, size);
    }
    return found != NULL ? found : bad_place(record->name, ps2_offset, size);
}

void *port_data_address(uint32_t ps2_address, uint32_t size) {
    void *found = data != NULL ? place(data, ps2_address, size) : NULL;

    return found != NULL ? found : bad_place("PS2 memory", ps2_address, size);
}

void *port_script_variable(void *table, int32_t ps2_offset, uint32_t size) {
    uintptr_t at = (uintptr_t)table;
    size_t i;

    if (table == NULL || data == NULL) {
        return bad_place("no table", ps2_offset, size);
    }
    if (at - (uintptr_t)data->image < data->image_size) {
        return port_data_address(data->image_address + (uint32_t)(at - (uintptr_t)data->image) + (uint32_t)ps2_offset,
                                 size);
    }
    for (i = 0; i < data->region_count; i++) { /* the tables are whole symbols: only a region's start */
        if (data->regions[i].host == table) {
            return port_data_address(data->regions[i].address + (uint32_t)ps2_offset, size);
        }
    }
    return port_record_address(&port_record_ModelInstance, table, 0, ps2_offset, size);
}

/* ---- The program file -------------------------------------------------------------------------------------------- */

typedef struct {
    const unsigned char *bytes;
    uint32_t address;
    uint32_t file_size; /* the rest of memory_size is zeros */
    uint32_t memory_size;
} Segment;

/* The program's one loadable segment. The file's numbers are not trusted. */
static int find_segment(const void *elf, size_t size, Segment *segment) {
    const unsigned char *file = elf;
    uint32_t headers, count, i;
    int found = 0;

    if (size < 52 || memcmp(file, "\177ELF\1\1", 6) != 0) { /* 32-bit, little-endian */
        return 0;
    }
    headers = word_at(file + 28);
    count = word_at(file + 44) & 0xFFFF;
    if ((word_at(file + 40) >> 16) != 32) { /* e_phentsize */
        return 0;
    }
    for (i = 0; i < count; i++) {
        uint64_t at = (uint64_t)headers + i * 32;
        const unsigned char *header = file + at;

        if (at + 32 > size) {
            return 0;
        }
        if (word_at(header) == 1) { /* PT_LOAD */
            uint32_t offset = word_at(header + 4);

            segment->address = word_at(header + 8);
            segment->file_size = word_at(header + 16);
            segment->memory_size = word_at(header + 20);
            if (found || (uint64_t)offset + segment->file_size > size || segment->file_size > segment->memory_size) {
                return 0;
            }
            segment->bytes = file + offset;
            found = 1;
        }
    }
    return found;
}

const void *port_data_program_bytes(const void *elf, size_t elf_size, uint32_t address, uint32_t size) {
    Segment segment;

    if (!find_segment(elf, elf_size, &segment) || address < segment.address ||
        (uint64_t)(address - segment.address) + size > segment.file_size) {
        return NULL;
    }
    return segment.bytes + (address - segment.address);
}

/* Copies PS2 memory as it is when the program starts: the file's bytes, then zeros */
static void read_memory(const Segment *segment, uint32_t address, void *to, uint32_t size) {
    uint32_t into = address - segment->address;
    uint32_t have = into < segment->file_size ? segment->file_size - into : 0;

    if (have > size) {
        have = size;
    }
    memcpy(to, segment->bytes + (have ? into : 0), have);
    memset((unsigned char *)to + have, 0, size - have);
}

/* ---- Pointers ---------------------------------------------------------------------------------------------------- */

static int find_function(const PortDataTables *tables, uint32_t address, void **out) {
    size_t low = 0;
    size_t high = tables->function_count;

    while (low < high) {
        size_t middle = low + (high - low) / 2;

        if (tables->functions[middle].address == address) {
            memcpy(out, &tables->functions[middle].function, sizeof(*out));
            return 1;
        }
        if (tables->functions[middle].address < address) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    return 0;
}

/* `count` pointers of the program at `address`, as the PC's into `to`; 0 (and the pointer NULL) for one unresolved */
static int convert_pointers(const PortDataTables *tables, const Segment *segment, const char *name, uint32_t address,
                            uint32_t count, unsigned char *to) {
    int ok = 1;
    uint32_t i;

    for (i = 0; i < count; i++) {
        unsigned char bytes[4];
        void *pointer = NULL;
        uint32_t word;

        read_memory(segment, address + i * 4, bytes, 4);
        word = word_at(bytes);
        if (word == 0) {
            pointers.null++;
        } else if (word - EE_SCRATCHPAD_ADDRESS < sizeof(ee_scratchpad)) {
            pointer = ee_scratchpad + (word - EE_SCRATCHPAD_ADDRESS);
            pointers.scratchpad++;
        } else if (find_function(tables, word, &pointer)) {
            pointers.functions++;
        } else if ((pointer = place(tables, word, 0)) != NULL) {
            pointers.data++;
        } else {
            if (error_text[0] == 0) {
                fail("the game's table %s has a pointer (at 0x%08X) that leads nowhere on the PC: 0x%08X", name,
                     (unsigned)(address + i * 4), (unsigned)word);
            }
            ok = 0;
        }
        memcpy(to + i * sizeof(void *), &pointer, sizeof(void *));
    }
    return ok;
}

static int fill_region(const PortDataTables *tables, const Segment *segment, const PortRegion *region) {
    const PortRecord *record = region->record;
    int ok = 1;
    uint32_t i;
    size_t f;

    switch (region->kind) {
    case PORT_REGION_BYTES:
        read_memory(segment, region->address, region->host, region->size);
        break;
    case PORT_REGION_POINTERS:
        ok = convert_pointers(tables, segment, region->name, region->address, region->size / 4, region->host);
        break;
    case PORT_REGION_RECORDS:
        for (i = 0; i < region->size / record->ps2_size; i++) {
            unsigned char *to = (unsigned char *)region->host + (size_t)i * record->host_size;
            uint32_t from = region->address + i * record->ps2_size;

            memset(to, 0, record->host_size);
            for (f = 0; f < record->field_count; f++) {
                const PortField *field = &record->fields[f];

                if (field->pointers) {
                    ok &= convert_pointers(tables, segment, region->name, from + field->ps2_offset, field->size / 4,
                                           to + field->host_offset);
                } else {
                    read_memory(segment, from + field->ps2_offset, to + field->host_offset, field->size);
                }
            }
        }
        break;
    }
    return ok;
}

int port_data_load_program(const PortDataTables *tables, const void *elf, size_t size) {
    Segment segment;
    int again = data == tables;
    int ok = 1;
    size_t i;
    uint32_t file_part;

    error_text[0] = 0;
    bad_places = 0;
    memset(&pointers, 0, sizeof(pointers));
    if (!find_segment(elf, size, &segment)) {
        return fail("the game's program is damaged: not a PS2 program with one part to load");
    }
    if (segment.address > tables->image_address ||
        (uint64_t)segment.address + segment.memory_size < (uint64_t)tables->image_address + tables->image_size) {
        return fail("the game's program is damaged: its data is not where it should be");
    }
    data = tables;
    port_unpoison(tables->image, tables->image_size);
    /* only the file's part, not to touch the megabytes of zeros after it, which are zeros already the first time */
    file_part = segment.address + segment.file_size;
    file_part = file_part > tables->image_address ? file_part - tables->image_address : 0;
    read_memory(&segment, tables->image_address, tables->image,
                again || file_part > tables->image_size ? tables->image_size : file_part);
    for (i = 0; i < tables->region_count; i++) {
        const PortRegion *region = &tables->regions[i];

        ok &= fill_region(tables, &segment, region);
        POISON(tables->image + (region->address - tables->image_address), region->size);
    }
    return ok;
}

/* ---- The disc ---------------------------------------------------------------------------------------------------- */

/* A PS2 program's file name: four letters, a line, three digits, a dot, two digits */
static int is_program_name(const char *name) {
    const char *form = "AAAA_000.00";
    int i;

    for (i = 0; form[i] != 0; i++) {
        int right = form[i] == 'A'   ? name[i] >= 'A' && name[i] <= 'Z'
                    : form[i] == '0' ? name[i] >= '0' && name[i] <= '9'
                                     : name[i] == form[i];

        if (!right) {
            return 0;
        }
    }
    return name[i] == 0;
}

/* Finds the program in the disc's root directory. `other` gets the name of another game's program, if one is there. */
static int find_program(PortDataRead read, void *disc, uint32_t *lsn, uint32_t *size, char other[16]) {
    unsigned char sector[SECTOR_SIZE];
    uint32_t directory, sectors, s;

    other[0] = 0;
    if (!read(disc, 16, 1, sector) || memcmp(sector + 1, "CD001", 5) != 0) {
        return 0;
    }
    directory = word_at(sector + 156 + 2);
    sectors = (word_at(sector + 156 + 10) + SECTOR_SIZE - 1) / SECTOR_SIZE;
    for (s = 0; s < sectors && s < 64; s++) {
        uint32_t at = 0;

        if (!read(disc, directory + s, 1, sector)) {
            return 0;
        }
        while (at + 34 <= SECTOR_SIZE && sector[at] >= 34 && at + sector[at] <= SECTOR_SIZE) {
            const unsigned char *entry = sector + at;
            char name[16] = "";
            uint32_t length = entry[32];
            uint32_t i;

            for (i = 0; i < length && i < sizeof(name) - 1 && 33 + i < entry[0] && entry[33 + i] != ';'; i++) {
                name[i] = (char)entry[33 + i];
            }
            name[i] = 0;
            if (strcmp(name, PROGRAM_NAME) == 0) {
                *lsn = word_at(entry + 2);
                *size = word_at(entry + 10);
                return 1;
            }
            if (is_program_name(name)) {
                memcpy(other, name, sizeof(name));
            }
            at += entry[0];
        }
    }
    return 0;
}

int port_data_init(PortDataRead read, void *disc) {
    uint32_t lsn, size, sectors;
    unsigned char *program;
    char other[16], sha1[41];
    int ok;

    if (!find_program(read, disc, &lsn, &size, other)) {
        if (other[0] != 0) {
            return fail("this disc is %s; the port needs the US version of Eternal Ring, " PROGRAM_NAME, other);
        }
        return fail("this is not an Eternal Ring disc: it has no " PROGRAM_NAME);
    }
    if (size != PROGRAM_SIZE) {
        return fail(PROGRAM_NAME " on this disc is %u bytes, not the %u of the US version: a changed or damaged image",
                    (unsigned)size, PROGRAM_SIZE);
    }
    sectors = (size + SECTOR_SIZE - 1) / SECTOR_SIZE;
    program = malloc((size_t)sectors * SECTOR_SIZE);
    if (program == NULL) {
        return fail("not enough memory to read the game's program");
    }
    if (!read(disc, lsn, sectors, program)) {
        free(program);
        return fail("cannot read " PROGRAM_NAME " from the disc image");
    }
    port_sha1_text(program, size, sha1);
    if (strcmp(sha1, program_sha1) != 0) {
        free(program);
        return fail(PROGRAM_NAME " on this disc is not the US version's (SHA-1 %s): a changed or damaged image", sha1);
    }
    ok = port_data_load_program(&port_game_data_tables, program, size);
    free(program);
    if (ok) {
        port_log("game data: %u pointers to functions, %u to data, %u to the scratchpad, %u null",
                 (unsigned)pointers.functions, (unsigned)pointers.data, (unsigned)pointers.scratchpad,
                 (unsigned)pointers.null);
    }
    return ok;
}
