/* --route's words for playing the story through step by step: they wait for what a step should bring about (a world
   flag, a stage, an enemy's death), check it, fight one enemy to its end and quick save for the next step
   (docs/STORY_PATH.md, tools/story_test.py). Moving about is left to route.c, or to --do's verbs behind `do`. */
/* (the host's own C library here, not the names the build gives the game: port/game_names.h) */
#undef rand
#undef srand
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common.h"
#include "game_work.h"
#include "game/core.h"
#include "game/enemy.h"
#include "game/item.h"
#include "game/libdev.h"
#include "game/player.h"
#include "game/ring.h"
#include "game/script.h"
#include "game/ui.h"
#include "port/dev_options.h"
#include "port/platform.h"
#include "port/quicksave.h"
#include "survey.h"

#define STAGE_FLAGS 64      /* a stage's world flags are this many bytes (script variable table 5) */
#define PATIENCE 6000       /* vblanks that `until` and `boss` wait, unless told otherwise */
#define HEAL_BELOW 0.45f    /* of the health there can be */

int dev_story_safe, dev_story_died;
static int crossing = 1; /* `until` presses cross through messages */
static long long last_cross;

/* ---- Conditions ---------------------------------------------------------------------------------- */
static int compare(int have, const char *op, int want) {
    return strcmp(op, "=") == 0    ? have == want
           : strcmp(op, "!=") == 0 ? have != want
           : strcmp(op, ">=") == 0 ? have >= want
           : strcmp(op, "<=") == 0 ? have <= want
                                   : -1;
}

static int count_of(int id) {
    return id < 200 ? item_icon_flags[id] : id < 300 ? ring_icon_flags[id - 200] : id < 500 ? ring_owned_counts[id - 300]
                                                                                            : magic_level_table[id - 500];
}

/* what the condition is about, by name; *known 0 when there is no such thing */
static int value_of(const char *name, int *known) {
    int a = 0, b = 0;

    *known = 1;
    if (sscanf(name, "flag%d.%d", &a, &b) == 2 && a >= 0 && a < 100 && b >= 0 && b < STAGE_FLAGS) {
        return stage_world_flags[a * STAGE_FLAGS + b];
    }
    if (sscanf(name, "have%d", &a) == 1 && a > 0 && a < 564) {
        return count_of(a);
    }
    if (sscanf(name, "health%d", &a) == 1 && a >= 0 && a < stage_control->active_slots) {
        return active_actor_slots[a].health;
    }
    if (sscanf(name, "awake%d", &a) == 1 && a >= 0 && a < stage_control->active_slots) {
        return active_actor_slots[a].active;
    }
    if (sscanf(name, "status%d", &a) == 1 && a >= 0 && a < 8) {
        return game_work_state.status_timers[a];
    }
    if (strcmp(name, "stage") == 0) {
        return current_stage_id;
    }
    if (strcmp(name, "free") == 0) {
        return game_work_state.clock_pause_b == 0 && game_work_state.menu_request == 0 &&
               game_work_state.cam_anchor_flag_b == 0;
    }
    if (strcmp(name, "menu") == 0) {
        return game_work_state.menu_request;
    }
    if (strcmp(name, "level") == 0) {
        return game_work_state.level;
    }
    if (strcmp(name, "hp") == 0) {
        return game_work_state.cur_hp;
    }
    if (strcmp(name, "message") == 0) {
        return message_window.state;
    }
    *known = 0;
    return 0;
}

/* NAME OP NUMBER; -1 when it is not understood */
static int holds(const char *text, char *said, size_t size) {
    char name[32], op[4];
    int want, known, have;

    if (sscanf(text, "%31[a-z0-9.]%*[ ]%3[=!<>]%*[ ]%d", name, op, &want) != 3) {
        return -1;
    }
    have = value_of(name, &known);
    if (!known) {
        return -1;
    }
    snprintf(said, size, "%s is %d", name, have);
    return compare(have, op, want);
}

/* ---- Fighting one enemy -------------------------------------------------------------------------- */
static struct {
    int actor, swings, casts, healed;
    s16 last_health, last_hp, lowest_hp;
    long long began, last_hurt, last_log, back_until, last_back;
} bout = {.actor = -1};

/* uses the first item the player has of one of these kinds, as the item menu asks for it; 0 when there is none */
static int use_kind(const u8 *kinds, size_t count) {
    if (item_use_request.pending || player_render_work.unk_1BC != 0) {
        return 0;
    }
    for (int i = 1; i < 128; i++) {
        if (item_icon_flags[i] > 0 && memchr(kinds, item_info_table[i].use_kind, count) != NULL) {
            item_use_request.item_id = (s16)i;
            item_use_request.pending = 1;
            return 1;
        }
    }
    return 0;
}

void dev_story_heal(void) {
    static const u8 health[] = {0x33, 0x34, 0x35, 0x39, 0x3A}, cures[4] = {0x3D, 0x3E, 0x3B, 0x3C};
    static const u8 magic[] = {0x36, 0x37, 0x38};
    const RingDef *ring = &spell_entry_table[game_work_state.equipped_rings[game_work_state.ring_slot]];
    const s16 *ills[4] = {D_001FFB02, D_001FFB04, D_001FFB06, D_001FFB08}; /* what Item_Use ends with those cures */

    if (game_work_state.cur_hp < (s32)(HEAL_BELOW * game_work_state.max_hp)) {
        bout.healed += use_kind(health, sizeof(health));
    }
    if (game_work_state.cur_mp < ring->mp_cost && game_work_state.max_mp >= ring->mp_cost) {
        bout.healed += use_kind(magic, sizeof(magic));
    }
    for (int i = 0; i < 4; i++) {
        if (ills[i][0] != 0) {
            bout.healed += use_kind(&cures[i], 1);
        }
    }
}

static int can_cast(void) {
    int worn = game_work_state.equipped_rings[game_work_state.ring_slot];
    RingDef *ring = &spell_entry_table[worn];

    return worn != 0 && ring->spell_idx != 0xFF && game_work_state.ring_charge >= 100 &&
           game_work_state.cur_mp >= ring->mp_cost;
}

int dev_story_cast(void) {
    return can_cast() && dev_route_tap("square");
}

static void bout_line(const char *what) {
    ActorCtrl *ctrl = &active_actor_slots[bout.actor];
    ModelInstance *model = &stage_actor_model_slots[bout.actor];

    port_log("story: %s: actor %d (enemy %d) health %d at %.0f,%.0f,%.0f state %d, radius %.0f, height %.0f; player %d of %d, magic %d, level %d at "
             "%.0f,%.0f,%.0f; %d swings, %d casts, %d healed; %lld vblanks",
             what, bout.actor, ctrl->entity_id, ctrl->health, model->pos[0], model->pos[1], model->pos[2],
             ctrl->step_state, model->radius, model->height, game_work_state.cur_hp, game_work_state.max_hp, game_work_state.cur_mp,
             game_work_state.level, game_camera.pos[0], game_camera.pos[1], game_camera.pos[2], bout.swings, bout.casts,
             bout.healed, (long long)port_vblank_count() - bout.began);
}

enum { WITH_BLOWS, WITH_SPELLS, STANDING, DARTING }; /* STANDING: spells from where the player is, as on a roof below a flying one */

/* DARTING, for the wyvern of stage 13: it lunges at who comes within 380 of it, strikes on if they are still there, and
   then takes a second to recover. So: in, out before the lunge lands, in again and strike while it recovers. */
#define WYVERN_REACH 380.0f
#define WYVERN_CLEAR 540.0f

static void dart(const ActorCtrl *ctrl, const f32 *aim, f32 apart, f32 far) {
    int recovers = ctrl->step_fn == (ActorStepFn)enemy_w41_e_wyvern_combo_step && ctrl->step_state == 5;
    int strikes = !recovers && (ctrl->step_fn == (ActorStepFn)enemy_w41_e_wyvern_combo_step ||
                                ctrl->step_fn == (ActorStepFn)Wyvern_FlyToGoalAndLand);

    if (strikes) {
        dev_route_steer(aim, 0, 1);
        if (apart < WYVERN_CLEAR) {
            dev_route_back();
        }
    } else if (ctrl->step_fn == (ActorStepFn)enemy_w37_j_wyvern_sweep_step && apart > WYVERN_REACH) {
        dev_route_steer(aim, 0, 1); /* it breathes */
        dev_route_aside(1);
    } else if (dev_route_steer(aim, far > 130.0f, 1) && far < 220.0f) {
        if (dev_story_cast()) {
            bout.casts++;
        } else {
            bout.swings += dev_route_tap("triangle");
        }
    }
}

static int fight_to_end(int actor, int how, long long now, long long patience) {
    ActorCtrl *ctrl = &active_actor_slots[actor];
    ModelInstance *model = &stage_actor_model_slots[actor];
    f32 aim[4], far;
    int before, blocked;

    if (bout.actor != actor) {
        memset(&bout, 0, sizeof(bout));
        bout.actor = actor;
        bout.began = bout.last_hurt = bout.last_log = now;
        bout.last_health = ctrl->health;
        bout.lowest_hp = game_work_state.cur_hp;
        bout_line("the fight begins");
    }
    if (game_work_state.cur_hp < bout.lowest_hp) {
        bout.lowest_hp = game_work_state.cur_hp;
    }
    if (ctrl->health != bout.last_health) {
        bout.last_health = ctrl->health;
        bout.last_hurt = now;
    }
    if (ctrl->health <= 0) {
        bout_line("won");
        port_log("story: the player's lowest health was %d", bout.lowest_hp);
        bout.actor = -1;
        return 1;
    }
    if (now - bout.last_log >= 200) {
        bout.last_log = now;
        bout_line("the fight goes on");
    }
    if (now - bout.began > patience) {
        bout_line("no end");
        PORT_FATAL("--route: the fight does not end (last hurt %lld vblanks ago)", now - bout.last_hurt);
    }
    dev_story_heal();
    if (dev_route_in_the_way(model)) {
        return 0;
    }
    memcpy(aim, model->pos, sizeof(aim));
    aim[1] = game_camera.pos[1] < model->pos[1] - model->height ? model->pos[1] - model->height * 0.9f
             : game_camera.pos[1] > model->pos[1]               ? model->pos[1] - model->height * 0.1f
                                                                : game_camera.pos[1]; /* (level, when it is tall) */
    far = hypotf(aim[0] - game_camera.pos[0], aim[2] - game_camera.pos[2]) - model->radius;
    if (how == STANDING) {
        if (hypotf(far + model->radius, aim[1] - game_camera.pos[1]) < 4000.0f && dev_route_steer(aim, 0, 1)) {
            bout.casts += dev_story_cast();
        }
        return 0;
    }
    if (how == DARTING) {
        dart(ctrl, aim, far + model->radius, far);
        return 0;
    }
    if (how == WITH_SPELLS && fabsf(aim[1] - game_camera.pos[1]) > 1500.0f) {
        return 0; /* it has flown off: not after it over the edge */
    }
    if (how == WITH_BLOWS && now > bout.last_back + 60 && dev_gathered_wall_between(game_camera.pos, model->pos) == 0 &&
        fabsf(aim[1] - game_camera.pos[1]) > (far + model->radius) * 1.2f) {
        bout.back_until = now + 20; /* it flies over the player's head: where the view reaches it */
        bout.last_back = now;
    }
    if (far < 20.0f && bout.back_until < now && bout.last_back + 240 < now) {
        bout.back_until = now + 40; /* under or in a big one: a few steps back */
        bout.last_back = now;
    }
    if (now < bout.back_until) {
        dev_route_back();
        return 0;
    }
    /* (an eye in its door is near a wall, and one that flies is over them) */
    blocked = fabsf(aim[1] - game_camera.pos[1]) < 400.0f && far > (how == WITH_SPELLS ? 700.0f : 200.0f) && dev_gathered_wall_between(game_camera.pos, model->pos);
    /* (nearer when the spells do nothing: they may hit a corner) */
    if (blocked || far > (how == WITH_SPELLS ? now - bout.last_hurt > 1500 ? 250.0f : 900.0f : 130.0f)) {
        dev_route_go(aim[0], aim[2], model->radius + 100.0f); /* (it turns the player its own way) */
        return 0;
    }
    before = dev_route_steer(aim, 0, 1);
    if (!before) {
        return 0;
    }
    if (dev_story_cast()) {
        bout.casts++;
    } else if (how == WITH_BLOWS && far < 220.0f) {
        bout.swings += dev_route_tap("triangle");
    }
    return 0;
}

/* ---- The words ----------------------------------------------------------------------------------- */
int dev_story_word(const char *word, const char *text, long long began, long long now) {
    const char *rest = text + strcspn(text, " ");
    char condition[64], said[64] = "", mode[16] = "";
    int number = 0, patience = PATIENCE, yes;
    PortQuickInfo info;

    rest += strspn(rest, " ");
    if (strcmp(word, "do") == 0 || strcmp(word, "now") == 0) { /* do: once the player is free; now: at once */
        if (word[0] == 'd' && !value_of("free", &yes)) {
            return 0;
        }
        port_log("story: vblank %lld: %s", now, rest);
        if (!dev_do_text(rest)) {
            PORT_FATAL("--route: not understood: %s", text);
        }
        return 1;
    }
    if (strcmp(word, "check") == 0) {
        yes = holds(rest, said, sizeof(said));
        if (yes != 1) {
            PORT_FATAL("--route: %s: %s", text, yes < 0 ? "not understood" : said);
        }
        port_log("story: %s: yes", text);
        return 1;
    }
    if (strcmp(word, "until") == 0) { /* until NAME OP NUMBER [within VBLANKS] */
        const char *within = strstr(rest, " within ");

        snprintf(condition, sizeof(condition), "%.*s", within != NULL ? (int)(within - rest) : 63, rest);
        if (within != NULL) {
            patience = atoi(within + 8);
        }
        yes = holds(condition, said, sizeof(said));
        if (yes < 0) {
            PORT_FATAL("--route: not understood: %s", text);
        }
        if (yes) {
            port_log("story: %s: after %lld vblanks", text, now - began);
            return 1;
        }
        if (now - began > patience) {
            PORT_FATAL("--route: %s: not after %lld vblanks: %s; paused %d, scene %d, menu %d, message %d", text, now - began,
                       said, game_work_state.clock_pause_b, game_work_state.cam_anchor_flag_b,
                       game_work_state.menu_request, message_window.state);
        }
        if (crossing && game_work_state.clock_pause_b != 0 && game_work_state.menu_request == 0 && now - last_cross >= 40) {
            last_cross = now;
            dev_route_tap("cross");
        }
        return 0;
    }
    if (strcmp(word, "item") == 0) { /* item ID: use one the player has, on nothing (`use KIND N item ID` is on something) */
        number = atoi(rest);
        if (!value_of("free", &yes)) {
            return 0;
        }
        if (number <= 0 || number >= 128 || item_icon_flags[number] <= 0) {
            PORT_FATAL("--route: %s: the player has none", text);
        }
        item_use_request.item_id = number;
        item_use_request.pending = 1;
        return 1;
    }
    if (strcmp(word, "ring") == 0) { /* ring SLOT ID: wear one the player has; magic and charge stay the player's own */
        int ring = 0;

        if (sscanf(rest, "%d %d", &number, &ring) != 2 || number < 1 || number > 10 || ring <= 300 || ring >= 428 ||
            count_of(ring) <= 0) {
            PORT_FATAL("--route: %s: not a ring the player has", text);
        }
        if (number > 5) { /* (the slots of the rings that only have to be worn) */
            game_work_state.equipped_rings[number - 1] = (u8)(ring - 300);
            Ring_UpdateAccessoryFlags();
        } else if (!dev_wear_ring(number - 1, ring - 300)) {
            PORT_FATAL("--route: %s: it casts nothing", text);
        }
        return 1;
    }
    if (strcmp(word, "level") == 0) { /* level N: the experience for it, as if from the enemies on the way */
        number = atoi(rest);
        while (game_work_state.level < number && number < 100) {
            Player_GainExp(game_work_state.next_exp, 0);
        }
        game_work_state.cur_hp = game_work_state.max_hp;
        game_work_state.cur_mp = game_work_state.max_mp;
        port_log("story: level %d, health %d, magic %d", game_work_state.level, game_work_state.max_hp,
                 game_work_state.max_mp);
        return 1;
    }
    if (strcmp(word, "hour") == 0) { /* hour N: as if the player had waited for it */
        game_clock_state.frames += (u32)((atoi(rest) + 24 - game_clock_state.hour) % 24) * 3600u;
        return 1;
    }
    if (strcmp(word, "die") == 0) { /* die [within VBLANKS]: stand there until an enemy has killed the player */
        if (sscanf(rest, "within %d", &patience) == 1 && now - began > patience) {
            PORT_FATAL("--route: %s: the player lives, health %d", text, game_work_state.cur_hp);
        }
        if (player_render_work.death_frames == 0) {
            return 0;
        }
        port_log("story: the player died at %.0f,%.0f,%.0f after %lld vblanks, on a floor of kind %d", game_camera.pos[0],
                 game_camera.pos[1], game_camera.pos[2], now - began, player_render_work.floor_kind);
        dev_story_died = 1;
        return 1;
    }
    if (strcmp(word, "end") == 0) { /* stop the program: a step is as short as it can be */
        port_options.frames = now + 4;
        return 1;
    }
    if (strcmp(word, "crossing") == 0) {
        crossing = strcmp(rest, "on") == 0;
        return 1;
    }
    if (strcmp(word, "shoot") == 0) { /* shoot ACTOR until NAME OP NUMBER: spells at what does not die of them */
        const char *until = strstr(rest, "until ");

        yes = until != NULL && sscanf(rest, "%d", &number) == 1 ? holds(until + 6, said, sizeof(said)) : -1;
        if (yes < 0 || number < 0 || number >= stage_control->active_slots) {
            PORT_FATAL("--route: not understood: %s", text);
        }
        if (yes) {
            bout.actor = -1;
            return 1;
        }
        if (value_of("free", &yes)) {
            fight_to_end(number, WITH_SPELLS, now, PATIENCE);
        }
        return 0;
    }
    if (strcmp(word, "boss") == 0) { /* boss ACTOR [spells|stand|dart] [within VBLANKS] */
        const char *within = strstr(rest, "within ");

        if (sscanf(rest, "%d %15s", &number, mode) < 1 || number < 0 || number >= stage_control->active_slots) {
            PORT_FATAL("--route: not understood: %s", text);
        }
        if (now - began > (within != NULL ? atoi(within + 7) : 4 * PATIENCE)) {
            PORT_FATAL("--route: %s: no end after %lld vblanks; paused %d, scene %d, menu %d, message %d", text, now - began,
                       game_work_state.clock_pause_b, game_work_state.cam_anchor_flag_b, game_work_state.menu_request,
                       message_window.state);
        }
        if (active_actor_slots[number].health > 0 && !value_of("free", &yes)) {
            if (game_work_state.menu_request == 0 && now - last_cross >= 40) {
                last_cross = now; /* (a message: something was touched on the way) */
                dev_route_tap("cross");
            }
            return 0;
        }
        return fight_to_end(number,
                            strcmp(mode, "spells") == 0  ? WITH_SPELLS
                            : strcmp(mode, "stand") == 0 ? STANDING
                            : strcmp(mode, "dart") == 0  ? DARTING
                                                         : WITH_BLOWS,
                            now, within != NULL ? atoi(within + 7) : 4 * PATIENCE);
    }
    if (strcmp(word, "safe") == 0) { /* safe on|off: for the ways between, as this walks into every blow */
        dev_story_safe = strncmp(rest, "on", 2) == 0;
        return 1;
    }
    if (strcmp(word, "save") == 0) { /* save SLOT: a quick save; asked for again while the game refuses, as after a boss */
        static long long asked = -1;
        static u32 clock_then;

        number = atoi(rest);
        if (asked < began || (port_quick_wanted() == PORT_QUICK_NONE && now - asked >= 100)) {
            if (!value_of("free", &yes)) {
                return 0;
            }
            if (now - began > PATIENCE) {
                PORT_FATAL("--route: %s: no quick save was made", text);
            }
            asked = now;
            clock_then = game_clock_state.frames;
            port_quick_request_save(number);
            return 0;
        }
        return port_quick_wanted() == PORT_QUICK_NONE && port_quick_info(number, &info) && info.clock >= clock_then;
    }
    return -1;
}
