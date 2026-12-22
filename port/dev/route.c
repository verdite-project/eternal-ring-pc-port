/* --route FILE: play by the pad alone, but with the pad's presses worked out as it goes. The file says where to go
   and what to do there; the way is searched on the stage's own floors and walls, and only buttons are pressed. Each
   press is logged as --press takes it, so the same play can be had without this (tools/route_presses.py). */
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
#include "game/math.h"
#include "game/player.h"
#include "port/dev_options.h"
#include "port/input.h"
#include "port/platform.h"
#include "survey.h"

#define STEP 100.0f      /* the search's grid */
#define PERIOD 4         /* vblanks from one decision to the next */
#define MAX_NODES 60000
#define HASH 0x20000
#define MAX_LINES 512
#define MAX_WAY 4096

typedef struct {
    s32 x, z;
    f32 feet, cost, left;
    s32 from, closed;
} Node;

static Node nodes[MAX_NODES];
static s32 node_count, hash[HASH], heap[MAX_NODES * 8], heap_count;
static f32 origin[2], way[MAX_WAY][2];
static s32 way_count, way_at;

static struct {
    char words[96];
    int line;
} lines[MAX_LINES];
static int line_count, line_at, started;
static long long line_began, next_decision, stuck_since, tapped;
static f32 stuck_at[2];
static int fighting, line_stage, fights;

void dev_route_load(const char *path) {
    FILE *file = fopen(path, "r");
    char text[256];
    int number = 0;

    if (file == NULL) {
        PORT_FATAL("--route: %s cannot be read", path);
    }
    while (fgets(text, sizeof(text), file) != NULL && line_count < MAX_LINES) {
        number++;
        text[strcspn(text, "#\r\n")] = 0;
        if (text[strspn(text, " ")] != 0) {
            snprintf(lines[line_count].words, sizeof(lines[0].words), "%s", text + strspn(text, " "));
            lines[line_count++].line = number;
        }
    }
    fclose(file);
}

/* ---- The way ------------------------------------------------------------------------------------- */
static s32 node_for(s32 x, s32 z, f32 feet) {
    u32 at = ((u32)x * 73856093u ^ (u32)z * 19349663u) % HASH;

    while (hash[at] != 0) {
        Node *n = &nodes[hash[at] - 1];

        if (n->x == x && n->z == z && fabsf(n->feet - feet) < 40.0f) {
            return hash[at] - 1;
        }
        at = (at + 1) % HASH;
    }
    if (node_count == MAX_NODES) {
        return -1;
    }
    nodes[node_count] = (Node){x, z, feet, 1e30f, 0.0f, -1, 0};
    hash[at] = ++node_count;
    return node_count - 1;
}

static int before(s32 a, s32 b) {
    return nodes[a].cost + nodes[a].left < nodes[b].cost + nodes[b].left;
}

static void push(s32 n) {
    s32 at = heap_count;

    if (heap_count == (s32)(sizeof(heap) / sizeof(heap[0]))) {
        return;
    }
    heap_count++;
    for (; at > 0 && before(n, heap[(at - 1) / 2]); at = (at - 1) / 2) {
        heap[at] = heap[(at - 1) / 2];
    }
    heap[at] = n;
}

static s32 pop(void) {
    s32 top = heap[0], last = heap[--heap_count], at = 0;

    while (at * 2 + 1 < heap_count) {
        s32 child = at * 2 + 1;

        if (child + 1 < heap_count && before(heap[child + 1], heap[child])) {
            child++;
        }
        if (!before(heap[child], last)) {
            break;
        }
        heap[at] = heap[child];
        at = child;
    }
    heap[at] = last;
    return top;
}

/* A way from the player to x, z, or to the place reached that is nearest to it. Returns how far off it ends. */
static f32 find_way(f32 x, f32 z) {
    static const s32 side[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
    s32 best, n, count = 0;

    dev_floors_gather();
    memset(hash, 0, sizeof(hash));
    node_count = heap_count = 0;
    origin[0] = game_camera.pos[0];
    origin[1] = game_camera.pos[2];
    best = n = node_for(0, 0, player_render_work.eye_height_offset);
    nodes[n].cost = 0.0f;
    nodes[n].left = hypotf(x - origin[0], z - origin[1]);
    push(n);
    while (heap_count > 0) {
        n = pop();
        if (nodes[n].closed) {
            continue;
        }
        nodes[n].closed = 1;
        if (nodes[n].left < nodes[best].left) {
            best = n;
        }
        if (nodes[n].left < STEP * 0.75f) {
            break;
        }
        for (int i = 0; i < 8; i++) {
            s32 nx = nodes[n].x + side[i][0], nz = nodes[n].z + side[i][1], to;
            f32 wx = origin[0] + (f32)nx * STEP, wz = origin[1] + (f32)nz * STEP, cost;
            DevFloor floor = dev_gathered_floor(wx, nodes[n].feet, wz);
            int walls;

            if (!floor.found || floor.kind == 1 || floor.kind == 2 || floor.height > nodes[n].feet + 150.0f) {
                continue;
            }
            to = node_for(nx, nz, floor.height);
            if (to < 0 || nodes[to].closed) {
                continue;
            }
            walls = dev_gathered_walls(wx, floor.height, wz, player_render_work.radius + 5.0f);
            if (walls == 2) {
                continue;
            }
            cost = nodes[n].cost + (i < 4 ? STEP : STEP * 1.4142f) * (walls == 1 ? 4.0f : 1.0f);
            if (dev_gathered_walls(wx, floor.height, wz, player_render_work.radius + 50.0f)) {
                cost += STEP;
            }
            if (cost < nodes[to].cost) {
                nodes[to].cost = cost;
                nodes[to].left = hypotf(x - wx, z - wz);
                nodes[to].from = n;
                push(to);
            }
        }
    }
    for (n = best; n >= 0; n = nodes[n].from) {
        count++;
    }
    way_count = count < MAX_WAY ? count : MAX_WAY;
    for (n = best; n >= 0; n = nodes[n].from) {
        if (--count < MAX_WAY) {
            way[count][0] = origin[0] + (f32)nodes[n].x * STEP;
            way[count][1] = origin[1] + (f32)nodes[n].z * STEP;
        }
    }
    way_at = 0;
    port_log("route: line %d: a way of %d steps to %.0f,%.0f, %.0f off (%d places looked at)", lines[line_at].line,
             way_count, x, z, nodes[best].left, node_count);
    return nodes[best].left;
}

/* ---- The pad ------------------------------------------------------------------------------------- */
static void hold(const char *buttons, int vblanks) {
    char spec[96];

    snprintf(spec, sizeof(spec), "%lld:%s:%d", (long long)port_vblank_count() + 2, buttons, vblanks);
    if (!port_input_script_add(spec)) {
        PORT_FATAL("--route: a press was refused: %s", spec);
    }
    port_log("route: press %s", spec);
}

static f32 turn_to(const f32 *target) {
    f32 off = Vec_AngleXZ(game_camera.pos, (f32 *)target) - game_camera.rot[1];

    while (off > PI) {
        off -= TWO_PI;
    }
    while (off < -PI) {
        off += TWO_PI;
    }
    return off;
}

/* turns to the place, and walks to it when go is given; look: up or down to it too. 1 when it is before the player */
static int steer(const f32 *target, int go, int look) {
    char buttons[64] = "";
    f32 off = turn_to(target), pitch = 0.0f;

    if (look) {
        pitch = Vec_AnglePitch(game_camera.pos, (f32 *)target) - game_camera.rot[0];
        if (fabsf(pitch) > 0.08f) {
            strcat(buttons, pitch > 0.0f ? "+l2" : "+r2");
        }
    }
    if (fabsf(off) > (go ? 0.12f : 0.06f)) {
        strcat(buttons, off > 0.0f ? "+right" : "+left");
    }
    if (go && fabsf(off) < 0.6f) {
        strcat(buttons, "+up");
    }
    if (buttons[0] != 0) {
        hold(buttons + 1, PERIOD);
    }
    return fabsf(off) < 0.12f && fabsf(pitch) < 0.12f;
}

static void tap(const char *button) {
    long long now = (long long)port_vblank_count();

    if (now >= tapped + 16) {
        tapped = now;
        hold(button, 6);
    }
}

/* the nearest enemy that can be fought; NULL when there is none about */
static ModelInstance *enemy_near(f32 reach) {
    ModelInstance *found = NULL;

    for (s32 i = 0; i < stage_control->active_slots; i++) {
        ActorCtrl *ctrl = &active_actor_slots[i];
        ModelInstance *model = &stage_actor_model_slots[i];
        f32 far = hypotf(model->pos[0] - game_camera.pos[0], model->pos[2] - game_camera.pos[2]) - model->radius;

        if (!ctrl->active || ctrl->entity_id == 0 || (ctrl->motion.fields.flags & 0x80) || (model->flags & 7) ||
            model->info->interaction_script_id != 0 ||
            fabsf(model->pos[1] - player_render_work.eye_height_offset) > 250.0f) {
            continue;
        }
        if (far < reach && !dev_gathered_wall_between(game_camera.pos, model->pos)) {
            reach = far;
            found = model;
        }
    }
    return found;
}

static int fight(void) {
    ModelInstance *enemy = enemy_near(600.0f);
    f32 aim[4], far;

    if (enemy == NULL) {
        return 0;
    }
    memcpy(aim, enemy->pos, sizeof(aim));
    aim[1] -= enemy->height * 0.5f;
    far = hypotf(aim[0] - game_camera.pos[0], aim[2] - game_camera.pos[2]) - enemy->radius;
    if (steer(aim, far > 130.0f, 1) && far < 200.0f) {
        tap("triangle");
        fights++;
    }
    way_count = 0; /* (looked for anew afterwards) */
    return 1;
}

/* ---- The file's lines ---------------------------------------------------------------------------- */
static void next_line(void) {
    line_at++;
    line_began = 0;
    way_count = 0;
    if (line_at < line_count) {
        port_log("route: vblank %lld: line %d: %s", (long long)port_vblank_count(), lines[line_at].line, lines[line_at].words);
    } else {
        port_log("route: done at vblank %lld, stage %d, hp %d", (long long)port_vblank_count(), current_stage_id,
                 game_work_state.cur_hp);
    }
}

/* one decision on the way to x, z; 1 when there */
static int walk(f32 x, f32 z, f32 near) {
    long long now = (long long)port_vblank_count();
    f32 target[4] = {x, game_camera.pos[1], z, 1.0f};

    if (hypotf(x - game_camera.pos[0], z - game_camera.pos[2]) < near) {
        return 1;
    }
    if (way_count == 0) {
        find_way(x, z);
        stuck_since = now;
        stuck_at[0] = game_camera.pos[0];
        stuck_at[1] = game_camera.pos[2];
    }
    if (hypotf(stuck_at[0] - game_camera.pos[0], stuck_at[1] - game_camera.pos[2]) > 60.0f) {
        stuck_since = now;
        stuck_at[0] = game_camera.pos[0];
        stuck_at[1] = game_camera.pos[2];
    } else if (now - stuck_since > 240) {
        port_log("route: stuck at %.0f,%.0f", game_camera.pos[0], game_camera.pos[2]);
        tap("cross"); /* (a door) */
        stuck_since = now;
        way_count = 0;
        return 0;
    }
    while (way_at < way_count - 1 &&
           hypotf(way[way_at][0] - game_camera.pos[0], way[way_at][1] - game_camera.pos[2]) < STEP * 1.2f) {
        way_at++;
    }
    if (way_at < way_count - 1) {
        target[0] = way[way_at][0];
        target[2] = way[way_at][1];
    }
    steer(target, 1, 0);
    return 0;
}

static int use(const char *kind, int index) {
    ModelInstance *model = strcmp(kind, "prop") == 0    ? &stage_prop_model_slots[index]
                           : strcmp(kind, "actor") == 0 ? &stage_actor_model_slots[index]
                                                        : &stage_item_model_slots[index];
    f32 aim[4];

    if (player_render_work.interaction_target == model &&
        (model->info->interaction_script_id != 0 || player_render_work.pickup_index != 0xFF)) {
        tap("cross");
        return 1;
    }
    memcpy(aim, model->pos, sizeof(aim));
    aim[1] -= model->height * 0.5f;
    if (hypotf(aim[0] - game_camera.pos[0], aim[2] - game_camera.pos[2]) > model->radius + 160.0f) {
        walk(aim[0], aim[2], 10.0f);
    } else {
        steer(aim, 0, 1);
    }
    return 0;
}

void dev_route_frame(void) {
    long long now = (long long)port_vblank_count();
    char word[32] = "", kind[32] = "";
    f32 a = 0.0f, b = 0.0f, c = 150.0f;
    int number = 0, done = 0;
    const char *text;

    if (line_at >= line_count) {
        return;
    }
    if (!started) {
        started = 1;
        line_at = -1;
        next_line();
    }
    if (now < next_decision) {
        return;
    }
    next_decision = now + PERIOD;
    text = lines[line_at].words;
    if (line_began == 0) {
        line_began = now;
        line_stage = current_stage_id;
        dev_floors_gather();
    }
    sscanf(text, "%31s", word);
    if (strcmp(word, "stage") == 0) { /* until that stage is being played */
        done = sscanf(text, "%*s %d", &number) == 1 && current_stage_id == number && game_work_state.clock_pause_b == 0;
    } else if (strcmp(word, "wait") == 0) {
        done = sscanf(text, "%*s %d", &number) == 1 && now - line_began >= number;
    } else if (strcmp(word, "press") == 0) {
        if (sscanf(text, "%*s %31[^:]:%d", kind, &number) >= 1) {
            hold(kind, number > 0 ? number : 6);
        }
        done = 1;
    } else if (strcmp(word, "fight") == 0) {
        fighting = sscanf(text, "%*s %31s", kind) == 1 && strcmp(kind, "on") == 0;
        done = 1;
    } else if (game_work_state.clock_pause_b != 0 || game_work_state.menu_request != 0 ||
               game_work_state.cam_anchor_flag_b != 0) {
        way_count = 0;
        return; /* (the game has the player) */
    } else if (current_stage_id != line_stage) {
        done = 1; /* the way led out of the stage */
    } else if (fighting && fight()) {
        return;
    } else if (strcmp(word, "walk") == 0) {
        done = sscanf(text, "%*s %f %f %f", &a, &b, &c) >= 2 && walk(a, b, c);
    } else if (strcmp(word, "face") == 0) {
        f32 target[4] = {0.0f, game_camera.pos[1], 0.0f, 1.0f};

        done = sscanf(text, "%*s %f %f", &target[0], &target[2]) == 2 && steer(target, 0, 0);
    } else if (strcmp(word, "use") == 0) {
        done = sscanf(text, "%*s %31s %d", kind, &number) == 2 && use(kind, number);
    } else {
        PORT_FATAL("--route: line %d not understood: %s", lines[line_at].line, text);
    }
    if (done) {
        next_line();
    }
}
