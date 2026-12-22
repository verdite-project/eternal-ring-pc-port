/* --console (developers): commands from standard input, in lock-step with the game, for tests that look before they
   press (tools/menu_test.py; docs/STAGES.md). The game stands still while it waits for one. An answer is a line that
   begins with "> ". Each vblank asks here before the pad is read, so this works in play, in the game's menus and in its
   card screens alike.

     run N              go on for N vblanks, then ask again
     hold B[+B]         these buttons of the pad are held from now on (none: "hold")
     do VERB...         an action of --do, once the game can
     key NAME           a key of the port's own (--keys), act ACTION[=AMOUNT][:HOLD] a play action (--act)
     device 1|0 BINDING a key, a notch of the wheel or a controller's button goes down or up ("device 1 key:Escape"); in a
                        window of SDL's dummy driver only
     point X Y          the mouse is at that place of the game's 640 x 224 menus; click left|right,
                        release (the left button), wheel N notches up (port/include/port/menu_mouse.h)
     state              numbers of the game, as JSON
     set NAME[.I] N     changes one of them
     flag N             world flag N (stage * 64 + number)
     actors, spells     the stage's actors and what is cast, as JSON
     actor I WHAT N     health N, hurt N (as if the player did it), struck N (by a spell), awake 0|1, ill K N, step N (the
                        function at that distance from Actor_Update leads it from now on, as the game's own functions have it)
     crowd 1|0          every slot for spells and particles is taken from now on, and free again
     card FAULT         the memory card is bad in this way from now on, as --card-fault has it; "ok": no more
     texts              what the last whole frame wrote: x, y, where it ended, y of its end, the letters it has no picture for,
                        and the text with its colours (JSON strings, a byte a letter)
     names              the names and descriptions of the game's things, and the texts of its lists, as JSON
     picture            the next vblank's picture goes to --dump-frames; the answer is its number
     quit               ends the program */
#include <stdio.h>
#include <string.h>

#include "common.h"
#include "game_work.h"
#include "game/core.h"
#include "game/effect.h"
#include "game/entity.h"
#include "game/enemy.h"
#include "game/gfx.h"
#include "game/item.h"
#include "game/libdev.h"
#include "game/player.h"
#include "game/ring.h"
#include "game/save.h"
#include "game/ui.h"
#include "port/console.h"
#include "port/dev_options.h"
#include "port/mc_fault.h"
#include "port/menu_mouse.h"
#include "port/host_keys.h"
#include "port/play_input.h"
#include "port/platform.h"
#include "port/window.h"

_Noreturn void exit(int code); /* (stdlib.h is the decomp's here) */
int port_input_hold(const char *names); /* port/include/port/input.h, whose PAD_* are the game's names as well */

/* ---- The texts of a frame ------------------------------------------------------------------------ */
#define MOST_TEXTS 512
#define TEXT_BYTES 240

typedef struct {
    int x, y, end_x, end_y, unknown;
    char kind;
    char text[TEXT_BYTES];
} DrawnText;

static DrawnText texts[2][MOST_TEXTS];
static int text_count[2];
static int writing; /* which of the two the frame under way fills */

void port_console_text(char kind, int x, int y, int end_x, int end_y, int unknown, const char *text) {
    DrawnText *t;

    if (!dev_options.console || text_count[writing] == MOST_TEXTS) {
        return;
    }
    t = &texts[writing][text_count[writing]++];
    t->kind = kind;
    t->x = x;
    t->y = y;
    t->end_x = end_x;
    t->end_y = end_y;
    t->unknown = unknown;
    snprintf(t->text, sizeof(t->text), "%s", text);
}

/* the game reads its pad once a frame, before it draws */
static void frame_begins(void) {
    writing ^= 1;
    text_count[writing] = 0;
}

static void put_string(const char *text) {
    putchar('"');
    for (; *text != 0; text++) {
        unsigned char c = (unsigned char)*text;

        if (c < 0x20 || c > 0x7E || c == '"' || c == '\\') {
            printf("\\u%04x", c);
        } else {
            putchar(c);
        }
    }
    putchar('"');
}

static void print_texts(void) {
    const DrawnText *t = texts[writing ^ 1];
    int count = text_count[writing ^ 1];

    printf("> [");
    for (int i = 0; i < count; i++, t++) {
        printf("%s[%d,%d,%d,%d,%d,\"%c\",", i ? "," : "", t->x, t->y, t->end_x, t->end_y, t->unknown, t->kind);
        put_string(t->text);
        putchar(']');
    }
    printf("]\n");
}

/* ---- The game's numbers --------------------------------------------------------------------------- */
typedef struct {
    const char *name;
    void *at;
    int size, count; /* bytes each (negative: signed), and how many */
} Number;

static int stage_now, list_rows, list_at, list_top, forge_state, forge_step, forge_ring, forge_slot;
static int hour_now, day_now, facing, forge_gems[6];

static const Number numbers[] = {
    {"level", &game_work_state.level, -2, 1},
    {"hp", &game_work_state.cur_hp, -2, 1},
    {"max_hp", &game_work_state.max_hp, -2, 1},
    {"mp", &game_work_state.cur_mp, -2, 1},
    {"max_mp", &game_work_state.max_mp, -2, 1},
    {"exp", &game_work_state.exp, -4, 1},
    {"next_exp", &game_work_state.next_exp, -4, 1},
    {"charge", &game_work_state.ring_charge, -2, 1},
    {"power", game_work_state.elem_power, -2, 8},
    {"base_power", game_work_state.unk_90, -2, 8}, /* (power is made of it each frame) */
    {"levels", game_work_state.elem_levels, -2, 8},
    {"seen", game_work_state.ring_seen_bits, 4, 4},
    {"walk_bob", &game_work_state.walk_bob, -1, 1},
    {"rumble", &game_work_state.rumble_enabled, -1, 1},
    {"ring_window", &game_work_state.ring_window_always, -1, 1},
    {"analog", &game_work_state.pressure_mode, -1, 1},
    {"sensitivity", &game_work_state.pressure_level, -1, 1},
    {"gauge", &game_work_state.gauge_fade, -1, 1},
    {"mono", &game_work_state.sound_mono, 1, 1},
    {"volume", game_work_state.volume, 1, 2},
    {"buttons", &game_work_state.button_config, 1, 1},
    {"worn", game_work_state.equipped_rings, 1, 10},
    {"worn_count", &game_work_state.equipped_ring_count, 1, 1},
    {"ring_slot", &game_work_state.ring_slot, 1, 1},
    {"active_item", &game_work_state.active_item, -2, 1},
    {"ill", game_work_state.status_timers, -2, 8},
    {"tint", game_work_state.overlay_queue, -1, 4},
    {"aura", player_render_work.aura_timers, -4, 4},
    {"menu", &game_work_state.menu_request, -1, 1},
    {"pause_menu", &game_work_state.ring_menu_open_timer, -1, 1},
    {"paused", &game_work_state.clock_pause_b, -1, 1},
    {"scene", &game_work_state.cam_anchor_flag_b, 1, 1},
    {"message", &game_work_state.message_result, -4, 1},
    {"half_cost", &player_render_work.unk_1BE, -2, 1},
    {"floor_kind", &player_render_work.floor_kind, 1, 1},
    {"death", &player_render_work.death_frames, 2, 1},
    {"weapon", &player_render_work.accessory_id, 1, 1},
    {"bought", &player_render_work.items_bought, -4, 1},
    {"use_wait", &player_render_work.unk_1BC, -2, 1},
    {"page", &ring_menu_work.state, -2, 1},
    {"first_row", &ring_menu_work.page_index, -2, 1},
    {"items", item_icon_flags, -1, 128},
    {"weapons", ring_icon_flags, -1, 16},
    {"rings", ring_owned_counts, -1, 128},
    {"gems", magic_level_table, -1, 64},
    {"gems_owned", &shop_gems_owned, -4, 1},
    {"gems_needed", &shop_gems_needed, -4, 1},
    {"gems_selected", &shop_gems_selected, -4, 1},
    {"stage", &stage_now, -4, 1},
    {"rows", &list_rows, -4, 1},
    {"row", &list_at, -4, 1},
    {"top", &list_top, -4, 1},
    {"forge", &forge_state, -4, 1},
    {"forge_step", &forge_step, -4, 1},
    {"forge_ring", &forge_ring, -4, 1},
    {"forge_slot", &forge_slot, -4, 1},
    {"forge_gems", forge_gems, -4, 6},
    {"hour", &hour_now, -4, 1},
    {"day", &day_now, -4, 1},
    {"facing", &facing, -4, 1},
};
#define NUMBER_COUNT (sizeof(numbers) / sizeof(numbers[0]))

static void look(void) {
    stage_now = current_stage_id;
    hour_now = game_clock_state.hour;
    day_now = game_clock_state.day;
    facing = 0; /* (the script of what the player could act on) */
    if (player_render_work.interaction_target != NULL && player_render_work.interaction_target->info != NULL) {
        facing = player_render_work.interaction_target->info->flags.fields.script_id;
    }
    if (ring_menu_buffer != NULL) {
        list_rows = ring_menu_buffer->name_list.item_count;
        list_at = ring_menu_buffer->name_list.selected;
        list_top = ring_menu_buffer->name_list.scroll;
    }
    if (item_tex_state != NULL) {
        forge_state = item_tex_state->state;
        forge_step = item_tex_state->vars[0];
        forge_ring = item_tex_state->slot_idx;
        forge_slot = item_tex_state->gem_cursor;
        for (int i = 0; i < 6; i++) {
            forge_gems[i] = forge_orb_slots[i] != NULL ? forge_orb_slots[i]->magic_id : 0;
        }
    }
}

static size_t bytes(int size) {
    return (size_t)(size < 0 ? -size : size);
}

static long long value_of(const Number *n, int i) {
    const unsigned char *at = (const unsigned char *)n->at + (size_t)i * bytes(n->size);
    int32_t word;
    int16_t half;

    switch (n->size) {
    case -4:
        memcpy(&word, at, 4);
        return word;
    case 4:
        memcpy(&word, at, 4);
        return (uint32_t)word;
    case -2:
        memcpy(&half, at, 2);
        return half;
    case 2:
        memcpy(&half, at, 2);
        return (uint16_t)half;
    case -1:
        return (signed char)*at;
    default:
        return *at;
    }
}

static void print_state(void) {
    look();
    printf("> {\"vblank\":%lld", (long long)port_vblank_count());
    for (size_t k = 0; k < NUMBER_COUNT; k++) {
        printf(",\"%s\":%s", numbers[k].name, numbers[k].count > 1 ? "[" : "");
        for (int i = 0; i < numbers[k].count; i++) {
            printf("%s%lld", i ? "," : "", value_of(&numbers[k], i));
        }
        printf("%s", numbers[k].count > 1 ? "]" : "");
    }
    printf("}\n");
}

static int set_number(const char *text) {
    char name[32];
    long long value;
    int index = 0;

    if (sscanf(text, "%31[a-z_].%d %lld", name, &index, &value) != 3) {
        index = 0;
        if (sscanf(text, "%31[a-z_] %lld", name, &value) != 2) {
            return 0;
        }
    }
    for (size_t k = 0; k < NUMBER_COUNT; k++) {
        if (strcmp(name, numbers[k].name) == 0 && index >= 0 && index < numbers[k].count) {
            memcpy((unsigned char *)numbers[k].at + (size_t)index * bytes(numbers[k].size), &value, bytes(numbers[k].size));
            return 1;
        }
    }
    return 0;
}

static void print_names(void) {
    if (item_info_table == NULL || spell_entry_table == NULL) {
        printf("> null\n"); /* (not loaded yet) */
        return;
    }
    printf("> {\"items\":[");
    for (int i = 0; i < 128; i++) {
        printf("%s[", i ? "," : "");
        put_string(item_info_table[i].name);
        putchar(',');
        put_string(item_info_table[i].desc);
        printf(",%d,%d,%d,%d]", item_info_table[i].use_kind, item_info_table[i].amount, item_info_table[i].amount2,
               item_info_table[i].consume_mode);
    }
    printf("],\"weapons\":[");
    for (int i = 0; i < 16; i++) {
        printf("%s[", i ? "," : "");
        put_string(ring_info_table[i].name);
        putchar(',');
        put_string(ring_info_table[i].desc);
        printf("]");
    }
    printf("],\"rings\":[");
    for (int i = 0; i < 128; i++) {
        printf("%s[", i ? "," : "");
        put_string(spell_entry_table[i].name);
        putchar(',');
        put_string(spell_entry_table[i].desc);
        printf(",%d,%d,%d]", spell_entry_table[i].mp_cost, spell_entry_table[i].unk_06, spell_entry_table[i].load_flag);
    }
    printf("],\"gems\":[");
    for (int i = 0; i < 64; i++) {
        printf("%s[", i ? "," : "");
        put_string(magic_info_table[i].name);
        putchar(',');
        put_string(magic_info_table[i].desc);
        printf(",%d,%d]", magic_info_table[i].level, magic_info_table[i].unk_00);
    }
    printf("],\"shops\":[");
    for (int s = 0; s < 2; s++) {
        int first = 1;

        printf("%s[", s ? "," : "");
        for (int i = 0; i < 64; i++) {
            const RingShopSlot *slot = &shop_inventory_slots[s][i];

            if (slot->active) {
                printf("%s[%d,%d,%d]", first ? "" : ",", slot->kind, slot->item_id, slot->price);
                first = 0;
            }
        }
        printf("]");
    }
    printf("],\"menus\":[");
    for (int m = 0; m <= 20; m++) {
        printf("%s[", m ? "," : "");
        for (int i = 0; i < effect_config_menus[m].item_count && i < 8; i++) {
            printf("%s", i ? "," : "");
            put_string(effect_config_menus[m].labels[i]);
        }
        printf("]");
    }
    printf("],\"places\":[");
    for (int i = 0; i < 18; i++) {
        printf("%s", i ? "," : "");
        put_string(area_names[i]);
    }
    printf("],\"props\":[");
    for (int i = 0; i < stage_control->prop_count; i++) {
        const ModelInstance *prop = &stage_prop_model_slots[i];

        printf("%s%d", i ? "," : "", prop->info != NULL ? prop->info->flags.fields.script_id : 0);
    }
    printf("],\"stage\":");
    put_string(stage_names[current_stage_id]);
    printf("}\n");
}

/* ---- The stage's actors, and what is cast --------------------------------------------------------- */
static void print_actors(void) {
    printf("> [");
    for (int i = 0, n = 0; stage_control != NULL && i < stage_control->active_slots; i++) {
        const ActorCtrl *ctrl = &active_actor_slots[i];
        const ModelInstance *model = &stage_actor_model_slots[i];
        long long step = ctrl->step_fn == NULL ? 0 : (long long)((intptr_t)ctrl->step_fn - (intptr_t)Actor_Update);

        if (ctrl->entity_id == 0) {
            continue;
        }
        printf("%s{\"actor\":%d,\"enemy\":%d,\"active\":%d,\"health\":%d,\"step\":%lld,\"timer\":%d,"
               "\"pos\":[%.1f,%.1f,%.1f],\"yaw\":%.4f,\"flags\":%d,\"gone\":%d,\"reacts\":%d,\"flinches\":%d,\"radius\":%.1f,\"height\":%.1f}",
               n++ ? "," : "", i, ctrl->entity_id, ctrl->active, ctrl->health, step, ctrl->step_timer, model->pos[0],
               model->pos[1], model->pos[2], model->rot[1], model->flags, ctrl->motion.fields.flags >> 7,
               (int)(ACTOR_ACTION_BITS(ctrl) >> 49 & 3), model->data != NULL ? model->data->stats[7] : 0, model->radius, model->height);
    }
    printf("]\n");
}

/* crowd 1: every free slot for spells and particles gets a glow that stays; crowd 0: they go */
static Spell *crowd[0x200];
static int crowd_wanted = -1;

static void change_crowd(int more) {
    static float at[4] = {0, 0, 0, 1}, turn[4] = {0, 0, 0, 1};
    int count = 0;

    if (more && stage_control != NULL) {
        for (int i = 0; i < 0x200; i++) {
            if (crowd[i] == NULL && (crowd[i] = entity_spawn_effect_simple(0x2B, at, turn)) != NULL) {
                count++;
            }
        }
        for (int i = 0; i < 0x200; i++) { /* (a spell can be gone already whose particle is not) */
            Particle_Spawn(0x1B, 0xE, at, turn, at, at);
        }
        port_log("console: %d spells more: no room for another", count);
    } else if (!more) {
        for (int i = 0; i < 0x200; i++) {
            if (crowd[i] != NULL) {
                SPELL_AS(crowd[i], SpellEffectState)->remove_flag = 1;
            }
            crowd[i] = NULL;
        }
    }
}

static void print_spells(void) {
    printf("> [");
    for (int i = 0, n = 0; i < 0x200; i++) {
        const Spell *spell = &menu_spell_slots[i];
        long long owner = spell->owner == NULL ? -1 : (long long)(spell->owner - active_actor_slots);

        if (spell->active) {
            printf("%s{\"kind\":%d,\"owner\":%lld,\"side\":%d,\"state\":%d,\"timer\":%u,\"pos\":[%.1f,%.1f,%.1f]}",
                   n++ ? "," : "", spell->spell_id, owner, (int)(spell->flags >> 8 & 3), spell->state, spell->timer,
                   spell->pos[0], spell->pos[1], spell->pos[2]);
        }
    }
    printf("]\n");
}

static char changes[8][64]; /* wait for the game to come to where it takes hits */
static int change_count;

/* actor I health N, actor I hurt N (as by the player), actor I struck N (as by a spell), actor I step N (the function at that distance from Actor_Update,
   as the game's own functions queue it), actor I ill K N, actor I awake 0|1 */
static int change_actor(const char *text, int now) {
    char what[16];
    long long a = 0, b = 0;
    int index, count = sscanf(text, "%d %15s %lld %lld", &index, what, &a, &b);
    ActorCtrl *ctrl;

    if (count < 3 || stage_control == NULL || index < 0 || index >= stage_control->active_slots || active_actor_slots[index].entity_id == 0) {
        return 0;
    }
    ctrl = &active_actor_slots[index];
    if (!now) {
        if (change_count == 8) {
            return 0;
        }
        snprintf(changes[change_count++], sizeof(changes[0]), "%s", text);
        return 1;
    }
    if (strcmp(what, "health") == 0) {
        ctrl->health = (s16)a;
    } else if (strcmp(what, "hurt") == 0) {
        ctrl->hit_damage = ctrl->player_damage = (s16)a;
        ctrl->unk_60 |= 1; /* (a weapon's hit: Collision_CheckWeaponHits) */
    } else if (strcmp(what, "struck") == 0) {
        ctrl->hit_damage = ctrl->player_damage = (s16)a;
        ctrl->mark_expired |= 2; /* (a spell's hit: Spell_CheckHits) */
    } else if (strcmp(what, "awake") == 0) {
        ctrl->active = a != 0;
    } else if (strcmp(what, "ill") == 0 && count == 4 && a >= 0 && a < 8) {
        ctrl->status_timers[a] = (s16)b;
    } else if (strcmp(what, "step") == 0) {
        entity_w31_d_queue_step_handler(ctrl, (ActorStepFn)((intptr_t)Actor_Update + (intptr_t)a));
    } else {
        return 0;
    }
    return 1;
}

void port_console_frame(void) {
    if (crowd_wanted >= 0) {
        change_crowd(crowd_wanted);
        crowd_wanted = -1;
    }
    for (int i = 0; i < change_count; i++) {
        if (!change_actor(changes[i], 1)) {
            port_log("console: actor %s: not understood", changes[i]);
        }
    }
    change_count = 0;
}

/* ---- The commands -------------------------------------------------------------------------------- */
static long long ask_at;
static char picture_at[32];

static void answer(const char *text) {
    printf("> %s\n", text);
}

static int timed(const char *text, int (*add)(const char *)) {
    char line[160];

    snprintf(line, sizeof(line), "%lld:%s", (long long)port_vblank_count() + 1, text);
    return add(line);
}

static int do_soon(const char *text) {
    char line[160];

    snprintf(line, sizeof(line), "0:%s", text);
    return dev_option_do(line);
}

/* one command; 0 when the game is to go on */
static int command(char *line, long long vblank) {
    char *rest = line + strcspn(line, " ");
    int known = 1;

    if (*rest != 0) {
        *rest++ = 0;
    }
    if (strcmp(line, "run") == 0) {
        long long count = 1;

        (void)sscanf(rest, "%lld", &count);
        ask_at = vblank + (count > 0 ? count : 1);
        return 0;
    }
    if (strcmp(line, "state") == 0) {
        print_state();
        return 1;
    }
    if (strcmp(line, "flag") == 0) {
        long long number = -1;

        (void)sscanf(rest, "%lld", &number);
        printf("> %d\n", number >= 0 && number < 6400 ? stage_world_flags[number] : -1);
        return 1;
    }
    if (strcmp(line, "actors") == 0) {
        print_actors();
        return 1;
    }
    if (strcmp(line, "spells") == 0) {
        print_spells();
        return 1;
    }
    if (strcmp(line, "texts") == 0) {
        print_texts();
        return 1;
    }
    if (strcmp(line, "names") == 0) {
        print_names();
        return 1;
    }
    if (strcmp(line, "picture") == 0) {
        /* (the picture of this vblank is taken after the pad is asked, or before: the next one is safe) */
        snprintf(picture_at, sizeof(picture_at), "%lld", vblank + 1);
        port_options.dump_at = picture_at;
        printf("> %lld\n", vblank + 1);
        return 1;
    }
    if (strcmp(line, "quit") == 0) {
        answer("bye");
        fflush(stdout);
        exit(0);
    }
    if (strcmp(line, "hold") == 0) {
        known = port_input_hold(rest);
    } else if (strcmp(line, "do") == 0) {
        known = do_soon(rest);
    } else if (strcmp(line, "card") == 0) {
        known = port_mc_fault_parse(rest);
    } else if (strcmp(line, "key") == 0) {
        known = timed(rest, port_host_keys_script);
    } else if (strcmp(line, "device") == 0) {
        char binding[40];
        int down;

        known = sscanf(rest, "%d %39[^\n]", &down, binding) == 2 && port_window_test_input(binding, down);
    } else if (strcmp(line, "point") == 0) {
        double x, y;

        known = sscanf(rest, "%lf %lf", &x, &y) == 2;
        if (known) {
            port_menu_mouse_at((x + 0.5) / 640.0, (y + 0.5) / 224.0);
        }
    } else if (strcmp(line, "click") == 0) {
        known = strcmp(rest, "left") == 0 || strcmp(rest, "right") == 0;
        if (known) {
            port_menu_mouse_button(rest[0] == 'r', 1);
        }
    } else if (strcmp(line, "release") == 0) {
        port_menu_mouse_button(0, 0);
    } else if (strcmp(line, "wheel") == 0) {
        int notches;

        known = sscanf(rest, "%d", &notches) == 1;
        if (known) {
            port_menu_mouse_wheel(notches);
        }
    } else if (strcmp(line, "act") == 0) {
        known = timed(rest, port_play_script_add);
    } else if (strcmp(line, "crowd") == 0) {
        crowd_wanted = rest[0] == '1';
    } else if (strcmp(line, "actor") == 0) {
        known = change_actor(rest, 0);
    } else if (strcmp(line, "set") == 0) {
        known = set_number(rest);
    } else {
        known = 0;
    }
    answer(known ? "ok" : "not understood");
    return 1;
}

static void at_vblank(long long vblank) {
    static char line[256];
    static long long last;

    if (vblank <= last) { /* (a state was loaded: its vblank is the time now) */
        ask_at -= last + 1 - vblank;
    }
    last = vblank;
    if (vblank > 0 && vblank >= ask_at) {
        uint32_t mode = port_host_float_begin();

        printf("> at %lld\n", vblank);
        do {
            fflush(stdout);
            if (fgets(line, sizeof(line), stdin) == NULL) {
                exit(0); /* (whoever asked is gone) */
            }
            line[strcspn(line, "\r\n")] = 0;
        } while (command(line, vblank));
        fflush(stdout);
        port_host_float_end(mode);
    }
}

void port_console_start(void) {
    port_pad_at_vblank = at_vblank;
    port_pad_at_read = frame_begins;
}
