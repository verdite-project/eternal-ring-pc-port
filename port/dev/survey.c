/* --do survey: what the loaded stage's data says of the places the player is sent to and of its light. For each
   entrance the floor under it, found as Collision's own search does (the highest one from 80 above the feet down),
   but over every model, those switched off too. */
#include <math.h>
#include <stdio.h>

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
static int height_at(f32 corner[3][3], f32 x, f32 z, f32 *y) {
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

/* the floors of one model; kinds counts its floor triangles by what they do when given */
static void search_model(ModelInstance *model, int index, int prop, f32 x, f32 feet, f32 z, DevFloor *best, u32 *kinds) {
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
            f32 corner[3][3], y;

            if (entry[i].color[0] == 0xFF || entry[i].color[1] != 0xFF) {
                continue; /* (a wall, or neither) */
            }
            if (kinds != NULL) {
                kinds[entry[i].color[2]]++;
                continue;
            }
            for (int c = 0; c < 3; c++) {
                /* (the corners are named by their places on the scratchpad, where Collision puts them) */
                to_world(model, vertices[EE_PTR(sceVu0FVECTOR *, entry[i + c].target) - COLLISION_VERTS], corner[c]);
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
        if (with_off || !(stage_model_slots[i].flags & 2)) {
            search_model(&stage_model_slots[i], i, 0, x, feet, z, &best, NULL);
        }
    }
    for (s32 i = 0; i < stage_control->prop_count; i++) {
        if (with_off || !(stage_prop_model_slots[i].flags & 2)) {
            search_model(&stage_prop_model_slots[i], i, 1, x, feet, z, &best, NULL);
        }
    }
    return best;
}

void dev_survey(void) {
    const DevStageInfo *stage = &dev_stage_list()[current_stage_id];
    const StageSettings *set = &stage_control->settings;
    u32 kinds[256] = {0};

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
        if (kinds[i] != 0) {
            port_log("survey %d: %u floor triangles of kind %d%s", current_stage_id, kinds[i], i,
                     i == 1 || i == 2 ? " (deadly)" : "");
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
