/* The functions that come from the decomp's near-miss drafts (patches/, decomp/docs/near_misses) in a world made up
   here: a floor, a wall and a few actors. The expected values are worked out from the geometry. It is the whole game,
   linked with this file's main in the place of the program's: no disc, so all of the game's data is zero until set.

   Not here: func_00101F20, the title (it plays on a disc's files; every run with a disc goes through it), and
   func_00171D38, the ring menu. */
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "common.h"
#include "actor.h"
#include "game_work.h"
#include "particle.h"
#include "game/collision.h"
#include "game/core.h"
#include "game/effect.h"
#include "game/enemy.h"
#include "game/gfx.h"
#include "game/math.h"
#include "game/model.h"
#include "game/player.h"
#include "game/ring.h"
#include "game/sound.h"
#include "port/platform.h"

void func_0011CF80(void);
void func_0011D9E0(void);
void func_0013D088(ActorCtrl *ctrl, ModelInstance *actor);
void func_0019B6D0(Spell *spell);
void func_001BA038(void);

static int failures;

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            fprintf(stderr, "%s:%d: %s: CHECK(%s) failed\n", __FILE__, __LINE__, now, #cond);                          \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)
static const char *now = "";
static int near(float a, float b) {
    return fabsf(a - b) < 0.05f;
}

/* ---- What the program's main file gives the port ------------------------------------------------- */
PortOptions port_options = {.headless = 1, .no_audio = 1};
void port_log(const char *format, ...) {
    (void)format;
}
const char *port_data_dir(void) {
    return ".";
}
/* ---- The world ------------------------------------------------------------------------------------ */
/* y grows downward. A hit mesh of one group: a strip of four corners. */
typedef struct {
    ModelHmdHeader header;
    ModelHmdGroup group;
    ModelHmdEntry entries[4];
    f32 verts[4][4] __attribute__((aligned(16)));
} Mesh;

static StageControl stage;
static ModelInstance stage_models[2], props[2], actors[4];
static ActorInfo info[8];
static ActorData data[4];
static Mesh floor_mesh, wall_mesh, prop_mesh;
static AnimBank no_animations;

static void make_mesh(Mesh *mesh, int wall, int kind) {
    memset(&mesh->header, 0, sizeof(mesh->header));
    mesh->header.group_count = 1;
    mesh->header.groups = EE_WORD(&mesh->group);
    mesh->header.verts = EE_WORD(&mesh->verts);
    mesh->header.vert_count = 4;
    mesh->header.radius = 2000.0f;
    mesh->group.entry_count = 4;
    for (int i = 0; i < 4; i++) {
        /* a corner's target is where the function leaves the moved vertex */
        mesh->entries[i].target = EE_WORD(&COLLISION_VERTS[i]);
        mesh->entries[i].color[0] = wall ? 0xFF : 0;
        mesh->entries[i].color[1] = wall ? 0 : 0xFF;
        mesh->entries[i].color[2] = kind;
        mesh->verts[i][0] = wall ? 0.0f : i & 1 ? 1000.0f : -1000.0f;
        mesh->verts[i][1] = !wall ? 0.0f : i & 1 ? 1000.0f : -1000.0f;
        mesh->verts[i][2] = i & 2 ? 1000.0f : -1000.0f;
        mesh->verts[i][3] = 1.0f;
    }
}

static void place(ModelInstance *model, ActorInfo *its_info, Mesh *mesh, float x, float y, float z) {
    memset(model, 0, sizeof(*model));
    model->info = its_info;
    model->hmd_data = mesh != NULL ? &mesh->header : NULL;
    for (int i = 0; i < 4; i++) {
        model->world_mat[i][i] = 1.0f;
    }
    model->pos[0] = model->world_mat[3][0] = x;
    model->pos[1] = model->world_mat[3][1] = y;
    model->pos[2] = model->world_mat[3][2] = z;
    model->pos[3] = 1.0f;
}

/* a floor at y = 100, a wall at x = 500, and the player at the origin, 50 around and 150 tall */
static void make_world(int floor_kind) {
    memset(&stage, 0, sizeof(stage));
    memset(info, 0, sizeof(info));
    memset(data, 0, sizeof(data));
    memset(&player_render_work, 0, sizeof(player_render_work));
    memset(&game_work_state, 0, sizeof(game_work_state));
    memset(active_actor_slots, 0, sizeof(ActorCtrl) * 4);
    memset(&player_actor_data, 0, sizeof(player_actor_data));
    memset(&game_camera, 0, sizeof(game_camera));
    make_mesh(&floor_mesh, 0, floor_kind);
    make_mesh(&wall_mesh, 1, 0);
    make_mesh(&prop_mesh, 0, 0);
    place(&stage_models[0], &info[0], &floor_mesh, 0, 100, 0);
    place(&stage_models[1], &info[1], &wall_mesh, 500, 0, 0);
    info[0].flags.fields.area = 7;
    info[1].flags.fields.area = 8;
    stage.slot_count = 2;
    memset(stage.se_map, 0xFF, sizeof(stage.se_map)); /* no sounds */
    se_voice_scratch_ptr = &se_voice_scratch_slot;
    stage_control = &stage;
    stage_model_slots = stage_models;
    stage_prop_model_slots = props;
    stage_actor_model_slots = actors;
    player_render_work.radius = 50.0f;
    player_render_work.height = 150.0f;
    game_work_state.max_hp = 90;
    game_work_state.cur_hp = 90;
}

static void add_actor(int i, float x, float y, float z) {
    ActorCtrl *ctrl = &active_actor_slots[i];

    place(&actors[i], &info[4 + i], NULL, x, y, z);
    actors[i].radius = 40.0f;
    actors[i].height = 100.0f;
    actors[i].data = &data[i];
    actors[i].ctrl = ctrl;
    actors[i].anim_bank = &no_animations;
    data[i].unk_08 = 4;
    memset(ctrl, 0, sizeof(*ctrl));
    ctrl->actor = &actors[i];
    ctrl->active = 1;
    ctrl->entity_id = 1;
    ctrl->health = 50;
    stage.active_slots = (u16)(i + 1);
}

/* ---- The two player movers: the second looks at one layer of the stage only ------------------------ */
static void check_player_mover(const char *name, void (*move)(void)) {
    now = name;

    /* above the floor: the fall starts, 5 a frame at first, and the floor's model carries the player only when near */
    make_world(3);
    move();
    CHECK(player_render_work.floor_height == 100.0f && player_render_work.falling == 1);
    CHECK(near(player_render_work.eye_height_offset, 5.0f));
    CHECK(player_render_work.floor_kind == 3 && player_render_work.platform_active == 0);
    CHECK(game_work_state.cur_area == 7 && game_work_state.fall_damage == 0);
    CHECK(game_camera.pos[0] == 0.0f && game_camera.pos[2] == 0.0f);
    for (int i = 0; i < 60 && player_render_work.falling; i++) {
        move();
    }
    CHECK(player_render_work.eye_height_offset == 100.0f && player_render_work.falling == 0);
    CHECK(player_render_work.platform_active == 1 && player_render_work.platform_actor == &stage_models[0]);

    /* on a floor below which death waits (kinds 1 and 2) */
    make_world(2);
    player_render_work.eye_height_offset = 90.0f;
    move();
    CHECK(game_work_state.fall_damage == 90 && player_render_work.floor_kind == 2);

    /* 20 into the wall: back to 50 from it, along x only */
    make_world(0);
    game_camera.pos[0] = 470.0f;
    game_camera.pos[2] = 12.0f;
    move();
    CHECK(near(game_camera.pos[0], 450.0f) && near(game_camera.pos[2], 12.0f));

    /* over the top of an actor, with no floor there: a landing, no platform (retail read an unset pointer) */
    make_world(0);
    stage.slot_count = 0;
    add_actor(0, 0.0f, 95.0f, 10.0f);
    move();
    CHECK(player_render_work.floor_height == -5.0f && player_render_work.platform_active == 0);
    CHECK(player_render_work.platform_actor == NULL);

    /* beside an actor: pushed off, 50.1 from its side */
    make_world(0);
    add_actor(0, 60.0f, 0.0f, 0.0f);
    move();
    CHECK(near(game_camera.pos[0], 60.0f - 40.0f - 50.1f) && near(game_camera.pos[2], 0.0f));

    /* pushed at the wall by more than the radius, as when two crowd the player: not through it (retail: through) */
    make_world(0);
    game_camera.pos[0] = 449.0f;
    add_actor(0, 440.0f, 0.0f, 0.0f);
    move();
    CHECK(near(game_camera.pos[0], 450.0f));
}

static void check_layers(void) {
    now = "func_0011D9E0, layers";
    make_world(0);
    info[0].stage_layer = 1;
    func_0011D9E0();
    CHECK(player_render_work.falling == 0 && player_render_work.floor_height == 0.0f);
    game_work_state.active_stage_layer = 1;
    func_0011D9E0();
    CHECK(player_render_work.falling == 1 && player_render_work.floor_height == 100.0f);
}

/* ---- The actors' mover ----------------------------------------------------------------------------- */
static void check_actor_mover(void) {
    now = "func_0011E488";
    make_world(0);
    add_actor(0, 0.0f, 0.0f, 0.0f);
    add_actor(1, 460.0f, 100.0f, 0.0f); /* on the floor, in the wall; its reach is twice its radius */
    player_actor_data.pos[2] = 900.0f;
    func_0011E488();
    CHECK(active_actor_slots[0].floor_height == 100.0f && (active_actor_slots[0].unk_78 & 2));
    CHECK(active_actor_slots[0].motion.fields.falling == 1 && actors[0].pos[1] > 0.0f);
    CHECK(near(actors[1].pos[0], 420.0f) && (active_actor_slots[1].unk_78 & 1));
    CHECK(actors[1].pos[1] == 100.0f && active_actor_slots[1].motion.fields.falling == 0);
    CHECK(active_actor_slots[0].health == 50 && active_actor_slots[1].health == 50);

    /* a prop alone under it: an ordinary floor (retail had not set its kind) */
    make_world(0);
    stage.slot_count = 0;
    stage.prop_count = 1;
    place(&props[0], &info[2], &prop_mesh, 0, 60, 0);
    add_actor(0, 0.0f, 50.0f, 0.0f);
    active_actor_slots[0].floor_height = 60.0f;
    player_actor_data.pos[2] = 900.0f;
    func_0011E488();
    CHECK(active_actor_slots[0].floor_height == 60.0f && active_actor_slots[0].health == 50);
    CHECK(actors[0].unk_15A == 0);

    /* the same over a floor of kind 1: it dies there */
    make_world(1);
    add_actor(0, 0.0f, 95.0f, 0.0f);
    active_actor_slots[0].floor_height = 100.0f;
    player_actor_data.pos[2] = 900.0f;
    func_0011E488();
    CHECK(active_actor_slots[0].health == 0 && actors[0].unk_15A == 1);
}

/* ---- The patrol boss's charge ---------------------------------------------------------------------- */
static void check_patrol_boss(void) {
    static f32 target[4];
    ActorCtrl *ctrl = &active_actor_slots[0];
    ActorWorkPatrolBoss *work = ACTOR_WORK(ctrl, ActorWorkPatrolBoss);

    now = "func_0013D088";
    make_world(0);
    add_actor(0, 0.0f, 0.0f, 0.0f);
    patrol_boss_max_turn_deg = 45.0f;
    ctrl->target_pos = target;
    ctrl->target_range.max_y = 1000.0f;
    ctrl->target_range.max_angle = 10.0f; /* any angle */
    for (int i = 0; i < 4; i++) {
        ctrl->target_range.thresholds[i] = 100.0f * (float)(i + 1);
    }

    /* another mode was asked for */
    work->requested_mode = PATROL_BOSS_WAIT;
    work->move_mode = PATROL_BOSS_CHARGE;
    func_0013D088(ctrl, &actors[0]);
    CHECK(work->move_mode == PATROL_BOSS_WAIT && work->move_phase == 0);

    /* the target is in the nearest band: it stays */
    work->requested_mode = PATROL_BOSS_CHARGE;
    target[2] = -50.0f;
    func_0013D088(ctrl, &actors[0]);
    CHECK(work->move_phase == 0 && work->turn_frames == 0);

    /* in the third band, straight ahead: phase 3, no turn; then 4 */
    target[2] = -250.0f;
    work->move_timer = 9;
    func_0013D088(ctrl, &actors[0]);
    if (work->move_phase == 1) { /* (ahead is the other way) */
        target[2] = 250.0f;
        work->move_phase = 0;
        func_0013D088(ctrl, &actors[0]);
    }
    CHECK(work->move_phase == 3 && work->move_timer == 0);
    func_0013D088(ctrl, &actors[0]);
    CHECK(work->move_phase == 4);
    work->move_timer = 46;
    func_0013D088(ctrl, &actors[0]);
    CHECK(work->move_phase == 5);

    /* to the side: a turn of at most patrol_boss_max_turn_deg, in 46 frames, that ends there */
    target[0] = 250.0f;
    target[2] = 0.0f;
    actors[0].rot[1] = 0.0f;
    work->move_phase = 0;
    func_0013D088(ctrl, &actors[0]);
    CHECK(work->move_phase == 1 && work->turn_frames == 46);
    CHECK(near(fabsf(work->turn_delta), 45.0f * PI / 180.0f));
    work->move_timer = 46;
    func_0013D088(ctrl, &actors[0]);
    CHECK(work->move_phase == 5 && near(actors[0].rot[1], work->turn_delta));
}

/* ---- The orbiter ring's glows ----------------------------------------------------------------------- */
static void count_particle(Particle *particle) {
    (void)particle;
}

/* A stalker that is hit stands still at once. Not a draft: retail clears its speed through the record of another kind */
static void check_stalker_hit(void) {
    ActorCtrl *ctrl = &active_actor_slots[0];

    now = "model_behav_stalk_on_damage";
    make_world(0);
    add_actor(0, 0.0f, 0.0f, 0.0f);
    ctrl->step_state = 1;
    ACTOR_WORK(ctrl, ActorWorkStalker)->move_speed = 3.0f;
    model_behav_stalk_on_damage(ctrl);
    CHECK(ACTOR_WORK(ctrl, ActorWorkStalker)->move_speed == 0.0f);
}

static void check_orbiter(void) {
    static Spell spell;
    int found = 0;

    now = "func_0019B6D0";
    make_world(0);
    for (int i = 0; i < 0x1400; i++) {
        sin_cos_table[i] = sinf((float)i * TWO_PI / 4096.0f);
    }
    D_00330738[10] = (ParticleFn)count_particle;
    memset(memory_work_buf_primary, 0, sizeof(Particle) * 16);
    player_render_work.aura_timers[AURA_ORBITER] = 64; /* a quarter of the circle */
    player_render_work.eye_height_offset = 200.0f;
    func_0019B6D0(&spell);
    CHECK(spell.timer == 2);
    /* six of them, 96 from the player, 60 degrees apart, at half the player's height */
    for (int i = 0; i < 16; i++) {
        Particle *p = &memory_work_buf_primary[i];

        if (p->active) {
            float angle = PI - TWO_PI / 4.0f + (float)found / 6.0f * TWO_PI;

            CHECK(near(p->pos[1], 125.0f));
            CHECK(fabsf(p->pos[0] + 96.0f * sinf(angle)) < 0.3f && fabsf(p->pos[2] + 96.0f * cosf(angle)) < 0.3f);
            found++;
        }
    }
    CHECK(found == 6);
    spell.timer = 1;
    player_render_work.aura_timers[AURA_ORBITER] = 0;
    func_0019B6D0(&spell);
    CHECK(spell.timer == 1);
}

/* ---- The frame's damage and deaths ------------------------------------------------------------------ */
static void check_frame(void) {
    now = "func_001BA038";
    make_world(0);
    game_work_state.pending_damage = 10;
    game_work_state.fall_damage = 5;
    func_001BA038();
    CHECK(game_work_state.cur_hp == 75 && game_work_state.damage_flash == 32);
    CHECK(player_render_work.rumble_timer == 32 && player_render_work.rumble_power == (15 * 4 + 16) * (15 * 4 + 16) / 16);

    /* the clock stopped: no damage */
    make_world(0);
    game_work_state.pending_damage = 10;
    game_work_state.clock_pause_b = 1;
    func_001BA038();
    CHECK(game_work_state.cur_hp == 90);

    /* the Sacrifice ring (0x28) gives everything back once */
    make_world(0);
    game_work_state.pending_damage = 200;
    game_work_state.accessory_flags = ACCESSORY_SACRIFICE;
    game_work_state.equipped_rings[6] = 0x28;
    ring_owned_counts[0x28] = 1;
    func_001BA038();
    CHECK(game_work_state.cur_hp == 90 && ring_owned_counts[0x28] == 0 && game_work_state.equipped_rings[6] == 0);
    CHECK(player_render_work.death_frames == 0);

    /* and without it: death, here from its sixth frame (the first stops the sound, which is not set up) */
    make_world(0);
    player_render_work.death_frames = 5;
    game_work_state.pending_damage = 200;
    func_001BA038();
    CHECK(game_work_state.cur_hp == 0 && player_render_work.death_frames == 6 && game_work_state.fade_mode == 3);

    /* an actor's damage, and its fade once dead */
    make_world(0);
    add_actor(0, 0.0f, 0.0f, 0.0f);
    info[4].spawn_mode = 1;
    active_actor_slots[0].motion.fields.flags = 0x80;
    for (int i = 0; i < 0x82; i++) {
        func_001BA038();
    }
    CHECK(actors[0].death_frames == 0x80 && (actors[0].flags & 4) && !(actors[0].flags & 0x10));
}

int main(void) {
    port_memory_init();
    port_address_init();
    check_player_mover("func_0011CF80", func_0011CF80);
    check_player_mover("func_0011D9E0", func_0011D9E0);
    check_layers();
    check_actor_mover();
    check_patrol_boss();
    check_stalker_hit();
    check_orbiter();
    check_frame();
    if (failures) {
        fprintf(stderr, "drafts_test: %d failed\n", failures);
        return 1;
    }
    puts("drafts_test: ok");
    return 0;
}
