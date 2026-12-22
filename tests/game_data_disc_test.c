/* The game's data tables (port/data/generated/) against the program on a disc: every plain symbol byte for byte, every
   pointer worked out a second time from the program, and places the C names inside records.
   game_data_disc_test [DISC.iso] (or ER_TEST_DISC in the environment); skipped (77) without one. Prints counts only. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common.h"
#include "game_work.h"
#include "actor.h"
#include "game/enemy.h"
#include "game/entity.h"
#include "game/script.h"
#include "game/sound.h"

#include "game_data_tables.h"

/* ---- What the loader uses of the port ---- */
unsigned char ee_scratchpad[0x4000];
void port_log(const char *format, ...) {
    va_list args;

    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    putchar('\n');
}

static int failures;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                \
        }                                                              \
    } while (0)

static int read_disc(void *disc, uint32_t lsn, uint32_t sectors, void *buffer) {
#ifdef _WIN32
    return _fseeki64(disc, (long long)lsn * 2048, SEEK_SET) == 0 && fread(buffer, 2048, sectors, disc) == sectors;
#else
    return fseeko(disc, (off_t)lsn * 2048, SEEK_SET) == 0 && fread(buffer, 2048, sectors, disc) == sectors;
#endif
}

/* The program's bytes, which the loader does not keep: found by the length and the check port_data_init made */
static unsigned char *program;
#define PROGRAM_LSN 1100001u
#define PROGRAM_SIZE 2485924u

/* PS2 memory at the start: the file's bytes, or zeros past them */
static void ps2_memory(uint32_t address, unsigned char *to, uint32_t size) {
    const void *whole = port_data_program_bytes(program, PROGRAM_SIZE, address, size);
    uint32_t i;

    if (whole != NULL) {
        memcpy(to, whole, size);
        return;
    }
    for (i = 0; i < size; i++) {
        const unsigned char *byte = port_data_program_bytes(program, PROGRAM_SIZE, address + i, 1);

        to[i] = byte != NULL ? *byte : 0;
    }
}

static uint32_t ps2_word(uint32_t address) {
    unsigned char b[4];

    ps2_memory(address, b, 4);
    return b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

typedef struct {
    uint32_t address;
    uint32_t size;
    unsigned char *host;
    const char *name;
} Symbol;

#define SYMBOL(address, size, name) extern unsigned char check_##name[] __asm__(PORT_C_NAME(#name));
#define PORT_C_NAME_(prefix) #prefix
#define PORT_C_NAME__(prefix) PORT_C_NAME_(prefix)
#define PORT_C_NAME(name) PORT_C_NAME__(__USER_LABEL_PREFIX__) name
#include "generated/symbols.inc"
#undef SYMBOL
static const Symbol symbols[] = {
#define SYMBOL(address, size, name) {address, size, check_##name, #name},
#include "generated/symbols.inc"
#undef SYMBOL
};

static void check_plain_symbols(void) {
    static unsigned char expected[0x1700000];
    size_t i;
    unsigned long long bytes = 0;

    for (i = 0; i < sizeof(symbols) / sizeof(symbols[0]); i++) {
        const Symbol *s = &symbols[i];
        uint32_t in_file = s->address < 0x35C410 ? 0x35C410 - s->address : 0;

        if (in_file > s->size) {
            in_file = s->size;
        }
        memset(expected, 0, s->size);
        ps2_memory(s->address, expected, in_file);
        if (memcmp(expected, s->host, s->size) != 0) {
            fprintf(stderr, "%s: its bytes are not the program's\n", s->name);
            failures++;
        }
        bytes += s->size;
    }
    printf("%zu plain symbols, %llu bytes: checked against the program\n", i, bytes);
}

/* A pointer's target worked out without the loader's own look-up: by the symbols and the regions' starts */
static int right_pointer(uint32_t word, const void *pointer) {
    const PortDataTables *t = &port_game_data_tables;
    size_t i;

    if (word == 0) {
        return pointer == NULL;
    }
    if (word >= 0x70000000 && word < 0x70004000) {
        return pointer == ee_scratchpad + (word - 0x70000000);
    }
    for (i = 0; i < t->function_count; i++) {
        if (t->functions[i].address == word) {
            return pointer == (void *)t->functions[i].function;
        }
    }
    for (i = 0; i < t->region_count; i++) {
        if (word >= t->regions[i].address && word < t->regions[i].address + t->regions[i].size) {
            return word == t->regions[i].address && pointer == t->regions[i].host;
        }
    }
    for (i = 0; i < sizeof(symbols) / sizeof(symbols[0]); i++) {
        if (word >= symbols[i].address && word < symbols[i].address + symbols[i].size) {
            return pointer == symbols[i].host + (word - symbols[i].address);
        }
    }
    /* data only the tables reach: its bytes are the evidence */
    return memcmp(pointer, port_data_program_bytes(program, PROGRAM_SIZE, word, 4), 4) == 0;
}

static void check_pointers(void) {
    const PortDataTables *t = &port_game_data_tables;
    PortDataPointers loaded = port_data_pointers();
    uint32_t count = 0;
    size_t r, f;
    uint32_t i, p;

    for (r = 0; r < t->region_count; r++) {
        const PortRegion *region = &t->regions[r];

        if (region->kind == PORT_REGION_POINTERS) {
            for (p = 0; p < region->size / 4; p++, count++) {
                CHECK(right_pointer(ps2_word(region->address + p * 4), ((void **)region->host)[p]));
            }
        } else if (region->kind == PORT_REGION_RECORDS) {
            for (i = 0; i < region->size / region->record->ps2_size; i++) {
                for (f = 0; f < region->record->field_count; f++) {
                    const PortField *field = &region->record->fields[f];
                    uint32_t from = region->address + i * region->record->ps2_size + field->ps2_offset;
                    unsigned char *host = (unsigned char *)region->host + (size_t)i * region->record->host_size + field->host_offset;
                    unsigned char expected[0x1000];

                    if (field->pointers) {
                        for (p = 0; p < field->size / 4; p++, count++) {
                            CHECK(right_pointer(ps2_word(from + p * 4), ((void **)host)[p]));
                        }
                    } else if (region->address < 0x35C410) {
                        CHECK(field->size <= sizeof(expected));
                        ps2_memory(from, expected, field->size);
                        CHECK(memcmp(expected, host, field->size) == 0);
                    }
                }
            }
        }
    }
    CHECK(count == loaded.null + loaded.functions + loaded.data + loaded.scratchpad);
    printf("%u pointers: %u to functions, %u to data, %u to the scratchpad, %u null; 0 unresolved\n", count,
           loaded.functions, loaded.data, loaded.scratchpad, loaded.null);
}

extern f32 player_eye_height_offset[], player_tilt_angle[];
extern u8 player_combat_flag[];

static int is_text(const char *text) {
    int i;

    for (i = 0; text[i] != 0; i++) {
        if (i == 64 || (unsigned char)text[i] < ' ') {
            return 0;
        }
    }
    return i > 0;
}

/* Two names for one place: the compiler takes two variables' addresses to differ, so it must not see both */
static int same_place(const volatile void *a, const volatile void *b) {
    const volatile void *volatile first = a;

    return first == b;
}

/* The same through the game's own declarations */
static void check_as_the_game_sees_it(void) {
    int i;

    CHECK(same_place(player_eye_height_offset, &player_render_work.eye_height_offset));
    CHECK(same_place(player_tilt_angle, &player_render_work.floor_height));
    CHECK(same_place(player_combat_flag, &player_render_work.swings_left));
    CHECK(same_place(&se_voice_scratch_slot, &se_voice_slots[63]));
    CHECK((unsigned char *)&game_camera - port_game_data_tables.image == 0x1FF340 - 0x1F0380);

    for (i = 0; i < 5; i++) {
        CHECK(is_text(actor_debug_menu[i].label));
    }
    for (i = 0; i < 4; i++) {
        CHECK(is_text(enemy_debug_body_lines[i].label));
    }
    CHECK(enemy_debug_body_lines[0].value == &enemy_debug_body_hp);
    CHECK(script_var_tables[6] == &player_render_work);
    CHECK(script_var_tables[13] == active_actor_slots);
    CHECK(port_script_variable(script_var_tables[6], 0xE4, 4) == &player_render_work.eye_height_offset);
    CHECK(port_script_variable(script_var_tables[13], 255 * port_record_ActorCtrl.ps2_size + 0x58, 4) ==
          &active_actor_slots[255].motion);
    CHECK(port_data_bad_places() == 0);
}

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : getenv("ER_TEST_DISC");
    FILE *disc;

    if (path == NULL || path[0] == 0) {
        printf("skipped: no disc given (ER_TEST_DISC)\n");
        return 77;
    }
    disc = fopen(path, "rb");
    if (disc == NULL) {
        fprintf(stderr, "cannot open the disc image\n");
        return 1;
    }
    if (!port_data_init(read_disc, disc)) {
        fprintf(stderr, "%s\n", port_data_error());
        return 1;
    }
    program = malloc(PROGRAM_SIZE + 2048);
    if (program == NULL || !read_disc(disc, PROGRAM_LSN, (PROGRAM_SIZE + 2047) / 2048, program)) {
        fprintf(stderr, "cannot read the program\n");
        return 1;
    }
    check_plain_symbols();
    check_pointers();
    check_as_the_game_sees_it();

    /* once more, after the game has used it: all as at the start */
    game_camera.pos[0] = 5.0f;
    active_actor_slots[255].motion.bits = 5;
    script_var_tables[1] = &game_camera.rot;
    CHECK(port_data_init(read_disc, disc));
    CHECK(game_camera.pos[0] == 0.0f && active_actor_slots[255].motion.bits == 0);
    check_plain_symbols();
    check_pointers();
    fclose(disc);
    free(program);
    if (failures == 0) {
        printf("game_data_disc: OK\n");
    }
    return failures != 0;
}
