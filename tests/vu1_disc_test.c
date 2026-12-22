/* The game's four VU1 programs, read from the disc, in the port's interpreter: uploaded through the DMA controller and
   VIF1 as Vu1_UploadMicroprograms sends them, then each run on a made-up strip, with what it makes compared with the
   same sums done here in C. Between them the runs go through every instruction of the four programs. A result that is
   ready later than on the PS2 shows here too, as the programs read Q, P and the clip flags as soon as they can; one
   that is ready too early does not (tests/vu1_test.c has those).
   vu1_disc_test [DISC.iso] (or ER_TEST_DISC in the environment); skipped (77) without one. Prints no program words.

   What a program takes (quadwords of VU1's memory): 0-3 the view and screen matrix, 4-7 the model's matrix, 12-15 the
   lights' directions, 16-19 their colours and the ambient light, 20 the fog (z + w / depth), 64 and 65 the glow's
   place (w: its range) and colour; at TOP the strip's GIF tag and its vertices. It makes a strip at TOP + 0x100. */
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/host.h"
#include "port/platform.h"
#include "../port/data/sha1.h"

static int failures;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                \
        }                                                              \
    } while (0)

/* ---- What vu1.c, vif1.c and dmac.c use of the port ---- */
unsigned char ee_scratchpad[0x4000];
unsigned char *ee_ram;
static uint8_t hw_pages[2][0x10000] __attribute__((aligned(16))); /* 0x10000000 the registers, 0x11000000 VU1's memory */

void *ee_hw_ptr(uint32_t ee_address) {
    return hw_pages[(ee_address >> 24) & 1] + (ee_address & 0xFFFF);
}
void *ee_static_ptr_of(EEWord word) {
    fprintf(stderr, "no memory at %08X\n", word);
    exit(1);
}
static int kicks;
void port_gs_gif(int path, const void *data, size_t bytes) {
    (void)data;
    (void)bytes;
    kicks += path == 1;
}
void port_fatal(const char *file, int line, const char *format, ...) {
    va_list args;

    fprintf(stderr, "%s:%d: ", file, line);
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputc('\n', stderr);
    exit(1);
}
void port_todo(const char *what, const char *file, int line) {
    fprintf(stderr, "%s:%d: %s\n", file, line, what);
    failures++;
}

/* ---- The program on the disc ---- */
#define PROGRAM_LSN 1100001u
#define PROGRAM_SIZE 2485924u
static const char program_sha1[] = "6087a8cadb7538a849a4f5760502a39daa6a12af";
#define VU_DATA 0x352770u /* .vudata: the four programs' DMA chains */
#define VU_DATA_END 0x353E00u

static int read_program(FILE *disc, unsigned char *program) {
#ifdef _WIN32
    int found = _fseeki64(disc, (long long)PROGRAM_LSN * 2048, SEEK_SET) == 0;
#else
    int found = fseeko(disc, (off_t)PROGRAM_LSN * 2048, SEEK_SET) == 0;
#endif
    char sha1[41];

    if (!found || fread(program, 1, PROGRAM_SIZE, disc) != PROGRAM_SIZE) {
        return 0;
    }
    port_sha1_text(program, PROGRAM_SIZE, sha1);
    return strcmp(sha1, program_sha1) == 0;
}

/* .vudata at its PS2 address in game RAM, so the chains' tags are where the PS2 has them */
static int load_vu_data(const unsigned char *program) {
    uint32_t headers, i;
    uint16_t count;

    memcpy(&headers, program + 28, 4);
    memcpy(&count, program + 44, 2);
    for (i = 0; i < count; i++) {
        uint32_t h[8];

        memcpy(h, program + headers + i * 32, 32);
        if (h[0] == 1 && h[2] <= VU_DATA && VU_DATA_END <= h[2] + h[4]) {
            memcpy(ee_ram + VU_DATA, program + h[1] + (VU_DATA - h[2]), VU_DATA_END - VU_DATA);
            return 1;
        }
    }
    return 0;
}

/* SEND_VU1_PROGRAM (game/gfx/vu1_upload.c) */
static void send_program(uint32_t address) {
    *(uint32_t *)ee_hw_ptr(0x10009030) = address;                     /* D1_TADR */
    *(uint32_t *)ee_hw_ptr(0x10009020) = 0;                           /* D1_QWC */
    *(uint32_t *)ee_hw_ptr(0x10009000) = 0x100 | 0x40 | 1 << 2 | 0x1; /* STR, TTE, a chain, from memory */
    port_dmac_wake();
    CHECK((*(uint32_t *)ee_hw_ptr(0x10009000) & 0x100) == 0);
}

/* Each program's place in micro memory and its length in pairs, as its MPG says */
enum { GLOW, LIT, PLAIN, PLACES }; /* vu1_microprogram_0 to 3 */
static const struct {
    uint32_t chain, start, pairs;
} programs[4] = {
    {0x352770, 0x400, 220}, {0x352E80, 0x200, 167}, {0x3533F0, 0x000, 148}, {0x3538D0, 0x600, 146}};

static void check_upload(void) {
    const uint8_t *micro = port_vu1_micro();
    uint32_t p, i, used = 0;

    /* in the game's order. Each chain but the last two has no END tag of its own: it runs on through the programs
       after it, as on the PS2, so .vudata must stay in one piece. */
    send_program(programs[1].chain);
    send_program(programs[2].chain);
    send_program(programs[0].chain);
    send_program(programs[3].chain);
    for (p = 0; p < 4; p++) {
        /* the MPG's data follows a tag, the tag's own NOP and the MPG code */
        const uint8_t *from = ee_ram + programs[p].chain + 0x30;

        CHECK(memcmp(micro + programs[p].start * 8, from, programs[p].pairs * 8) == 0);
        used += programs[p].pairs * 8;
    }
    for (i = 0; i < 0x4000; i++) {
        uint32_t pair = i / 8;
        int inside = 0;

        for (p = 0; p < 4; p++) {
            inside |= pair >= programs[p].start && pair < programs[p].start + programs[p].pairs;
        }
        if (!inside && micro[i] != 0) {
            CHECK(!"nothing is written outside the programs");
            break;
        }
    }
    printf("programs: 4, %u bytes, as the disc has them\n", used);
}

/* ---- The strips ---- */
#define VERTICES 7
#define FAR_AWAY 3 /* the vertex that is off the screen's side */
typedef float Matrix[4][4]; /* columns */

static const Matrix screen = {{512, 0, 0, 0}, {0, 448, 0, 0}, {2048, 2048, 1000, 1}, {0, 0, 65536, 0}};
/* a turn about y (3-4-5), at (1, -2, 40) */
static const Matrix model = {{0.8f, 0, -0.6f, 0}, {0, 1, 0, 0}, {0.6f, 0, 0.8f, 0}, {1, -2, 40, 1}};
static const Matrix lights = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0.5f, -1, 0}, {0, 0, 0, 1}};
static const Matrix colours = {{0.5f, 0.25f, 0.125f, 0}, {0.25f, 0.5f, 0, 0}, {0, 0.25f, 1, 0}, {0.25f, 0.125f, 0.5f, 0}};
static const float fog[4] = {0, 0, 300, -4000};
static const float glow_place[4] = {3, -1, 38, 16};
static const float glow_colour[4] = {200, 100, 50, 0};

typedef struct {
    float place[4], normal[4], st[4], colour[4];
} Vertex;
static Vertex strip[2][VERTICES];

static void make_strips(void) {
    static const float normals[4][4] = {{0, 0, -1, 0}, {0.6f, 0.8f, 0, 0}, {-0.8f, 0, -0.6f, 0}, {0, 1, 0, 0}};
    int b, i;

    for (b = 0; b < 2; b++) {
        for (i = 0; i < VERTICES; i++) {
            Vertex *v = &strip[b][i];
            float x = (float)(i * 3 - 9) + 0.25f * (float)b, y = (float)((i & 1) * 5) - 1.5f, z = (float)(i * i) * 0.5f;

            v->place[0] = i == FAR_AWAY ? 60 : x;
            v->place[1] = y;
            v->place[2] = z;
            v->place[3] = 1;
            memcpy(v->normal, normals[(i + b) & 3], 16);
            v->st[0] = 0.125f * (float)i;
            v->st[1] = 0.25f * (float)(i & 1) + 0.5f;
            v->st[2] = 1;
            v->colour[0] = (float)(20 * i + 40);
            v->colour[1] = (float)(200 - 10 * i);
            v->colour[2] = (float)(90 + b);
            v->colour[3] = 128;
        }
    }
}

static void multiply(double out[4], const Matrix m, const double v[4]) {
    int r;

    for (r = 0; r < 4; r++) {
        out[r] = m[0][r] * v[0] + m[1][r] * v[1] + m[2][r] * v[2] + m[3][r] * v[3];
    }
}

static int near(double is, double should, double by) {
    return fabs(is - should) <= by;
}

/* One vertex of the strip made: {S T Q, colour, place} or, from the fourth program, {colour, place} */
static void check_vertex(int kind, const Vertex *v, int adc, const uint32_t *made) {
    double place[4], in_world[4], on_screen[4], fogged;
    const uint32_t *xyz = made + (kind == PLACES ? 4 : 8);
    int before = failures, f;

    for (f = 0; f < 4; f++) {
        place[f] = v->place[f];
    }
    multiply(in_world, model, place);
    multiply(on_screen, screen, in_world);
    CHECK(near((int32_t)xyz[0], on_screen[0] / on_screen[3] * 16, 1.5));
    CHECK(near((int32_t)xyz[1], on_screen[1] / on_screen[3] * 16, 1.5));
    CHECK(near((int32_t)xyz[2], on_screen[2] / on_screen[3] * 16, 1.5));
    CHECK(((xyz[3] >> 15) & 1) == (uint32_t)adc);
    if (kind == PLACES) {
        CHECK((made[0] & 0xFF) == 240 && (made[1] & 0xFF) == 240 && (made[2] & 0xFF) == 240 && made[3] == 0);
    } else {
        float st[4];
        double colour[4];

        fogged = fog[2] + fog[3] / on_screen[3];
        fogged = fogged < 0 ? 0 : fogged > 255 ? 255 : fogged;
        CHECK(near((xyz[3] & 0x7FFF) / 16.0, fogged, 0.1));
        memcpy(st, made, 16);
        for (f = 0; f < 3; f++) {
            CHECK(near(st[f], v->st[f] / on_screen[3], 1e-7));
        }
        for (f = 0; f < 4; f++) {
            colour[f] = v->colour[f];
        }
        if (kind != PLAIN) {
            double turned[4], light[4], lit[4], normal[4];

            for (f = 0; f < 4; f++) {
                normal[f] = f < 3 ? v->normal[f] : 0;
            }
            multiply(turned, model, normal);
            multiply(light, lights, turned);
            for (f = 0; f < 4; f++) {
                light[f] = f == 3 ? 1 : light[f] > 0 ? light[f] : 0;
            }
            multiply(lit, colours, light);
            for (f = 0; f < 3; f++) {
                colour[f] *= lit[f];
            }
            colour[3] = 128;
        }
        if (kind == GLOW) {
            /* the distance in the model's space, which for a turn about one axis is the world's */
            double dx = in_world[0] - glow_place[0], dy = in_world[1] - glow_place[1], dz = in_world[2] - glow_place[2];
            double left = 1 - sqrt(dx * dx + dy * dy + dz * dz) / glow_place[3];

            for (f = 0; f < 3 && left > 0; f++) {
                colour[f] += glow_colour[f] * left;
            }
        }
        for (f = 0; f < 4; f++) {
            CHECK(near((int32_t)made[4 + f], colour[f] > 255 ? 255 : floor(colour[f]), 1));
        }
    }
    if (failures != before) {
        fprintf(stderr, "  program %d, vertex %d\n", kind, (int)(v - strip[v >= strip[1]]));
    }
}

static void code(uint32_t word) {
    port_vif1_feed(&word, 1);
}

static void unpack(uint32_t address, const void *qwords, uint32_t count) {
    code(0x6C000000u | count << 16 | address); /* V4-32 */
    port_vif1_feed(qwords, count * 4);
}

static void check_program(int kind) {
    const uint32_t top[2] = {0x50, 0x200};
    uint32_t stride = kind == PLAIN ? 3 : 4, regs = kind == PLACES ? 2 : 3;
    uint32_t setup = kind == PLAIN ? 11 : 9; /* the packet kicked before the strip, sent with it */
    uint32_t drawn = 0;
    int b, i;

    code(0x01000404); /* STCYCL 4, 4 */
    code(0x03000000 | top[0]);
    code(0x02000000 | (top[1] - top[0]));
    unpack(0, screen, 4);
    unpack(4, model, 4);
    unpack(12, lights, 4);
    unpack(16, colours, 4);
    unpack(20, fog, 1);
    unpack(64, glow_place, 1);
    unpack(65, glow_colour, 1);
    kicks = 0;
    for (b = 0; b < 2; b++) {
        uint32_t tag[4] = {VERTICES | 0x8000, regs << 28, 0x412, 0}, nothing[4] = {0x8000, 0, 0, 0};
        const uint32_t *made;

        unpack(0x8000, tag, 1);
        for (i = 0; i < VERTICES; i++) {
            const Vertex *v = &strip[b][i];
            uint32_t at = 0x8001 + (uint32_t)i * stride;

            unpack(at++, v->place, 1);
            if (stride == 4) {
                unpack(at++, v->normal, 1);
            }
            unpack(at++, v->st, 1);
            unpack(at, v->colour, 1);
        }
        unpack(0x8100, nothing, 1);
        code(b == 0 ? 0x14000000 | programs[kind].start : 0x17000000); /* MSCAL, then MSCNT for the next buffer */
        made = (const uint32_t *)(port_vu1_data() + (top[b] + 0x100 + setup) * 16);
        CHECK(memcmp(made, tag, 16) == 0);
        /* The fourth program has a fault of its own: its strip begins with a vertex left over from before, and the last
           one is not made (the place before it comes twice). No model on the disc starts that program. */
        made += 4 + (kind == PLACES ? 8 : 0);
        for (i = 0; i < VERTICES - (kind == PLACES); i++) {
            int adc = i >= FAR_AWAY && i < FAR_AWAY + 3; /* the triangles that vertex is in are not drawn */

            check_vertex(kind, &strip[b][i], adc, made + (uint32_t)i * regs * 4);
            drawn += !adc;
        }
    }
    CHECK(kicks == 4);
    printf("program %d: %d vertices as computed here, %u drawn\n", kind, 2 * (VERTICES - (kind == PLACES)), drawn);
}

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : getenv("ER_TEST_DISC");
    unsigned char *program = malloc(PROGRAM_SIZE);
    FILE *disc;
    int kind;

    if (path == NULL || path[0] == 0) {
        printf("skipped: no disc given (ER_TEST_DISC)\n");
        free(program);
        return 77;
    }
    disc = fopen(path, "rb");
    ee_ram = calloc(1, 0x400000);
    if (disc == NULL || program == NULL || ee_ram == NULL || !read_program(disc, program) || !load_vu_data(program)) {
        fprintf(stderr, "cannot read the US version's program from the disc image\n");
        return 1;
    }
    fclose(disc);
    free(program);
    port_vu1_reset();
    port_vif1_reset();
    check_upload();
    make_strips();
    for (kind = 0; kind < 4; kind++) {
        check_program(kind);
    }
    free(ee_ram);
    if (failures == 0) {
        printf("vu1_disc: OK\n");
    }
    return failures != 0;
}
