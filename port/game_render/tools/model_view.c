/* er_model_view: every model on the player's disc through the native renderer, without the game running.
 *
 *   er_model_view --disc DISC [--stage N | --stages | --weapons | --particles] [--pictures DIR] [--strict]
 *
 * Reads each stage's file (and the weapons', and the particle models'), sets it up as the game's loader does, gives
 * each model to port/game_render as the game's draw functions do, and looks at the picture: no crash, no texture that
 * nobody loaded, no model that leaves nothing on the screen. It says what it counted. With --pictures it writes a view
 * of each stage and sheets of its models; they are the game's own content and must not go into the repository. */
#include <float.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/gs_backend.h"
#include "port/native.h"
#include "port/native_draw.h"
#include "port/platform.h"
#include "port/png.h"
#include "render.h"

enum {
    ARCHIVE_TABLE_SECTORS = 0x10,
    ENTRY_PARTICLES = 1,
    ENTRY_WEAPONS = 0x320,
    ENTRY_STAGES = 0x76C,
    STAGES = 100,
    WEAPONS = 400,
    MOST_PARTS = 512,
    MOST_MODELS = 1024
};

typedef float Mat[4][4];

/* (the program's own are in port/platform/main_host.c, with its main) */
PortOptions port_options;

void port_log(const char *fmt, ...) {
    va_list args;

    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    fputc('\n', stderr);
}

/* ---- The files ---- */

static uint32_t archive_lsn;
static uint32_t archive[ARCHIVE_TABLE_SECTORS * 2048 / 8][2]; /* sector, sectors */

static uint16_t u16_at(const uint8_t *p) {
    uint16_t v;

    memcpy(&v, p, 2);
    return v;
}

static uint32_t u32_at(const uint8_t *p) {
    uint32_t v;

    memcpy(&v, p, 4);
    return v;
}

static uint64_t u64_at(const uint8_t *p) {
    uint64_t v;

    memcpy(&v, p, 8);
    return v;
}

static void die(const char *what) {
    fprintf(stderr, "er_model_view: %s\n", what);
    exit(2);
}

static void open_archive(const char *disc) {
    uint32_t size;

    port_disc_open(disc);
    if (!port_disc_find("cdrom0:\\ERDATA.BIN;1", &archive_lsn, &size) ||
        !port_disc_read(archive_lsn, ARCHIVE_TABLE_SECTORS, archive)) {
        die("no ERDATA.BIN on this disc");
    }
}

static uint8_t *read_entry(uint32_t entry, size_t *size) {
    uint32_t sectors = archive[entry][1];
    uint8_t *data;

    if (sectors == 0) {
        return NULL;
    }
    data = calloc(sectors + 1, 2048);
    if (data == NULL || !port_disc_read(archive_lsn + ARCHIVE_TABLE_SECTORS + archive[entry][0], sectors, data)) {
        die("cannot read the archive");
    }
    *size = (size_t)sectors * 2048;
    return data;
}

/* ---- Matrices, as libvu0 makes them ---- */

static void identity(Mat m) {
    memset(m, 0, sizeof(Mat));
    m[0][0] = m[1][1] = m[2][2] = m[3][3] = 1.0f;
}

static void multiply(Mat out, float a[4][4], float b[4][4]) {
    Mat m;

    for (int c = 0; c < 4; c++) {
        for (int r = 0; r < 4; r++) {
            m[c][r] = a[0][r] * b[c][0] + a[1][r] * b[c][1] + a[2][r] * b[c][2] + a[3][r] * b[c][3];
        }
    }
    memcpy(out, m, sizeof m);
}

/* Turned about one axis, after what is in m already. */
static void turn(Mat m, int axis, float angle) {
    int a = (axis + 1) % 3, b = (axis + 2) % 3;
    Mat t;

    identity(t);
    t[a][a] = t[b][b] = cosf(angle);
    t[a][b] = sinf(angle);
    t[b][a] = -sinf(angle);
    multiply(m, t, m);
}

static void move(Mat m, const float by[3]) {
    for (int i = 0; i < 3; i++) {
        m[3][i] += by[i];
    }
}

static void place(const Mat m, const float p[3], float out[3]) {
    for (int r = 0; r < 3; r++) {
        out[r] = m[0][r] * p[0] + m[1][r] * p[1] + m[2][r] * p[2] + m[3][r];
    }
}

/* ModelXform_BuildPartMatrix */
static void part_matrix(Mat m, const float pos[3], const float rot[3]) {
    identity(m);
    turn(m, 0, rot[0]);
    turn(m, 2, rot[2]);
    turn(m, 1, rot[1]);
    move(m, pos);
}

/* ---- A model ---- */

typedef struct {
    const char *name; /* (never freed: the renderer keeps tags) */
    uint32_t id;
    uint32_t packet_parts, strip_parts, rest_count;
    float (*rest)[4][4]; /* the parts' matrices */
    const uint8_t *slots, *packet;
    NativePart *strips; /* NULL: it has none */
    bool receiver;      /* strips that only shadows are drawn on */
} Model;

static Model models[MOST_MODELS];
static uint32_t model_count;
static struct {
    uint32_t packets, strip_models, strips, clips, parts, empty, invisible;
    uint64_t vertices;
} total;

static void *more(size_t size) {
    void *p = calloc(1, size ? size : 1);

    if (p == NULL) {
        die("out of memory");
    }
    return p;
}

static Model *new_model(const char *kind, uint32_t id) {
    Model *m;

    if (model_count == MOST_MODELS) {
        die("a stage with too many models");
    }
    m = &models[model_count++];
    memset(m, 0, sizeof *m);
    m->name = memcpy(more(48), kind, strlen(kind));
    snprintf((char *)m->name + strlen(kind), 16, "%u", (unsigned)id);
    m->id = id;
    return m;
}

static void forget_models(void) {
    for (uint32_t i = 0; i < model_count; i++) {
        free(models[i].rest);
        free(models[i].strips);
    }
    model_count = 0;
}

static void set_rest(Model *m, const uint8_t *parts, uint32_t count) {
    if (m->rest != NULL) {
        return;
    }
    m->rest = more(count * sizeof *m->rest);
    m->rest_count = count;
    for (uint32_t i = 0; i < count; i++) {
        float pos[3], rot[3];

        memcpy(pos, parts + i * 0x50, 12);
        memcpy(rot, parts + i * 0x50 + 0x10, 12);
        part_matrix(m->rest[i], pos, rot);
    }
}

/* An OMD: a head, a slot and a definition for each part, then the packet. prim_bits: what the loader makes of every
 * strip's PRIM (core_w29_a_set_packet_prim_bits); 0: left alone. */
static uint8_t *read_omd(Model *m, uint8_t *omd, uint32_t prim_bits) {
    uint32_t parts = u16_at(omd);
    uint8_t *p = omd + 0x10 + parts * 0x60;

    m->packet_parts = parts;
    m->slots = omd + 0x10;
    m->packet = p;
    set_rest(m, omd + 0x10 + parts * 0x10, parts);
    for (uint32_t i = 0; i < parts; i++) {
        uint32_t strips = u16_at(m->slots + i * 0x10 + 0x0A);

        p += 0x30;
        for (uint32_t s = 0; s < strips; s++) {
            uint32_t n = ((u32_at(p) & 0xFFFF) - 5) / 4, word = u32_at(p + 0x74);

            if (prim_bits) {
                word = (word & 0xFC07FFFF) | prim_bits;
                memcpy(p + 0x74, &word, 4);
            }
            p += 0x90 + n * 0x40;
            total.vertices += n;
        }
        total.strips += strips;
    }
    total.packets++;
    total.parts += parts;
    return omd + u32_at(omd + 4);
}

static uint8_t *read_hmd(uint8_t *hmd) {
    uint8_t *p = hmd + 0x20;

    for (uint32_t i = 0; i < u32_at(hmd); i++) {
        p += 0x20 + 16 * u16_at(p);
    }
    return p + 16 * u32_at(hmd + 12);
}

/* A TP2; with `linked`, an OP2: the same, then for each part whom its first vertices follow. */
static uint8_t *read_strips(Model *m, uint8_t *tp2, bool linked) {
    uint32_t parts = u16_at(tp2 + 8);
    uint8_t *defs = tp2 + 0x10, *p = defs + parts * 0x50;

    m->strip_parts = parts;
    m->strips = more(parts * sizeof *m->strips);
    set_rest(m, defs, parts);
    for (uint32_t i = 0; i < parts; i++) {
        NativePart *part = &m->strips[i];

        part->strip_count = u16_at(defs + i * 0x50 + 0x30);
        part->vert_count = u16_at(defs + i * 0x50 + 0x38);
        part->norm_count = u16_at(defs + i * 0x50 + 0x40);
        part->strips = p;
        for (uint32_t s = 0; s < part->strip_count; s++) {
            total.vertices += u16_at(p);
            p += 0x20 + 0x20 * u16_at(p);
        }
        part->verts = (const float(*)[4])(void *)p;
        p += 16 * part->vert_count;
        part->norms = (const float(*)[4])(void *)p;
        p += 16 * part->norm_count;
        total.strips += part->strip_count;
    }
    total.strip_models++;
    if (linked) {
        for (uint32_t i = 0; i < parts; i++, p += 16) {
            m->strips[i].link_verts = u32_at(p);
            m->strips[i].link_norms = u32_at(p + 4);
            if (m->strips[i].link_verts && u32_at(p + 8) < m->rest_count) {
                m->strips[i].link = &m->rest[u32_at(p + 8)][0][0];
            }
        }
    }
    return p;
}

/* One animation clip; with `pose_it` the model takes its first key. */
static uint8_t *read_clip(Model *m, uint8_t *clip, bool pose_it) {
    uint8_t *tracks = clip + 0x10;
    uint32_t count = u16_at(clip + 8);
    Mat *pose = more(count * sizeof *pose);
    uint8_t *p = tracks + count * 0x40;

    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *track = tracks + i * 0x40;
        float pos[3] = {0}, rot[3] = {0};

        if (u16_at(track)) {
            memcpy(pos, p + 0x10, 12);
            memcpy(rot, p + 0x40, 12);
        }
        part_matrix(pose[i], pos, rot);
        p += u16_at(track) * 0x80;
    }
    /* parents come before their children: each turns its whole list of them */
    for (uint32_t i = 0; pose_it && i < count; i++) {
        uint32_t child = u32_at(tracks + i * 0x40 + 0x38);

        for (uint32_t n = 0; child != 0 && n < count; n++) {
            uint32_t k = (child - 0x10) / 0x40;

            if (k >= count) {
                break;
            }
            multiply(pose[k], pose[i], pose[k]);
            child = u32_at(tracks + k * 0x40 + 0x3C);
        }
    }
    for (uint32_t i = 0; pose_it && i < count; i++) {
        uint32_t part = u16_at(tracks + i * 0x40 + 4);

        if (part < m->rest_count) {
            memcpy(m->rest[part], pose[i], sizeof pose[i]);
        }
    }
    free(pose);
    total.clips++;
    return p;
}

static uint8_t *read_clips(Model *m, uint8_t *pack) {
    uint32_t clips = u32_at(pack);
    uint8_t *p = pack + 0x10 + clips * 0x10;

    for (uint32_t c = 0; c < clips; c++) {
        p = read_clip(m, p, c == 0);
    }
    return p;
}

/* ---- Textures ---- */

/* Texture_LoadTable: each picture to where its own TEX0 says, its palette after it. */
static uint32_t load_textures(const uint8_t *table) {
    uint32_t count = u32_at(table + 4);

    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *chunk = table + u32_at(table + 0x10 + i * 0x10);
        uint64_t tex0 = u64_at(chunk + 0x10);
        int format = (tex0 >> 20) & 63, w = 1 << ((tex0 >> 26) & 15), h = 1 << ((tex0 >> 30) & 15);

        native_upload((int)(tex0 & 0x3FFF), (tex0 >> 14) & 63, format, 0, 0, w, h, chunk + 0x20);
        if (format == 0x13 || format == 0x14) {
            native_upload((tex0 >> 37) & 0x3FFF, 1, (tex0 >> 51) & 15, 0, 0, format == 0x13 ? 16 : 8,
                          format == 0x13 ? 16 : 2, chunk + 0x20 + u32_at(chunk + 4));
        }
    }
    return count;
}

/* ---- Drawing ---- */

static const uint64_t TEST_WORLD = 0x70FF5, ALPHA_OVER = 0x44, ALPHA_NONE = 0x0A;
static const float screen[4][4] = {
    {512, 0, 0, 0}, {0, 256, 0, 0}, {2048, 2048, -256, 1}, {0, 0, 16777471.0f, 0}}; /* the game's D_001FF100 */
static Mat light_directions, light_colours;
static float fog_terms[2] = {255, 0};
static uint32_t *picture;
static int picture_w, picture_h;

/* A camera at `eye` looking at `at`; Y points down, as in the game. */
static void look(const float eye[3], const float at[3]) {
    float f[3], x[3], y[3], length = 0;
    Mat v;

    for (int i = 0; i < 3; i++) {
        f[i] = at[i] - eye[i];
        length += f[i] * f[i];
    }
    for (int i = 0; i < 3; i++) {
        f[i] /= sqrtf(length);
    }
    length = sqrtf(f[0] * f[0] + f[2] * f[2]);
    x[0] = f[2] / length;
    x[1] = 0;
    x[2] = -f[0] / length;
    y[0] = f[1] * x[2] - f[2] * x[1];
    y[1] = f[2] * x[0] - f[0] * x[2];
    y[2] = f[0] * x[1] - f[1] * x[0];
    identity(v);
    for (int i = 0; i < 3; i++) {
        v[i][0] = x[i];
        v[i][1] = y[i];
        v[i][2] = f[i];
        v[3][0] -= x[i] * eye[i];
        v[3][1] -= y[i] * eye[i];
        v[3][2] -= f[i] * eye[i];
    }
    native_camera_cut();
    native_camera((NativeMatrix)v, (NativeMatrix)screen);
}

static void widen(float box[2][3], const Mat bone, const float *p) {
    float at[3];

    place(bone, p, at);
    for (int k = 0; k < 3; k++) {
        box[0][k] = at[k] < box[0][k] ? at[k] : box[0][k];
        box[1][k] = at[k] > box[1][k] ? at[k] : box[1][k];
    }
}

/* The box around a model's packet or strips. */
static void box_of(const Model *m, bool strips, const Mat world, float box[2][3]) {
    const uint8_t *p = m->packet;

    for (uint32_t i = 0; i < (strips ? m->strip_parts : m->packet_parts); i++) {
        Mat bone;

        multiply(bone, (float(*)[4])world, i < m->rest_count ? m->rest[i] : (float(*)[4])world);
        if (strips) {
            for (uint32_t v = 0; v < m->strips[i].vert_count; v++) {
                widen(box, bone, m->strips[i].verts[v]);
            }
            continue;
        }
        p += 0x30;
        for (uint32_t s = 0; s < u16_at(m->slots + i * 0x10 + 0x0A); s++) {
            uint32_t n = ((u32_at(p) & 0xFFFF) - 5) / 4;

            for (uint32_t v = 0; v < n; v++) {
                float at[3];

                memcpy(at, p + 0x80 + v * 0x40, 12);
                widen(box, bone, at);
            }
            p += 0x90 + n * 0x40;
        }
    }
}

static void draw_model(const Model *m, bool strips, const Mat world, const void *owner) {
    const float *bones[MOST_PARTS];
    NativeModel d = {0};

    d.part_count = strips ? m->strip_parts : m->packet_parts;
    for (uint32_t i = 0; i < d.part_count; i++) {
        bones[i] = i < m->rest_count ? &m->rest[i][0][0] : NULL;
    }
    d.tag = m->name;
    d.owner = owner;
    d.context = 1;
    d.bones = bones;
    d.world = (NativeMatrix)world;
    d.light = (NativeMatrix)light_directions;
    d.colours = (NativeMatrix)light_colours;
    d.fog[0] = fog_terms[0];
    d.fog[1] = fog_terms[1];
    if (m->receiver) {
        static const float white[4] = {200, 200, 200, 128};

        native_strips_colour(&d, m->strips, white, NATIVE_PRIM_TEXTURE, 0);
    } else if (strips) {
        native_strips_lit(&d, m->strips, NATIVE_PRIM_BLEND);
    } else {
        native_packet(&d, m->slots, m->packet);
    }
}

static void begin(uint32_t clear) {
    native_frame_begin(clear, TEST_WORLD);
    for (int c = 1; c <= 2; c++) {
        native_alpha(c, ALPHA_OVER);
        native_test(c, TEST_WORLD);
    }
}

static uint32_t clear_colour = 0x503828; /* (no game texture is this) */

/* The frame's picture; how many of its pixels are not the clear colour. */
static uint32_t finish(bool strict) {
    uint32_t seen = 0, w, h;

    native_frame_end();
    if (!port_native_picture(strict, 0, picture, &w, &h)) {
        die("no picture");
    }
    picture_w = (int)w;
    picture_h = (int)h;
    for (uint32_t i = 0; i < w * h; i++) {
        seen += (picture[i] & 0xFFFFFF) != clear_colour;
    }
    return seen;
}

static void write_picture(const char *dir, const char *name) {
    char path[512];

    snprintf(path, sizeof path, "%s/%s.png", dir, name);
    if (!port_png_write(path, picture, (uint32_t)picture_w, (uint32_t)picture_h)) {
        die("cannot write a picture");
    }
}

/* A sheet of small pictures of single models. */
static struct {
    uint32_t *pixels;
    int across, down, w, h, next, page;
} sheet = {NULL, 8, 6, 160, 112, 0, 0};

static void flush_sheet(const char *dir, const char *name) {
    char path[512];

    if (sheet.next == 0) {
        return;
    }
    snprintf(path, sizeof path, "%s/%s_models%d.png", dir, name, sheet.page++);
    (void)port_png_write(path, sheet.pixels, (uint32_t)(sheet.across * sheet.w), (uint32_t)(sheet.down * sheet.h));
    memset(sheet.pixels, 0, (size_t)(sheet.across * sheet.w * sheet.down * sheet.h) * 4);
    sheet.next = 0;
}

static void add_to_sheet(const char *dir, const char *name) {
    int ox = sheet.next % sheet.across * sheet.w, oy = sheet.next / sheet.across * sheet.h;

    if (sheet.pixels == NULL) {
        sheet.pixels = more((size_t)(sheet.across * sheet.w * sheet.down * sheet.h) * 4);
    }
    for (int y = 0; y < sheet.h; y++) {
        for (int x = 0; x < sheet.w; x++) {
            sheet.pixels[(oy + y) * sheet.across * sheet.w + ox + x] =
                picture[y * picture_h / sheet.h * picture_w + x * picture_w / sheet.w];
        }
    }
    if (++sheet.next == sheet.across * sheet.down) {
        flush_sheet(dir, name);
    }
}

/* One model alone in the middle of the picture, from in front and a little above. */
static void show_model(const Model *m, bool strips, bool strict, const char *dir, const char *where) {
    float box[2][3] = {{FLT_MAX, FLT_MAX, FLT_MAX}, {-FLT_MAX, -FLT_MAX, -FLT_MAX}}, eye[3], at[3], size = 0;
    NativeDrawStats before, after;
    uint32_t seen = 0;
    Mat world;

    identity(world);
    box_of(m, strips, (const float(*)[4])world, box);
    if (box[0][0] > box[1][0]) {
        printf("%s %s (%s): no vertices\n", where, m->name, strips ? "strips" : "packet");
        total.empty++;
        return;
    }
    for (int k = 0; k < 3; k++) {
        at[k] = (box[0][k] + box[1][k]) / 2;
        size += (box[1][k] - box[0][k]) * (box[1][k] - box[0][k]);
    }
    size = sqrtf(size);
    native_draw_stats(&before);
    /* (a flat model may show its edge to one side, a one-sided one is seen from both: the GS culls nothing) */
    for (int side = 0; side < 6 && seen == 0; side++) {
        const float from[3][3] = {{0.55f, -0.45f, -0.95f}, {0.1f, -1.0f, 0.1f}, {1.0f, 0.1f, 0.2f}};

        for (int k = 0; k < 3; k++) {
            eye[k] = at[k] + from[side % 3][k] * (size > 0 ? size : 1) * 1.15f;
        }
        begin(clear_colour);
        if (side >= 3) {
            /* its alpha is 0 all over: the game draws it with a blend that takes none from it */
            native_alpha(1, ALPHA_NONE);
        }
        look(eye, at);
        draw_model(m, strips, (const float(*)[4])world, m);
        seen = finish(strict);
    }
    native_draw_stats(&after);
    if (after.draws == before.draws) {
        printf("%s %s (%s): not drawn\n", where, m->name, strips ? "strips" : "packet");
        total.empty++;
    } else if (seen == 0) {
        printf("%s %s (%s): nothing to see\n", where, m->name, strips ? "strips" : "packet");
        total.invisible++;
    }
    if (dir != NULL) {
        add_to_sheet(dir, where);
    }
}

static void show_models(bool strict, const char *dir, const char *where) {
    sheet.page = 0;
    for (uint32_t i = 0; i < model_count; i++) {
        if (models[i].packet != NULL) {
            show_model(&models[i], false, strict, dir, where);
        }
        if (models[i].strips != NULL) {
            show_model(&models[i], true, strict, dir, where);
        }
    }
    if (dir != NULL && sheet.pixels != NULL) {
        flush_sheet(dir, where);
    }
}

/* ---- A stage ---- */

enum {
    CONTROL = 0x10, /* StageControl in a stage's file */
    CONTROL_SIZE = 0x80280,
    SETTINGS = CONTROL + 0x80,
    SPAWNS = CONTROL + 0x280,
    SPAWN = 0x80,
    KIND_SLOT = 0,
    KIND_PROP,
    KIND_ACTOR,
    KIND_ITEM,
    KINDS
};
static const char *const kind_names[KINDS] = {"slot", "prop", "actor", "item"};
static const uint32_t first_spawn[KINDS] = {0, 1024, 2048, 2304};

typedef struct {
    const Model *model;
    float world[4][4];
} Placed;
static Placed placed[2432];
static uint32_t placed_count;

/* What the loader makes of a strip's PRIM, by kind and the stage's fog (game/core/stage_main.c). */
static uint32_t prim_bits_of(int kind, bool fog, bool over) {
    if (kind == KIND_ACTOR) {
        return fog ? 0x380000 : 0x280000;
    }
    if (fog) {
        return kind == KIND_SLOT ? over ? 0x380000 : 0x180000 : 0;
    }
    return over ? 0x280000 : kind == KIND_SLOT ? 0xC0000 : 0x80000;
}

static uint8_t *read_kind(uint8_t *file, uint8_t *p, int kind, uint32_t count) {
    bool fog = file[SETTINGS + 0x61] != 0, shadows = file[SETTINGS + 0xA6] != 0;
    uint32_t first = model_count;

    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *spawn = file + SPAWNS + (first_spawn[kind] + i) * SPAWN;
        uint32_t id = u32_at(spawn + 0x30), k;
        Placed *at = &placed[placed_count];
        float pos[3], rot[3], scale[3];
        Model *m;

        if (id == 0) {
            continue;
        }
        for (k = first; k < model_count && models[k].id != id; k++) {
        }
        if (k == model_count) {
            uint32_t bits = prim_bits_of(kind, fog, (spawn[0x38] & 0x40) != 0);

            m = new_model(kind_names[kind], id);
            if (kind == KIND_ACTOR && u32_at(p + 8) != 0xFFFFFFFF) {
                p = read_strips(m, p, true);
                p = read_omd(m, p, bits);
                p = read_clips(m, p);
            } else {
                p = read_omd(m, p, bits);
                if (kind == KIND_SLOT || kind == KIND_PROP) {
                    p = read_hmd(p);
                }
                if (shadows && (kind == KIND_SLOT || kind == KIND_ACTOR)) {
                    Model *receiver = new_model("receiver", id);

                    receiver->id = 0;
                    receiver->receiver = true;
                    p = read_strips(receiver, p, false);
                }
                if (kind == KIND_ACTOR) {
                    p = read_clips(m, p);
                }
            }
        }
        memcpy(pos, spawn, 12);
        memcpy(rot, spawn + 0x10, 12);
        memcpy(scale, spawn + 0x20, 12);
        at->model = &models[k];
        identity(at->world);
        for (int c = 0; c < 3; c++) {
            at->world[c][c] = scale[c];
        }
        turn(at->world, 0, rot[0]);
        turn(at->world, 1, rot[1]);
        turn(at->world, 2, rot[2]);
        move(at->world, pos);
        placed_count++;
    }
    return p;
}

static void set_lights(const uint8_t *settings) {
    memcpy(light_colours, settings + 0x10, 48);
    memset(light_colours[3], 0, 16);
    if (settings[0x63]) {
        memcpy(light_colours[3], settings + 0x64, 12);
    }
    identity(light_directions);
    memcpy(light_directions, settings + 0x70, 48);
}

static void draw_stage(const uint8_t *settings, const float eye[3], const float at[3]) {
    begin(clear_colour);
    native_fog_colour((int)settings[0x50], (int)settings[0x54], (int)settings[0x58]);
    look(eye, at);
    for (uint32_t i = 0; i < placed_count; i++) {
        const Model *m = placed[i].model;

        draw_model(m, m->packet == NULL, (const float(*)[4])placed[i].world, &placed[i]);
    }
}

static int by_size(const void *a, const void *b) {
    float x = *(const float *)a, y = *(const float *)b;

    return (x > y) - (x < y);
}

/* Where most of a stage is, and how far across; a few things wait far outside it. */
static float frame_stage(float middle[3]) {
    static float at[2432][3], line[2432];
    uint32_t n = placed_count;

    if (n == 0) {
        memset(middle, 0, 12);
        return 1000;
    }
    for (uint32_t i = 0; i < n; i++) {
        float box[2][3] = {{FLT_MAX, FLT_MAX, FLT_MAX}, {-FLT_MAX, -FLT_MAX, -FLT_MAX}};

        box_of(placed[i].model, placed[i].model->packet == NULL, (const float(*)[4])placed[i].world, box);
        for (int k = 0; k < 3; k++) {
            at[i][k] = box[0][k] <= box[1][k] ? (box[0][k] + box[1][k]) / 2 : 0;
        }
    }
    for (int k = 0; k < 3; k++) {
        for (uint32_t i = 0; i < n; i++) {
            line[i] = at[i][k];
        }
        qsort(line, n, sizeof *line, by_size);
        middle[k] = line[n / 2];
    }
    for (uint32_t i = 0; i < n; i++) {
        float d = 0;

        for (int k = 0; k < 3; k++) {
            d += (at[i][k] - middle[k]) * (at[i][k] - middle[k]);
        }
        line[i] = sqrtf(d);
    }
    qsort(line, n, sizeof *line, by_size);
    return line[n * 3 / 4] * 2.2f + 2000;
}

static void show_stage(uint32_t stage, bool strict, const char *dir) {
    size_t size;
    uint8_t *file = read_entry(ENTRY_STAGES + stage, &size), *data, *p, *settings;
    uint16_t counts[4];
    float eye[3], at[3], far;
    uint32_t textures;
    char where[32];
    RenderStats stats;
    NativeDrawStats draws;
    enum { TIMED = 10 };
    double began;
    uint64_t bytes;
    double ms;

    if (file == NULL) {
        return;
    }
    snprintf(where, sizeof where, "stage%02u", (unsigned)stage);
    settings = file + SETTINGS;
    memcpy(counts, file + CONTROL, sizeof counts);
    data = file + CONTROL + CONTROL_SIZE;
    model_count = placed_count = 0;
    p = read_kind(file, data, KIND_SLOT, counts[0]);
    p = read_kind(file, p, KIND_PROP, counts[1]);
    p = read_kind(file, p, KIND_ITEM, counts[3]);
    p = read_kind(file, p, KIND_ACTOR, counts[2]);
    if ((size_t)(p - file) > size) {
        die("a stage's models go past its file");
    }
    p += u32_at(file + 4); /* (past the script) */
    textures = load_textures(p);
    p += u32_at(p);
    textures += load_textures(p);
    p += u32_at(p);
    if (settings[0x62]) { /* (two more pages, sent each frame before the stage's models) */
        native_upload(0x1A40, 8, 0, 0, 0, 512, 256, p + 0x20);
    }
    set_lights(settings);
    fog_terms[0] = 255;
    fog_terms[1] = 0;
    show_models(strict, dir, where);
    far = frame_stage(at);
    eye[0] = at[0] + far * 0.25f;
    eye[1] = at[1] - far * 0.55f;
    eye[2] = at[2] - far * 0.4f;
    draw_stage(settings, eye, at);
    (void)finish(strict);
    if (dir != NULL) {
        write_picture(dir, where);
    }
    /* what the game's thread would spend on telling a frame with nothing left out */
    native_checks(0);
    native_draw_stats(&draws);
    bytes = draws.hashed_bytes;
    began = port_wall_seconds();
    for (int i = 0; i < TIMED; i++) {
        draw_stage(settings, eye, at);
        native_frame_end();
    }
    ms = (port_wall_seconds() - began) * 1e3 / TIMED;
    native_checks(1);
    render_stats(&stats);
    native_draw_stats(&draws);
    printf("%s: %u models at %u places, %u textures; the whole of it %u draws, %u triangles, told in %.2f ms "
           "(%.1f MB hashed); %u meshes kept, %u "
           "textures, %llu MB on the GPU\n",
           where, (unsigned)model_count, (unsigned)placed_count, (unsigned)textures, stats.draw_calls, stats.triangles,
           ms, (double)(draws.hashed_bytes - bytes) / TIMED / 1e6, draws.models, stats.textures,
           (unsigned long long)(stats.gpu_memory >> 20));
    forget_models();
    free(file);
}

/* ---- Models that belong to no stage ---- */

static void show_weapons(bool strict, const char *dir) {
    for (uint32_t id = 0; id < WEAPONS; id++) {
        size_t size;
        uint8_t *file = read_entry(ENTRY_WEAPONS + id, &size), *p;

        if (file == NULL) {
            continue;
        }
        p = read_omd(new_model("weapon", id), file + 0x100, 0xC0000);
        p = read_clips(&models[model_count - 1], p);
        (void)load_textures(p);
        /* (they share one place for their textures, so each is drawn before the next is loaded; most of the files are
         * rings, which have a picture for the hand's and no model) */
        if (models[model_count - 1].packet_parts != 0) {
            show_model(&models[model_count - 1], false, strict, dir, "weapons");
        }
        forget_models();
        free(file);
    }
    if (dir != NULL) {
        flush_sheet(dir, "weapons");
    }
}

static void show_particles(bool show, bool strict, const char *dir) {
    size_t size;
    uint8_t *file = read_entry(ENTRY_PARTICLES, &size), *p;
    uint32_t count = u32_at(file);

    p = file + 0x10 + count * 0x10;
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *entry = file + 0x10 + i * 0x10;
        Model *m = new_model("particle", entry[0]);

        if ((size_t)(p - file) != u32_at(entry + 4)) {
            die("the particle models are not where their list says");
        }
        p = read_strips(m, p, entry[2] != 0);
        if (entry[2] != 0) {
            p = read_clip(m, p, true);
        }
    }
    (void)load_textures(p);
    if (show) {
        show_models(strict, dir, "particles");
    }
    forget_models();
    free(file);
}

/* The textures the game has loaded before any stage: the particles', and the first weapon's (some of a stage's items
 * use the one, some the other). */
static void load_always(void) {
    size_t size;
    uint8_t *file = read_entry(ENTRY_WEAPONS + 1, &size);
    __typeof__(total) before = total;

    (void)load_textures(read_clips(new_model("", 0), read_omd(&models[model_count - 1], file + 0x100, 0)));
    free(file);
    forget_models();
    show_particles(false, false, NULL);
    total = before;
}

int main(int argc, char **argv) {
    const char *disc = NULL, *dir = NULL;
    int first = 0, last = STAGES - 1, stages = 0, weapons = 0, particles = 0;
    bool strict = false;
    NativeDrawStats draws;
    RenderStats stats;

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--disc") && i + 1 < argc) {
            disc = argv[++i];
        } else if (!strcmp(argv[i], "--pictures") && i + 1 < argc) {
            dir = argv[++i];
        } else if (!strcmp(argv[i], "--stage") && i + 1 < argc) {
            first = last = atoi(argv[++i]);
            stages = 1;
        } else if (!strcmp(argv[i], "--stages")) {
            stages = 1;
        } else if (!strcmp(argv[i], "--weapons")) {
            weapons = 1;
        } else if (!strcmp(argv[i], "--particles")) {
            particles = 1;
        } else if (!strcmp(argv[i], "--strict")) {
            strict = true;
        } else {
            disc = NULL;
            break;
        }
    }
    if (disc == NULL || first < 0 || first >= STAGES) {
        fprintf(stderr, "er_model_view --disc DISC [--stage N | --stages] [--weapons] [--particles] [--pictures DIR] "
                        "[--strict]\n(with none of them: all)\n");
        return 2;
    }
    if (!stages && !weapons && !particles) {
        stages = weapons = particles = 1;
    }
    setvbuf(stdout, NULL, _IONBF, 0);
    open_archive(disc);
    port_native_on = 1;
    if (!port_native_open(NULL)) {
        die("no Vulkan 1.3 here");
    }
    native_checks(1);
    picture = more((size_t)PORT_GS_FRAME_PIXELS * 4);
    for (int c = 0; c < 3; c++) {
        identity(light_directions);
        for (int k = 0; k < 4; k++) {
            light_colours[k][c] = k == 3 ? 0.6f : 0.4f;
        }
    }
    if (particles) {
        show_particles(true, strict, dir);
    }
    if (weapons) {
        show_weapons(strict, dir);
    }
    for (int s = first; stages && s <= last; s++) {
        render_texmem_clear();
        load_always();
        show_stage((uint32_t)s, strict, dir);
    }
    native_draw_stats(&draws);
    render_stats(&stats);
    printf("%u packets, %u strip models, %u clips, %u parts, %u strips, %llu vertices\n", (unsigned)total.packets,
           (unsigned)total.strip_models, (unsigned)total.clips, (unsigned)total.parts, (unsigned)total.strips,
           (unsigned long long)total.vertices);
    printf("%llu meshes made, %u draws, %u not possible, %u of a texture nobody loaded, %u vertices mended, %u models "
           "empty, %u with nothing to see, %u validation messages\n",
           (unsigned long long)draws.made, draws.draws, draws.dropped, draws.unloaded, draws.mended,
           (unsigned)total.empty, (unsigned)total.invisible, stats.validation_messages);
    port_native_close();
    return draws.dropped || total.empty || stats.validation_messages ? 1 : 0;
}
