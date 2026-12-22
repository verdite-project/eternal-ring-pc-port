/* The game data loader (port/data/game_data.c) against a small program and tables made up here: what is copied, how
   pointers are turned into the PC's, which places of a record a PS2 offset may name, and what is refused. */
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "game_data_tables.h"
#include "port/host.h"
#include "port/platform.h"
#include "port/sanitize.h"
#include "sha1.h"

static int failures;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                \
        }                                                              \
    } while (0)

/* ---- What the loader uses of the port ---- */
unsigned char ee_scratchpad[0x4000];
static int logged;
static char last_log[512];
void port_log(const char *format, ...) {
    va_list args;

    va_start(args, format);
    vsnprintf(last_log, sizeof(last_log), format, args);
    va_end(args);
    logged++;
}

/* ---- A program of 0x400 bytes at 0x001FF000 (0x300 of them in the file) and its storage ---- */
#define PROGRAM_START 0x001FF000u
#define FILE_BYTES 0x300u
#define MEMORY_BYTES 0x400u
#define IMAGE_START 0x001FF100u
#define IMAGE_BYTES 0x300u

typedef struct {
    int16_t first;
    int16_t second;
    void *pointer;
    int32_t number;
    void (*functions[2])(void);
    int8_t letters[3]; /* then a byte of padding */
    float vector[2];
} Thing;
#define THING_PS2_SIZE 0x20u

static const PortField thing_fields[] = {
    {0x00, offsetof(Thing, first), 2, 0},     {0x02, offsetof(Thing, second), 2, 0},
    {0x04, offsetof(Thing, pointer), 4, 1},   {0x08, offsetof(Thing, number), 4, 0},
    {0x0C, offsetof(Thing, functions), 8, 1}, {0x14, offsetof(Thing, letters), 3, 0},
    {0x18, offsetof(Thing, vector), 8, 0},
};
static const PortRecord thing_record = {"Thing", THING_PS2_SIZE, sizeof(Thing), thing_fields, 7};
/* (the loader names it: port_script_variable's tables that are not the game's own data are arrays of these) */
const PortRecord port_record_ModelInstance = {"ModelInstance", THING_PS2_SIZE, sizeof(Thing), thing_fields, 7};

/* a record that starts with a pointer, kept behind the PS2 layout here (docs/MEMORY_LAYOUT.md) */
typedef struct {
    uint32_t pc_00;
    int32_t number;
    void *link;
} Led;
#define LED_PS2_SIZE 8u
static const PortField led_fields[] = {{0x00, offsetof(Led, link), 4, 1}, {0x04, offsetof(Led, number), 4, 0}};
static const PortRecord led_record = {"Led", LED_PS2_SIZE, sizeof(Led), led_fields, 2};

static unsigned char image[IMAGE_BYTES] __attribute__((aligned(16)));
static unsigned char moved[0x10] __attribute__((aligned(16)));
static void *pointer_table[8];
static Thing things[3];
static Thing late_things[2];
static Led led[2];

static void function_a(void) {
    ee_scratchpad[0]++;
}
static void function_b(void) {
    ee_scratchpad[1]++;
}

static const PortRegion regions[] = {
    {0x001FF148, 0x10, PORT_REGION_BYTES, moved, NULL, "moved"},
    {0x001FF180, 0x20, PORT_REGION_POINTERS, pointer_table, NULL, "pointer_table"},
    {0x001FF200, 3 * THING_PS2_SIZE, PORT_REGION_RECORDS, things, &thing_record, "things"},
    {0x001FF280, 2 * LED_PS2_SIZE, PORT_REGION_RECORDS, led, &led_record, "led"},
    {0x001FF340, 2 * THING_PS2_SIZE, PORT_REGION_RECORDS, late_things, &thing_record, "late_things"},
};
static const PortFunction functions[] = {{0x001FF010, function_a}, {0x001FF020, function_b}};
static const PortOwned owned[] = {{0x001FF2C0, 8, "owned"}};
const PortDataTables port_game_data_tables = {
    image, IMAGE_START, IMAGE_BYTES, regions, 5, functions, 2, owned, 1,
};

/* ---- The program file ---- */
#define FILE_OFFSET 0x80u
static unsigned char elf[FILE_OFFSET + FILE_BYTES];

static void put32(uint32_t at, uint32_t value) {
    int i;

    for (i = 0; i < 4; i++) {
        elf[at + i] = (unsigned char)(value >> (8 * i));
    }
}

static void put_memory(uint32_t address, uint32_t value) {
    put32(FILE_OFFSET + address - PROGRAM_START, value);
}

static void make_program(void) {
    uint32_t i;

    memset(elf, 0, sizeof(elf));
    memcpy(elf, "\177ELF\1\1\1", 7);
    put32(28, 52);              /* e_phoff */
    put32(40, 52 | 32u << 16);  /* e_ehsize, e_phentsize */
    put32(44, 1);               /* e_phnum */
    put32(52, 1);               /* PT_LOAD */
    put32(56, FILE_OFFSET);
    put32(60, PROGRAM_START);
    put32(68, FILE_BYTES);
    put32(72, MEMORY_BYTES);
    for (i = 0; i < FILE_BYTES; i++) {
        elf[FILE_OFFSET + i] = (unsigned char)(i * 7 + (i >> 8));
    }
    for (i = 0; i < 8; i++) {
        put_memory(0x001FF180 + i * 4, 0);
    }
    put_memory(0x001FF180, 0x001FF010); /* function_a */
    put_memory(0x001FF184, 0x001FF020); /* function_b */
    put_memory(0x001FF188, 0x001FF123); /* a byte in the block */
    put_memory(0x001FF18C, 0x001FF14C); /* in the moved bytes */
    put_memory(0x001FF190, 0x001FF194); /* the next pointer of this table */
    put_memory(0x001FF194, 0x001FF238); /* things[1].vector */
    put_memory(0x001FF198, 0x70002000); /* the scratchpad */
    put_memory(0x001FF19C, 0x001FF288); /* led[1], whose first field is elsewhere */
    put_memory(0x001FF280, 0x001FF288); /* led[0].link */
    put_memory(0x001FF288, 0);
    for (i = 0; i < 3; i++) {
        uint32_t at = 0x001FF200 + i * THING_PS2_SIZE;

        put_memory(at + 0x04, i == 1 ? 0x001FF1FF : 0);
        put_memory(at + 0x0C, i == 2 ? 0x001FF020 : 0);
        put_memory(at + 0x10, i == 2 ? 0x001FF010 : 0);
    }
}

static const unsigned char *in_file(uint32_t address) {
    return elf + FILE_OFFSET + (address - PROGRAM_START);
}

static void check_load(void) {
    PortDataPointers count;
    int i;

    make_program();
    CHECK(port_data_load_program(&port_game_data_tables, elf, sizeof(elf)));
    CHECK(port_data_error()[0] == 0);

    /* the block: the file's bytes, then zeros */
    CHECK(memcmp(image, in_file(IMAGE_START), 0x48) == 0);
    CHECK(memcmp(image + 0x58, in_file(IMAGE_START + 0x58), 0x28) == 0);
    for (i = 0x200; i < 0x240; i++) {
        CHECK(image[i] == 0);
    }
    CHECK(memcmp(moved, in_file(0x001FF148), 0x10) == 0);

    CHECK(pointer_table[0] == (void *)function_a);
    CHECK(pointer_table[1] == (void *)function_b);
    CHECK(pointer_table[2] == image + 0x23);
    CHECK(pointer_table[3] == moved + 4);
    CHECK(pointer_table[4] == &pointer_table[5]);
    CHECK(pointer_table[5] == &things[1].vector);
    CHECK(pointer_table[6] == ee_scratchpad + 0x2000);
    CHECK(pointer_table[7] == &led[1]); /* the record, not its first field */
    CHECK(led[0].link == &led[1] && led[1].link == NULL);

    for (i = 0; i < 3; i++) {
        const unsigned char *from = in_file(0x001FF200 + (uint32_t)i * THING_PS2_SIZE);

        CHECK(memcmp(&things[i].first, from, 2) == 0);
        CHECK(memcmp(&things[i].second, from + 2, 2) == 0);
        CHECK(memcmp(&things[i].number, from + 8, 4) == 0);
        CHECK(memcmp(things[i].letters, from + 0x14, 3) == 0);
        CHECK(memcmp(things[i].vector, from + 0x18, 8) == 0);
    }
    CHECK(things[0].pointer == NULL);
    CHECK(things[1].pointer == image + 0xFF);
    CHECK(things[2].functions[0] == function_b && things[2].functions[1] == function_a);
    CHECK(late_things[1].number == 0 && late_things[1].pointer == NULL);

#if PORT_ASAN
    /* the places in the block that are kept elsewhere: reading them is an error */
    CHECK(__asan_address_is_poisoned(image + 0x48) && __asan_address_is_poisoned(image + 0x15F));
    CHECK(!__asan_address_is_poisoned(image + 0x47) && !__asan_address_is_poisoned(image + 0x160));
#endif

    count = port_data_pointers();
    CHECK(count.functions == 4 && count.data == 7 && count.scratchpad == 1);
    CHECK(count.null == 3 * 3 - 3 + 2 * 3 + 1);
}

static void check_reload(void) {
    image[0x10] ^= 0xFF;
    image[0x2F0] = 5;
    things[1].number = 77;
    late_things[1].number = 77;
    pointer_table[0] = NULL;
    CHECK(port_data_load_program(&port_game_data_tables, elf, sizeof(elf)));
    CHECK(image[0x10] == *in_file(IMAGE_START + 0x10));
    CHECK(image[0x2F0] == 0);
    CHECK(memcmp(&things[1].number, in_file(0x001FF228), 4) == 0);
    CHECK(late_things[1].number == 0);
    CHECK(pointer_table[0] == (void *)function_a);
}

static void check_places(void) {
    uint32_t bad = port_data_bad_places();
    Thing elsewhere[4];

#define GOOD(expression, place) CHECK((expression) == (void *)(place) && port_data_bad_places() == bad)
#define BAD(expression) CHECK((expression) == NULL && port_data_bad_places() == ++bad)
    GOOD(port_data_address(0x001FF100, 4), image);
    GOOD(port_data_address(0x001FF144, 4), image + 0x44);
    BAD(port_data_address(0x001FF146, 4)); /* from the block into the moved bytes */
    GOOD(port_data_address(0x001FF14A, 2), moved + 2);
    BAD(port_data_address(0x001FF156, 4)); /* and out of them */
    BAD(port_data_address(0x001FF184, 4)); /* a pointer */
    BAD(port_data_address(0x001FF2C4, 1)); /* the C's own */
    BAD(port_data_address(0x001FF2BE, 4));
    GOOD(port_data_address(0x001FF2BC, 4), image + 0x1BC);
    GOOD(port_data_address(0x001FF3FC, 4), image + 0x2FC);
    BAD(port_data_address(0x001FF3FE, 4)); /* past the end */
    BAD(port_data_address(0x001FF0FF, 1)); /* before the start */
    BAD(port_data_address(0, 4));
    BAD(port_data_address(0xFFFFFFFF, 4));

    /* a record's fields */
    GOOD(port_record_address(&thing_record, elsewhere, 4, 0, 2), &elsewhere[0].first);
    GOOD(port_record_address(&thing_record, elsewhere, 4, 0, 4), &elsewhere[0].first); /* two fields side by side */
    BAD(port_record_address(&thing_record, elsewhere, 4, 2, 4));                       /* runs into the pointer */
    BAD(port_record_address(&thing_record, elsewhere, 4, 4, 4));
    GOOD(port_record_address(&thing_record, elsewhere, 4, 8, 4), &elsewhere[0].number);
    BAD(port_record_address(&thing_record, elsewhere, 4, 0x10, 4)); /* the second of an array of pointers */
    BAD(port_record_address(&thing_record, elsewhere, 4, 0x17, 1)); /* padding */
    BAD(port_record_address(&thing_record, elsewhere, 4, 0x16, 2)); /* runs into padding */
    /* the middle of a field */
    GOOD(port_record_address(&thing_record, elsewhere, 4, 0x0A, 2), (char *)&elsewhere[0].number + 2);
    GOOD(port_record_address(&thing_record, elsewhere, 4, 0x15, 1), &elsewhere[0].letters[1]);
    GOOD(port_record_address(&thing_record, elsewhere, 4, 0x1C, 4), &elsewhere[0].vector[1]);
    /* other elements, the last one, and past it */
    GOOD(port_record_address(&thing_record, elsewhere, 4, 0x28, 4), &elsewhere[1].number);
    GOOD(port_record_address(&thing_record, elsewhere, 4, 0x7C, 4), &elsewhere[3].vector[1]);
    GOOD(port_record_address(&thing_record, elsewhere, 4, 0x7F, 1), (char *)&elsewhere[3].vector[1] + 3);
    BAD(port_record_address(&thing_record, elsewhere, 4, 0x7E, 4)); /* across the end of an element */
    BAD(port_record_address(&thing_record, elsewhere, 4, 0x80, 4));
    GOOD(port_record_address(&thing_record, elsewhere, 0, 0x68, 4), &elsewhere[3].number); /* length not known */
    BAD(port_record_address(&thing_record, elsewhere, 0, -4, 4));
    BAD(port_record_address(&thing_record, NULL, 0, 8, 4));

    /* script tables: in the block, a record of the game's data (and past it, as on the PS2), an array elsewhere */
    GOOD(port_script_variable(image + 0x20, 0x10, 4), image + 0x30);
    GOOD(port_script_variable(image + 0x20, -0x10, 4), image + 0x10);
    GOOD(port_script_variable(things, 0x28, 4), &things[1].number);
    GOOD(port_script_variable(things, 3 * THING_PS2_SIZE + 8, 4), image + 0x168);
    GOOD(port_script_variable(moved, 4, 4), moved + 4);
    GOOD(port_script_variable(elsewhere, 0x34, 2), &elsewhere[1].letters);
    GOOD(port_script_variable(led, LED_PS2_SIZE + 4, 4), &led[1].number);
    BAD(port_script_variable(led, LED_PS2_SIZE, 4)); /* its pointer */
    BAD(port_script_variable(things, 0x24, 4));
    BAD(port_script_variable(NULL, 0, 4));
}

static void check_refusals(void) {
    int before;

    /* a pointer to nothing is NULL, not garbage, and the load says so */
    make_program();
    put_memory(0x001FF184, 0x001FF024); /* no function starts there */
    CHECK(!port_data_load_program(&port_game_data_tables, elf, sizeof(elf)));
    CHECK(pointer_table[1] == NULL);
    CHECK(strstr(port_data_error(), "pointer_table") != NULL && strstr(port_data_error(), "0x001FF024") != NULL);
    make_program();
    put_memory(0x001FF224, 0x001FF2C4); /* the C's own variable */
    CHECK(!port_data_load_program(&port_game_data_tables, elf, sizeof(elf)));
    CHECK(things[1].pointer == NULL && strstr(port_data_error(), "things") != NULL);

    make_program();
    CHECK(!port_data_load_program(&port_game_data_tables, elf, 40));
    CHECK(!port_data_load_program(&port_game_data_tables, elf, sizeof(elf) - 1)); /* cut short */
    elf[4] = 2;                                                                  /* 64-bit */
    CHECK(!port_data_load_program(&port_game_data_tables, elf, sizeof(elf)));
    make_program();
    put32(28, 0xFFFFFFF0u); /* headers outside the file */
    CHECK(!port_data_load_program(&port_game_data_tables, elf, sizeof(elf)));
    make_program();
    put32(60, PROGRAM_START + 0x200); /* loaded elsewhere */
    CHECK(!port_data_load_program(&port_game_data_tables, elf, sizeof(elf)));

    /* only the first bad places are logged */
    make_program();
    CHECK(port_data_load_program(&port_game_data_tables, elf, sizeof(elf)));
    before = logged;
    while (port_data_bad_places() < 100) {
        port_data_address(0, 4);
    }
    CHECK(logged - before == 16);
}

static void check_program_bytes(void) {
    CHECK(port_data_program_bytes(elf, sizeof(elf), 0x001FF110, 4) == in_file(0x001FF110));
    CHECK(port_data_program_bytes(elf, sizeof(elf), PROGRAM_START + FILE_BYTES - 4, 4) != NULL);
    CHECK(port_data_program_bytes(elf, sizeof(elf), PROGRAM_START + FILE_BYTES - 3, 4) == NULL);
    CHECK(port_data_program_bytes(elf, sizeof(elf), PROGRAM_START - 1, 4) == NULL);
}

/* ---- Discs that are not the game's: 20 sectors, the root directory in the last ---- */
static unsigned char disc_sectors[20][2048];

static int read_disc(void *disc, uint32_t lsn, uint32_t sectors, void *buffer) {
    if (disc != disc_sectors || lsn + sectors > 20) {
        return 0;
    }
    memcpy(buffer, disc_sectors[lsn], sectors * 2048);
    return 1;
}

static void make_disc(const char *name, uint32_t size) {
    unsigned char *entry = disc_sectors[19];
    size_t length = strlen(name);

    memset(disc_sectors, 0, sizeof(disc_sectors));
    memcpy(disc_sectors[16] + 1, "CD001", 5);
    disc_sectors[16][156 + 2] = 19;
    disc_sectors[16][156 + 11] = 8; /* 2048 bytes */
    entry[0] = 34; /* the folder itself */
    entry[32] = 1;
    entry += 34;
    entry[0] = (unsigned char)((33 + length + 1) & ~1u);
    entry[2] = 17;
    memcpy(entry + 10, &size, 4);
    entry[32] = (unsigned char)length;
    memcpy(entry + 33, name, length);
}

static void check_discs(void) {
    make_disc("SLES_999.99;1", 2048);
    CHECK(!port_data_init(read_disc, disc_sectors));
    CHECK(strstr(port_data_error(), "SLES_999.99") != NULL);
    make_disc("README.TXT;1", 2048);
    CHECK(!port_data_init(read_disc, disc_sectors));
    CHECK(strstr(port_data_error(), "not an Eternal Ring disc") != NULL);
    make_disc("SLUS_200.15;1", 2048);
    CHECK(!port_data_init(read_disc, disc_sectors));
    CHECK(strstr(port_data_error(), "2048 bytes") != NULL);
    make_disc("SLUS_200.15;1", 2485924);
    CHECK(!port_data_init(read_disc, disc_sectors)); /* past the image's end */
    CHECK(strstr(port_data_error(), "cannot read") != NULL);
    CHECK(!port_data_init(read_disc, NULL));
}

static void check_sha1(void) {
    char text[41];

    port_sha1_text("abc", 3, text);
    CHECK(strcmp(text, "a9993e364706816aba3e25717850c26c9cd0d89d") == 0);
    port_sha1_text("", 0, text);
    CHECK(strcmp(text, "da39a3ee5e6b4b0d3255bfef95601890afd80709") == 0);
    port_sha1_text("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56, text);
    CHECK(strcmp(text, "84983e441c3bd26ebaae4aa1f95129e5e54670f1") == 0);
}

int main(void) {
    check_sha1();
    check_load();
    check_reload();
    check_places();
    check_refusals();
    check_program_bytes();
    check_discs();
    if (failures == 0) {
        printf("game_data: OK\n");
    }
    return failures != 0;
}
