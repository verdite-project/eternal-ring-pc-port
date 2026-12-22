/* Which stages the player's disc has and the entrances into them. A stage is one file of ERDATA.BIN: a header, the
   control record, the models and then the event script and the textures (Stage_LoadFile). Only the header's counts and
   the script are looked at. The script is found by its words, as nothing says where it starts but the models before
   it; the two commands that send the player to another stage give the entrances. */
/* (the host's own C library here, not the names the build gives the game: port/game_names.h) */
#undef rand
#undef srand
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common.h"
#include "game_work.h"
#include "game/core.h"
#include "game/save.h"
#include "game/script.h"
#include "port/dev_options.h"
#include "port/platform.h"
#include "stage_list.h"

#define SECTOR 2048u
#define FIRST_STAGE_ENTRY 0x76C   /* Stage_LoadFile's */
#define ARCHIVE_TABLE_SECTORS 16u /* CdArchive_ReadEntry's */
#define STAGE_AFTER_LAST 1000     /* the "stage" that is the ending (main.c) */
#define SCRIPT_START 0x7FFF       /* the script each stage starts with */

enum { OP_LABEL = 0x190, OP_END, OP_IF, OP_NEXT = 0x194, OP_YIELD, OP_ASSIGN, OP_JUMP, OP_MESSAGE = 0x19D };

static DevStageInfo stages[DEV_STAGES];

void save_w32_i_set_camera_anchor(ScriptCmd *cmd);

/* the event script's command functions, by number (script_vm.c) */
static ScriptOpFn command_function(u32 op) {
    return op >= 0xC8 ? D_0034CE30[op - 0xC8] : op >= 0x64 ? D_0034CCA0[op - 0x64] : D_0034CA10[op];
}

/* 1 when the command sends the player to another stage: at once, or by a later command (its place is kept) */
static int changes_stage(u32 op) {
    static signed char known[OP_LABEL];

    if (op >= 0xC8 + 100 || op == 0) {
        return 0;
    }
    if (known[op] == 0) {
        ScriptOpFn fn = command_function(op);

        known[op] = fn == save_w32_i_set_camera_anchor || fn == ScriptOp_SetSavedCameraAnchor ? 1 : -1;
    }
    return known[op] > 0;
}

/* The words one operation takes; 0 when these are not a script's words */
static u32 operation_words(const u32 *code) {
    u32 op = *code >> 16, arg = *code & 0xFFFF;

    switch (op) {
    case OP_LABEL:
    case OP_END:
    case OP_NEXT:
    case OP_YIELD:
    case OP_JUMP:
        return 1;
    case OP_IF:
        return (arg >> 8) * 5 + 2;
    case OP_ASSIGN:
        return arg + 1;
    case OP_MESSAGE:
        return arg + 2;
    default:
        return op < OP_LABEL && arg <= 16 && *code != 0 ? arg * 2 + 1 : 0;
    }
}

/* How far a script that starts at words[at] goes: the operations read, and whether words[through] is one of them */
static u32 script_length(const u32 *words, u32 count, u32 at, u32 through, int *passes) {
    u32 operations = 0;

    *passes = 0;
    while (at < count) {
        u32 n = operation_words(&words[at]);

        if (n == 0) {
            break;
        }
        *passes |= at == through;
        operations++;
        at += n;
    }
    return operations;
}

static void add_entrance(const u32 *command, int from) {
    const u32 *operand = command + 1;
    DevEntrance entrance = {.from = from};
    DevStageInfo *to;
    s32 stage;

    for (int i = 0; i < 7; i++) {
        if ((operand[2 * i] & 0xFF) != 0) {
            return; /* (a variable: not known here. The game has none) */
        }
    }
    stage = (s32)operand[1];
    if (stage == STAGE_AFTER_LAST) {
        stages[from].leads_to_ending = 1;
        return;
    }
    if (stage < 0 || stage >= DEV_STAGES) {
        return;
    }
    stages[from].leads_to[stage] = 1;
    memcpy(&entrance.place[0], &operand[3], sizeof(f32));
    memcpy(&entrance.place[1], &operand[5], sizeof(f32));
    memcpy(&entrance.place[2], &operand[7], sizeof(f32));
    memcpy(&entrance.turn[0], &operand[9], sizeof(f32));
    memcpy(&entrance.turn[1], &operand[11], sizeof(f32));
    entrance.mode = (u8)operand[13];
    to = &stages[stage];
    for (int i = 0; i < to->entrance_count; i++) {
        if (memcmp(to->entrances[i].place, entrance.place, sizeof(entrance.place)) == 0 &&
            memcmp(to->entrances[i].turn, entrance.turn, sizeof(entrance.turn)) == 0) {
            return;
        }
    }
    if (to->entrance_count < DEV_MAX_ENTRANCES) {
        to->entrances[to->entrance_count++] = entrance;
    }
}

static void read_script(const u32 *words, u32 count, int stage) {
    u32 best = 0, best_length = 0, begin = 0;

    for (u32 i = 0; i < count; i++) {
        if (words[i] != ((u32)OP_LABEL << 16 | SCRIPT_START)) {
            continue;
        }
        /* the labels before it that lead to it: the script may start with any */
        for (u32 start = i + 1; start-- > begin;) {
            int passes;
            u32 length;

            if (words[start] >> 16 != OP_LABEL) {
                continue;
            }
            length = script_length(words, count, start, i, &passes);
            if (passes && length > best_length) {
                best = start;
                best_length = length;
            }
        }
        begin = i + 1;
    }
    stages[stage].script_words = (int)best_length;
    for (u32 at = best; best_length > 0 && at < count; best_length--) {
        u32 op = words[at] >> 16;

        if ((words[at] & 0xFFFF) >= 7 && op < OP_LABEL && changes_stage(op)) {
            add_entrance(&words[at], stage);
        }
        at += operation_words(&words[at]);
    }
}

static void read_kinds(const StageControl *control, DevStageInfo *stage) {
    for (int i = 0; i < control->active_slots && i < 256; i++) {
        int k = 0;

        while (k < stage->kind_count &&
               control->actor_spawns[stage->kinds[k]].item_id != control->actor_spawns[i].item_id) {
            k++;
        }
        if (k == stage->kind_count && k < DEV_MAX_KINDS) {
            stage->kinds[stage->kind_count++] = i;
        }
    }
}

const DevStageInfo *dev_stage_list(void) {
    static int read;
    static CdArchiveEntry table[ARCHIVE_TABLE_SECTORS * SECTOR / sizeof(CdArchiveEntry)];
    uint32_t lsn, size;

    if (read) {
        return stages;
    }
    if (!port_disc_find("ERDATA.BIN", &lsn, &size) || !port_disc_read(lsn, ARCHIVE_TABLE_SECTORS, table)) {
        return NULL;
    }
    for (int stage = 0; stage < DEV_STAGES; stage++) {
        const CdArchiveEntry *entry = &table[FIRST_STAGE_ENTRY + stage];
        size_t bytes = (size_t)entry->sectors * SECTOR;
        StageFile *file;

        if (bytes <= sizeof(StageFile) || (file = malloc(bytes)) == NULL) {
            continue;
        }
        if (port_disc_read(lsn + ARCHIVE_TABLE_SECTORS + entry->offset, entry->sectors, file)) {
            stages[stage].there = 1;
            stages[stage].models = file->control.slot_count;
            stages[stage].props = file->control.prop_count;
            stages[stage].actors = file->control.active_slots;
            stages[stage].items = file->control.item_count;
            read_kinds(&file->control, &stages[stage]);
            read_script((const u32 *)(file + 1), (u32)((bytes - sizeof(StageFile)) / sizeof(u32)), stage);
        }
        free(file);
    }
    read = 1;
    return stages;
}

int port_dev_list_stages(void) {
    const DevStageInfo *list = dev_stage_list();
    int count = 0;

    if (list == NULL) {
        fputs("the disc's ERDATA.BIN cannot be read\n", stderr);
        return 1;
    }
    puts("stage models props actors items script entrances first-of-each-actor leads-to");
    for (int stage = 0; stage < DEV_STAGES; stage++) {
        const DevStageInfo *s = &list[stage];

        if (!s->there) {
            continue;
        }
        count++;
        printf("%5d %6d %5d %6d %5d %6d %9d", stage, s->models, s->props, s->actors, s->items, s->script_words,
               s->entrance_count);
        printf(s->kind_count > 0 ? " " : " -");
        for (int k = 0; k < s->kind_count; k++) {
            printf(k > 0 ? ",%d" : "%d", s->kinds[k]);
        }
        for (int to = 0; to < DEV_STAGES; to++) {
            if (s->leads_to[to]) {
                printf(" %d", to);
            }
        }
        puts(s->leads_to_ending ? " ending" : "");
    }
    printf("%d stages\n", count);
    return 0;
}
