/* --watch: a line in the log for each thing the enemies do: which function an enemy's controller runs from now on, each
   kind of spell it casts, and the health it and the player lose. For fights with bosses (docs/STAGES.md). A function is
   given by its distance from Actor_Update, which tools/watch_names.py turns into a name. */
#include <string.h>

#include "common.h"
#include "actor.h"
#include "game_work.h"
#include "game/core.h"
#include "game/entity.h"
#include "game/libdev.h"
#include "port/dev_options.h"
#include "port/platform.h"

#define ACTORS 256
#define SPELLS 0x200
#define KINDS 256
#define QUIET 60 /* vblanks until a kind of spell by the same actor is told again */

static struct {
    void *step;
    s16 health;
    u8 known;
} seen[ACTORS];
static int slot_kind[SPELLS]; /* the kind + 1 of the spell there; 0: none */
static f32 slot_place[SPELLS][4]; /* and where it was last: how far the player's spells come */
static long long told[ACTORS + 1][KINDS];
static int stage = -1;

static void watch_actors(long long now) {
    for (int i = 0; i < stage_control->active_slots && i < ACTORS; i++) {
        const ActorCtrl *ctrl = &active_actor_slots[i];
        const ModelInstance *model = &stage_actor_model_slots[i];
        void *step = (void *)ctrl->step_fn;

        if (!ctrl->active || ctrl->entity_id == 0) {
            seen[i].known = 0;
            continue;
        }
        if (!seen[i].known || step != seen[i].step) {
            port_log("watch: %lld: actor %d (enemy %d) does %+lld at %.0f,%.0f,%.0f, health %d", now, i, ctrl->entity_id,
                     step == NULL ? 0LL : (long long)((intptr_t)step - (intptr_t)Actor_Update), model->pos[0], model->pos[1],
                     model->pos[2], ctrl->health);
        } else if (ctrl->health != seen[i].health) {
            port_log("watch: %lld: actor %d (enemy %d) health %d to %d", now, i, ctrl->entity_id, seen[i].health,
                     ctrl->health);
        }
        seen[i].known = 1;
        seen[i].step = step;
        seen[i].health = ctrl->health;
    }
}

static void watch_spells(long long now) {
    for (int i = 0; i < SPELLS; i++) {
        const Spell *spell = &menu_spell_slots[i];
        int fresh = spell->active && slot_kind[i] != spell->spell_id + 1;
        long long who = ACTORS;

        if (slot_kind[i] != 0 && (fresh || !spell->active) && slot_place[i][3] == 1.0f) {
            port_log("watch: %lld: the player's spell %d ends at %.0f,%.0f,%.0f", now, slot_kind[i] - 1, slot_place[i][0],
                     slot_place[i][1], slot_place[i][2]);
        }
        memcpy(slot_place[i], spell->pos, 3 * sizeof(f32));
        slot_place[i][3] = (spell->flags & 0x300) == 0x100; /* (1: it hits enemies) */
        slot_kind[i] = spell->active ? spell->spell_id + 1 : 0;
        if (!fresh || spell->spell_id >= KINDS) {
            continue;
        }
        if (spell->owner >= active_actor_slots && spell->owner < active_actor_slots + ACTORS) {
            who = spell->owner - active_actor_slots;
        }
        if (told[who][spell->spell_id] == 0 || now - told[who][spell->spell_id] > QUIET) {
            port_log("watch: %lld: spell %d of %s %lld at %.0f,%.0f,%.0f", now, spell->spell_id,
                     who == ACTORS ? "the player or nobody" : "actor", who == ACTORS ? 0 : who, spell->pos[0], spell->pos[1],
                     spell->pos[2]);
            told[who][spell->spell_id] = now;
        }
    }
}

/* What the last blow at the player was made of (Damage_CalcAgainstPlayer), to work it out by hand. A blow that weakens
   the player (status 3) is told with what is left after it. */
static void watch_blow(int lost) {
    const ActorAttack *attack = spell_damage_attacker_buf.attack;
    const s16 *power = attack == NULL ? NULL : attack->elements.power;
    const s16 *stats = spell_damage_attacker_buf.resist_table;
    const s16 *guard = game_work_state.elem_power;

    if (power == NULL || stats == NULL || craft_preview_result.damage <= 0 ||
            (lost < craft_preview_result.damage && game_work_state.cur_hp > 0)) {
        return; /* (poison, a fall) */
    }
    port_log("watch: a blow of %d at hour %d: power %d %d %d %d %d %d %d, stats %d %d %d %d %d %d %d %d, against %d %d %d "
             "%d %d %d %d %d",
             craft_preview_result.damage, game_clock_state.hour, power[0], power[1], power[2], power[3], power[4], power[5],
             power[6], stats[0], stats[1], stats[2], stats[3], stats[4], stats[5], stats[6], stats[7], guard[0], guard[1],
             guard[2], guard[3], guard[4], guard[5], guard[6], guard[7]);
}

void port_dev_watch(void) {
    static s16 health;
    long long now = (long long)port_vblank_count();

    if (stage != current_stage_id) {
        stage = current_stage_id;
        memset(seen, 0, sizeof(seen));
        memset(told, 0, sizeof(told));
    }
    watch_actors(now);
    watch_spells(now);
    if (game_work_state.cur_hp < health) {
        port_log("watch: %lld: the player's health %d to %d", now, health, game_work_state.cur_hp);
        watch_blow(health - game_work_state.cur_hp);
    }
    health = game_work_state.cur_hp;
}
