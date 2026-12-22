/* The play actions for the game (port/include/port/play_input.h). After Citadel's play_input.c and mouse_look.c
   (github.com/verdite-project/citadel, MIT). */
#include "port/play_input.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "port/input.h"
#include "port/mouse_hand.h"
#include "port/pacing.h"
#include "port/platform.h"
#include "port/play_controls.h"
#include "port/savestate.h"

#define OUT_OF_PLAY_VBLANKS 15 /* no pass of the game's loop for this long: it is loading, or in a menu's own loop */
#define MOST_VBLANKS 8         /* turning kept for the game's next pass: a pause of the host is no turn */
#define MOST_PIXELS 4096.0     /* motion between two passes held to this (a jump of the cursor) */
#define RADIANS_PER_PIXEL (0.15 * 3.14159265358979323846 / 180.0) /* at a sensitivity of 1, as Holyland's */

#define AMOUNT(action) amounts[(action) - PORT_ACTION_PLAY_FIRST]
#define BIT(action) (1u << ((action) - PORT_ACTION_PLAY_FIRST))

static float amounts[PLAY_ACTION_COUNT]; /* at the last vblank */
static double turned, looked;            /* by the sticks and keys, since the last pass: radians */
static int turn_vblanks;
static double mouse_x, mouse_y;          /* pixels since the last pass */
static unsigned down;                    /* the actions held as buttons (BIT) */
static unsigned tapped;                  /* gone down since the last pass */
static unsigned blocked;                 /* held since before play began: not play's until let go */
static unsigned before;                  /* held on the pass before, for what is pressed */
static int in_play;
static long long vblank_now, passed_at;
static PortPlayMove current;

/* ---- A script's actions (developers) --------------------------------------------------------------------------- */
#define MAX_ACTS 16384
#define MOUSE_READINGS 16 /* a step's motion of a scripted mouse in so many parts */

typedef struct {
    long long from, hold;
    int action;        /* -1: the mouse */
    double amount, dy; /* the mouse: pixels a vblank */
} Act;
static Act acts[MAX_ACTS];
static int act_count;

/* ":HOLD" at the end of a text, `hold` vblanks without; 0 when it is something else */
static int read_hold(const char *text, long long *hold) {
    char *end;

    if (*text == '\0') {
        return 1;
    }
    if (*text != ':' || text[1] < '1' || text[1] > '9') {
        return 0;
    }
    *hold = strtoll(text + 1, &end, 10);
    return *end == '\0';
}

static int read_from(const char **text, long long *from) {
    char *end;

    if (**text < '0' || **text > '9') {
        return 0;
    }
    *from = strtoll(*text, &end, 10);
    *text = end + 1;
    return *end == ':';
}

int port_play_script_add(const char *text) {
    Act act = {0, 6, 0, 1.0, 0.0};
    char name[40];
    size_t length;
    char *end;

    if (act_count >= MAX_ACTS || !read_from(&text, &act.from)) {
        return 0;
    }
    length = strcspn(text, "=:");
    if (length >= sizeof(name)) {
        return 0;
    }
    memcpy(name, text, length);
    name[length] = '\0';
    act.action = port_controls_action_from_id(name);
    if (act.action < PORT_ACTION_PLAY_FIRST) {
        return 0;
    }
    text += length;
    if (*text == '=') {
        act.amount = strtod(text + 1, &end);
        if (end == text + 1 || !(act.amount >= 0.0 && act.amount <= 1.0)) {
            return 0;
        }
        text = end;
    }
    if (!read_hold(text, &act.hold)) {
        return 0;
    }
    acts[act_count++] = act;
    return 1;
}

int port_play_script_mouse(const char *text) {
    Act act = {0, 1, -1, 0.0, 0.0};
    char *end;

    if (act_count >= MAX_ACTS || !read_from(&text, &act.from)) {
        return 0;
    }
    act.amount = strtod(text, &end);
    if (end == text || *end != ',') {
        return 0;
    }
    text = end + 1;
    act.dy = strtod(text, &end);
    if (end == text || !read_hold(end, &act.hold) || !isfinite(act.amount) || !isfinite(act.dy)) {
        return 0;
    }
    act.amount /= (double)act.hold;
    act.dy /= (double)act.hold;
    acts[act_count++] = act;
    return 1;
}

static int acts_at(const Act *act, long long vblank) {
    return vblank >= act->from && vblank - act->from < act->hold;
}

/* The mouse's motion of the step that ends at `vblank`, its next part of MOUSE_READINGS */
static int mouse_parts_given;

static int add_mouse_part(long long vblank, double at) {
    int moves = 0;

    for (int i = 0; i < act_count; i++) {
        if (acts[i].action < 0 && acts_at(&acts[i], vblank)) {
            port_play_mouse_motion(at, (float)acts[i].amount / MOUSE_READINGS, (float)acts[i].dy / MOUSE_READINGS);
            moves = 1;
        }
    }
    mouse_parts_given++;
    return moves;
}

/* While the vblank due at `until` is waited for: a scripted mouse moves as time goes by, as a hand does */
int port_play_script_moves(double until) {
    double now = port_wall_seconds();
    int moves = 0;

    for (int i = 0; i < act_count && !moves; i++) {
        moves = acts[i].action < 0 && acts_at(&acts[i], vblank_now + 1);
    }
    while (moves && mouse_parts_given < MOUSE_READINGS - 1) {
        double at = until - PORT_STEP_SECONDS * (MOUSE_READINGS - 1 - mouse_parts_given) / MOUSE_READINGS;

        if (at > now) {
            break;
        }
        (void)add_mouse_part(vblank_now + 1, at);
    }
    return moves;
}

static void add_script(long long vblank) {
    double now = port_step_due();

    /* (what is left of the step's; all of it with --fast) */
    while (mouse_parts_given < MOUSE_READINGS &&
           add_mouse_part(vblank, now - PORT_STEP_SECONDS * (MOUSE_READINGS - 1 - mouse_parts_given) / MOUSE_READINGS)) {
    }
    mouse_parts_given = 0;
    for (int i = 0; i < act_count; i++) {
        const Act *act = &acts[i];

        if (act->action >= 0 && acts_at(act, vblank) && AMOUNT(act->action) < (float)act->amount) {
            AMOUNT(act->action) = (float)act->amount;
        }
    }
}

/* ---- The devices, each vblank ---------------------------------------------------------------------------------- */
/* Whether play is the port's: not in a run whose script presses the pad's buttons alone */
static int ours(void) {
    return act_count > 0 || !port_input_scripted();
}

/* the actions whose keys and buttons are down, a bit each */
static unsigned held(void) {
    unsigned actions = 0;

    for (int i = 0; i < PLAY_ACTION_COUNT; i++) {
        if (amounts[i] >= PLAY_HELD_AMOUNT) {
            actions |= 1u << i;
        }
    }
    return actions;
}

void port_play_capture(long long vblank) {
    unsigned now;
    int in_menu;

    vblank_now = vblank;
    if (!ours()) {
        return;
    }
    in_menu = !port_input_host_play(amounts);
    if (in_menu) {
        blocked = held(); /* (the button that closes the player's menu is not play's until it is let go) */
        memset(amounts, 0, sizeof(amounts));
    }
    add_script(vblank);
    if (in_play && vblank - passed_at > OUT_OF_PLAY_VBLANKS) {
        in_play = 0;
        port_play_mouse_released();
    }
    now = held();
    if (!in_menu) {
        blocked &= now;
    }
    now &= ~blocked;
    tapped |= now & ~down;
    down = now;
    if (turn_vblanks < MOST_VBLANKS) {
        turn_vblanks++;
        turned += (AMOUNT(ACTION_TURN_RIGHT) - AMOUNT(ACTION_TURN_LEFT)) * PLAY_TURN_SPEED / PORT_STEPS_PER_SECOND;
        looked += (AMOUNT(ACTION_LOOK_UP) - AMOUNT(ACTION_LOOK_DOWN)) * PLAY_LOOK_SPEED / PORT_STEPS_PER_SECOND;
    }
}

int port_play_active(void) {
    return in_play && ours();
}

void port_play_mouse_motion(double at, float dx, float dy) {
    const PortControls *controls = port_controls();
    float turn = 0.0f, look = 0.0f;

    if (!isfinite(dx) || !isfinite(dy)) {
        return;
    }
    mouse_x += dx;
    mouse_y += dy;
    if (controls->mouse_look) {
        play_mouse_turn(dx, dy, controls->mouse_sensitivity, controls->invert_y, &turn, &look);
    }
    port_hand_read(at, turn, look);
}

void port_play_mouse_released(void) {
    mouse_x = mouse_y = 0.0;
    port_hand_dropped();
}

static double held_to(double value, double most) {
    return value < -most ? -most : value > most ? most : value;
}

void play_mouse_turn(double dx, double dy, double sensitivity, int invert_y, float *turn, float *look) {
    *turn = (float)(held_to(dx, MOST_PIXELS) * sensitivity * RADIANS_PER_PIXEL);
    /* (the mouse moved up is negative) */
    *look = (float)(held_to(dy, MOST_PIXELS) * sensitivity * RADIANS_PER_PIXEL * (invert_y ? 1.0 : -1.0));
}

/* ---- The game's pass ------------------------------------------------------------------------------------------- */
/* The actions that the game has a button for, as the first of its layouts: what reads the pad's bits itself (the
   player's attack, cast and use, a script that waits for a button) finds them */
static const struct {
    int action;
    unsigned button;
} game_buttons[] = {
    {ACTION_WALK_FORWARD, PAD_UP},   {ACTION_WALK_BACK, PAD_DOWN},  {ACTION_STRAFE_LEFT, PAD_L1},
    {ACTION_STRAFE_RIGHT, PAD_R1},   {ACTION_TURN_LEFT, PAD_LEFT},  {ACTION_TURN_RIGHT, PAD_RIGHT},
    {ACTION_LOOK_UP, PAD_L2},        {ACTION_LOOK_DOWN, PAD_R2},    {ACTION_INTERACT, PAD_CROSS},
    {ACTION_ATTACK, PAD_TRIANGLE},   {ACTION_CAST, PAD_SQUARE},     {ACTION_USE_ITEM, PAD_SELECT},
    {ACTION_GAME_MENU, PAD_START},
};

/* What came together since the last pass is taken, or not wanted */
static void forget(void) {
    turned = looked = 0.0;
    turn_vblanks = 0;
    tapped = 0;
    port_play_mouse_released();
}

void port_play_view_turned(void) {
    port_hand_turned_view();
}

int port_play_frame(int playing, unsigned *buttons) {
    const PortControls *controls = port_controls();
    const unsigned looks = BIT(ACTION_LOOK_UP) | BIT(ACTION_LOOK_DOWN);
    unsigned held, pressed;
    float length;
    int was = in_play;

    memset(&current, 0, sizeof(current));
    current.ring_choice = -1;
    if (!ours()) {
        return 0;
    }
    passed_at = vblank_now;
    in_play = playing;
    if (!playing) {
        forget();
        if (was) {
            port_input_hold_over(); /* (the key that opened the menu may be one that closes it) */
            *buttons = 0;
        }
        return was;
    }
    if (!was) {
        blocked |= down;
        down = before = 0;
        forget();
    }
    held = down | tapped;
    pressed = held & ~before;
    before = down;

    current.side = AMOUNT(ACTION_STRAFE_RIGHT) - AMOUNT(ACTION_STRAFE_LEFT);
    current.forward = AMOUNT(ACTION_WALK_FORWARD) - AMOUNT(ACTION_WALK_BACK);
    length = sqrtf(current.side * current.side + current.forward * current.forward);
    if (length > 1.0f) {
        current.side /= length;
        current.forward /= length;
    }
    current.turn = (float)turned;
    current.look = (float)looked;
    if (controls->mouse_look) {
        play_mouse_turn(mouse_x, mouse_y, controls->mouse_sensitivity, controls->invert_y, &current.mouse_turn,
                        &current.mouse_look);
    }
    current.walk_slowly = (held & BIT(ACTION_WALK_SLOWLY)) != 0;
    /* (or both looks at once, as in the game's own layouts) */
    current.level_view = (pressed & BIT(ACTION_LEVEL_VIEW)) != 0 ||
                         ((held & looks) == looks && (pressed & looks) != 0);
    current.ring_step = ((pressed & BIT(ACTION_NEXT_RING)) != 0) - ((pressed & BIT(ACTION_PREVIOUS_RING)) != 0);
    for (int ring = 0; ring < 5; ring++) {
        if (pressed & BIT(ACTION_RING_1 + ring)) {
            current.ring_choice = ring;
        }
    }
    *buttons = 0;
    for (size_t i = 0; i < sizeof(game_buttons) / sizeof(game_buttons[0]); i++) {
        if (held & BIT(game_buttons[i].action)) {
            *buttons |= game_buttons[i].button;
        }
    }
    port_hand_taken();
    forget();
    return 1;
}

int port_play_move(PortPlayMove *move) {
    *move = current;
    return ours();
}

/* (the vblanks go back with a load, so the time of the last pass has to as well) */
void port_play_state(PortStateIo *io) {
    const unsigned held_now = down | blocked;

    PORT_STATE(io, amounts);
    PORT_STATE(io, turned);
    PORT_STATE(io, looked);
    PORT_STATE(io, turn_vblanks);
    PORT_STATE(io, mouse_x);
    PORT_STATE(io, mouse_y);
    PORT_STATE(io, down);
    PORT_STATE(io, tapped);
    PORT_STATE(io, blocked);
    PORT_STATE(io, before);
    PORT_STATE(io, in_play);
    PORT_STATE(io, vblank_now);
    PORT_STATE(io, passed_at);
    PORT_STATE(io, current);
    if (io->loading) {
        blocked |= held_now & ~down; /* (the button that chose Load State in the player's menu is not play's) */
    }
}
