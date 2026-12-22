/* The play actions between the devices and the game (port/platform/play_input.c), with made-up devices: turning goes by
   time and the mouse by distance however often the game's loop comes round, a tap between two passes counts, and what
   is held as play begins or ends stays where it was pressed. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "port/controls.h"
#include "port/input.h"
#include "port/platform.h"
#include "port/play_input.h"

/* (kernel.c is not here) */
double port_step_due(void) {
    return port_wall_seconds();
}

static float amounts[PLAY_ACTION_COUNT];
static int menu_has_input, scripted, held_over;
static PortControls controls;

int port_input_host_play(float *out) {
    memcpy(out, amounts, sizeof(amounts));
    return !menu_has_input;
}

void port_input_hold_over(void) {
    held_over++;
}

int port_input_scripted(void) {
    return scripted;
}

const PortControls *port_controls(void) {
    return &controls;
}

int port_controls_action_from_id(const char *id) {
    return strcmp(id, "attack") == 0 ? ACTION_ATTACK : strcmp(id, "cross") == 0 ? ACTION_CROSS : -1;
}

static int failures;
#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                \
        }                                                              \
    } while (0)

static long long vblank = 1000;
static unsigned buttons;
static PortPlayMove move;

static void set(int action, float amount) {
    amounts[action - PORT_ACTION_PLAY_FIRST] = amount;
}

static void vblanks(int count) {
    while (count-- > 0) {
        port_play_capture(++vblank);
    }
}

static int pass(int playing) {
    int ours = port_play_frame(playing, &buttons);

    port_play_move(&move);
    return ours;
}

/* a second of play with `each` vblanks to a pass: how far the view turned */
static void second_of_turning(int each, double *turned, double *by_mouse) {
    *turned = *by_mouse = 0.0;
    for (int v = 0; v < 60; v += each) {
        for (int i = 0; i < each; i++) {
            port_play_mouse_motion(port_wall_seconds(), 1.5f, 0.0f);
            vblanks(1);
        }
        pass(1);
        *turned += move.turn;
        *by_mouse += move.mouse_turn;
    }
}

/* The player's menu has the devices, and closes by a button that is still held: not play's until it is let go */
static void menu_closes(void) {
    vblanks(1);
    pass(1);
    menu_has_input = 1;
    set(ACTION_ATTACK, 1.0f);
    set(ACTION_WALK_FORWARD, 1.0f);
    vblanks(3);
    pass(1);
    CHECK(buttons == 0 && move.forward == 0.0f);
    menu_has_input = 0;
    for (int i = 0; i < 4; i++) {
        vblanks(1);
        pass(1);
        CHECK((buttons & PAD_TRIANGLE) == 0 && move.forward == 1.0f); /* (walking may go on) */
    }
    set(ACTION_ATTACK, 0.0f);
    set(ACTION_WALK_FORWARD, 0.0f);
    vblanks(1);
    pass(1);
    set(ACTION_ATTACK, 1.0f);
    vblanks(1);
    pass(1);
    CHECK((buttons & PAD_TRIANGLE) != 0);
    set(ACTION_ATTACK, 0.0f);
    vblanks(1);
    pass(1);
}

int main(void) {
    double turned[4], by_mouse[4];
    static const int each[4] = {1, 2, 3, 5};

    controls.mouse_look = 1;
    controls.mouse_sensitivity = 1.0;
    vblanks(1);
    CHECK(pass(1) == 1 && buttons == 0);

    set(ACTION_TURN_RIGHT, 1.0f);
    for (int i = 0; i < 4; i++) {
        second_of_turning(each[i], &turned[i], &by_mouse[i]);
        CHECK(fabs(turned[i] - 60 * 0.026) < 1e-4);
        CHECK(fabs(by_mouse[i] - 90 * 0.15 * 3.14159265358979 / 180.0) < 1e-4);
    }
    /* the host stood still a while: no leap */
    vblanks(12);
    pass(1);
    CHECK(move.turn < 9 * 0.026f);
    set(ACTION_TURN_RIGHT, 0.0f);

    /* a tap that is over before the game's next pass, once */
    vblanks(1);
    pass(1);
    set(ACTION_ATTACK, 1.0f);
    set(ACTION_RING_3, 1.0f);
    vblanks(1);
    set(ACTION_ATTACK, 0.0f);
    set(ACTION_RING_3, 0.0f);
    vblanks(1);
    pass(1);
    CHECK(buttons == PAD_TRIANGLE && move.ring_choice == 2);
    vblanks(1);
    pass(1);
    CHECK(buttons == 0 && move.ring_choice == -1);

    /* both looks at once level the view, as in the original layouts */
    set(ACTION_LOOK_UP, 1.0f);
    vblanks(1);
    pass(1);
    CHECK(!move.level_view && move.look > 0.0f);
    set(ACTION_LOOK_DOWN, 1.0f);
    vblanks(1);
    pass(1);
    CHECK(move.level_view && move.look == 0.0f);
    vblanks(1);
    pass(1);
    CHECK(!move.level_view);
    set(ACTION_LOOK_UP, 0.0f);
    set(ACTION_LOOK_DOWN, 0.0f);

    /* a stage loads for a second while the player holds walk and attack: walking goes on, the attack waits */
    set(ACTION_WALK_FORWARD, 1.0f);
    vblanks(1);
    pass(1);
    CHECK(port_play_active());
    vblanks(60);
    CHECK(!port_play_active());
    set(ACTION_ATTACK, 1.0f);
    vblanks(1);
    CHECK(pass(1) == 1);
    CHECK(move.forward == 1.0f && (buttons & PAD_TRIANGLE) == 0);
    vblanks(1);
    pass(1);
    CHECK((buttons & PAD_TRIANGLE) == 0);
    set(ACTION_ATTACK, 0.0f);
    vblanks(1);
    set(ACTION_ATTACK, 1.0f);
    vblanks(1);
    pass(1);
    CHECK((buttons & PAD_TRIANGLE) != 0);

    /* out of play: one pass without buttons, then the pad's */
    CHECK(pass(0) == 1 && buttons == 0 && held_over == 1 && move.forward == 0.0f);
    CHECK(pass(0) == 0 && held_over == 1);

    /* a script that presses the pad's buttons alone plays as on the PS2 */
    scripted = 1;
    CHECK(pass(1) == 0 && !port_play_move(&move));

    CHECK(!port_play_script_add("attack") && !port_play_script_add("1:cross") && !port_play_script_add("1:attack=2") &&
          !port_play_script_add("1:attack:0") && !port_play_script_add("1:attack=0.5:x") &&
          !port_play_script_mouse("1:5") && !port_play_script_mouse("1:5,x"));
    memset(amounts, 0, sizeof(amounts));
    CHECK(port_play_script_add("5000:attack=0.75:2") && port_play_script_mouse("5000:-30,0:3"));
    vblank = 4998;
    vblanks(1);
    CHECK(pass(1) == 1 && buttons == 0);
    vblanks(3);
    pass(1);
    CHECK(buttons == PAD_TRIANGLE && fabs(move.mouse_turn + 30 * 0.15 * 3.14159265358979 / 180.0) < 1e-4);

    menu_closes();
    if (failures == 0) {
        printf("play_input: ok\n");
    }
    return failures != 0;
}
