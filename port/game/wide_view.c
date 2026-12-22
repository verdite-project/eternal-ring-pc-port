/* See port/include/port/wide_view.h. */
#include "port/wide_view.h"

#include <math.h>
#include <string.h>

#include "common.h"
#include "actor.h"
#include "game/collision.h"
#include "game/core.h"
#include "game/gfx.h"
#include "game/math.h"
#include "game/native_models.h"
#include "gfx/model_matrix.h"
#include "port/host.h"
#include "port/native_draw.h"

/* What a draw writes in the game's memory: the matrices of the model, the scratchpad, VU0's registers, and the places
   in the model's packet that name its matrices. */
typedef struct {
    f32 view_mat[4][4], world_mat[4][4];
    f32 bones[NATIVE_MOST_PARTS][4][4];
    u32 packet[NATIVE_MOST_PARTS];
    u8 scratchpad[sizeof(ee_scratchpad)];
    EeVu0 vu0;
    u32 float_flags; /* the processor's MXCSR: what has happened in sums stays set in it */
} Saved;

enum { MOST_EXTRA = 1024 };

/* The game's limits go by a model's origin, and even at 4:3 leave little over for the largest pieces. */
#define SLACK 1.25f

/* (not in this file's own variables, which are the game's to a save state) */
typedef struct {
    Saved saved;
    u32 receiver_count, caster_count;
    ModelInstance *receivers[MOST_EXTRA];
    ModelInstance *casters[MOST_EXTRA];
} Memory;

static Memory *memory(void) {
    return native_memory(sizeof(Memory));
}

static u32 *packet_matrix(const ModelInstance *model, u32 i) {
    ModelPacketMatrixSlot slot;

    slot.addr = model->omd_slots[i].offset + (uptr)model->omd_packet_end - (model->mesh_count * 0x60 + 0x10);

    return slot.matrix;
}

static int has_packet(const ModelInstance *model) {
    return model->omd_packet_end != NULL && model->omd_slots != NULL;
}

static int save(Saved *to, const ModelInstance *model) {
    u32 i;

    if (model->part_count > NATIVE_MOST_PARTS || model->mesh_count > NATIVE_MOST_PARTS) {
        return 0;
    }

    memcpy(to->view_mat, model->view_mat, sizeof(to->view_mat));
    memcpy(to->world_mat, model->world_mat, sizeof(to->world_mat));
    for (i = 0; i < model->part_count; i++) {
        memcpy(to->bones[i], model->bones[i].mat, sizeof(to->bones[i]));
    }

    if (has_packet(model)) {
        for (i = 0; i < model->mesh_count; i++) {
            to->packet[i] = *packet_matrix(model, i);
        }
    }

    memcpy(to->scratchpad, ee_scratchpad, sizeof(to->scratchpad));
    to->vu0 = ee_vu0;
    to->float_flags = __builtin_ia32_stmxcsr();

    return 1;
}

static void restore(const Saved *from, ModelInstance *model) {
    u32 i;

    memcpy(model->view_mat, from->view_mat, sizeof(from->view_mat));
    memcpy(model->world_mat, from->world_mat, sizeof(from->world_mat));
    for (i = 0; i < model->part_count; i++) {
        memcpy(model->bones[i].mat, from->bones[i], sizeof(from->bones[i]));
    }

    if (has_packet(model)) {
        for (i = 0; i < model->mesh_count; i++) {
            *packet_matrix(model, i) = from->packet[i];
        }
    }

    memcpy(ee_scratchpad, from->scratchpad, sizeof(from->scratchpad));
    ee_vu0 = from->vu0;
    __builtin_ia32_ldmxcsr(from->float_flags);
}

/* A piece of the stage beside the eye reaches into the view though its origin is far outside it, which the game's rules
   miss. `at`: the origin by world_view_matrix. */
static int sphere_shows(const ModelInstance *model, const f32 at[4], f32 wide) {
    const f32 size = fmaxf(fabsf(model->scale[0]), fmaxf(fabsf(model->scale[1]), fabsf(model->scale[2])));
    const f32 radius = (model->hmd_data != NULL ? model->hmd_data->radius : model->radius) * size;
    const f32 side = 320.0f / 512.0f * wide; /* the view's edge, for each unit of depth */
    const f32 x = fabsf(at[0] - 2048.0f * at[3]) / 512.0f;

    return at[3] > -radius && x - side * at[3] <= radius * sqrtf(1.0f + side * side);
}

/* Whether the player's view has it: the game's own rules (gfx/model_cull.c), with the limits across and down as many times
   farther from the middle as the view is wider and higher, and the distance as many times as the setting says. */
static int shows(const ModelInstance *model, int kind) {
    const f32 wide = native_view_widening(), high = native_view_heightening();
    const f32 farther = native_draw_distance(), reach = D_0035B838 * farther;
    const f32 dx = fabsf(game_camera.pos[0] - model->pos[0]), dz = fabsf(game_camera.pos[2] - model->pos[2]);
    const f32 dy = game_camera.pos[1] - model->pos[1];
    const f32 flat = dx * dx + dz * dz;
    f32 behind[4], at[4], x, y, up, down, across;
    s32 i;

    if (wide <= 1.0f && high <= 1.0f && farther <= 1.0f) {
        return 0;
    }

    for (i = 0; i < 4; i++) {
        behind[i] = D_001FF240[0][i] * model->pos[0] + D_001FF240[1][i] * model->pos[1] +
                    D_001FF240[2][i] * model->pos[2] + D_001FF240[3][i];
        at[i] = world_view_matrix[0][i] * model->pos[0] + world_view_matrix[1][i] * model->pos[1] +
                world_view_matrix[2][i] * model->pos[2] + world_view_matrix[3][i];
    }

    if (kind != WIDE_TEST_ACTOR) {
        if (dx > reach || dz > reach || reach * reach <= flat + dy * dy) {
            return 0;
        }

        if (sphere_shows(model, at, wide)) {
            return 1;
        }

        if (behind[2] > 17010000.0f) {
            return 0;
        }

        if (behind[2] > 16777400.0f && fabsf(behind[0]) > 1024000.0f * wide) {
            return 0;
        }
    }

    if (flat <= 1440000.0f) {
        return 1;
    }

    if (at[3] <= 0.0f) {
        return 0;
    }

    x = at[0] / at[3] - 2048.0f; /* pixels from the middle */
    y = at[1] / at[3] - 2048.0f;
    if (kind == WIDE_TEST_PROP) {
        across = up = down = flat > 5760000.0f ? 1024.0f : 3072.0f;
    } else {
        across = down = flat > 3240000.0f ? 1024.0f : 2048.0f;
        up = kind == WIDE_TEST ? 2048.0f : down;
    }

    if (kind == WIDE_TEST_ACTOR && at[2] < 0.0f) {
        return 0;
    }

    return fabsf(x) <= across * wide * SLACK && y <= down * high * SLACK && y >= -up * high * SLACK;
}

static void pose(ModelInstance *model, int kind) {
    s32 i;

    if (kind == (WIDE_TEST_PROP | WIDE_TRANSLUCENT)) {
        ModelXform_BuildInstanceMatrix(model);
    } else {
        ModelXform_BuildWorldMatrixScaled(model, model->pos, model->rot, model->scale);
    }

    for (i = 0; i < model->part_count; i++) {
        ModelXform_BuildPartMatrix(model, &model->bones[i], model->bones[i].mat);
    }

    if ((kind & WIDE_TEST_KINDS) == WIDE_TEST_ACTOR) {
        for (i = 0; i < model->part_count; i++) {
            Bone_TransformChildren(&model->bones[i]);
        }
    }

    for (i = 0; i < model->part_count; i++) {
        Matrix_Multiply(model->bones[i].mat, model->world_mat, model->bones[i].mat);
    }
}

static void draw_packet(ModelInstance *model, sceVu0FMATRIX light_mat, sceVu0FMATRIX color_mat) {
    ModelPacket_BindBoneMatrices(model);
    if (model->flags2 & 8) {
        NativeModel_DrawPacket(model, model->omd_packet_end, model->omd_slots, world_view_matrix, light_mat, color_mat,
                stage_control->settings.fog_vec, model->color, model->packet_vector);
    } else {
        NativeModel_DrawPacket(model, model->omd_packet_end, model->omd_slots, world_view_matrix, light_mat, color_mat,
                D_001FF330.v, NULL, NULL);
    }
}

/* The states Stage_DrawTranslucentModelsAndOverlays gives an actor (core/stage_scene.c). */
static void set_translucent(const ModelInstance *model, int strips) {
    const u64 fading = 1 | 2 << 4 | (u64)(u8)model->death_frames << 32;

    if (strips && !(model->flags2 & 0x20) && !(model->flags & 0x10)) {
        native_test(1, 1 | (u64)0xFF << 4 | (u64)1 << 12 | (u64)1 << 16 | (u64)3 << 17);
        native_alpha(1, 2 << 2 | 2 << 4 | 1 << 6 | (u64)0xA0 << 32);
        return;
    }

    native_test(1, 1 | 2 << 1 | (u64)0xFF << 4 | (u64)1 << 16 | (u64)3 << 17);
    if ((model->flags & 0x10) || (strips && (model->flags2 & 0x20))) {
        native_alpha(1, fading);
    } else {
        native_alpha(1, 2 << 2 | 1 << 6 | (u64)0x40 << 32);
    }
}

/* The skinned version, by tex_ops_b_check_depth_cull's rule, as many times as far. (That has just set view_mat's last.) */
static int near_version(const ModelInstance *model) {
    return model->radius > 400.0f || model->view_mat[3][3] < model->tune_scale * native_draw_distance();
}

static void draw(ModelInstance *model, int kind) {
    sceVu0FMATRIX light_mat, color_mat;
    int strips;

    pose(model, kind & ~WIDE_RECEIVER);
    if ((kind & WIDE_TEST_KINDS) != WIDE_TEST_ACTOR) {
        LightMatrix_BuildScaled(model, light_mat, color_mat);
        draw_packet(model, light_mat, color_mat);
        return;
    }

    strips = (model->render_flags & 0x4000) && (tex_ops_b_check_depth_cull(model) != 0 || near_version(model));
    if (kind & WIDE_TRANSLUCENT) {
        native_state_push();
        set_translucent(model, strips);
    }

    if (!strips) {
        LightMatrix_Build(model, light_mat, color_mat);
        draw_packet(model, light_mat, color_mat);
    } else if (model->flags2 & 0x20) {
        NativeModel_DrawEnvironmentStrips(model, NATIVE_PRIM_FOG, 0x8007CC05DD31F240ULL);
    } else {
        NativeModel_DrawLitStrips(
                model, NATIVE_PRIM_BLEND | (stage_control->settings.unk_61 ? NATIVE_PRIM_FOG : 0));
    }

    if (kind & WIDE_TRANSLUCENT) {
        native_state_pop();
    }
}

int WideView_Cull(struct ModelInstance *model, int kind) {
    const int test = kind & WIDE_TEST_KINDS;
    const s32 out = test == WIDE_TEST ? ModelCull_Test(model)
                    : test == WIDE_TEST_PROP ? ModelCull_TestWide(model)
                                             : ModelCull_TestSmall(model);
    Memory *m;

    /* (a picture that is compared is the PS2's) */
    if (out == 0 || !PORT_NATIVE_ONLY || !shows(model, test)) {
        return out;
    }

    m = memory();
    if (!save(&m->saved, model)) {
        return out;
    }

    draw(model, kind);
    restore(&m->saved, model);
    if ((kind & WIDE_RECEIVER) && m->receiver_count < MOST_EXTRA) {
        m->receivers[m->receiver_count++] = model;
    } else if (kind == WIDE_TEST_ACTOR && m->caster_count < MOST_EXTRA) {
        m->casters[m->caster_count++] = model;
    }

    return out;
}

void WideView_DrawNear(ModelInstance *model, int kind) {
    Memory *m;

    if (!PORT_NATIVE_ONLY || native_draw_distance() <= 1.0f || !near_version(model)) {
        return;
    }

    m = memory();
    if (save(&m->saved, model)) {
        draw(model, kind);
        restore(&m->saved, model);
        native_quiet(1);
    }
}

void WideView_EndNear(void) {
    native_quiet(0);
}

void WideView_BeginStage(void) {
    if (PORT_NATIVE_ONLY) {
        memory()->receiver_count = memory()->caster_count = 0;
    }
}

/* One shadow, by the rules of Stage_DrawActorShadows. */
static void shadow(ModelInstance *receiver, ModelInstance *caster) {
    const f32 range = stage_params[current_stage_id].shadow_height_range;
    const f32 y = receiver->pos[1] + stage_params[current_stage_id].shadow_receiver_y_offset;
    const f32 size = caster->data->shadow_scale;
    const ActorCtrl *ctrl = caster->ctrl;
    f32 scale;

    if ((caster->flags & 0x80) || y < caster->pos[1] || y + range < caster->pos[1] ||
            ctrl->floor_height < game_camera.pos[1] || size < 0.1f ||
            Model_IsBeyondRangeXZ(receiver, caster->pos, size * 60.0f + receiver->hmd_data->radius)) {
        return;
    }

    scale = size * (range - (ctrl->floor_height - caster->pos[1])) * (1.0f / range);
    if (scale >= 0.0f) {
        NativeModel_DrawShadow(receiver->linked_model, caster, scale, 0x8007F40599307840ULL);
    }
}

void WideView_DrawShadows(void) {
    Memory *m;
    u32 i;
    s32 k;

    if (!PORT_NATIVE_ONLY) {
        return;
    }

    m = memory();
    for (i = 0; i < m->receiver_count; i++) { /* on what only the wide view shows, the shadows of the others */
        for (k = 0; k < actor_shadow_caster_count; k++) {
            if (save(&m->saved, actor_shadow_casters[k]->actor)) {
                shadow(m->receivers[i], actor_shadow_casters[k]->actor);
                restore(&m->saved, actor_shadow_casters[k]->actor);
            }
        }
    }

    for (i = 0; i < m->caster_count; i++) { /* and all the shadows of those that only it shows */
        if (!save(&m->saved, m->casters[i])) {
            continue;
        }

        pose(m->casters[i], WIDE_TEST_ACTOR);
        for (k = 0; k < stage_shadow_receiver_count; k++) {
            shadow(stage_shadow_receivers[k], m->casters[i]);
        }

        for (k = 0; k < (s32)m->receiver_count; k++) {
            shadow(m->receivers[k], m->casters[i]);
        }

        restore(&m->saved, m->casters[i]);
    }
}
