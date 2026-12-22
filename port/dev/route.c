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
#include "game/item.h"
#include "game/math.h"
#include "game/player.h"
#include "port/dev_options.h"
#include "port/input.h"
#include "port/play_input.h"
#include "port/platform.h"
#include "survey.h"

#define STEP 50.0f      /* the search's grid */
#define DROP 700.0f /* a fall of more than about 400 hurts a little (Player_FallToFloor: from 22 frames on) */
#define PERIOD 4         /* vblanks from one decision to the next */
#define MAX_NODES 250000
#define HASH 0x100000
#define MAX_LINES 512
#define MAX_WAY 4096

typedef struct {
    s32 x, z;
    f32 feet, cost, left;
    s32 from, closed;
} Node;

static Node nodes[MAX_NODES];
static struct {
    s32 x, z;
    char why;
} refused[MAX_NODES];
static s32 refused_count;
static s32 node_count, hash[HASH], heap[MAX_NODES * 8], heap_count;
static f32 origin[2], way[MAX_WAY][2];
static s32 way_count, way_at;

static struct {
    char words[96];
    int line;
} lines[MAX_LINES];
static int last_hp;
static int line_count, line_at, started;
static long long line_began, next_decision, stuck_since, aside_until, fight_until, tapped;
static s32 stuck_way, stuck_times;
static f32 stuck_at[2];
static long long used_since;
static int uses;
static int fighting; /* 1 with the weapon, 2 with the worn ring and herbs too */
static int line_stage, fights;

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

/* The game's kind 1 kills whoever falls onto it; one may stand and walk on it (all of stage 7's floor by the entrance). */
static int deadly(const DevFloor *floor, f32 feet) {
    return floor->kind == 2 || (floor->kind == 1 && floor->height > feet + 1.0f);
}

/* an edge within a few steps that one would not come back from */
static int edge_near(f32 x, f32 feet, f32 z) {
    for (int i = 0; i < 8; i++) {
        f32 far = i < 4 ? 80.0f : 170.0f;
        DevFloor floor = dev_gathered_floor(x + (i % 4 == 0 ? far : i % 4 == 1 ? -far : 0.0f), feet,
                                            z + (i % 4 == 2 ? far : i % 4 == 3 ? -far : 0.0f));

        if (floor.found && (deadly(&floor, feet) || floor.height > feet + 200.0f)) {
            return 1 + (i < 4);
        }
    }
    return 0;
}

/* somebody one can talk to stands there: the player goes round them */
static int person_at(f32 x, f32 feet, f32 z) {
    for (s32 i = 0; i < stage_control->active_slots; i++) {
        ModelInstance *model = &stage_actor_model_slots[i];

        if (active_actor_slots[i].active && model->info->interaction_script_id != 0 && !(model->flags & 7) &&
            (model->info->stage_layer & 1) == game_work_state.active_stage_layer && fabsf(model->pos[1] - feet) < 200.0f &&
            hypotf(model->pos[0] - x, model->pos[2] - z) < model->radius + player_render_work.radius + 10.0f) {
            return 1;
        }
    }
    return 0;
}

static void refuse(s32 x, s32 z, char why) {
    if (refused_count < MAX_NODES) {
        refused[refused_count].x = x;
        refused[refused_count].z = z;
        refused[refused_count++].why = why;
    }
}

/* on which storey `walk` wants to arrive, as the height of its floor (stages lie over each other); NAN any */
static f32 storey = NAN;

/* What the search saw, a letter for each 50 by 50, x to the right and z down: + the way, . reached, - on
   another storey than asked for, and why not:
   # wall, ' nothing there, ~ deadly floor, v too deep a drop */
static void draw_search(void) {
    s32 low[2] = {0, 0}, high[2] = {0, 0}, wide;
    char *map;

    for (s32 i = 0; i < node_count; i++) {
        low[0] = nodes[i].x < low[0] ? nodes[i].x : low[0];
        low[1] = nodes[i].z < low[1] ? nodes[i].z : low[1];
        high[0] = nodes[i].x > high[0] ? nodes[i].x : high[0];
        high[1] = nodes[i].z > high[1] ? nodes[i].z : high[1];
    }
    low[0]--, low[1]--, high[0]++, high[1]++;
    wide = high[0] - low[0] + 2;
    map = malloc((size_t)wide * (size_t)(high[1] - low[1] + 1));
    if (map == NULL) {
        return;
    }
    memset(map, ' ', (size_t)wide * (size_t)(high[1] - low[1] + 1));
    for (s32 i = 0; i < refused_count; i++) {
        map[(refused[i].z - low[1]) * wide + refused[i].x - low[0]] = refused[i].why;
    }
    for (s32 i = 0; i < node_count; i++) {
        if (nodes[i].closed) {
            map[(nodes[i].z - low[1]) * wide + nodes[i].x - low[0]] =
                !isnan(storey) && fabsf(nodes[i].feet - storey) > 100.0f ? '-' : '.';
        }
    }
    for (s32 i = 0; i < way_count; i++) {
        map[((s32)lroundf((way[i][1] - origin[1]) / STEP) - low[1]) * wide +
            (s32)lroundf((way[i][0] - origin[0]) / STEP) - low[0]] = '+';
    }
    port_log("route: what was seen, from x %.0f", origin[0] + (f32)low[0] * STEP);
    for (s32 z = low[1]; z <= high[1]; z++) {
        map[(z - low[1]) * wide + wide - 1] = 0;
        port_log("route: %6.0f %s", origin[1] + (f32)z * STEP, &map[(z - low[1]) * wide]);
    }
    free(map);
}

/* how far a node is from the end, more on another storey */
static f32 left_from(f32 x, f32 z, f32 at_x, f32 at_z, f32 feet) {
    f32 far = hypotf(x - at_x, z - at_z);

    return !isnan(storey) && fabsf(feet - storey) > 100.0f ? far + 400.0f : far;
}

/* A way from the player to x, z, or to the place reached that is nearest to it. Returns how far off it ends. */
static f32 find_way(f32 x, f32 z) {
    static const s32 side[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
    s32 best, n, count = 0;

    dev_floors_gather();
    memset(hash, 0, sizeof(hash));
    node_count = heap_count = refused_count = 0;
    origin[0] = game_camera.pos[0];
    origin[1] = game_camera.pos[2];
    best = n = node_for(0, 0, player_render_work.eye_height_offset);
    nodes[n].cost = 0.0f;
    nodes[n].left = left_from(x, z, origin[0], origin[1], nodes[n].feet);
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
        if (nodes[n].left < 75.0f) {
            break;
        }
        for (int i = 0; i < 8; i++) {
            s32 nx = nodes[n].x + side[i][0], nz = nodes[n].z + side[i][1], to;
            f32 wx = origin[0] + (f32)nx * STEP, wz = origin[1] + (f32)nz * STEP, cost;
            /* (by way of the middle: steps and slopes rise by more than the game's 80 in a whole one) */
            DevFloor floor = dev_gathered_floor(wx - (f32)side[i][0] * STEP * 0.5f, nodes[n].feet,
                                                wz - (f32)side[i][1] * STEP * 0.5f);
            int walls;

            if (floor.found) {
                floor = dev_gathered_floor(wx, floor.height, wz);
            }

            if (!floor.found || deadly(&floor, nodes[n].feet) || floor.height > nodes[n].feet + DROP) {
                refuse(nx, nz, !floor.found ? '\'' : deadly(&floor, nodes[n].feet) ? '~' : 'v');
                continue;
            }
            to = node_for(nx, nz, floor.height);
            if (to < 0 || nodes[to].closed) {
                continue;
            }
            /* (closer than the player can be: the grid misses the middle of a narrow way, and the game pushes to it) */
            walls = dev_gathered_walls(wx, floor.height, wz, player_render_work.radius * 0.7f);
            if (walls != 2 && dev_gathered_walls(wx - (f32)side[i][0] * STEP * 0.5f, floor.height,
                                                 wz - (f32)side[i][1] * STEP * 0.5f,
                                                 player_render_work.radius * 0.7f) == 2) {
                walls = 2; /* (a corner between the two) */
            }
            if (walls == 2 || (person_at(wx, floor.height, wz) && nodes[n].from >= 0)) {
                refuse(nx, nz, '#');
                continue;
            }
            cost = nodes[n].cost + (i < 4 ? STEP : STEP * 1.4142f)  + (walls == 1 ? 600.0f : 0.0f);
            if (floor.height > nodes[n].feet + 150.0f) {
                cost += 500.0f; /* (only where there is no other way) */
            }
            cost += STEP * 12.0f * (f32)edge_near(wx, floor.height, wz);
            if (dev_gathered_walls(wx, floor.height, wz, player_render_work.radius + 30.0f)) {
                cost += STEP * 2.0f;
            }
            if (cost < nodes[to].cost) {
                nodes[to].cost = cost;
                nodes[to].left = left_from(x, z, wx, wz, floor.height);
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
    port_log("route: line %d: from %.0f,%.0f, feet %.0f: a way of %d steps to %.0f,%.0f, %.0f off at feet %.0f (%d places looked at)",
             lines[line_at].line, origin[0], origin[1], player_render_work.eye_height_offset, way_count, x, z,
             nodes[best].left, nodes[best].feet, node_count);
    if (nodes[best].left > 200.0f) {
        draw_search();
    }
    return nodes[best].left;
}

/* ---- The pad ------------------------------------------------------------------------------------- */
static void press_at(const char *buttons, int later, int vblanks) {
    char spec[96];

    snprintf(spec, sizeof(spec), "%lld:%s:%d", (long long)port_vblank_count() + 2 + later, buttons, vblanks);
    if (!port_input_script_add(spec)) {
        PORT_FATAL("--route: a press was refused: %s", spec);
    }
    port_log("route: press %s at %.0f,%.0f feet %.0f", spec, game_camera.pos[0], game_camera.pos[2],
             player_render_work.eye_height_offset);
}

static void hold(const char *buttons, int vblanks) {
    press_at(buttons, 0, vblanks);
}

/* `controls modern` in the file: in play, the port's own actions and the mouse (as --act and --mouse), not the pad */
static int modern;

static void act(const char *action, int vblanks) {
    char spec[96];

    snprintf(spec, sizeof(spec), "%lld:%s:%d", (long long)port_vblank_count() + 2, action, vblanks);
    if (!port_play_script_add(spec)) {
        PORT_FATAL("--route: an action was refused: %s", spec);
    }
    port_log("route: act %s", spec);
}

/* a turn to the right and up, in radians, as a hand would do it: some of the way at a time */
static void mouse(f32 turn, f32 look) {
    const f32 most = 0.35f, pixels = 180.0f / PI / 0.15f; /* (docs/CONTROLS.md) */
    char spec[96];

    turn = turn > most ? most : turn < -most ? -most : turn;
    look = look > most ? most : look < -most ? -most : look;
    snprintf(spec, sizeof(spec), "%lld:%.2f,%.2f:%d", (long long)port_vblank_count() + 2, turn * pixels, -look * pixels,
             PERIOD);
    if (!port_play_script_mouse(spec)) {
        PORT_FATAL("--route: a motion was refused: %s", spec);
    }
    port_log("route: mouse %s", spec);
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
    /* where a step aside would be deadly the player turns first, and then goes */
    int edge = go && edge_near(game_camera.pos[0], player_render_work.eye_height_offset, game_camera.pos[2]);

    if (look) {
        pitch = Vec_AnglePitch(game_camera.pos, (f32 *)target) - game_camera.rot[0];
        if (fabsf(pitch) > 0.08f) {
            strcat(buttons, pitch > 0.0f ? "+l2" : "+r2");
        }
    }
    if (modern) {
        if (fabsf(off) > 0.02f || (look && fabsf(pitch) > 0.03f)) {
            mouse(off * 0.6f, look ? pitch * 0.6f : 0.0f);
        }
        if (go && fabsf(off) < (edge ? 0.15f : 0.6f)) {
            act("walk_forward", PERIOD);
        }
        return fabsf(off) < 0.12f && fabsf(pitch) < 0.12f;
    }
    if (fabsf(off) > (go ? 0.12f : 0.06f)) {
        strcat(buttons, off > 0.0f ? "+right" : "+left");
    }
    if (go && fabsf(off) < (edge ? 0.15f : 0.6f)) {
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
        if (modern && game_work_state.clock_pause_b == 0) {
            act(strcmp(button, "triangle") == 0 ? "attack" : strcmp(button, "square") == 0 ? "cast" : "interact", 6);
        } else {
            hold(button, 6);
        }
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
    int go;

    if (enemy == NULL) {
        return 0;
    }
    memcpy(aim, enemy->pos, sizeof(aim));
    aim[1] -= enemy->height * 0.5f;
    far = hypotf(aim[0] - game_camera.pos[0], aim[2] - game_camera.pos[2]) - enemy->radius;
    go = far > 130.0f;
    for (int i = 1; i <= 3 && far > 130.0f; i++) { /* not after it over an edge: it comes, or is left */
        f32 there = 50.0f * (f32)i / (far + enemy->radius);

        if (edge_near(game_camera.pos[0] + (aim[0] - game_camera.pos[0]) * there, player_render_work.eye_height_offset,
                      game_camera.pos[2] + (aim[2] - game_camera.pos[2]) * there) == 2) {
            if (far >= 200.0f && fighting < 2) {
                return 0;
            }
            go = 0;
        }
    }
    if (!go && edge_near(game_camera.pos[0], player_render_work.eye_height_offset, game_camera.pos[2]) == 2 &&
        far > 0.0f) {
        hold("down", PERIOD); /* (the edge is on its side: back from there) */
        return 1;
    }
    if (steer(aim, go, 1) && (fighting < 2 || !dev_story_cast()) && far < 200.0f) {
        tap("triangle");
        fights++;
    }
    way_count = 0; /* (looked for anew afterwards) */
    return 1;
}

/* ---- The file's lines ---------------------------------------------------------------------------- */
static int was_free; /* the player was free once since the line began: a scene that begins after that ends `meet` */

static void next_line(void) {
    line_at++;
    line_began = was_free = 0;
    stuck_times = uses = 0;
    fight_until = 0;
    way_count = 0;
    if (line_at < line_count) {
        port_log("route: vblank %lld: line %d: %s", (long long)port_vblank_count(), lines[line_at].line, lines[line_at].words);
    } else {
        port_log("route: done at vblank %lld, stage %d, hp %d", (long long)port_vblank_count(), current_stage_id,
                 game_work_state.cur_hp);
    }
}

/* straight on over an edge to x, z, deeper than `walk` would fall; 1 once the player stands below */
static int drop(f32 x, f32 z) {
    static f32 from;
    static int line = -1;
    f32 target[4] = {x, game_camera.pos[1], z, 1.0f};

    if (line != line_at) {
        line = line_at;
        from = player_render_work.eye_height_offset;
    }
    if (player_render_work.falling) {
        return 0;
    }
    if (player_render_work.eye_height_offset > from + 100.0f) {
        return 1;
    }
    steer(target, 1, 0);
    return 0;
}

/* one decision on the way to x, z; 1 when there */
static long long door_until;
static int no_doors;

static int door_in_front(void) {
    ModelInstance *model;

    Player_FindInteractionTarget();
    model = player_render_work.interaction_target;
    return model >= stage_prop_model_slots && model < stage_prop_model_slots + stage_control->prop_count &&
           model->info->interaction_script_id != 0;
}

static int walk(f32 x, f32 z, f32 near) {
    long long now = (long long)port_vblank_count();
    f32 target[4] = {x, game_camera.pos[1], z, 1.0f};
    f32 ahead;

    if (left_from(x, z, game_camera.pos[0], game_camera.pos[2], player_render_work.eye_height_offset) < near) {
        return 1;
    }
    if (way_count == 0) {
        find_way(x, z);
        stuck_since = now;
    }
    if (way_at != stuck_way) {
        stuck_way = way_at;
        stuck_since = now;
    } else if (now - stuck_since > 40 && now > door_until && !no_doors && door_in_front()) {
        tap("cross");
        door_until = now + 400; /* (once, and time for it to open) */
        stuck_since = now;
    } else if (now - stuck_since > 300) {
        port_log("route: stuck at %.0f,%.0f on the way to %.0f,%.0f (step %d of %d; walls there %d, half way %d; "
                 "enemy %d)",
                 game_camera.pos[0], game_camera.pos[2], way[way_at][0], way[way_at][1], way_at, way_count,
                 dev_gathered_walls(way[way_at][0], player_render_work.eye_height_offset, way[way_at][1],
                                    player_render_work.radius),
                 dev_gathered_walls((way[way_at][0] + game_camera.pos[0]) / 2, player_render_work.eye_height_offset,
                                    (way[way_at][1] + game_camera.pos[2]) / 2, player_render_work.radius),
                 enemy_near(350.0f) != NULL ? (int)(enemy_near(350.0f) - stage_actor_model_slots) : -1);
        if (hypotf(stuck_at[0] - game_camera.pos[0], stuck_at[1] - game_camera.pos[2]) > 400.0f) {
            stuck_times = 0; /* (it got on since) */
        }
        stuck_at[0] = game_camera.pos[0];
        stuck_at[1] = game_camera.pos[2];
        if (++stuck_times == 9) {
            PORT_FATAL("--route: line %d: no way on from %.0f,%.0f", lines[line_at].line, game_camera.pos[0],
                       game_camera.pos[2]);
        }
        tap("cross"); /* (a door) */
        aside_until = stuck_times > 1 ? now + 60 : 0; /* not a door: a corner, or something pushes back */
        fight_until = enemy_near(350.0f) != NULL ? now + 400 : 0; /* (it may stand in a narrow way) */
        stuck_since = now;
        way_count = 0;
        return 0;
    }
    if (now < aside_until) {
        static const char *const aside[] = {"down", "l1", "r1", "down+l1", "down+r1"};

        if (!edge_near(game_camera.pos[0], player_render_work.eye_height_offset, game_camera.pos[2])) {
            hold(aside[stuck_times % 5], PERIOD);
            way_count = now + PERIOD < aside_until ? way_count : 0;
            return 0;
        }
    }
    ahead = edge_near(game_camera.pos[0], player_render_work.eye_height_offset, game_camera.pos[2]) ? 45.0f : 90.0f;
    if (stuck_times & 1) {
        ahead = 30.0f; /* (round a corner step by step) */
    }
    while (way_at < way_count - 1 &&
           hypotf(way[way_at][0] - game_camera.pos[0], way[way_at][1] - game_camera.pos[2]) < ahead) {
        way_at++;
    }
    if (way_at < way_count - 1) {
        target[0] = way[way_at][0];
        target[2] = way[way_at][1];
    } else {
        /* The way ends here, at the place nearest to where it was to go. Not on over an edge: what is there may come. */
        f32 far = hypotf(x - game_camera.pos[0], z - game_camera.pos[2]) + 1.0f;

        for (f32 step = 50.0f; step <= 100.0f; step += 50.0f) {
            if (edge_near(game_camera.pos[0] + (x - game_camera.pos[0]) * step / far, player_render_work.eye_height_offset,
                          game_camera.pos[2] + (z - game_camera.pos[2]) * step / far) == 2) {
                way_count = 0; /* (looked for anew: a boss moves) */
                return 0;
            }
        }
    }
    steer(target, 1, 0);
    return 0;
}

/* for port/dev/story.c: 1 while the player fights somebody else, who stands in the way */
int dev_route_in_the_way(const ModelInstance *wanted) {
    return (long long)port_vblank_count() < fight_until && enemy_near(350.0f) != wanted && fight();
}

/* for port/dev/story.c */
int dev_route_steer(const float *target, int go, int look) {
    return steer(target, go, look);
}

void dev_route_back(void) {
    if (modern) {
        act("walk_back", PERIOD);
        return;
    }
    hold("down", PERIOD);
}

/* a step to the side, for a fight: 1 right, -1 left */
void dev_route_aside(int side) {
    if (modern) {
        act(side > 0 ? "strafe_right" : "strafe_left", PERIOD);
    } else {
        hold(side > 0 ? "r1" : "l1", PERIOD);
    }
}

int dev_route_go(float x, float z, float near) {
    return walk(x, z, near);
}

int dev_route_tap(const char *button) {
    long long last = tapped;

    tap(button);
    return tapped != last;
}

static long long free_since;
static f32 used_place[5]; /* heights of the player and the thing, its place and turn at the last press */
static int aimed_line = -1;
static long long aimed_since;

static ModelInstance *dropped(int thing) {
    for (size_t i = 0; i < sizeof(item_drops) / sizeof(item_drops[0]); i++) {
        if (item_drops[i].active && item_drops[i].model->info->item_id == thing) {
            return item_drops[i].model;
        }
    }
    return NULL;
}

/* (`item` is one the player has, used on it from the item page, which asks for it as here when it closes; 0 is a touch) */
static int use(const char *kind, int index, int item) {
    ModelInstance *model = strcmp(kind, "prop") == 0    ? &stage_prop_model_slots[index]
                           : strcmp(kind, "actor") == 0 ? &stage_actor_model_slots[index]
                                                        : &stage_item_model_slots[index];
    f32 aim[4];

    if (strcmp(kind, "drop") == 0) { /* what an enemy left, by the kind of thing: taken as an item is */
        kind = "item";
        model = dropped(index);
        if (model == NULL && uses == 0) {
            PORT_FATAL("--route: line %d: nobody dropped a thing %d", lines[line_at].line, index);
        }
        if (model == NULL) {
            return 1;
        }
    }
    Player_FindInteractionTarget(); /* (the frame does it later, and forgot the last frame's) */
    if (player_render_work.interaction_target == model &&
        (model->info->interaction_script_id != 0 || player_render_work.pickup_index != 0xFF)) {
        /* once more when nothing came of it: the player may have turned on */
        if ((long long)port_vblank_count() > used_since + 40) {
            used_since = (long long)port_vblank_count();
            used_place[0] = player_render_work.eye_height_offset;
            used_place[1] = model->pos[1];
            used_place[2] = model->pos[0];
            used_place[4] = model->pos[2];
            used_place[3] = model->rot[0] + model->rot[1] + model->rot[2];
            if (item == 0) {
                tap("cross");
                if (kind[0] == 'i') {
                    press_at("cross", 100, 6); /* it is shown in a loop of its own until cross, which asks nothing here */
                }
            } else if (item_icon_flags[item] <= 0) {
                PORT_FATAL("--route: line %d: the player has no item %d", lines[line_at].line, item);
            } else {
                item_use_request.item_id = item;
                item_use_request.pending = 1;
                uses = 3; /* (once: it may be used up) */
            }
            uses++;
        }
        /* (presses that follow are for the menu it opens, which keeps this from being asked again) */
        return uses > 3 || (uses > 0 && line_at + 1 < line_count && strncmp(lines[line_at + 1].words, "press", 5) == 0);
    }
    if (uses > 0) {
        if (kind[0] == 'i' || fabsf(player_render_work.eye_height_offset - used_place[0]) > 2.0f ||
            fabsf(model->pos[1] - used_place[1]) > 0.04f ||
            fabsf(model->pos[0] - used_place[2]) > 0.04f || fabsf(model->pos[2] - used_place[4]) > 0.04f ||
            fabsf(model->rot[0] + model->rot[1] + model->rot[2] - used_place[3]) > 0.01f) {
            return 1; /* (it or the floor under the player has moved: not after it off the edge) */
        }
        if ((long long)port_vblank_count() < used_since + 40) {
            return 0;
        } /* (else the player was pushed off it before the press came: once more) */
    }
    dev_model_middle(model, aim);
    if (kind[0] != 'p') {
        aim[1] -= model->height * 0.5f;
    }
    if (hypotf(aim[0] - game_camera.pos[0], aim[2] - game_camera.pos[2]) > model->radius + 160.0f) {
        /* (rather on the storey the player is on, or that of the thing) */
        storey = fabsf(model->pos[1] - player_render_work.eye_height_offset) < 250.0f
                     ? player_render_work.eye_height_offset
                 : kind[0] == 'i' ? model->pos[1]
                                  : NAN;
        no_doors = hypotf(aim[0] - game_camera.pos[0], aim[2] - game_camera.pos[2]) < model->radius + 700.0f;
        walk(aim[0], aim[2], 10.0f); /* (near it a press is for it, and may need the item) */
        storey = NAN;
        no_doors = 0;
    } else {
        /* and up and down it, 40 at a time, in case it has a hole there */
        if (aimed_line != line_at) {
            aimed_line = line_at;
            aimed_since = (long long)port_vblank_count();
        }
        aim[1] += (f32)((((long long)port_vblank_count() - aimed_since) / 60 + 2) % 5 - 2) * 40.0f;
        steer(aim, 0, 1);
    }
    return 0;
}

void dev_route_frame(void) {
    long long now = (long long)port_vblank_count();
    char word[32] = "", kind[32] = "";
    f32 a = 0.0f, b = 0.0f, c = 150.0f;
    int number = 0, done = 0, extra;
    const char *text;

    if (line_at >= line_count) {
        return;
    }
    if (!started) {
        started = 1;
        line_at = -1;
        next_line();
    }
    if (game_work_state.cur_hp < last_hp) {
        ModelInstance *enemy = enemy_near(1000.0f);

        port_log("route: vblank %lld: health %d to %d at %.0f,%.0f,%.0f; the nearest enemy is actor %d", now, last_hp,
                 game_work_state.cur_hp, game_camera.pos[0], game_camera.pos[1], game_camera.pos[2],
                 enemy != NULL ? (int)(enemy - stage_actor_model_slots) : -1);
    }
    if (dev_story_safe && game_work_state.cur_hp > 0) {
        game_work_state.cur_hp = game_work_state.max_hp;
    }
    last_hp = game_work_state.cur_hp;
    if (now < next_decision) {
        return;
    }
    next_decision = now + PERIOD;
    if (dev_story_died && game_work_state.cur_hp > 0) {
        dev_story_died = 0; /* (another game has begun) */
    }
    if (game_work_state.cur_hp <= 0 && game_work_state.clock_pause_b != 0 && !dev_story_died &&
        strncmp(lines[line_at].words, "die", 3) != 0) {
        PORT_FATAL("--route: line %d: the player is dead at %.0f,%.0f", lines[line_at].line, game_camera.pos[0],
                   game_camera.pos[2]);
    }
    if (fighting == 2 && game_work_state.clock_pause_b == 0) {
        dev_story_heal(); /* (also when no enemy is near: poison goes on) */
    }
    text = lines[line_at].words;
    if (line_began == 0) {
        line_began = now;
        line_stage = current_stage_id;
        dev_floors_gather();
    }
    sscanf(text, "%31s", word);
    if (strcmp(word, "stage") == 0) { /* until that stage is being played */
        done = sscanf(text, "%*s %d", &number) == 1 && current_stage_id == number && game_work_state.clock_pause_b == 0;
    } else if (strcmp(word, "controls") == 0) { /* modern: the port's actions and the mouse, or pad */
        done = sscanf(text, "%*s %31s", kind) == 1;
        modern = strcmp(kind, "modern") == 0;
        if (modern) {
            act("interact=0", 1); /* (from the first on, play goes by the port's controls) */
        }
    } else if (strcmp(word, "wait") == 0) {
        done = sscanf(text, "%*s %d", &number) == 1 && now - line_began >= number;
    } else if (strcmp(word, "press") == 0) {
        /* B[+B]@LATER... all at once, as a menu keeps this from being asked until it closes */
        char rest[96];

        snprintf(rest, sizeof(rest), "%s", text + 5);
        for (char *part = strtok(rest, " "); part != NULL; part = strtok(NULL, " ")) {
            int later = 0;

            if (sscanf(part, "%31[^@]@%d", kind, &later) >= 1) {
                press_at(kind, later, 6);
            }
        }
        done = 1;
    } else if (strcmp(word, "talk") == 0) { /* press on until the player is free again */
        if (game_work_state.clock_pause_b != 0) {
            tap("cross");
            free_since = now;
        } else if (free_since < line_began) {
            free_since = line_began;
        }
        done = now - free_since > 60;
    } else if ((extra = dev_story_word(word, text, line_began, now)) >= 0) {
        done = extra;
    } else if (strcmp(word, "fight") == 0) {
        fighting = sscanf(text, "%*s %31s", kind) != 1 ? 0 : strcmp(kind, "well") == 0 ? 2 : strcmp(kind, "on") == 0;
        done = 1;
    } else if (game_work_state.clock_pause_b != 0 || game_work_state.menu_request != 0 ||
               game_work_state.cam_anchor_flag_b != 0) {
        way_count = 0;
        if ((strcmp(word, "use") == 0 && uses > 0) || (strcmp(word, "meet") == 0 && was_free)) {
            next_line();
        }
        return; /* (the game has the player) */
    } else if ((was_free = 1) && current_stage_id != line_stage) {
        done = 1; /* the way led out of the stage */
    } else if ((fighting || now < fight_until) && fight()) {
        return;
    } else if (strcmp(word, "walk") == 0 || strcmp(word, "meet") == 0) { /* meet: or until the game takes the player */
        storey = NAN;
        done = sscanf(text, "%*s %f %f %f %f", &a, &b, &c, &storey) >= 2 && walk(a, b, c);
        storey = NAN;
    } else if (strcmp(word, "drop") == 0) {
        done = sscanf(text, "%*s %f %f", &a, &b) == 2 && drop(a, b);
    } else if (strcmp(word, "face") == 0) {
        f32 target[4] = {0.0f, game_camera.pos[1], 0.0f, 1.0f};

        done = sscanf(text, "%*s %f %f", &target[0], &target[2]) == 2 && steer(target, 0, 0);
    } else if (strcmp(word, "use") == 0) {
        extra = 0;
        done = sscanf(text, "%*s %31s %d item %d", kind, &number, &extra) >= 2 && extra >= 0 && extra < 128 &&
               use(kind, number, extra);
    } else {
        PORT_FATAL("--route: line %d not understood: %s", lines[line_at].line, text);
    }
    if (done) {
        next_line();
    }
}
