/* The game's kinds of data, made up here, through the bridge and the renderer, and the pictures checked by number.
 * Exit 77: no Vulkan 1.3 here (a failure when ER_RENDER_NEEDS_GPU is set). */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bridge.h"
#include "port/gs_backend.h"
#include "port/platform.h"
#include "port/savestate.h"

PortOptions port_options;

void port_log(const char *fmt, ...) {
    va_list args;

    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    fputc('\n', stderr);
}

static int checks, failures;

#define CHECK(ok, ...)                                                                                                 \
    do {                                                                                                               \
        checks++;                                                                                                      \
        if (!(ok)) {                                                                                                   \
            failures++;                                                                                                \
            printf("%s:%d: ", __FILE__, __LINE__);                                                                     \
            printf(__VA_ARGS__);                                                                                       \
            printf("\n");                                                                                              \
        }                                                                                                              \
    } while (0)

static uint32_t picture[PORT_GS_FRAME_PIXELS];
static uint32_t width, height;

static void take(void) {
    native_frame_end();
    CHECK(port_native_picture(1, picture, &width, &height) && width == 640 && height == 224, "no picture");
}

static int near_to(int x, int y, int r, int g, int b) {
    uint32_t c = picture[(uint32_t)y * 640 + (uint32_t)x];

    return abs((int)(c & 255) - r) <= 1 && abs((int)(c >> 8 & 255) - g) <= 1 && abs((int)(c >> 16 & 255) - b) <= 1;
}

#define PIXEL(x, y, r, g, b)                                                                                           \
    CHECK(near_to(x, y, r, g, b), "%d,%d is %06X (blue green red), not %d %d %d", x, y,                                \
          (unsigned)(picture[(y) * 640 + (x)] & 0xFFFFFF), r, g, b)

/* ---- Made-up data ---- */

/* A TEX0: T32 or so of 8 x 8 at a block. */
static uint64_t tex0_of(uint32_t block, uint32_t format, int own_alpha, int decal) {
    return block | 1ull << 14 | (uint64_t)format << 20 | 3ull << 26 | 3ull << 30 | (uint64_t)own_alpha << 34 |
           (uint64_t)decal << 35;
}

static void load_plain(uint32_t block, uint32_t texel) {
    uint32_t texels[64];

    for (int i = 0; i < 64; i++) {
        texels[i] = texel;
    }
    native_upload((int)block, 1, 0, 0, 0, 8, 8, texels);
}

static uint8_t data[1 << 16];
static size_t used;

static void put(const void *p, size_t n) {
    memcpy(data + used, p, n);
    used += n;
}

static void put_words(uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    const uint32_t w[4] = {a, b, c, d};

    put(w, 16);
}

static void put_pair(uint64_t value, uint64_t address) {
    put(&value, 8);
    put(&address, 8);
}

static void put_floats(float a, float b, float c, float d) {
    const float f[4] = {a, b, c, d};

    put(f, 16);
}

/* A strip of an OMD's packet; its corners at z 0, `rgb` for all but the last, whose colour is `last`. */
static void put_strip(uint32_t prim, uint64_t tex0, bool tex1_first, const float (*at)[2], uint32_t n, const float *rgb,
                      const float *last) {
    put_words(0x10000000 | (n * 4 + 5), 0, 0, 0);
    put_words(0, 0, 0, 0);
    put_words(0x8003, 0x10000000, 0xE, 0);
    if (tex1_first) {
        put_pair(0x60, 0x14);
        put_pair(tex0, 0x06);
    } else {
        put_pair(tex0, 0x06);
        put_pair(0x60, 0x14);
    }
    put_pair(0, 0x08);
    put_words(0, 0, 0, 0);
    put_words(0x8000 | n, prim << 15 | 0x30004000, 0x412, 0);
    for (uint32_t i = 0; i < n; i++) {
        const float *c = i + 1 == n ? last : rgb;

        put_floats(at[i][0], at[i][1], 0, 1);
        put_floats(0, 0, -1, 0);
        put_floats(0.5f, 0.5f, 1, 0);
        put_floats(c[0], c[1], c[2], 128);
    }
    put_words(0, 0, 0, 0x14000200);
}

static void put_mesh_head(void) {
    for (int i = 0; i < 3; i++) {
        put_words(0, 0, 0, 0);
    }
}

/* 512 units before the eye a unit is a pixel across and half a line down. */
static const float view[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 512, 1}};
static const float screen[4][4] = {{512, 0, 0, 0}, {0, 256, 0, 0}, {2048, 2048, -256, 1}, {0, 0, 16777471.0f, 0}};
static const float unit[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
/* No light but the ambient's, 1: a colour comes out as it is. */
static const float no_light[4][4], ambient[4][4] = {{0}, {0}, {0}, {1, 1, 1, 0}};

static void begin(void) {
    native_frame_begin(0x80302010, 0x70FF5, 0);
    native_test(1, 0x70FF5);
    native_test(2, 0x70FF5);
    native_alpha(1, 0x44);
    native_alpha(2, 0x44);
    native_camera(view, screen);
}

static NativeModel model_of(const char *tag, const void *owner, uint32_t parts, const float *const *bones) {
    NativeModel m = {0};

    m.tag = tag;
    m.owner = owner;
    m.context = 1;
    m.part_count = parts;
    m.bones = bones;
    m.light = no_light;
    m.colours = ambient;
    m.fog[0] = 255;
    return m;
}

/* ---- The tests ---- */

static void test_state(void) {
    BridgeState s = bridge_state_of(0x44, 0x70FF5, PRIM_BLEND);

    CHECK(s.blend == RENDER_OVER && s.holes == RENDER_HOLES_CUT && s.depth == RENDER_DEPTH_GREATER && s.depth_write &&
              !s.nothing,
          "the game's usual state");
    s = bridge_state_of(0x44, 0x70FF5, 0);
    CHECK(s.blend == RENDER_OPAQUE, "no blend without the PRIM's bit");
    s = bridge_state_of(0x48, 0x70FF5, PRIM_BLEND);
    CHECK(s.blend == RENDER_ADD, "add");
    s = bridge_state_of(0x4000000068ull, 0x70FF5, PRIM_BLEND);
    CHECK(s.blend == RENDER_ADD_FIX && s.fix == 0.5f, "add by a constant");
    s = bridge_state_of(0x2000000021ull, 0x70FF5, PRIM_BLEND);
    CHECK(s.blend == RENDER_MIX_FIX && s.fix == 0.25f, "mix by a constant");
    s = bridge_state_of(0x2000000064ull, 0x70FF5, PRIM_BLEND);
    CHECK(s.blend == RENDER_MIX_FIX && s.fix == 0.75f, "the same mix from the other side");
    s = bridge_state_of(0x42, 0x70FF5, PRIM_BLEND);
    CHECK(s.blend == RENDER_SUBTRACT, "subtract");
    s = bridge_state_of(0x0A, 0x70FF5, PRIM_BLEND);
    CHECK(s.blend == RENDER_OPAQUE, "the source as it is");
    s = bridge_state_of(0x44, 0x71FF5, 0);
    CHECK(s.holes == RENDER_HOLES_KEEP_DEPTH && s.depth_write, "holes that leave Z alone");
    s = bridge_state_of(0x44, 0x71FF1, 0);
    CHECK(!s.depth_write && s.holes == RENDER_HOLES_DRAWN && !s.nothing, "colour only");
    s = bridge_state_of(0x44, 0x70FF1, 0);
    CHECK(s.nothing, "a test that nothing passes");
    s = bridge_state_of(0x44, 0x10000, 0);
    CHECK(s.nothing, "a depth test that nothing passes");
    s = bridge_state_of(0x44, 0x30000, 0);
    CHECK(s.depth == RENDER_DEPTH_ALWAYS && !s.nothing, "no depth test");
    s = bridge_state_of(0x44, 0x50000, 0);
    CHECK(s.depth == RENDER_DEPTH_GEQUAL, "not further");
}

static void test_packet(void) {
    static const float left[4][2] = {{-200, -100}, {-200, 100}, {-100, -100}, {-100, 100}};
    /* a fan of a hexagon's half: as a strip it would leave a gap */
    static const float fan[5][2] = {{0, 100}, {-60, 0}, {-30, -100}, {30, -100}, {60, 0}};
    static const float right[4][2] = {{100, -100}, {100, 100}, {200, -100}, {200, 100}};
    static const float red[3] = {200, 0, 0}, green[3] = {0, 200, 0}, blue[3] = {0, 0, 200};
    static const uint8_t slots[2][16] = {{[10] = 2}, {[10] = 1}};
    float moved[4][4];
    const float *bones[2] = {&unit[0][0], &moved[0][0]};
    NativeModel m = model_of("packet", slots, 2, bones);
    NativeDrawStats before, after;

    memcpy(moved, unit, sizeof moved);
    load_plain(0x2300, 0x80404040); /* half of 128 */
    used = 0;
    put_mesh_head();
    put_strip(PRIM_STRIP | PRIM_SMOOTH, 0, false, left, 4, red, red);
    put_strip(PRIM_FAN | PRIM_SMOOTH, 0, true, fan, 5, green, green);
    put_mesh_head();
    put_strip(PRIM_STRIP | PRIM_TEXTURED | PRIM_SMOOTH, tex0_of(0x2300, 0, 1, 0), true, right, 4, blue, blue);

    begin();
    native_packet(&m, slots, data);
    take();
    PIXEL(170, 112, 200, 0, 0);
    PIXEL(320, 70, 0, 200, 0);
    PIXEL(350, 105, 0, 200, 0);
    PIXEL(290, 105, 0, 200, 0);
    PIXEL(470, 112, 0, 0, 100);
    PIXEL(400, 112, 0x10, 0x20, 0x30);

    /* the same data for another thing, moved; and a part hidden */
    native_draw_stats(&before);
    begin();
    moved[3][0] = 40;
    native_packet(&m, slots, data);
    m.owner = bones;
    bones[0] = NULL;
    moved[3][0] = -300;
    moved[3][2] = -10;
    native_packet(&m, slots, data);
    take();
    native_draw_stats(&after);
    CHECK(after.made == before.made, "data seen before made a new mesh");
    CHECK(after.draws == before.draws + 2, "two draws, not %u", after.draws - before.draws);
    PIXEL(430, 112, 0x10, 0x20, 0x30);
    PIXEL(550, 112, 0, 0, 100);
    PIXEL(170, 112, 0, 0, 100);
}

/* Data changed in place between two draws of one frame, and in every frame. */
static void test_edits(void) {
    static const float at[4][2] = {{-200, -100}, {-200, 100}, {-100, -100}, {-100, 100}};
    static const float red[3] = {200, 0, 0};
    static const uint8_t slots[1][16] = {{[10] = 1}};
    float moved[4][4], colour[4] = {0, 200, 0, 128};
    const float *bones[1] = {&moved[0][0]};
    NativeModel m = model_of("edits", slots, 1, bones);
    NativeDrawStats before, after;

    memcpy(moved, unit, sizeof moved);
    used = 0;
    put_mesh_head();
    put_strip(PRIM_STRIP | PRIM_SMOOTH, 0, false, at, 4, red, red);
    native_checks(1);
    native_draw_stats(&before);
    begin();
    native_packet(&m, slots, data);
    for (int i = 0; i < 4; i++) {
        memcpy(data + 0x30 + 0x80 + i * 0x40 + 0x30, colour, 16);
    }
    moved[3][0] = 300;
    m.pass = 1;
    native_packet(&m, slots, data);
    /* (the head the game writes its matrices to is no part of the content) */
    memset(data, 0x55, 0x30);
    native_packet(&m, slots, data);
    take();
    native_draw_stats(&after);
    PIXEL(170, 112, 200, 0, 0);
    PIXEL(470, 112, 0, 200, 0);
    CHECK(after.changed == before.changed + 1, "%u changes found, not 1", after.changed - before.changed);
    CHECK(after.made == before.made + 2, "%u meshes made, not 2", (unsigned)(after.made - before.made));
    for (int f = 0; f < 100; f++) {
        colour[2] = (float)f;
        memcpy(data + 0x30 + 0x80 + 0x30, colour, 16);
        begin();
        native_packet(&m, slots, data);
        native_frame_end();
    }
    native_draw_stats(&after);
    CHECK(after.models < 40, "%u meshes kept after a hundred new ones", after.models);
    native_checks(0);
}

static void test_shading(void) {
    static const float left[4][2] = {{-200, -100}, {-200, 100}, {-100, -100}, {-100, 100}};
    static const float middle[4][2] = {{-50, -100}, {-50, 100}, {50, -100}, {50, 100}};
    static const float right[4][2] = {{100, -100}, {100, 100}, {200, -100}, {200, 100}};
    static const float red[3] = {200, 0, 0}, blue[3] = {0, 0, 200};
    static const uint8_t slots[1][16] = {{[10] = 3}};
    const float *bones[1] = {&unit[0][0]};
    NativeModel m = model_of("shading", slots, 1, bones);

    load_plain(0x2310, 0x20405060); /* (its alpha is to be left out) */
    used = 0;
    put_mesh_head();
    /* one colour a triangle, the last corner's */
    put_strip(PRIM_STRIP, 0, false, left, 4, red, blue);
    /* the texture's colour whatever the vertex's */
    put_strip(PRIM_STRIP | PRIM_TEXTURED | PRIM_SMOOTH, tex0_of(0x2310, 0, 0, 1), false, middle, 4, red, red);
    /* one that blends among those that do not: half of it and half the clear colour */
    put_strip(PRIM_STRIP | PRIM_TEXTURED | PRIM_SMOOTH | PRIM_BLEND, tex0_of(0x2320, 0, 1, 0), false, right, 4, red,
              red);
    load_plain(0x2320, 0x40808080);
    begin();
    native_packet(&m, slots, data);
    take();
    PIXEL(130, 70, 200, 0, 0);
    PIXEL(210, 155, 0, 0, 200);
    PIXEL(320, 112, 0x60, 0x50, 0x40);
    PIXEL(470, 112, 108, 0x10, 0x18);

    /* additive by the context's ALPHA: the opaque strips do not care */
    begin();
    native_alpha(1, 0x4000000068ull);
    native_packet(&m, slots, data);
    take();
    PIXEL(320, 112, 0x60, 0x50, 0x40);
    PIXEL(470, 112, 116, 0x20, 0x30);
}

typedef struct {
    uint16_t place, normal;
    uint32_t pad;
    float st[2];
    uint32_t more[4];
} StripVertex;

typedef struct {
    uint16_t count, pad[2], prim;
    uint64_t tex0, unused, tex1;
    StripVertex at[5];
} Strip5;

static Strip5 strip_of(uint32_t prim, uint64_t tex0, uint32_t n) {
    Strip5 s = {0};

    s.count = (uint16_t)n;
    s.prim = (uint16_t)prim;
    s.tex0 = tex0;
    s.tex1 = 0x60;
    for (uint32_t i = 0; i < n; i++) {
        s.at[i].place = (uint16_t)i;
        s.at[i].st[0] = s.at[i].st[1] = 0.5f;
    }
    return s;
}

static void test_strips(void) {
    static const float verts[4][4] = {{-200, -100, 0, 1}, {-200, 100, 0, 1}, {-100, -100, 0, 1}, {-100, 100, 0, 1}};
    static const float norms[1][4] = {{0, 0, -1, 0}};
    static const float yellow[4] = {200, 200, 0, 128};
    static const float from_the_eye[4][4] = {{0}, {0}, {-1, 0, 0, 0}}, red_light[4][4] = {{1, 0, 0, 0}};
    static const float bent[2][4] = {{-0.6f, 0, -0.8f, 0}, {0.6f, 0, -0.8f, 0}};
    static const uint8_t shines = 1, first_shines[2] = {1, 0};
    float nearer[4][4];
    NativePart pair[2];
    static uint32_t halves[64];
    static const float two_norms[2][4] = {{0, 0, -1, 0}, {0, 0, -1, 0}};
    static const float one_place[4][4] = {{-200, -100, 0, 1}, {-200, -100, 0, 1}, {-200, 100, 0, 1}, {-200, 100, 0, 1}};
    float linked[4][4];
    const float *bones[2] = {&unit[0][0], &unit[0][0]};
    Strip5 strip = strip_of(PRIM_STRIP | PRIM_SMOOTH, 0, 4), flat = strip_of(PRIM_STRIP, 0, 4);
    NativePart part = {&strip, 1, verts, 4, norms, 1, 0, 0, NULL};
    NativeModel m = model_of("strips", verts, 1, bones);
    NativeDrawStats before, after;

    begin();
    native_strips_colour(&m, &part, yellow, 0, 0);
    take();
    PIXEL(170, 112, 200, 200, 0);
    PIXEL(270, 112, 0x10, 0x20, 0x30);

    /* the first two corners follow another bone, 300 to the right: the quad turns over and lies from there */
    memcpy(linked, unit, sizeof linked);
    linked[3][0] = 300;
    part.link = &linked[0][0];
    part.link_verts = 2;
    begin();
    native_strips_lit(&m, &part, 0);
    take();
    PIXEL(270, 112, 128, 128, 128);
    PIXEL(170, 112, 0x10, 0x20, 0x30);

    /* the normals' own count says which of them the other bone turns, whatever moves the place: here it turns them away
       from the light */
    memcpy(linked, unit, sizeof linked);
    linked[0][0] = linked[2][2] = -1;
    part.link_verts = 0;
    m.light = from_the_eye;
    m.colours = red_light;
    begin();
    native_strips_lit(&m, &part, 0);
    take();
    PIXEL(170, 112, 128, 0, 0);
    part.link_norms = 1;
    begin();
    native_strips_lit(&m, &part, 0);
    take();
    PIXEL(170, 112, 0, 0, 0);
    /* a flat strip's triangle is lit by its last corner's normal, turned by that normal's bone; and corners at one place
       under two bones are two places */
    flat.at[0].normal = flat.at[1].normal = flat.at[2].normal = 1;
    part.strips = &flat;
    part.norms = two_norms;
    part.norm_count = 2;
    begin();
    native_strips_lit(&m, &part, 0);
    take();
    PIXEL(130, 80, 128, 0, 0);
    PIXEL(210, 150, 0, 0, 0);
    linked[0][0] = linked[2][2] = 1;
    linked[3][0] = 100;
    part.link_verts = 1;
    part.link_norms = 0;
    part.verts = one_place;
    begin();
    native_strips_lit(&m, &part, 0);
    take();
    PIXEL(150, 80, 128, 0, 0);
    part.strips = &strip;
    part.norms = norms;
    part.norm_count = 1;
    part.verts = verts;
    m.light = no_light;
    m.colours = ambient;
    memcpy(linked, unit, sizeof linked);
    linked[3][0] = 300;
    part.link_verts = 2;

    /* a normal past the last is held, and counted */
    strip.at[2].normal = 7;
    native_draw_stats(&before);
    begin();
    native_strips_lit(&m, &part, 0);
    take();
    native_draw_stats(&after);
    CHECK(after.mended == before.mended + 1, "a normal past the list");
    PIXEL(270, 112, 128, 128, 128);

    /* the second pass of a shining model: over the first by its Z, half of it by the fog's F */
    load_plain(0x2330, 0x80000000 | 0xFF); /* red */
    part.link_verts = 0;
    strip.at[2].normal = 0;
    begin();
    native_strips_environment(&m, &part, 0, tex0_of(0x2330, 0, 1, 0), &shines);
    take();
    PIXEL(170, 112, 253, 1, 1);

    /* each corner reflects its own way, also where the triangle's light is its last corner's: left the texture's left */
    for (int i = 0; i < 64; i++) {
        halves[i] = i % 8 < 4 ? 0x800000FF : 0x80FF0000;
    }
    native_upload(0x2330, 1, 0, 0, 0, 8, 8, halves);
    flat.at[0].normal = flat.at[1].normal = 0;
    flat.at[2].normal = flat.at[3].normal = 1;
    part.strips = &flat;
    part.norms = bent;
    part.norm_count = 2;
    part.link_verts = 0;
    begin();
    native_strips_environment(&m, &part, 0, tex0_of(0x2330, 0, 1, 0), &shines);
    take();
    PIXEL(125, 80, 253, 1, 1);
    PIXEL(212, 65, 1, 1, 253);

    /* the shine lies 125 before its part: a part drawn after it and 1,000 nearer hides it (Z is 32,512 here and grows by
       64 a unit) */
    for (int i = 0; i < 4; i++) {
        memcpy(nearer[i], verts[i], sizeof nearer[i]);
        nearer[i][2] = -16;
    }
    pair[0] = pair[1] = part;
    pair[0].strips = pair[1].strips = &strip;
    pair[0].norms = pair[1].norms = norms;
    pair[0].norm_count = pair[1].norm_count = 1;
    pair[1].verts = nearer;
    m.part_count = 2;
    begin();
    native_strips_environment(&m, pair, 0, tex0_of(0x2330, 0, 1, 0), first_shines);
    take();
    PIXEL(150, 80, 128, 128, 128);
}

/* A part of a person's model that reaches past all sides of the screen, 64 units before the eye, is left out; one with
 * a corner on the screen stays, and so does one off to a side, which a wide picture may show. */
static void test_near(void) {
    static const float verts[4][4] = {{-200, -100, 0, 1}, {-200, 100, 0, 1}, {200, -100, 0, 1}, {200, 100, 0, 1}};
    static const float norms[1][4] = {{0, 0, -1, 0}};
    static const struct {
        float right, z;
        bool drawn;
        const char *what;
    } cases[] = {{0, -448, false, "around the eye"}, {0, -100, true, "all on the screen"},
                 {180, -256, true, "a corner on the screen"}, {300, -448, true, "off to the right"},
                 {0, -600, false, "behind the eye"}, {0, -500, false, "nearer than 16 units"}};
    Strip5 strip = strip_of(PRIM_STRIP | PRIM_SMOOTH, 0, 4);
    NativePart part = {&strip, 1, verts, 4, norms, 1, 0, 0, NULL};

    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        float place[4][4];
        const float *bones[1] = {&place[0][0]};
        NativeModel m = model_of("actor", verts, 1, bones);
        RenderStats stats;

        memcpy(place, unit, sizeof place);
        place[3][0] = cases[i].right;
        place[3][2] = cases[i].z;
        begin();
        native_strips_lit(&m, &part, 0);
        take();
        render_stats(&stats);
        CHECK((stats.instances != 0) == cases[i].drawn, "a part %s: %u drawn", cases[i].what, stats.instances);
    }
}

/* The effects' drawers: each leaves out the whole parts that its own does in the game, and a triangle with a corner behind
 * the eye goes from the played picture too, where a wall's is cut. */
static void test_effects(void) {
    static const float verts[4][4] = {{-200, -100, 0, 1}, {-200, 100, 0, 1}, {200, -100, 0, 1}, {200, 100, 0, 1}};
    static const float yellow[4] = {200, 200, 0, 128};
    static const struct {
        const char *tag;
        int leaves;
        float slope, z, fog;
        bool drawn;
        const char *what;
    } cases[] = {{"particle", NATIVE_LEAVES_NONE, 0, -448, 255, true, "around the eye, textured"},
                 {"particle", NATIVE_LEAVES_NONE, 0, -100, -255, true, "beyond the fog, textured"},
                 {"particle", NATIVE_LEAVES_FOGGED, 0, -448, 255, true, "around the eye, fogged"},
                 {"particle", NATIVE_LEAVES_FOGGED, 0, -100, -255, false, "beyond the fog, fogged"},
                 {"particle", NATIVE_LEAVES_OUTSIDE, 0, -448, 255, false, "around the eye, projected"},
                 {"particle", NATIVE_LEAVES_OUTSIDE, 0, -100, -255, true, "beyond the fog, projected"},
                 {"particle", NATIVE_LEAVES_NONE, -1.5f, -300, 255, false, "with two corners behind the eye"},
                 {"slot", NATIVE_LEAVES_NONE, -1.5f, -300, 255, true, "of a wall with two corners behind the eye"}};
    Strip5 strip = strip_of(PRIM_STRIP | PRIM_SMOOTH, 0, 4);
    NativePart part = {&strip, 1, verts, 4, NULL, 0, 0, 0, NULL};

    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        float place[4][4];
        const float *bones[1] = {&place[0][0]};
        NativeModel m = model_of(cases[i].tag, verts, 1, bones);

        memcpy(place, unit, sizeof place);
        place[0][2] = cases[i].slope;
        place[3][2] = cases[i].z;
        m.leaves = cases[i].leaves;
        m.fog[0] = cases[i].fog;
        begin();
        native_strips_colour(&m, &part, yellow, 0, 0);
        native_frame_end();
        CHECK(port_native_picture(0, picture, &width, &height) && width == 640 && height == 448, "no picture");
        CHECK(near_to(320, 224, 200, 200, 0) == cases[i].drawn, "a part %s is %s", cases[i].what,
              cases[i].drawn ? "left out" : "drawn");
    }
}

static void test_sky(void) {
    static const float verts[5][4] = {{0, 0, 0, 1}, {-256, -256, 0, 1}, {256, -256, 0, 1}, {256, 256, 0, 1},
                                      {-256, 256, 0, 1}};
    static const float white[4] = {200, 200, 200, 128};
    float world[4][4];
    const float *bones[1] = {&unit[0][0]};
    Strip5 strip = strip_of(PRIM_FAN | PRIM_SMOOTH, 0, 5);
    NativePart part = {&strip, 1, verts, 5, NULL, 0, 0, 0, NULL};
    NativeModel m = model_of("sky", verts, 1, bones);

    memcpy(world, unit, sizeof world);
    world[2][2] = -1;
    world[3][2] = 512;
    m.world = (NativeMatrix)world;
    begin();
    native_fog_colour(0, 0, 100);
    native_strips_sky(&m, &part, screen, white, PRIM_FOG, 20);
    take();
    /* plain in the middle (moved up 20 lines), the fog's own at the corners, half way between them half */
    PIXEL(320, 92, 200, 200, 200);
    PIXEL(448, 92, 100, 100, 150);
}

static void test_shadow(void) {
    static const float verts[4][4] = {{-200, 50, -100, 1}, {-200, 50, 100, 1}, {200, 50, -100, 1}, {200, 50, 100, 1}};
    static const float grey[4] = {200, 200, 200, 128};
    const float *bones[1] = {&unit[0][0]};
    Strip5 strip = strip_of(PRIM_STRIP | PRIM_SMOOTH, 0, 4);
    NativePart part = {&strip, 1, verts, 4, NULL, 0, 0, 0, NULL};
    NativeModel m = model_of("shadow", verts, 1, bones);
    uint32_t blob[64];

    for (int i = 0; i < 64; i++) {
        blob[i] = i % 8 >= 2 && i % 8 < 6 && i / 8 >= 2 && i / 8 < 6 ? 0x80000000 : 0;
    }
    native_upload(0x2340, 1, 0, 0, 0, 8, 8, blob);
    begin();
    native_strips_colour(&m, &part, grey, 0, 0);
    m.z_bias = 1000000;
    native_strips_shadow(&m, &part, unit, 1.0f, tex0_of(0x2340, 0, 1, 0));
    take();
    /* 100 across, about the caster's place */
    PIXEL(320, 137, 0, 0, 0);
    PIXEL(380, 137, 200, 200, 200);
    PIXEL(265, 137, 200, 200, 200);
}

static void corner(int32_t v[4], int x, int y) {
    v[0] = (x + 0x6C0) << 4;
    v[1] = (y + 0x790) << 4;
    v[2] = 0xFFFFFF;
    v[3] = 0;
}

static void test_flat(void) {
    static const int32_t red[4] = {200, 0, 0, 64}, white[4] = {128, 128, 128, 128};
    static const int32_t colours[4][4] = {{0, 0, 0, 128}, {0, 0, 0, 128}, {0, 200, 0, 128}, {0, 0, 200, 128}};
    static const float whole[4] = {0, 0, 0.625f, 0.875f}, middle[4] = {0.5f, 0.5f, 0.5f, 0.5f};
    const uint64_t frame = 0x8007F40628028000ull; /* T32 of 1024 x 256 at 0, 640 wide */
    static const uint8_t in[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    int32_t v[4][4];
    uint8_t out[16] = {0};

    begin();
    corner(v[0], 100, 50);
    corner(v[1], 200, 100);
    native_sprite("texture", white, (const int32_t(*)[4])v, tex0_of(0x2300, 0, 1, 0), middle,
                  (PRIM_SPRITE | PRIM_TEXTURED | PRIM_CONTEXT_2) << 15, 0);
    corner(v[0], 300, 50);
    corner(v[1], 300, 100);
    corner(v[2], 400, 50);
    corner(v[3], 400, 100);
    native_polygon("quad", colours, (const int32_t(*)[4])v, 4, 0, NULL, PRIM_STRIP << 15, 1);
    corner(v[0], 500, 50);
    native_point("point", white, v[0], PRIM_POINT << 15);
    take();
    PIXEL(150, 75, 64, 64, 64);
    PIXEL(310, 55, 0, 200, 0);
    PIXEL(390, 95, 0, 0, 200);
    PIXEL(500, 50, 128, 128, 128);
    PIXEL(502, 50, 0x10, 0x20, 0x30);
    PIXEL(500, 52, 0x10, 0x20, 0x30);

    /* the frame drawn on itself 40 to the right, half and half; and the frame kept drawn whole in the next */
    begin();
    corner(v[0], 100, 50);
    corner(v[1], 200, 100);
    native_sprite("sprite", red, (const int32_t(*)[4])v, 0, NULL, PRIM_SPRITE << 15, 1);
    native_frame_backup();
    corner(v[0], 40, 0);
    corner(v[1], 680, 224);
    native_alpha(1, 0x4000000064ull);
    native_sprite("ripple", white, (const int32_t(*)[4])v, frame, whole,
                  (PRIM_SPRITE | PRIM_TEXTURED | PRIM_BLEND) << 15, 0);
    take();
    PIXEL(120, 75, 108, 16, 24);
    PIXEL(170, 75, 200, 0, 0);
    PIXEL(220, 75, 108, 16, 24);
    begin();
    corner(v[0], 0, 0);
    corner(v[1], 640, 224);
    native_sprite("kept", white, (const int32_t(*)[4])v, frame | 0x1180, whole, (PRIM_SPRITE | PRIM_TEXTURED) << 15, 1);
    take();
    PIXEL(120, 75, 200, 0, 0);
    PIXEL(220, 75, 0x10, 0x20, 0x30);

    /* texture memory written, copied and read back */
    native_upload(0x2350, 1, 0x13, 16, 16, 4, 4, in);
    native_copy(0x2350, 1, 16, 16, 0x2360, 1, 0, 0, 0x13, 4, 4);
    native_download(0x2360, 1, 0x13, 0, 0, 4, 4, out);
    CHECK(!memcmp(in, out, sizeof in), "texture memory came back changed");
}

/* ---- A save state ---- */

static uint8_t *state_bytes;
static size_t state_size, state_at;

static void state_copy(PortStateIo *io, void *part, size_t size) {
    if (io->loading) {
        CHECK(state_at + size <= state_size, "a load reads more than was saved");
        if (state_at + size <= state_size) {
            memcpy(part, state_bytes + state_at, size);
        }
        state_at += size;
        return;
    }
    state_bytes = realloc(state_bytes, state_size + size);
    if (state_bytes == NULL) {
        abort();
    }
    memcpy(state_bytes + state_size, part, size);
    state_size += size;
}

static void state_picture(void) {
    static const int32_t white[4] = {128, 128, 128, 128};
    static const float middle[4] = {0.5f, 0.5f, 0.5f, 0.5f};
    int32_t v[2][4];

    begin();
    native_frame_restore();
    corner(v[0], 300, 50);
    corner(v[1], 400, 100);
    native_sprite("texture", white, (const int32_t(*)[4])v, tex0_of(0x2370, 0, 1, 0), middle,
                  (PRIM_SPRITE | PRIM_TEXTURED) << 15, 1);
    take();
}

static void test_save_state(void) {
    static const int32_t red[4] = {200, 0, 0, 128}, green[4] = {0, 200, 0, 128};
    PortStateIo save = {state_copy, 0}, load = {state_copy, 1};
    int32_t v[2][4];

    load_plain(0x2370, 0x80C80000);
    corner(v[0], 100, 50);
    corner(v[1], 200, 100);
    begin();
    native_sprite("kept", red, (const int32_t(*)[4])v, 0, NULL, PRIM_SPRITE << 15, 1);
    native_frame_backup();
    take();
    port_native_state(&save);

    /* the game goes on: another texture at the same place, another kept frame, and a frame half built */
    load_plain(0x2370, 0x8000C800);
    begin();
    native_sprite("kept", green, (const int32_t(*)[4])v, 0, NULL, PRIM_SPRITE << 15, 1);
    native_frame_backup();
    take();
    state_picture();
    PIXEL(150, 75, 0, 200, 0);
    PIXEL(350, 75, 0, 200, 0);
    begin();

    for (int i = 0; i < 2; i++) { /* (twice: a state may be loaded again) */
        state_at = 0;
        port_native_state(&load);
        CHECK(state_at == state_size, "a load reads %zu of %zu bytes", state_at, state_size);
        state_picture();
        PIXEL(150, 75, 200, 0, 0);
        PIXEL(250, 75, 0x10, 0x20, 0x30);
        PIXEL(350, 75, 0, 0, 200);
    }

    /* a state saved after a load has the loaded kept frame; a new kept frame takes its place */
    state_size = 0;
    port_native_state(&save);
    begin();
    native_sprite("kept", green, (const int32_t(*)[4])v, 0, NULL, PRIM_SPRITE << 15, 1);
    native_frame_backup();
    take();
    state_picture();
    PIXEL(150, 75, 0, 200, 0);
    state_at = 0;
    port_native_state(&load);
    state_picture();
    PIXEL(150, 75, 200, 0, 0);
    /* the renderer started again with that kept frame */
    CHECK(render_restart(NULL), "the renderer starts again");
    bridge_models_lost();
    bridge_state_lost();
    state_picture();
    PIXEL(150, 75, 200, 0, 0);

    /* loaded again and again, each time with another kept frame: the textures of those before go, and their memory is
       used again (the renderer keeps it: what the first 200 loads took is enough for the next) */
    {
        RenderStats stats[3];

        for (int round = 0; round < 3; round++) {
            for (int i = 0; i < 200; i++) {
                state_bytes[state_size - 4096] = (uint8_t)(i % 100); /* (in the picture's last rows) */
                state_bytes[state_size - 4100] = (uint8_t)(i / 100 + 2 * round);
                state_at = 0;
                port_native_state(&load);
                state_picture();
            }
            for (int i = 0; i < 700; i++) {
                begin();
                take();
            }
            render_stats(&stats[round]);
            CHECK(stats[round].textures < 5 && stats[round].gpu_memory == stats[0].gpu_memory,
                  "%d loads: %u textures, %u MB", 200 * (round + 1), stats[round].textures,
                  (unsigned)(stats[round].gpu_memory >> 20));
        }
    }
    free(state_bytes);
}

static void test_tags(void) {
    static const int32_t white[4] = {128, 128, 128, 128};
    RenderSettings tags = {0};
    RenderTag seen[8];
    int32_t v[2][4];

    begin();
    corner(v[0], 100, 50);
    corner(v[1], 200, 100);
    native_sprite("one", white, (const int32_t(*)[4])v, 0, NULL, PRIM_SPRITE << 15, 1);
    corner(v[0], 300, 50);
    corner(v[1], 400, 100);
    native_sprite("two", white, (const int32_t(*)[4])v, 0, NULL, PRIM_SPRITE << 15, 1);
    native_sprite("two", white, (const int32_t(*)[4])v, 0, NULL, PRIM_SPRITE << 15, 1);
    native_frame_end();
    CHECK(render_tags(seen, 8) == 2 && !strcmp(seen[1].tag, "two") && seen[1].draws == 2, "the frame's tags");
    CHECK(memcmp(seen[0].colour, seen[1].colour, 3) != 0, "two tags of one colour");
    tags.tags = true;
    tags.width = 640;
    tags.height = 224;
    render_set_settings(&tags);
    CHECK(render_read_picture(1, picture, 640, 224), "no picture");
    for (int i = 0; i < 2; i++) {
        float light = 0.4f + 0.6f * 128 / 255;
        int x = i ? 350 : 150;

        PIXEL(x, 75, (int)((float)seen[i].colour[0] * light + 0.5f), (int)((float)seen[i].colour[1] * light + 0.5f),
              (int)((float)seen[i].colour[2] * light + 0.5f));
    }
    tags.tags = false;
    render_set_settings(&tags);
}

/* What only the game's own frames showed. */
static void test_as_the_game(void) {
    static const float square[4][2] = {{-100, -100}, {-100, 100}, {100, -100}, {100, 100}};
    static const float black[3] = {0, 0, 0};
    static const uint8_t slots[1][16] = {{[10] = 1}};
    static const float light[4] = {0, 0, 0, 1000}, light_colour[4] = {200, 0, 0, 0};
    static const float verts[4][4] = {{-200, -100, 0, 1}, {-200, 100, 0, 1}, {400, -200, 512, 1}, {400, 200, 512, 1}};
    static const float norms[1][4] = {{0, 0, -1, 0}};
    static const float white[4] = {128, 128, 128, 128};
    static const int32_t green[4] = {0, 200, 0, 128};
    static uint32_t halves[64];
    const float *bones[1] = {&unit[0][0]};
    NativeModel m = model_of("as the game", slots, 1, bones);
    Strip5 strip = strip_of(PRIM_STRIP | PRIM_SMOOTH | PRIM_TEXTURED, tex0_of(0x2330, 0, 0, 0), 4);
    NativePart part = {&strip, 1, verts, 4, norms, 1, 0, 0, NULL};
    int32_t line[2][4] = {{0}};
    uint32_t program = 0x14000400;

    /* the point light is handed over with every packet, but only VU1's program 0 has one */
    used = 0;
    put_mesh_head();
    put_strip(PRIM_STRIP | PRIM_SMOOTH, 0, false, square, 4, black, black);
    m.point_light = light;
    m.point_colour = light_colour;
    begin();
    native_packet(&m, slots, data);
    take();
    PIXEL(320, 112, 0, 0, 0);
    memcpy(data + used - 4, &program, 4);
    begin();
    native_packet(&m, slots, data);
    take();
    PIXEL(320, 112, 171, 0, 0); /* (the corners are lit, 141 from the light) */

    /* the PS2 lays a strip's texture without regard to depth: its middle is the middle on the screen (a third of the
       way along, were it right) */
    for (int i = 0; i < 64; i++) {
        halves[i] = i % 8 < 4 ? 0x800000FF : 0x80FF0000;
    }
    native_upload(0x2330, 1, 0, 0, 0, 8, 8, halves);
    for (int i = 0; i < 4; i++) {
        strip.at[i].st[0] = i < 2 ? 0.0f : 1.0f;
        strip.at[i].st[1] = 0.5f;
    }
    m = model_of("as the game", slots, 1, bones);
    begin();
    native_strips_colour(&m, &part, white, 0, 0);
    take();
    PIXEL(290, 112, 255, 0, 0);
    PIXEL(350, 112, 0, 0, 255);

    /* half a line high: there in a frame as it is, between the lines in one drawn half a line up */
    line[0][0] = (2048 - 320 + 100) * 16;
    line[1][0] = (2048 - 320 + 200) * 16;
    line[0][1] = (2048 - 112 + 50) * 16;
    line[1][1] = line[0][1] + 8;
    begin();
    native_sprite("line", green, (const int32_t(*)[4])line, 0, NULL, 6 << 15, 1);
    take();
    PIXEL(150, 50, 0, 200, 0);
    native_frame_begin(0x80302010, 0x70FF5, 1);
    native_sprite("line", green, (const int32_t(*)[4])line, 0, NULL, 6 << 15, 1);
    take();
    PIXEL(150, 50, 0x10, 0x20, 0x30);
    PIXEL(150, 49, 0x10, 0x20, 0x30);

    /* a kept frame comes back whole in a later one */
    begin();
    line[1][1] = line[0][1] + 20 * 16;
    native_sprite("line", green, (const int32_t(*)[4])line, 0, NULL, 6 << 15, 1);
    native_frame_backup();
    take();
    native_frame_begin(0x80000000, 0x70FF5, 0);
    native_frame_restore();
    take();
    PIXEL(150, 60, 0, 200, 0);
    PIXEL(400, 60, 0x10, 0x20, 0x30);
}

/* A picture twice as wide as the PS2's, whose 640 are in the middle: what waits beside the PS2's screen is not seen there,
 * and a menu's dimming, textured as it is, covers the sides too. */
static void test_wide(void) {
    static const int32_t red[4] = {200, 0, 0, 128}, green[4] = {0, 200, 0, 128}, white[4] = {128, 128, 128, 128};
    static const float whole[4] = {0.01f, 0.01f, 0.5f, 0.5f};
    static const float uv[4][2];
    RenderSettings wide = {0};
    int32_t v[2][4], q[4][4];

    load_plain(0x2300, 0x80004060);
    begin();
    corner(v[0], 0, 100);
    corner(v[1], 640, 124);
    native_whole_width(1);
    native_sprite("dimming", white, (const int32_t(*)[4])v, tex0_of(0x2300, 0, 1, 0), whole,
                  (PRIM_SPRITE | PRIM_TEXTURED) << 15, 0);
    native_whole_width(0);
    corner(v[0], 0, 130);
    corner(v[1], 640, 150);
    native_sprite("picture", white, (const int32_t(*)[4])v, tex0_of(0x2300, 0, 1, 0), whole,
                  (PRIM_SPRITE | PRIM_TEXTURED) << 15, 0);
    corner(v[0], -128, 50);
    corner(v[1], -96, 66);
    native_sprite("cursor", red, (const int32_t(*)[4])v, 0, NULL, PRIM_SPRITE << 15, 1);
    for (int i = 0; i < 4; i++) {
        corner(q[i], 640 + (i & 2) * 20, 50 + (i & 1) * 20);
    }
    native_polygon("quad", (const int32_t[4][4]){{200, 0, 0, 128}, {200, 0, 0, 128}, {200, 0, 0, 128}, {200, 0, 0, 128}},
                   (const int32_t(*)[4])q, 4, 0, uv, PRIM_STRIP << 15, 0);
    corner(v[0], -16, 20);
    corner(v[1], 16, 36);
    native_sprite("half out", green, (const int32_t(*)[4])v, 0, NULL, PRIM_SPRITE << 15, 1);
    /* the HUD as it is, half faded, and gone */
    for (int i = 0; i < 3; i++) {
        corner(v[0], 200 + i * 40, 80);
        corner(v[1], 220 + i * 40, 90);
        native_fade(1.0f - 0.5f * (float)i);
        native_sprite("hud", white, (const int32_t(*)[4])v, 0, NULL, (PRIM_SPRITE | PRIM_BLEND) << 15, 1);
    }
    native_fade(1.0f);
    native_frame_end();
    wide.width = 1280;
    wide.height = 224;
    wide.aspect = 8.0f / 3.0f;
    render_set_settings(&wide);
    CHECK(render_read_picture(1, picture, 1280, 224), "no picture");
#define WIDE(x, y, colour)                                                                                             \
    CHECK((picture[(y) * 1280 + (x)] & 0xFFFFFF) == (colour), "%d,%d is %06X, not %06X", x, y,                          \
          (unsigned)(picture[(y) * 1280 + (x)] & 0xFFFFFF), (unsigned)(colour))
    WIDE(5, 112, 0x004060);
    WIDE(640, 112, 0x004060);
    WIDE(1275, 112, 0x004060);
    WIDE(300, 140, 0x302010);
    WIDE(640, 140, 0x004060);
    WIDE(980, 140, 0x302010);
    WIDE(208, 58, 0x302010); /* the cursor at -112 */
    WIDE(980, 60, 0x302010); /* the quad at 660 */
    WIDE(310, 28, 0x00C800);
    WIDE(330, 28, 0x00C800);
    WIDE(530, 85, 0x808080);
    WIDE(570, 85, 0x585048);
    WIDE(610, 85, 0x302010);
#undef WIDE
}

int main(void) {
    RenderStats stats;

    port_native_on = 1;
    test_state();
    if (!port_native_open(NULL)) {
        printf("skipped: no Vulkan 1.3\n");
        return getenv("ER_RENDER_NEEDS_GPU") ? 1 : 77;
    }
    test_packet();
    test_edits();
    test_shading();
    test_strips();
    test_near();
    test_effects();
    test_sky();
    test_shadow();
    test_flat();
    test_as_the_game();
    test_save_state();
    test_tags();
    test_wide();
    render_stats(&stats);
    CHECK(stats.validation_messages == 0, "%u messages of the validation layer", stats.validation_messages);
    port_native_close();
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
