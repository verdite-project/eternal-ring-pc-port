/* Card import (port/platform/card_import.c) from cards made up here: a small formatter for card images, with ECC bytes and
   without, with bad blocks, cut short, of other games only; folder cards; what is written; and then thousands of cards with
   random damage, which must only never crash (build with -DER_SANITIZE=address,undefined).

   card_import_test DIR [ROUNDS [SEED]] */
#include "port/card_import.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#define make_dir(path) _mkdir(path)
#define remove_dir(path) _rmdir(path)
#else
#include <unistd.h>
#define make_dir(path) mkdir(path, 0777)
#define remove_dir(path) rmdir(path)
#endif

static int failures;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                \
        }                                                              \
    } while (0)

static uint32_t state = 1;

static uint32_t dice(uint32_t n) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state % n;
}

/* ---- A card image made here ---- */

enum { TITLE = 976 }; /* the game's icon.sys; half of the made-up ones have the usual 964 */
enum { CLUSTERS = 1024, AREA = 32, ICON = 5000 }; /* 1 MB, for speed: FAT table in cluster 8, FAT in 9 to 12 */

static uint8_t plain[CLUSTERS * 1024]; /* the image without ECC */
static uint32_t used;                  /* clusters of the area given out */
static int bad_blocks;                 /* every third block (8 clusters) of the area is bad */

static void put16(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v) {
    put16(p, v);
    put16(p + 2, v >> 16);
}

static uint8_t *fat(uint32_t n) {
    return plain + (9 + n / 256) * 1024 + n % 256 * 4;
}

static uint32_t take_cluster(void) {
    while (bad_blocks && used / 8 % 3 == 1) {
        put32(fat(used), 0xFFFFFFFDu);
        memset(plain + (AREA + used) * 1024, 0xBA, 1024);
        used++;
    }
    return used++;
}

/* A file's bytes in a chain of clusters; the first */
static uint32_t add_chain(const uint8_t *bytes, uint32_t length) {
    uint32_t first = take_cluster(), n = first;

    for (uint32_t at = 0;; at += 1024) {
        const uint32_t part = length - at < 1024 ? length - at : 1024;

        memcpy(plain + (AREA + n) * 1024, bytes + at, part);
        if (length - at <= 1024) {
            put32(fat(n), 0xFFFFFFFFu);
            return first;
        }
        {
            const uint32_t next = take_cluster();

            put32(fat(n), 0x80000000u | next);
            n = next;
        }
    }
}

static void put_entry(uint8_t *folder, uint32_t *count, uint32_t mode, uint32_t length, uint32_t cluster, const char *name) {
    uint8_t *e = folder + (*count)++ * 512;

    memset(e, 0, 512);
    put16(e, 0x8400u | mode);
    put32(e + 4, length);
    put32(e + 0x10, cluster);
    strcpy((char *)e + 0x40, name);
}

static uint8_t root[64 * 512];
static uint32_t root_count;

static void format(int with_bad_blocks) {
    memset(plain, 0, sizeof(plain));
    memcpy(plain, "Sony PS2 Memory Card Format 1.2.0.0", 36);
    put16(plain + 0x28, 512);
    put16(plain + 0x2A, 2);
    put16(plain + 0x2C, 16);
    put32(plain + 0x30, CLUSTERS);
    put32(plain + 0x34, AREA);
    put32(plain + 0x38, CLUSTERS - AREA);
    put32(plain + 0x3C, 0);
    put32(plain + 0x50, 8);
    for (uint32_t i = 0; i < 4; i++) {
        put32(plain + 8 * 1024 + i * 4, 9 + i);
    }
    for (uint32_t n = 0; n < 1024; n++) {
        put32(fat(n), 0x7FFFFFFFu);
    }
    used = 1; /* the root's first */
    bad_blocks = with_bad_blocks;
    root_count = 0;
    put_entry(root, &root_count, 0x27, 0, 0, ".");
    put_entry(root, &root_count, 0x27, 0, 0, "..");
}

/* The root directory: its first cluster is the area's first */
static void finish(void) {
    uint32_t rest;

    put32(root + 4, root_count);
    memcpy(plain + AREA * 1024, root, 1024);
    if (root_count > 2) {
        rest = add_chain(root + 1024, (root_count - 2) * 512);
        put32(fat(0), 0x80000000u | rest);
    } else {
        put32(fat(0), 0xFFFFFFFFu);
    }
}

typedef struct {
    uint8_t title[TITLE], icon[ICON], data[PORT_CARD_DATA_BYTES];
} Made;

static Made made[8];

static uint32_t title_of(const Made *m) {
    return (m - made) & 1 ? TITLE : 964;
}

/* Letters as the PS2 writes them, two bytes each */
static void wide_title(uint8_t *out, const char *text) {
    for (; *text != 0; text++, out += 2) {
        const int c = *text;

        put16(out, 0);
        out[0] = c == ' ' ? 0x81 : 0x82;
        out[1] = (uint8_t)(c == ' ' ? 0x40 : c <= '9' ? c - '0' + 0x4F : c <= 'Z' ? c - 'A' + 0x60 : c - 'a' + 0x81);
    }
}

static void make_save(int line, int level) {
    Made *m = &made[line];

    memset(m, 0, sizeof(*m));
    memcpy(m->title, "PS2D", 4);
    wide_title(m->title + 0xC0, "Eternal Ring No0 LV00");
    m->title[0xC0 + 0x1F] = (uint8_t)(0x50 + line);
    m->title[0xC0 + 0x27] = (uint8_t)(0x4F + level / 10);
    m->title[0xC0 + 0x29] = (uint8_t)(0x4F + level % 10);
    m->title[0xC0 + 0x3F] = (uint8_t)(line + 3);
    for (size_t i = 0; i < sizeof(m->icon); i++) {
        m->icon[i] = (uint8_t)dice(256);
    }
    for (size_t i = 0; i < sizeof(m->data); i++) {
        m->data[i] = (uint8_t)dice(256);
    }
    m->data[PORT_CARD_DATA_BYTES - 1] = 1;
}

/* The game's own check is in the game's code: here a last byte of 1, as there, and the title's numbers */
static int whole(const void *data, const void *icon_sys) {
    const uint8_t *title = (const uint8_t *)icon_sys + 0xC0;

    return ((const uint8_t *)data)[PORT_CARD_DATA_BYTES - 1] == 1 && title[0x27] >= 0x4F && title[0x27] <= 0x58 &&
           title[0x29] >= 0x4F && title[0x29] <= 0x58 && title[0x3F] < 36;
}

/* A folder with a save's three files (data_bytes: how much of the data) */
static void add_save(const char *name, const Made *m, uint32_t data_bytes, int with_icon) {
    uint8_t folder[5 * 512];
    uint32_t count = 0, cluster;

    put_entry(folder, &count, 0x27, 0, 0, ".");
    put_entry(folder, &count, 0x27, 0, 0, "..");
    if (with_icon) {
        cluster = add_chain(m->icon, sizeof(m->icon));
        put_entry(folder, &count, 0x17, sizeof(m->icon), cluster, "ETERNAL.ICO");
    }
    cluster = add_chain(m->title, title_of(m));
    put_entry(folder, &count, 0x17, title_of(m), cluster, "icon.sys");
    cluster = add_chain(m->data, data_bytes);
    put_entry(folder, &count, 0x17, data_bytes, cluster, name);
    cluster = add_chain(folder, count * 512);
    put_entry(root, &root_count, 0x27, count, cluster, name);
}

/* The finished image as a file has it (malloc'd at its very size, so that a read past it is seen) */
static uint8_t *image_of(int ecc, size_t *size) {
    const size_t page = ecc ? 528 : 512;
    uint8_t *image = malloc(CLUSTERS * 2 * page);

    if (image == NULL) {
        exit(1);
    }
    for (size_t i = 0; i < CLUSTERS * 2; i++) {
        memcpy(image + i * page, plain + i * 512, 512);
        if (ecc) {
            memset(image + i * page + 512, 0xEC, 16);
        }
    }
    *size = CLUSTERS * 2 * page;
    return image;
}

static void a_card(int with_bad_blocks) {
    format(with_bad_blocks);
    add_save("BASLUS-12345X", &made[7], 1000, 0);
    add_save("BISLUS-2001503", &made[3], PORT_CARD_DATA_BYTES, 1);
    add_save("BISLUS-2001500", &made[0], PORT_CARD_DATA_BYTES, 1);
    add_save("BISLUS-2001505", &made[5], PORT_CARD_DATA_BYTES, 0);
    add_save("BISLUS-2001509", &made[1], PORT_CARD_DATA_BYTES, 0); /* (no line of the game's list) */
    finish();
}

static PortCardSaves *saves;

static int is_save(const PortCardSave *s, int line, int level, int with_icon) {
    return s->number == line && s->whole && s->level == level && s->area == line + 3 &&
           memcmp(s->data, made[line].data, sizeof(s->data)) == 0 && s->title_bytes == title_of(&made[line]) &&
           memcmp(s->title, made[line].title, s->title_bytes) == 0 &&
           (with_icon ? s->icon != NULL && s->icon_bytes == ICON && memcmp(s->icon, made[line].icon, ICON) == 0
                      : s->icon == NULL && s->icon_bytes == 0);
}

static void test_images(void) {
    for (int kind = 0; kind < 4; kind++) {
        size_t size;
        uint8_t *image;

        a_card(kind & 1);
        image = image_of(kind >> 1, &size);
        CHECK(port_card_read_image(image, size, whole, saves) == PORT_CARD_OK);
        CHECK(saves->count == 3 && is_save(&saves->saves[0], 0, 12, 1) && is_save(&saves->saves[1], 3, 45, 1) &&
              is_save(&saves->saves[2], 5, 7, 0));
        CHECK(saves->others == 2 && strcmp(saves->other_names[0], "Eternal Ring No8 LV99 (BASLUS-12345X)") == 0);
        port_card_free(saves);

        /* cut short: what is whole is still there, and the rest is said to be damaged */
        for (size_t cut = size; cut > 0; cut -= cut > 40000 ? 40000 : cut) {
            uint8_t *part = malloc(cut);

            memcpy(part, image, cut);
            if (port_card_read_image(part, cut, whole, saves) == PORT_CARD_OK) {
                for (int i = 0; i < saves->count; i++) {
                    const int line = saves->saves[i].number;

                    CHECK(!saves->saves[i].whole || memcmp(saves->saves[i].data, made[line].data, PORT_CARD_DATA_BYTES) == 0);
                }
            }
            port_card_free(saves);
            free(part);
        }
        free(image);
    }
}

static void test_wrong(void) {
    size_t size;
    uint8_t *image;

    /* none of this game */
    format(0);
    add_save("BASLUS-12345X", &made[7], 1000, 0);
    memcpy(made[6].title + 0xC0, "\x83\x47\x83\x5E", 5); /* (a title in Japanese: only its folder is said) */
    add_save("BISLPS-54321", &made[6], 1000, 0);
    finish();
    image = image_of(1, &size);
    CHECK(port_card_read_image(image, size, whole, saves) == PORT_CARD_OK && saves->count == 0 && saves->others == 2 &&
          strcmp(saves->other_names[1], "BISLPS-54321") == 0);
    port_card_free(saves);
    make_save(6, 1);

    /* no card: too short, another file, never formatted; and one whose first page alone is left */
    CHECK(port_card_read_image(image, 100, whole, saves) == PORT_CARD_NOT_CARD);
    CHECK(port_card_read_image(image, 528, whole, saves) == PORT_CARD_DAMAGED);
    memset(image, 0xFF, size);
    CHECK(port_card_read_image(image, size, whole, saves) == PORT_CARD_NOT_CARD);
    free(image);

    /* a save whose data is short, one that is none, and one that is there twice */
    format(0);
    add_save("BISLUS-2001501", &made[1], PORT_CARD_DATA_BYTES - 1, 1);
    made[2].data[PORT_CARD_DATA_BYTES - 1] = 0;
    add_save("BISLUS-2001502", &made[2], PORT_CARD_DATA_BYTES, 1);
    made[2].data[PORT_CARD_DATA_BYTES - 1] = 1;
    add_save("BISLUS-2001504", &made[4], PORT_CARD_DATA_BYTES, 1);
    add_save("BISLUS-2001504", &made[5], PORT_CARD_DATA_BYTES, 1);
    finish();
    image = image_of(0, &size);
    CHECK(port_card_read_image(image, size, whole, saves) == PORT_CARD_OK && saves->count == 3 && !saves->saves[0].whole &&
          !saves->saves[1].whole && is_save(&saves->saves[2], 4, 31, 1));
    port_card_free(saves);
    free(image);
}

/* ---- Files ---- */

static char where[512];

static const char *at(const char *name) {
    static char paths[4][1024];
    static int next;
    char *path = paths[next++ % 4];

    snprintf(path, sizeof(paths[0]), "%s/%s", where, name);
    return path;
}

static void write_bytes(const char *path, const void *bytes, size_t size) {
    FILE *file = fopen(path, "wb");

    if (file == NULL || fwrite(bytes, 1, size, file) != size || fclose(file) != 0) {
        fprintf(stderr, "cannot write %s\n", path);
        exit(1);
    }
}

static int holds(const char *path, const void *bytes, size_t size) {
    static uint8_t read[CLUSTERS * 1056 + 1];
    FILE *file = fopen(path, "rb");
    const size_t n = file != NULL ? fread(read, 1, sizeof(read), file) : 0;

    if (file != NULL) {
        fclose(file);
    }
    return file != NULL && n == size && memcmp(read, bytes, size) == 0;
}

static void remove_save(const char *card, const char *name) {
    char path[1024];

    for (int i = 0; i < 3; i++) {
        snprintf(path, sizeof(path), "%s/%s/%s", card, name, i == 0 ? "icon.sys" : i == 1 ? "ETERNAL.ICO" : name);
        remove(path);
    }
    snprintf(path, sizeof(path), "%s/%s", card, name);
    remove_dir(path);
}

static void test_files(void) {
    char card[600], name[32];
    uint8_t *image, title[TITLE];
    size_t size;

    make_dir(where);
    snprintf(card, sizeof(card), "%s/mc0", where);
    make_dir(card);
    for (int line = 0; line < 8; line++) {
        snprintf(name, sizeof(name), "BISLUS-200150%d", line);
        remove_save(card, name);
    }
    a_card(1);
    image = image_of(1, &size);
    write_bytes(at("Mcd001.ps2"), image, size);
    CHECK(port_card_read(at("Mcd001.ps2"), whole, saves) == PORT_CARD_OK && saves->count == 3);

    /* the first free line, never over another; the title says the new line */
    make_dir(at("mc0/BISLUS-2001500"));
    write_bytes(at("mc0/BISLUS-2001500/mine"), "mine", 4);
    CHECK(port_card_free_line(card) == 1 && port_card_held_in(card, &saves->saves[1]) == -1);
    CHECK(port_card_import(card, &saves->saves[1]) == 1);
    CHECK(port_card_held_in(card, &saves->saves[1]) == 1 && port_card_free_line(card) == 2);
    memcpy(title, made[3].title, sizeof(title));
    title[0xC0 + 0x1F] = 0x51;
    CHECK(holds(at("mc0/BISLUS-2001501/BISLUS-2001501"), made[3].data, PORT_CARD_DATA_BYTES));
    CHECK(holds(at("mc0/BISLUS-2001501/icon.sys"), title, sizeof(title)));
    CHECK(holds(at("mc0/BISLUS-2001501/ETERNAL.ICO"), made[3].icon, ICON));
    CHECK(holds(at("mc0/BISLUS-2001500/mine"), "mine", 4));
    for (int line = 2; line < 8; line++) {
        CHECK(port_card_import(card, &saves->saves[line & 1 ? 0 : 2]) == line);
    }
    CHECK(port_card_free_line(card) == -1 && port_card_import(card, &saves->saves[0]) == -1);
    CHECK(holds(at("mc0/BISLUS-2001500/mine"), "mine", 4));
    CHECK(holds(at("Mcd001.ps2"), image, size)); /* the source is as it was */
    port_card_free(saves);

    /* the port's own card is as a folder card of PCSX2 */
    CHECK(port_card_read(card, whole, saves) == PORT_CARD_OK && saves->count == 8 && !saves->saves[0].whole &&
          saves->saves[1].whole && saves->saves[1].level == 45 && saves->saves[7].icon_bytes == ICON);
    saves->saves[0].whole = 0;
    CHECK(port_card_import(card, &saves->saves[0]) == -1);
    port_card_free(saves);
    remove(at("mc0/BISLUS-2001500/mine"));
    remove_dir(at("mc0/BISLUS-2001500"));

    /* what is no card */
    make_dir(at("empty"));
    remove(at("empty/_pcsx2_superblock"));
    CHECK(port_card_read(at("empty"), whole, saves) == PORT_CARD_NOT_CARD);
    CHECK(port_card_read(at("is not there"), whole, saves) == PORT_CARD_UNREADABLE);
    write_bytes(at("empty/_pcsx2_superblock"), "x", 1);
    CHECK(port_card_read(at("empty"), whole, saves) == PORT_CARD_OK && saves->count == 0);
    write_bytes(at("text.ps2"), "not a card", 10);
    CHECK(port_card_read(at("text.ps2"), whole, saves) == PORT_CARD_NOT_CARD);
    write_bytes(at("text.ps2"), "", 0);
    CHECK(port_card_read(at("text.ps2"), whole, saves) == PORT_CARD_NOT_CARD);
    CHECK(port_card_import(at("text.ps2"), &saves->saves[0]) == -1);
    free(image);
}

/* ---- Damage ---- */

/* Bytes changed where the card's own tables are, mostly, and anywhere; sometimes cut short */
static void test_damage(int rounds) {
    size_t size, sizes[2];
    uint8_t *good[2];
    int read = 0, found = 0;

    a_card(1);
    good[0] = image_of(0, &sizes[0]);
    good[1] = image_of(1, &sizes[1]);
    for (int round = 0; round < rounds; round++) {
        const int ecc = (int)dice(2);
        const size_t page = ecc ? 528 : 512;
        uint8_t *image;

        size = dice(4) == 0 ? 1 + dice((uint32_t)sizes[ecc]) : sizes[ecc];
        image = malloc(size);
        memcpy(image, good[ecc], size);
        for (uint32_t n = 1 + dice(12); n > 0; n--) {
            const uint32_t kind = dice(8);
            /* the superblock's numbers, the FAT, a directory's entries (each has its page), anywhere */
            const size_t where_to = kind == 0   ? 0x28 + dice(0x130)
                                    : kind <= 2 ? (16 + dice(10)) * page + dice(512)
                                    : kind <= 6 ? (AREA * 2 + dice((used + 1) * 2)) * page + dice(0x60)
                                                : dice((uint32_t)size);

            if (where_to + 4 <= size) {
                switch (dice(3)) {
                case 0:
                    image[where_to] ^= (uint8_t)(1u << dice(8));
                    break;
                case 1:
                    put32(image + (where_to & ~(size_t)3), dice(2) ? 0xFFFFFFFFu - dice(4) : 0x80000000u | dice(CLUSTERS + 8));
                    break;
                default:
                    put32(image + (where_to & ~(size_t)3), state);
                }
            }
        }
        if (port_card_read_image(image, size, whole, saves) == PORT_CARD_OK) {
            read++;
            CHECK(saves->count <= PORT_CARD_SAVES);
            for (int i = 0; i < saves->count; i++) {
                found += saves->saves[i].whole;
            }
        }
        port_card_free(saves);
        free(image);
    }
    free(good[0]);
    free(good[1]);
    printf("card_import: %d damaged cards: %d still read, %d saves on them\n", rounds, read, found);
    CHECK(rounds < 100 || (read > rounds / 10 && read < rounds && found > 0));
}

int main(int argc, char **argv) {
    static const int levels[8] = {12, 3, 20, 45, 31, 7, 1, 99};

    if (argc < 2) {
        fprintf(stderr, "usage: card_import_test DIR [ROUNDS [SEED]]\n");
        return 2;
    }
    snprintf(where, sizeof(where), "%s", argv[1]);
    state = argc > 3 ? (uint32_t)strtoul(argv[3], NULL, 10) | 1u : 1u;
    saves = calloc(1, sizeof(*saves));
    for (int line = 0; line < 8; line++) {
        make_save(line, levels[line]);
    }
    test_images();
    test_wrong();
    test_files();
    test_damage(argc > 2 ? atoi(argv[2]) : 1500);
    free(saves);
    if (failures == 0) {
        printf("card_import: ok\n");
    }
    return failures != 0;
}
