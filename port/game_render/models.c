/* Models: the game's model data made into meshes, kept by what is in them, and drawn.
 *
 * The game edits model data in place (colours, waves, mirrored and swapped axes, TEX0 and PRIM words) from two dozen
 * functions, reuses the same memory for the next stage's models, and draws one packet for several things with another
 * colour each time. So a mesh is not found by its address but by its content: the bytes are hashed at every draw (some
 * gigabytes a second; a stage's frame is a few megabytes), and data seen before gives the mesh made before. Nothing has
 * to be told about an edit, and none can be forgotten. */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "bridge.h"
#include "port/host.h"
#include "port/platform.h"

typedef struct {
    float m[4][4];
} Matrix;

/* ---- The data's layout (decomp's game/gfx.h and actor.h; the numbers are little-endian as the PC's) ---- */

enum {
    SLOT_BYTES = 0x10, /* ModelOmdSlot */
    SLOT_STRIP_COUNT = 0x0A,
    PACKET_MESH_HEAD = 0x30,  /* a mesh's reference to its matrix */
    PACKET_STRIP_HEAD = 0x80, /* ModelStripHead: DMA tag, the texture's registers, the strip's GIF tag */
    PACKET_REGISTERS = 0x20,  /* a GIF tag, then register pairs: TEX0, TEX1, CLAMP in either order */
    PACKET_GIF_TAG = 0x70,
    PACKET_VERTEX = 0x40, /* ModelVertex: place, normal, s t q, colour */
    PACKET_STRIP_END = 0x10,
    STRIP_HEAD = 0x20, /* ModelStripHeader: count, PRIM, TEX0, TEX1 */
    STRIP_PRIM = 0x06,
    STRIP_TEX0 = 0x08,
    STRIP_TEX1 = 0x18,
    STRIP_VERTEX = 0x20, /* ModelStripVertex: place's and normal's numbers, s t */
    STRIP_VERTEX_ST = 0x08,
    GS_TEX0_1 = 0x06,
    GS_TEX0_2 = 0x07,
    GS_TEX1_1 = 0x14,
    GS_TEX1_2 = 0x15,
    TEX1_MMAG = 0x20,
    TEX0_TFX_SHIFT = 35, /* 1: the texture's colour as it is */
};

static uint16_t u16_at(const uint8_t *p) {
    uint16_t v;

    memcpy(&v, p, sizeof v);
    return v;
}

static uint32_t u32_at(const uint8_t *p) {
    uint32_t v;

    memcpy(&v, p, sizeof v);
    return v;
}

static uint64_t u64_at(const uint8_t *p) {
    uint64_t v;

    memcpy(&v, p, sizeof v);
    return v;
}

static uint32_t packet_strip_vertices(const uint8_t *strip) {
    return ((u32_at(strip) & 0xFFFF) - 5) / 4;
}

/* ---- Content ---- */

/* Four lanes, so that the CPU does them side by side. Not against an attacker: against chance. */
static uint64_t hash(uint64_t h, const void *data, size_t size) {
    const uint64_t k = 0x9FB21C651E98DF25ull;
    const uint8_t *p = data;
    uint64_t a = h, b = h ^ 0x9E3779B97F4A7C15ull, c = h + 0xC2B2AE3D27D4EB4Full, d = ~h, w;

    bridge_stats.hashed_bytes += size;
    for (; size >= 32; size -= 32, p += 32) {
        a = (a ^ u64_at(p)) * k;
        b = (b ^ u64_at(p + 8)) * k;
        c = (c ^ u64_at(p + 16)) * k;
        d = (d ^ u64_at(p + 24)) * k;
        a ^= a >> 32;
        b ^= b >> 32;
        c ^= c >> 32;
        d ^= d >> 32;
    }
    for (; size; size -= size < 8 ? size : 8, p += 8) {
        w = 0;
        memcpy(&w, p, size < 8 ? size : 8);
        a = (a ^ w) * k;
        a ^= a >> 32;
    }
    a = (a ^ b >> 7) * k;
    a = (a ^ a >> 29 ^ c >> 5) * k;
    a = (a ^ a >> 29 ^ d >> 3) * k;
    return a ^ a >> 32;
}

/* ---- Meshes kept ---- */

typedef struct {
    uint64_t tex0; /* 0: the part has no texture */
} PartTexture;

/* What is drawn with one state: a model whose strips differ in blend or fog has several. */
typedef struct {
    RenderMesh mesh;
    uint32_t prim;
    uint32_t part_count;
    PartTexture *parts;
} Piece;

typedef struct {
    uint64_t key;
    uint32_t last_frame, frames; /* drawn last, and in how many */
    uint32_t triangles;
    uint32_t piece_count;
    Piece pieces[4]; /* blend and fog, each on or off */
} Kept;

static struct {
    Kept **at; /* open addressing; NULL: free */
    uint32_t room, count;
} kept;

/* An unused mesh stays as long again as it was in use, up to so many frames: one that is new every frame (a wave) goes
 * at once, a door's comes back. */
enum { KEPT_AT_LEAST = 4, KEPT_AT_MOST = 1200 };

static void *room_for(void *old, size_t size) {
    void *p = realloc(old, size);

    if (p == NULL) {
        PORT_FATAL("out of memory for the renderer's meshes");
    }
    return p;
}

static Kept **place_of(uint64_t key) {
    uint32_t i = (uint32_t)key & (kept.room - 1);

    while (kept.at[i] != NULL && kept.at[i]->key != key) {
        i = (i + 1) & (kept.room - 1);
    }
    return &kept.at[i];
}

static void resize_kept(uint32_t room) {
    Kept **old = kept.at;
    uint32_t old_room = kept.room;

    kept.at = calloc(room, sizeof *kept.at);
    if (kept.at == NULL) {
        PORT_FATAL("out of memory for the renderer's meshes");
    }
    kept.room = room;
    for (uint32_t i = 0; i < old_room; i++) {
        if (old[i] != NULL) {
            *place_of(old[i]->key) = old[i];
        }
    }
    free(old);
}

static void forget(Kept *k) {
    for (uint32_t i = 0; i < k->piece_count; i++) {
        render_mesh_destroy(k->pieces[i].mesh);
        free(k->pieces[i].parts);
    }
    bridge_stats.models--;
    bridge_stats.triangles -= k->triangles;
    free(k);
}

void bridge_models_lost(void) {
    for (uint32_t i = 0; i < kept.room; i++) {
        if (kept.at[i] != NULL) {
            for (uint32_t p = 0; p < kept.at[i]->piece_count; p++) {
                free(kept.at[i]->pieces[p].parts);
            }
            free(kept.at[i]);
        }
    }
    free(kept.at);
    memset(&kept, 0, sizeof kept);
    bridge_stats.models = bridge_stats.triangles = 0;
}

void bridge_models_end_frame(void) {
    uint32_t frame = bridge_frame_number(), gone = 0;

    if (frame % 16 != 0) {
        return;
    }
    for (uint32_t i = 0; i < kept.room; i++) {
        Kept *k = kept.at[i];

        if (k != NULL) {
            uint32_t keep = k->frames < KEPT_AT_LEAST ? KEPT_AT_LEAST : k->frames;

            if (frame - k->last_frame > (keep > KEPT_AT_MOST ? KEPT_AT_MOST : keep)) {
                forget(k);
                kept.at[i] = NULL;
                gone++;
            }
        }
    }
    if (gone) {
        kept.count -= gone;
        resize_kept(kept.room); /* (closes the gaps) */
    }
}

/* ---- Making a mesh ---- */

/* A strip, fan or list of triangles wherever it came from. */
typedef struct {
    uint32_t prim;
    uint64_t tex0;
    bool nearest;
    uint32_t first, count; /* its vertices in `made` */
} Strip;

static struct {
    Strip *strips;
    uint32_t strip_count, strip_room;
    RenderVertex *vertices;
    uint32_t vertex_count, vertex_room;
    /* one piece's */
    RenderVertex *out;
    uint32_t out_count, out_room;
    uint32_t *index;
    uint32_t index_count, index_room;
    RenderMeshPart *parts;
    PartTexture *textures;
    uint32_t part_count, part_room;
} made;

#define GROW(list, room, need)                                                                                         \
    do {                                                                                                               \
        if ((need) > (room)) {                                                                                         \
            (room) = (need) * 2;                                                                                       \
            (list) = room_for((list), (size_t)(room) * sizeof *(list));                                                \
        }                                                                                                              \
    } while (0)

static RenderVertex *new_strip(uint32_t prim, uint64_t tex0, uint64_t tex1, uint32_t count) {
    Strip *s;

    GROW(made.strips, made.strip_room, made.strip_count + 1);
    GROW(made.vertices, made.vertex_room, made.vertex_count + count);
    s = &made.strips[made.strip_count++];
    s->prim = prim;
    s->tex0 = prim & PRIM_TEXTURED ? tex0 : 0;
    s->nearest = !(tex1 & TEX1_MMAG);
    s->first = made.vertex_count;
    s->count = count;
    made.vertex_count += count;
    return &made.vertices[s->first];
}

static bool same_place(const RenderVertex *a, const RenderVertex *b) {
    return a->bone == b->bone && !memcmp(a->position, b->position, sizeof a->position);
}

static void add_triangle(const Strip *s, uint32_t base, uint32_t a, uint32_t b, uint32_t c) {
    const RenderVertex *v = &made.vertices[s->first];

    if (same_place(&v[a], &v[b]) || same_place(&v[b], &v[c]) || same_place(&v[a], &v[c])) {
        return; /* (strips are joined with triangles of no size) */
    }
    GROW(made.index, made.index_room, made.index_count + 3);
    if (s->prim & PRIM_SMOOTH) {
        made.index[made.index_count++] = base + a;
        made.index[made.index_count++] = base + b;
        made.index[made.index_count++] = base + c;
        return;
    }
    /* one colour, the last corner's: corners of its own, with that one's normal and colour */
    GROW(made.out, made.out_room, made.out_count + 3);
    for (int i = 0; i < 3; i++) {
        RenderVertex *o = &made.out[made.out_count];

        *o = v[i == 0 ? a : i == 1 ? b : c];
        memcpy(o->normal, v[c].normal, sizeof o->normal);
        o->normal_bone = v[c].normal_bone;
        memcpy(o->colour, v[c].colour, sizeof o->colour);
        made.index[made.index_count++] = made.out_count++;
    }
}

static void add_strip(const Strip *s) {
    uint32_t base = made.out_count, first = made.index_count;
    RenderMeshPart *last = made.part_count ? &made.parts[made.part_count - 1] : NULL;

    if (s->prim & PRIM_SMOOTH) {
        GROW(made.out, made.out_room, made.out_count + s->count);
        memcpy(&made.out[base], &made.vertices[s->first], s->count * sizeof *made.out);
        made.out_count += s->count;
    }
    switch (s->prim & PRIM_TYPE) {
    case PRIM_STRIP:
        for (uint32_t i = 2; i < s->count; i++) {
            add_triangle(s, base, i - 2, i - 1, i);
        }
        break;
    case PRIM_FAN:
        for (uint32_t i = 2; i < s->count; i++) {
            add_triangle(s, base, 0, i - 1, i);
        }
        break;
    case PRIM_TRIANGLE:
        for (uint32_t i = 2; i < s->count; i += 3) {
            add_triangle(s, base, i - 2, i - 1, i);
        }
        break;
    default:
        bridge_stats.dropped++;
        port_log("native: a model's strip with PRIM %X", s->prim);
        break;
    }
    if (made.index_count == first) {
        return;
    }
    /* Joined only to the strip just before it: of two surfaces in one place the first drawn is seen. */
    if (last != NULL && made.textures[made.part_count - 1].tex0 == s->tex0 && last->nearest == s->nearest) {
        last->index_count = made.index_count - last->first_index;
        return;
    }
    if (made.part_count == made.part_room) {
        made.part_room = made.part_room * 2 + 8;
        made.parts = room_for(made.parts, made.part_room * sizeof *made.parts);
        made.textures = room_for(made.textures, made.part_room * sizeof *made.textures);
    }
    made.textures[made.part_count].tex0 = s->tex0;
    made.parts[made.part_count++] = (RenderMeshPart){first, made.index_count - first, 0, s->nearest,
                                                     (s->tex0 >> TEX0_TFX_SHIFT & 3) == 1};
}

static Kept *keep_made(uint64_t key) {
    Kept *k = calloc(1, sizeof *k);

    if (k == NULL) {
        PORT_FATAL("out of memory for the renderer's meshes");
    }
    k->key = key;
    for (uint32_t kind = 0; kind < 4; kind++) {
        uint32_t want = (kind & 1 ? PRIM_BLEND : 0) | (kind & 2 ? PRIM_FOG : 0);
        Piece *piece = &k->pieces[k->piece_count];

        made.out_count = made.index_count = made.part_count = 0;
        for (uint32_t i = 0; i < made.strip_count; i++) {
            if ((made.strips[i].prim & (PRIM_BLEND | PRIM_FOG)) == want) {
                add_strip(&made.strips[i]);
            }
        }
        if (made.index_count == 0) {
            continue;
        }
        piece->mesh = render_mesh_create(made.out, made.out_count, made.index, made.index_count, made.parts,
                                         made.part_count);
        if (piece->mesh == 0) {
            continue;
        }
        piece->prim = want;
        piece->part_count = made.part_count;
        piece->parts = room_for(NULL, made.part_count * sizeof *piece->parts);
        memcpy(piece->parts, made.textures, made.part_count * sizeof *piece->parts);
        k->triangles += made.index_count / 3;
        k->piece_count++;
    }
    if (kept.count * 2 >= kept.room) {
        resize_kept(kept.room ? kept.room * 2 : 1024);
    }
    *place_of(key) = k;
    kept.count++;
    bridge_stats.models++;
    bridge_stats.made++;
    bridge_stats.triangles += k->triangles;
    return k;
}

static Kept *find(uint64_t key) {
    Kept *k = kept.room ? *place_of(key) : NULL;

    if (k == NULL) {
        made.strip_count = made.vertex_count = 0;
    }
    return k;
}

/* ---- From a draw packet ---- */

static Kept *packet_mesh(const NativeModel *m, const uint8_t *slots, const uint8_t *packet) {
    uint64_t key = m->part_count;
    const uint8_t *p = packet;
    Kept *k;

    for (uint32_t i = 0; i < m->part_count; i++) {
        uint32_t strips = u16_at(slots + i * SLOT_BYTES + SLOT_STRIP_COUNT);
        const uint8_t *first = p += PACKET_MESH_HEAD;

        for (uint32_t s = 0; s < strips; s++) {
            p += PACKET_STRIP_HEAD + packet_strip_vertices(p) * PACKET_VERTEX + PACKET_STRIP_END;
        }
        key = hash(key + strips, first, (size_t)(p - first));
    }
    bridge_check_change(m->tag, packet, key);
    k = find(key);
    if (k != NULL) {
        return k;
    }
    p = packet;
    for (uint32_t i = 0; i < m->part_count; i++) {
        uint32_t strips = u16_at(slots + i * SLOT_BYTES + SLOT_STRIP_COUNT);

        p += PACKET_MESH_HEAD;
        for (uint32_t s = 0; s < strips; s++) {
            uint32_t count = packet_strip_vertices(p), registers = u32_at(p + PACKET_REGISTERS) & 0x7FFF;
            uint64_t tex0 = 0, tex1 = 0;
            RenderVertex *v;

            for (uint32_t r = 1; r <= registers && PACKET_REGISTERS + (r + 1) * 16 <= PACKET_GIF_TAG; r++) {
                const uint8_t *pair = p + PACKET_REGISTERS + r * 16;

                if (pair[8] == GS_TEX0_1 || pair[8] == GS_TEX0_2) {
                    tex0 = u64_at(pair);
                } else if (pair[8] == GS_TEX1_1 || pair[8] == GS_TEX1_2) {
                    tex1 = u64_at(pair);
                }
            }
            v = new_strip(u32_at(p + PACKET_GIF_TAG + 4) >> 15 & 0x7FF, tex0, tex1, count);
            p += PACKET_STRIP_HEAD;
            for (uint32_t n = 0; n < count; n++, v++, p += PACKET_VERTEX) {
                memcpy(v->position, p, 12);
                memcpy(v->normal, p + 0x10, 12);
                memcpy(v->uv, p + 0x20, 12);
                memcpy(v->colour, p + 0x30, 16);
                v->bone = v->normal_bone = (uint16_t)i;
            }
            p += PACKET_STRIP_END;
        }
    }
    return keep_made(key);
}

/* Which of VU1's programs a packet calls: number 0 has the point light, which the game hands to every packet. */
static bool packet_point_lit(const NativeModel *m, const uint8_t *slots, const uint8_t *packet) {
    enum { MSCAL_POINT_LIGHT = 0x14000400 };
    const uint8_t *p = packet;

    for (uint32_t i = 0; i < m->part_count; i++) {
        p += PACKET_MESH_HEAD;
        if (u16_at(slots + i * SLOT_BYTES + SLOT_STRIP_COUNT)) {
            p += PACKET_STRIP_HEAD + packet_strip_vertices(p) * PACKET_VERTEX;
            return u32_at(p + 12) == MSCAL_POINT_LIGHT;
        }
    }
    return false;
}

/* ---- From strips of numbered vertices ---- */

static size_t part_strips_size(const NativePart *part) {
    const uint8_t *p = part->strips;

    for (uint32_t s = 0; s < part->strip_count; s++) {
        p += STRIP_HEAD + u16_at(p) * STRIP_VERTEX;
    }
    return (size_t)(p - (const uint8_t *)part->strips);
}

static bool any_link(const NativeModel *m, const NativePart *parts) {
    for (uint32_t i = 0; i < m->part_count; i++) {
        if (parts[i].link_verts || parts[i].link_norms) {
            return true;
        }
    }
    return false;
}

typedef enum {
    STRIPS_PLAIN,
    STRIPS_SKY,        /* each vertex's fog goes where its normal would */
    STRIPS_ENVIRONMENT /* each vertex's normal goes where its texture's place would: what it reflects is its own affair,
                          even where the light is the triangle's last corner's */
} StripsFor;

/* A linked model has two bones a part: its own and the one its first vertices follow. */
static Kept *strips_mesh(const NativeModel *m, const NativePart *parts, uint32_t prim_clear, uint32_t prim_set,
                         StripsFor what) {
    uint32_t each = any_link(m, parts) ? 2 : 1;
    uint64_t key = ((uint64_t)m->part_count << 32 | prim_clear << 16 | prim_set) * 16 + each + (uint32_t)what * 4;
    Kept *k;

    for (uint32_t i = 0; i < m->part_count; i++) {
        const NativePart *part = &parts[i];

        key = hash(key + part->strip_count + ((uint64_t)part->link_verts << 32), part->strips, part_strips_size(part));
        key = hash(key + part->link_norms, part->verts, part->vert_count * sizeof *part->verts);
        key = hash(key, part->norms, part->norm_count * sizeof *part->norms);
    }
    if (m->part_count) {
        bridge_check_change(m->tag, parts[0].strips, key);
    }
    k = find(key);
    if (k != NULL) {
        return k;
    }
    for (uint32_t i = 0; i < m->part_count; i++) {
        const NativePart *part = &parts[i];
        const uint8_t *p = part->strips;

        for (uint32_t s = 0; s < part->strip_count; s++) {
            uint32_t count = u16_at(p), prim = ((u16_at(p + STRIP_PRIM) & 0x7FFu) & ~prim_clear) | prim_set;
            RenderVertex *v = new_strip(prim, u64_at(p + STRIP_TEX0), u64_at(p + STRIP_TEX1), count);

            p += STRIP_HEAD;
            for (uint32_t n = 0; n < count; n++, v++, p += STRIP_VERTEX) {
                uint32_t place = u16_at(p), normal = u16_at(p + 2);

                memset(v, 0, sizeof *v);
                /* (some files' strips name a normal past the last: the PS2 lights those with what is left there) */
                if (place >= part->vert_count || (normal >= part->norm_count && part->norm_count)) {
                    bridge_stats.mended++;
                    place = place >= part->vert_count ? part->vert_count - 1 : place;
                    normal = normal >= part->norm_count ? part->norm_count - 1 : normal;
                }
                if (part->vert_count) {
                    memcpy(v->position, part->verts[place], 12);
                }
                if (what == STRIPS_SKY) {
                    /* the game's: (8192 - (x x + y y) / 8) sixteenths, held between 0 and 255 */
                    float f = (8192.0f - (v->position[0] * v->position[0] + v->position[1] * v->position[1]) * 0.125f) /
                              16.0f;

                    v->normal[0] = f < 0 ? 0 : f > 255 ? 255 : f;
                } else if (part->norm_count) {
                    memcpy(v->normal, part->norms[normal], 12);
                }
                if (what == STRIPS_ENVIRONMENT) {
                    memcpy(v->uv, v->normal, sizeof v->uv);
                } else {
                    memcpy(v->uv, p + STRIP_VERTEX_ST, 8);
                    v->uv[2] = 1.0f;
                }
                v->colour[0] = v->colour[1] = v->colour[2] = v->colour[3] = 128.0f;
                v->bone = (uint16_t)(i * each + (place < part->link_verts ? 1 : 0));
                v->normal_bone = (uint16_t)(i * each + (normal < part->link_norms ? 1 : 0));
            }
        }
    }
    return keep_made(key);
}

/* ---- Drawing ---- */

static Matrix bones[RENDER_MAX_BONES];
static uint8_t hidden[RENDER_MAX_BONES];

static void multiply(Matrix *out, NativeMatrix a, const float *b) {
    for (int c = 0; c < 4; c++) {
        for (int r = 0; r < 4; r++) {
            out->m[c][r] =
                a[0][r] * b[c * 4] + a[1][r] * b[c * 4 + 1] + a[2][r] * b[c * 4 + 2] + a[3][r] * b[c * 4 + 3];
        }
    }
}

static void set_bone(const NativeModel *m, uint32_t i, const float *matrix) {
    hidden[i] = matrix == NULL;
    if (matrix == NULL) {
        memset(&bones[i], 0, sizeof bones[i]);
    } else if (m->world != NULL) {
        multiply(&bones[i], m->world, matrix);
    } else {
        memcpy(&bones[i], matrix, sizeof bones[i]);
    }
}

/* The bones for a mesh made by packet_mesh (parts NULL) or strips_mesh; how many, 0: nothing to see. */
static uint32_t set_bones(const NativeModel *m, const NativePart *parts) {
    uint32_t each = parts != NULL && any_link(m, parts) ? 2 : 1, seen = 0;

    if (m->part_count * each > RENDER_MAX_BONES) {
        bridge_stats.dropped++;
        port_log("native: %s: a model of %u parts", m->tag, (unsigned)m->part_count);
        return 0;
    }
    for (uint32_t i = 0; i < m->part_count; i++) {
        set_bone(m, i * each, m->bones[i]);
        seen += m->bones[i] != NULL;
        if (each == 2) {
            set_bone(m, i * 2 + 1, m->bones[i] != NULL ? parts[i].link : NULL);
        }
    }
    return seen ? m->part_count * each : 0;
}

/* An instance with what every kind of draw has. */
static RenderInstance start(const NativeModel *m, uint32_t bone_count) {
    RenderInstance in = {0};

    in.id.owner = (uint64_t)(uintptr_t)m->owner ^ (uint64_t)m->life << 48;
    in.id.pass = m->pass;
    in.bones = (const float(*)[4][4])bones;
    in.hidden_bones = hidden;
    in.bone_count = bone_count;
    in.tint[0] = in.tint[1] = in.tint[2] = in.tint[3] = 1.0f;
    in.fog[0] = m->fog[0];
    in.fog[1] = m->fog[1];
    in.z_bias = m->z_bias;
    in.tag = m->tag;
    in.follows = strcmp(m->tag, "weapon") == 0 ? RENDER_WITH_VIEW : RENDER_IN_WORLD;
    if (m->point_light != NULL && m->point_colour != NULL) {
        memcpy(in.point_light, m->point_light, sizeof in.point_light);
        memcpy(in.point_colour, m->point_colour, sizeof in.point_colour);
    }
    return in;
}

static void draw(const NativeModel *m, Kept *k, RenderInstance *in) {
    if (k->last_frame != bridge_frame_number()) {
        k->last_frame = bridge_frame_number();
        k->frames++;
    }
    for (uint32_t i = 0; i < k->piece_count; i++) {
        const Piece *piece = &k->pieces[i];
        BridgeState s = bridge_state(m->context, piece->prim);
        uint32_t part = in->id.part;

        if (s.nothing) {
            continue;
        }
        in->state = (RenderState){s.blend, s.fix, s.holes, s.depth, s.depth_write, (piece->prim & PRIM_FOG) != 0};
        if (in->texture == 0) {
            for (uint32_t t = 0; t < piece->part_count; t++) {
                uint64_t tex0 = piece->parts[t].tex0;
                bool of_frame;

                /* (as the texture memory is now: the same place holds others at other times) */
                render_mesh_set_texture(piece->mesh, t,
                                        tex0 ? bridge_texture(m->tag, tex0, &of_frame) : 0);
            }
        }
        in->mesh = piece->mesh;
        in->id.part = part * 4 + i;
        render_draw(in);
        in->id.part = part;
        bridge_stats.draws++;
    }
}

static RenderLights lights_of(const NativeModel *m) {
    RenderLights l;

    memcpy(l.direction, m->light, sizeof l.direction);
    memcpy(l.colour, m->colours, sizeof l.colour);
    return l;
}

/* People, monsters and effects lose the triangles that come too near, so that one at arm's length, or a spell that starts
 * at the player's hand, does not cover the picture with its inside; walls, and what the player holds, are cut at the
 * eye. */
static bool drops_triangles(const NativeModel *m) {
    return strcmp(m->tag, "actor") == 0 || strcmp(m->tag, "particle") == 0;
}

/* What all drawers of strips have in common. Their Z is in sixteenths when they hold it against 0xFFFFFF, so that they
 * give up at 16 units from the eye, not at 1. */
static void strip_rules(const NativeModel *m, RenderInstance *in) {
    in->flat_texture = true;
    in->early_near = true;
    in->whole_triangles = drops_triangles(m);
}

void native_packet(const NativeModel *m, const void *slots, const void *packet) {
    RenderInstance in;
    RenderLights lights;
    uint32_t n;

    if (!bridge_drawing(m->tag) || (n = set_bones(m, NULL)) == 0) {
        return;
    }
    in = start(m, n);
    if (!bridge_world_camera(&in.camera)) {
        return;
    }
    lights = lights_of(m);
    in.lights = &lights;
    in.shade = RENDER_SHADE_LIT;
    in.whole_triangles = drops_triangles(m);
    if (!packet_point_lit(m, slots, packet)) {
        in.point_light[3] = 0;
    }
    draw(m, packet_mesh(m, slots, packet), &in);
}

/* Where a part's vertex comes on the picture, in the PS2's pixels from its middle, and how far off it is. False where
 * the game's drawers of strips take it for lost: behind the eye or nearer than 16 units. */
static bool vertex_seen(const NativePart *part, uint32_t v, const Matrix *own, const Matrix *link, float at[2], float *w) {
    const float(*view)[4] = bridge_view();
    const RenderCamera *camera = bridge_camera();
    const float *p = part->verts[v];
    const float(*b)[4] = v < part->link_verts ? link->m : own->m;
    float world[3], eye[3], z;

    for (int k = 0; k < 3; k++) {
        world[k] = b[0][k] * p[0] + b[1][k] * p[1] + b[2][k] * p[2] + b[3][k];
    }
    for (int k = 0; k < 3; k++) {
        eye[k] = view[0][k] * world[0] + view[1][k] * world[1] + view[2][k] * world[2] + view[3][k];
    }
    if (eye[2] <= 0) {
        return false;
    }
    z = camera->z_scale / eye[2] + camera->z_offset;
    if (z < 0 || z > 0xFFFFF) {
        return false;
    }
    at[0] = camera->focal[0] * eye[0] / eye[2] + camera->centre[0] - RENDER_SCREEN_W / 2;
    at[1] = camera->focal[1] * eye[1] / eye[2] + camera->centre[1] - RENDER_SCREEN_H / 2;
    *w = eye[2];
    return true;
}

/* The parts that a drawer leaves out whole (NATIVE_LEAVES_*). Settled here, once for a step of the game, so that all
 * pictures up to the next step agree. Returns how many are left.
 *
 * Outside: none of the vertices is on the screen, or not far off it. A part so near that it reaches past all sides goes,
 * and what is behind it is seen. One that is off to one side covers nothing, and a wider picture may show it: it stays.
 * Fogged: every vertex is where there is nothing but fog. */
static uint32_t leave_out_parts(const NativeModel *m, const NativePart *parts, uint32_t bone_count, int leaves) {
    uint32_t each = bone_count / m->part_count, left = 0;

    for (uint32_t i = 0; i < m->part_count; i++) {
        const Matrix *own = &bones[i * each];
        bool seen = false, clear = false;
        uint32_t sides = 15; /* those that every vertex before the eye is beyond: left, right, above, below */

        for (uint32_t v = 0; v < parts[i].vert_count && !hidden[i * each] && leaves != NATIVE_LEAVES_NONE; v++) {
            float at[2], w;

            if (!vertex_seen(&parts[i], v, own, own + (each == 2), at, &w)) {
                clear = true; /* (the game counts only those it can see as fogged) */
                continue;
            }
            seen = seen || (at[0] >= -350 && at[0] <= 350 && at[1] >= -150 && at[1] <= 150);
            clear = clear || m->fog[0] + m->fog[1] / w >= 0;
            sides &= (at[0] < -350 ? 1u : 0) | (at[0] > 350 ? 2u : 0) | (at[1] < -150 ? 4u : 0) | (at[1] > 150 ? 8u : 0);
        }
        if ((leaves == NATIVE_LEAVES_OUTSIDE && !seen && (sides == 0 || sides == 15)) || /* (15: all behind the eye) */
            (leaves == NATIVE_LEAVES_FOGGED && !clear)) {
            hidden[i * each] = hidden[(i + 1) * each - 1] = 1;
        }
        left += !hidden[i * each];
    }
    return left;
}

void native_strips_lit(const NativeModel *m, const NativePart *parts, uint32_t prim_set) {
    RenderInstance in;
    RenderLights lights;
    uint32_t n;

    if (!bridge_drawing(m->tag) || (n = set_bones(m, parts)) == 0) {
        return;
    }
    in = start(m, n);
    strip_rules(m, &in);
    if (!bridge_world_camera(&in.camera) || leave_out_parts(m, parts, n, NATIVE_LEAVES_OUTSIDE) == 0) {
        return;
    }
    lights = lights_of(m);
    in.lights = &lights;
    in.shade = RENDER_SHADE_LIT;
    draw(m, strips_mesh(m, parts, 0, prim_set, STRIPS_PLAIN), &in);
}

/* The way to the eye as the part sees it, as the game works it out: the camera's place in the part's space, turned by
 * the camera, made 1 long. */
static void eye_from(const Matrix *bone, float out[3]) {
    const float(*view)[4] = bridge_view();
    float place[3], there[3], local[3], length;
    const float(*b)[4] = bone->m;
    float det = b[0][0] * (b[1][1] * b[2][2] - b[1][2] * b[2][1]) - b[1][0] * (b[0][1] * b[2][2] - b[0][2] * b[2][1]) +
                b[2][0] * (b[0][1] * b[1][2] - b[0][2] * b[1][1]);

    for (int i = 0; i < 3; i++) {
        place[i] = -(view[i][0] * view[3][0] + view[i][1] * view[3][1] + view[i][2] * view[3][2]);
    }
    for (int i = 0; i < 3; i++) {
        there[i] = place[i] - b[3][i];
    }
    /* (the bones turn and may scale: the inverse by its cofactors) */
    for (int i = 0; i < 3; i++) {
        const float *p = b[(i + 1) % 3], *q = b[(i + 2) % 3];

        local[i] = ((p[1] * q[2] - p[2] * q[1]) * there[0] + (p[2] * q[0] - p[0] * q[2]) * there[1] +
                    (p[0] * q[1] - p[1] * q[0]) * there[2]) /
                   (det != 0 ? det : 1.0f);
    }
    for (int i = 0; i < 3; i++) {
        out[i] = view[0][i] * local[0] + view[1][i] * local[1] + view[2][i] * local[2];
    }
    length = sqrtf(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
    for (int i = 0; i < 3; i++) {
        out[i] /= length > 0 ? length : 1.0f;
    }
}

/* Leaves only the parts from `first` to before `end` to be seen, of those in `there`. */
static void show_parts(const uint8_t *there, uint32_t bone_count, uint32_t each, uint32_t first, uint32_t end) {
    for (uint32_t i = 0; i < bone_count; i++) {
        hidden[i] = i >= first * each && i < end * each ? there[i] : 1;
    }
}

void native_strips_environment(const NativeModel *m, const NativePart *parts, uint32_t prim_set, uint64_t tex0,
                               const uint8_t *shines) {
    static uint8_t there[RENDER_MAX_BONES];
    NativeModel over = *m;
    RenderInstance in, shine;
    RenderLights lights;
    Kept *k, *mirror;
    uint32_t n, each;
    bool of_frame;

    over.context = 2;
    if (!bridge_drawing(m->tag) || (n = set_bones(m, parts)) == 0) {
        return;
    }
    in = start(m, n);
    strip_rules(m, &in);
    if (!bridge_world_camera(&in.camera)) {
        return;
    }
    lights = lights_of(m);
    in.lights = &lights;
    in.shade = RENDER_SHADE_LIT;
    shine = in;
    shine.id.pass++;
    shine.shade = RENDER_SHADE_ENVIRONMENT;
    shine.texture = bridge_texture(m->tag, tex0, &of_frame);
    shine.z_offset_bias = 2000.0f / 16; /* (the game adds 2000 where Z is in sixteenths) */
    k = strips_mesh(m, parts, 0, prim_set, STRIPS_PLAIN);
    mirror = strips_mesh(m, parts, 0, PRIM_BLEND, STRIPS_ENVIRONMENT);
    each = n / m->part_count;
    memcpy(there, hidden, n);
    /* One part's shine is drawn before the next part: it lies a little before its own and can hide what of the next is
     * nearly as far away. Parts that do not shine go together. */
    for (uint32_t i = 0, first = 0; i < m->part_count; i++) {
        if (!shines[i] && i + 1 < m->part_count) {
            continue;
        }
        show_parts(there, n, each, first, i + 1);
        in.id.part = first;
        draw(m, k, &in);
        first = i + 1;
        if (shines[i] && !there[i * each]) {
            show_parts(there, n, each, i, i + 1);
            eye_from(&bones[i * each], shine.environment_eye); /* (each part has its own way to the eye) */
            shine.id.part = i;
            draw(&over, mirror, &shine);
        }
    }
}

void native_strips_colour(const NativeModel *m, const NativePart *parts, const float colour[4], uint32_t prim_clear,
                          uint32_t prim_set) {
    RenderInstance in;
    uint32_t n;

    if (!bridge_drawing(m->tag) || (n = set_bones(m, parts)) == 0) {
        return;
    }
    in = start(m, n);
    strip_rules(m, &in);
    if (!bridge_world_camera(&in.camera) || leave_out_parts(m, parts, n, m->leaves) == 0) {
        return;
    }
    in.shade = RENDER_SHADE_FLAT;
    memcpy(in.tint, colour, sizeof in.tint);
    draw(m, strips_mesh(m, parts, prim_clear, prim_set, STRIPS_PLAIN), &in);
}

void native_strips_sky(const NativeModel *m, const NativePart *parts, NativeMatrix screen, const float colour[4],
                       uint32_t prim_set, int y_offset) {
    RenderInstance in;
    RenderCamera c;
    uint32_t n;
    float middle;

    if (!bridge_drawing(m->tag) || (n = set_bones(m, parts)) == 0) {
        return;
    }
    in = start(m, n);
    strip_rules(m, &in);
    in.follows = RENDER_ROUND_THE_EYE;
    /* The game puts 65536 where its matrix has the Z row's own number, which comes to a Z of 1 or 2 out of 2^24 all
     * over: behind everything. With W = middle - z the same numbers are a camera's. */
    bridge_camera_numbers(screen, &c);
    middle = m->world != NULL ? m->world[3][2] : 0.0f;
    in.camera = bridge_eye_camera(screen, 65536.0f - c.z_offset * middle, c.z_offset, (float)y_offset, 2);
    in.shade = RENDER_SHADE_FLAT;
    in.fog_from_vertex = true;
    memcpy(in.tint, colour, sizeof in.tint);
    draw(m, strips_mesh(m, parts, 0, prim_set, STRIPS_SKY), &in);
}

void native_strips_shadow(const NativeModel *m, const NativePart *parts, NativeMatrix to_caster, float scale,
                          uint64_t tex0) {
    RenderInstance in;
    uint32_t n;
    bool of_frame;
    float size = 100.0f * scale;

    if (!bridge_drawing(m->tag) || size <= 0 || (n = set_bones(m, parts)) == 0) {
        return;
    }
    in = start(m, n);
    if (!bridge_world_camera(&in.camera)) {
        return;
    }
    in.shade = RENDER_SHADE_PROJECTED;
    in.tint[0] = in.tint[1] = in.tint[2] = 255.0f;
    in.tint[3] = 128.0f;
    in.texture = bridge_texture(m->tag, tex0, &of_frame);
    in.clamp_texture = true;
    /* s, t = the caster's x, z, over the blob's size, from its corner */
    for (int c = 0; c < 4; c++) {
        in.projection[c][0] = (to_caster[c][0] + (c == 3 ? size / 2 : 0)) / size;
        in.projection[c][1] = (to_caster[c][2] + (c == 3 ? size / 2 : 0)) / size;
    }
    in.projection[3][3] = 1.0f;
    draw(m, strips_mesh(m, parts, PRIM_FOG, PRIM_BLEND | PRIM_TEXTURED, STRIPS_PLAIN), &in);
}
