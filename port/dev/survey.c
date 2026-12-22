/* --do survey: what the loaded stage's data says of the places the player is sent to and of its light. For each
   entrance the floor under it, found as Collision's own search does (the highest one from 80 above the feet down),
   but over every model, those switched off too. */
/* (the host's own C library here, not the names the build gives the game: port/game_names.h) */
#undef rand
#undef srand
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common.h"
#include "game_work.h"
#include "game/collision.h"
#include "game/core.h"
#include "game/gfx.h"
#include "game/player.h"
#include "port/platform.h"
#include "stage_list.h"
#include "survey.h"

#define STEP_UP 80.0f /* Collision's: a floor this much above the feet is stepped on */
#define FARTHEST 8192.0f

static void to_world(ModelInstance *model, const f32 *vertex, f32 *world) {
    for (int i = 0; i < 3; i++) {
        world[i] = vertex[0] * model->world_mat[0][i] + vertex[1] * model->world_mat[1][i] +
                   vertex[2] * model->world_mat[2][i] + model->world_mat[3][i];
    }
}

/* the height of the triangle's plane at x, z; 0 when they are outside it */
static int height_at(f32 (*corner)[4], f32 x, f32 z, f32 *y) {
    f32 ax = corner[1][0] - corner[0][0], az = corner[1][2] - corner[0][2];
    f32 bx = corner[2][0] - corner[0][0], bz = corner[2][2] - corner[0][2];
    f32 px = x - corner[0][0], pz = z - corner[0][2];
    f32 area = ax * bz - az * bx, u, v;

    if (fabsf(area) < 0.001f) {
        return 0;
    }
    u = (px * bz - pz * bx) / area;
    v = (ax * pz - az * px) / area;
    if (u < 0.0f || v < 0.0f || u + v > 1.0f) {
        return 0;
    }
    *y = corner[0][1] + u * (corner[1][1] - corner[0][1]) + v * (corner[2][1] - corner[0][1]);
    return 1;
}

/* on the side of the stage (a house's inside, or the outside) that the player is on; most stages have one side */
static int on_this_side(ModelInstance *model) {
    return (model->info->stage_layer & 1) == game_work_state.active_stage_layer;
}

/* the floors of one kind: how many triangles, and the middle of the largest */
typedef struct {
    u32 count;
    f32 area, at[3];
} FloorKind;

static void note_kind(FloorKind *kind, f32 corner[3][4]) {
    f32 area = fabsf((corner[1][0] - corner[0][0]) * (corner[2][2] - corner[0][2]) -
                     (corner[2][0] - corner[0][0]) * (corner[1][2] - corner[0][2]));

    kind->count++;
    if (area >= kind->area) {
        kind->area = area;
        for (int a = 0; a < 3; a++) {
            kind->at[a] = (corner[0][a] + corner[1][a] + corner[2][a]) / 3.0f;
        }
    }
}

/* the floors of one model; kinds counts its floor triangles by what they do when given */
static void search_model(ModelInstance *model, int index, int prop, f32 x, f32 feet, f32 z, DevFloor *best, FloorKind *kinds) {
    ModelHmdHeader *hmd = model->hmd_data;
    ModelHmdCursor p;
    sceVu0FVECTOR *vertices;

    if (hmd == NULL || hmd->vert_count < 4) {
        return;
    }
    vertices = EE_PTR(sceVu0FVECTOR *, hmd->verts);
    p.group = EE_PTR(ModelHmdGroup *, hmd->groups);
    for (u32 g = 0; g < hmd->group_count; g++) {
        ModelHmdEntry *entry = p.group->entries;
        s32 count = p.group->entry_count - 2;

        for (s32 i = 0; i < count; i++) {
            f32 corner[3][4], y;

            if (entry[i].color[0] == 0xFF || entry[i].color[1] != 0xFF) {
                continue; /* (a wall, or neither) */
            }
            for (int c = 0; c < 3; c++) {
                /* (the corners are named by their places on the scratchpad, where Collision puts them) */
                to_world(model, vertices[EE_PTR(sceVu0FVECTOR *, entry[i + c].target) - COLLISION_VERTS], corner[c]);
            }
            if (kinds != NULL) {
                note_kind(&kinds[entry[i].color[2]], corner);
                continue;
            }
            if (height_at(corner, x, z, &y) && y >= feet - STEP_UP && y <= feet - STEP_UP + FARTHEST &&
                (!best->found || y < best->height)) {
                best->found = 1;
                best->height = y;
                best->kind = entry[i].color[2];
                best->model = index;
                best->prop = prop;
                best->off = (model->flags & 2) != 0;
            }
        }
        p.entry = entry + count + 2;
    }
}

DevFloor dev_floor_under(f32 x, f32 feet, f32 z, int with_off) {
    DevFloor best = {0};

    for (s32 i = 0; i < stage_control->slot_count; i++) {
        if (on_this_side(&stage_model_slots[i]) && (with_off || !(stage_model_slots[i].flags & 2))) {
            search_model(&stage_model_slots[i], i, 0, x, feet, z, &best, NULL);
        }
    }
    for (s32 i = 0; i < stage_control->prop_count; i++) {
        if (on_this_side(&stage_prop_model_slots[i]) && (with_off || !(stage_prop_model_slots[i].flags & 2))) {
            search_model(&stage_prop_model_slots[i], i, 1, x, feet, z, &best, NULL);
        }
    }
    return best;
}

/* ---- Many places ---------------------------------------------------------------------------------- */
#define CELL 400.0f
#define CELLS 256 /* a side; places farther out share the cells of others */
#define MAX_TRIANGLES 200000
#define MAX_ENTRIES 2000000

typedef struct __attribute__((aligned(16))) {
    sceVu0FVECTOR corner[3];
    u8 wall, kind, prop;
    s32 model;
} Triangle;

static Triangle *triangles;
static s32 triangle_count, *cell_first, *cell_next, *cell_triangle, cell_entries;

static s32 cell_of(f32 x) {
    return (s32)floorf(x / CELL) & (CELLS - 1);
}

static void gather_model(ModelInstance *model, s32 index, int prop) {
    ModelHmdHeader *hmd = model->hmd_data;
    ModelHmdCursor p;
    sceVu0FVECTOR *vertices;

    if (hmd == NULL || hmd->vert_count < 4) {
        return;
    }
    vertices = EE_PTR(sceVu0FVECTOR *, hmd->verts);
    p.group = EE_PTR(ModelHmdGroup *, hmd->groups);
    for (u32 g = 0; g < hmd->group_count; g++) {
        ModelHmdEntry *entry = p.group->entries;
        s32 count = p.group->entry_count - 2;

        for (s32 i = 0; i < count && triangle_count < MAX_TRIANGLES; i++) {
            Triangle *t = &triangles[triangle_count];
            f32 low[2], high[2];

            if (entry[i].color[0] != 0xFF && entry[i].color[1] != 0xFF) {
                continue;
            }
            for (int c = 0; c < 3; c++) {
                to_world(model, vertices[EE_PTR(sceVu0FVECTOR *, entry[i + c].target) - COLLISION_VERTS], t->corner[c]);
                t->corner[c][3] = 1.0f;
            }
            t->wall = entry[i].color[0] == 0xFF;
            t->kind = entry[i].color[2];
            t->prop = (u8)prop;
            t->model = index;
            for (int a = 0; a < 2; a++) {
                low[a] = fminf(fminf(t->corner[0][a * 2], t->corner[1][a * 2]), t->corner[2][a * 2]) - 120.0f;
                high[a] = fmaxf(fmaxf(t->corner[0][a * 2], t->corner[1][a * 2]), t->corner[2][a * 2]) + 120.0f;
            }
            for (f32 x = floorf(low[0] / CELL) * CELL; x <= high[0]; x += CELL) {
                for (f32 z = floorf(low[1] / CELL) * CELL; z <= high[1] && cell_entries < MAX_ENTRIES; z += CELL) {
                    s32 cell = cell_of(x) * CELLS + cell_of(z);

                    cell_triangle[cell_entries] = triangle_count;
                    cell_next[cell_entries] = cell_first[cell];
                    cell_first[cell] = cell_entries++;
                }
            }
            triangle_count++;
        }
        p.entry = entry + count + 2;
    }
}

void dev_model_middle(ModelInstance *model, f32 *middle) {
    ModelHmdHeader *hmd = model->hmd_data;
    f32 low[3] = {1e30f, 1e30f, 1e30f}, high[3] = {-1e30f, -1e30f, -1e30f}, at[3];

    memcpy(middle, model->pos, 4 * sizeof(f32));
    if (hmd == NULL || hmd->vert_count == 0) {
        return;
    }
    for (u32 i = 0; i < hmd->vert_count; i++) {
        to_world(model, EE_PTR(sceVu0FVECTOR *, hmd->verts)[i], at);
        for (int a = 0; a < 3; a++) {
            low[a] = fminf(low[a], at[a]);
            high[a] = fmaxf(high[a], at[a]);
        }
    }
    for (int a = 0; a < 3; a++) {
        middle[a] = (low[a] + high[a]) * 0.5f;
    }
}

void dev_floors_gather(void) {
    if (triangles == NULL) {
        triangles = calloc(MAX_TRIANGLES, sizeof(Triangle));
        cell_first = malloc(CELLS * CELLS * sizeof(s32));
        cell_next = malloc(MAX_ENTRIES * sizeof(s32));
        cell_triangle = malloc(MAX_ENTRIES * sizeof(s32));
        if (triangles == NULL || cell_first == NULL || cell_next == NULL || cell_triangle == NULL) {
            PORT_FATAL("--route: no memory");
        }
    }
    memset(cell_first, 0xFF, CELLS * CELLS * sizeof(s32));
    triangle_count = cell_entries = 0;
    for (s32 i = 0; i < stage_control->slot_count; i++) {
        if (on_this_side(&stage_model_slots[i])) {
            gather_model(&stage_model_slots[i], i, 0);
        }
    }
    for (s32 i = 0; i < stage_control->prop_count; i++) {
        if (on_this_side(&stage_prop_model_slots[i]) && !(stage_prop_model_slots[i].flags & 1)) {
            const ActorInfo *info = stage_prop_model_slots[i].info;

            /* (what can neither be touched nor take an item is no door) */
            gather_model(&stage_prop_model_slots[i], i, info->interaction_script_id != 0 || info->flags.fields.script_id != 0);
        }
    }
}

DevFloor dev_gathered_floor(f32 x, f32 feet, f32 z) {
    DevFloor best = {0};

    for (s32 e = cell_first[cell_of(x) * CELLS + cell_of(z)]; e >= 0; e = cell_next[e]) {
        Triangle *t = &triangles[cell_triangle[e]];
        f32 y;

        if (!t->wall && height_at(t->corner, x, z, &y) && y >= feet - STEP_UP && y <= feet - STEP_UP + FARTHEST &&
            (!best.found || y < best.height)) {
            best = (DevFloor){1, y, t->kind, t->model, t->prop, 0};
        }
    }
    return best;
}

int dev_gathered_walls(f32 x, f32 feet, f32 z, f32 radius) {
    sceVu0FVECTOR base = {x, feet, z, 1.0f};
    int found = 0;

    for (s32 e = cell_first[cell_of(x) * CELLS + cell_of(z)]; e >= 0 && found < 2; e = cell_next[e]) {
        Triangle *t = &triangles[cell_triangle[e]];

        if (t->wall && found < 2 - t->prop) {
            Collision_TestCylinderTriangle(t->corner[0], t->corner[1], t->corner[2], base, radius,
                                           player_render_work.height);
            if (COLLISION_RESULT->hit != 0) {
                found = 2 - t->prop;
            }
        }
    }
    return found;
}

int dev_gathered_wall_between(const f32 *eye, const f32 *feet) {
    f32 far = hypotf(feet[0] - eye[0], feet[2] - eye[2]);

    for (f32 at = 50.0f; at < far; at += 50.0f) {
        f32 x = eye[0] + (feet[0] - eye[0]) * at / far, z = eye[2] + (feet[2] - eye[2]) * at / far;

        if (dev_gathered_walls(x, feet[1], z, 10.0f)) {
            return 1;
        }
    }
    return 0;
}

void dev_survey(void) {
    const DevStageInfo *stage = &dev_stage_list()[current_stage_id];
    const StageSettings *set = &stage_control->settings;
    static FloorKind kinds[256];

    memset(kinds, 0, sizeof(kinds));

    port_log("survey %d: clear %.0f,%.0f,%.0f; lights %.2f,%.2f,%.2f %.2f,%.2f,%.2f %.2f,%.2f,%.2f; ambient (%d) "
             "%.2f,%.2f,%.2f; by the hour %d; fog %.0f to %.0f of %u,%u,%u; seen to %d steps (%d)",
             current_stage_id, set->clear_color[0], set->clear_color[1], set->clear_color[2],
             ((const f32 *)&set->light_color[0])[0], ((const f32 *)&set->light_color[0])[1],
             ((const f32 *)&set->light_color[0])[2], ((const f32 *)&set->light_color[1])[0],
             ((const f32 *)&set->light_color[1])[1], ((const f32 *)&set->light_color[1])[2],
             ((const f32 *)&set->light_color[2])[0], ((const f32 *)&set->light_color[2])[1],
             ((const f32 *)&set->light_color[2])[2], set->has_ambient, set->ambient[0], set->ambient[1], set->ambient[2],
             set->time_of_day_light, set->fog_near, set->fog_far, set->fog_red, set->fog_green, set->fog_blue,
             set->cull_distance_steps, set->cull_enabled);
    for (s32 i = 0; i < stage_control->slot_count; i++) {
        search_model(&stage_model_slots[i], i, 0, 0, 0, 0, NULL, kinds);
    }
    for (int i = 0; i < 256; i++) {
        if (kinds[i].count != 0) {
            port_log("survey %d: %u floor triangles of kind %d%s, the largest at %.0f,%.0f,%.0f", current_stage_id,
                     kinds[i].count, i, i == 1 || i == 2 ? " (deadly)" : "", kinds[i].at[0], kinds[i].at[1],
                     kinds[i].at[2]);
        }
    }
    for (int i = 0; i < stage->entrance_count; i++) {
        const DevEntrance *e = &stage->entrances[i];
        f32 feet = e->place[1] + player_render_work.height;
        DevFloor floor = dev_floor_under(e->place[0], feet, e->place[2], 0);
        const char *state = "";

        if (!floor.found) {
            floor = dev_floor_under(e->place[0], feet, e->place[2], 1);
            state = floor.found ? " SWITCHED OFF" : " NO FLOOR";
        }
        port_log("survey %d: entrance %d from %d at %.0f,%.0f,%.0f: feet %.0f, floor %.0f (%+.0f) of %s %d, kind %d%s%s",
                 current_stage_id, i, e->from, e->place[0], e->place[1], e->place[2], feet, floor.height,
                 floor.found ? floor.height - feet : 0.0f, floor.prop ? "prop" : "model", floor.model, floor.kind, state,
                 floor.found && fabsf(floor.height - feet) > 100.0f ? " FAR" : "");
    }
}
