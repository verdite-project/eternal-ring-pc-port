/* The menu's cheats done to the game (port/include/port/cheats.h), by the game's own functions. */
#include <stdio.h>
#include <string.h>

#include "common.h"
#include "game_work.h"
#include "game/core.h"
#include "game/item.h"
#include "game/ring.h"
#include "port/cheats.h"
#include "stage_list.h"
#include "survey.h"

#define MOST 99
#define FIRST_ITEM 51 /* before them: the keys and other things of the story */
#define LAST_RING 100 /* behind them: rings the English game does not give, and the general "Ring of Magic" */

/* Some have only a Japanese name, or none: nothing in the game gives them */
static s32 is_named(const char *name) {
    for (s32 i = 0; name[i] != 0; i++) {
        if ((unsigned char)name[i] >= 0x80) {
            return 0;
        }
    }
    return name[0] != 0;
}

static void give(s32 things) {
    s32 i;

    if (things & PORT_CHEAT_WEAPONS) {
        for (i = 1; i < 16; i++) {
            if (is_named(ring_info_table[i].name) && ring_icon_flags[i] <= 0) {
                Inventory_AddItem(200 + i, 1);
            }
        }
    }
    if (things & PORT_CHEAT_RINGS) {
        for (i = 1; i <= LAST_RING; i++) {
            if (is_named(spell_entry_table[i].name) && ring_owned_counts[i] <= 0) {
                Inventory_AddItem(300 + i, 1);
            }
        }
    }
    if (things & PORT_CHEAT_ITEMS) {
        for (i = FIRST_ITEM; i < 128; i++) {
            if (is_named(item_info_table[i].name) && item_icon_flags[i] < MOST) {
                Inventory_AddItem(i, MOST - item_icon_flags[i]);
            }
        }
    }
    if (things & PORT_CHEAT_GEMS) {
        for (i = 1; i < 64; i++) {
            if (is_named(magic_info_table[i].name) && magic_level_table[i] < MOST) {
                Inventory_AddItem(500 + i, MOST - magic_level_table[i]);
            }
        }
    }
}

void port_cheats_frame(int in_control) {
    char text[64];
    int things, stage, entrance;

    if (!in_control) {
        return;
    }
    things = port_cheat_take_things();
    if (things != 0) {
        give(things);
        port_cheat_said(things == PORT_CHEAT_ALL       ? "You have everything now"
                        : things == PORT_CHEAT_WEAPONS ? "You have every weapon now"
                        : things == PORT_CHEAT_RINGS   ? "You have every ring now"
                        : things == PORT_CHEAT_ITEMS   ? "You have 99 of each item now"
                                                       : "You have 99 of each gem now");
    }
    if (port_cheat_take_place(&stage, &entrance)) {
        snprintf(text, sizeof(text), "stage:%d:%d", stage, entrance);
        if (dev_do_text(text)) {
            port_cheat_said(stage_names[stage]);
        }
    }
}

int port_cheats_stages(const PortCheatStage **stages) {
    static PortCheatStage list[DEV_STAGES];
    static const char *from[DEV_STAGES][DEV_MAX_ENTRANCES];
    static int count = -1;
    const DevStageInfo *all;

    if (count < 0) {
        all = dev_stage_list();
        count = 0;
        for (int i = 0; all != NULL && i < DEV_STAGES; i++) {
            if (!all[i].there || all[i].entrance_count == 0 || !is_named(stage_names[i])) {
                continue;
            }
            for (int k = 0; k < all[i].entrance_count; k++) {
                from[i][k] = stage_names[all[i].entrances[k].from];
            }
            list[count].stage = i;
            list[count].name = stage_names[i];
            list[count].entrances = all[i].entrance_count;
            list[count++].from = from[i];
        }
    }
    *stages = list;
    return count;
}
