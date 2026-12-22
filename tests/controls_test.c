/* The controls' table (port/include/port/controls.h): settings.json's "controls" there and back, what is wrong in it
   left out, the presets, the port's own keys, and a slot that waits for its key. SDL's events are made here; no device
   and no window is used. */
#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "cJSON.h"
#include "port/controls.h"
#include "port/platform.h"
#include "port/play_controls.h"
#include "port/play_input.h"

static int failures;

/* (play_input.c and kernel.c are not here) */
int port_play_active(void) {
    return 0;
}

uint64_t port_vblank_count(void) {
    return 0;
}

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                \
        }                                                              \
    } while (0)

static PortControls from_text(const char *json) {
    PortControls controls = port_controls_defaults();
    cJSON *object = cJSON_Parse(json);

    CHECK(object != NULL);
    port_controls_from_json(object, &controls);
    cJSON_Delete(object);
    return controls;
}

static PortControls there_and_back(const PortControls *controls) {
    cJSON *object = port_controls_to_json(controls);
    char *text = cJSON_Print(object);
    PortControls back = from_text(text);

    cJSON_free(text);
    cJSON_Delete(object);
    return back;
}

static void names(void) {
    for (int action = 0; action < ACTION_COUNT; action++) {
        const char *id = port_controls_action_id(action);

        CHECK(id[0] != 0 && port_controls_action_from_id(id) == action);
        CHECK(port_controls_action_label(action)[0] != 0);
    }
    CHECK(port_controls_action_from_id("no such") == -1);
    for (int preset = 0; preset < PLAY_PRESET_COUNT; preset++) {
        PortControls controls = port_controls_defaults();

        CHECK(play_preset_from_id(play_preset_id(preset)) == preset);
        port_controls_apply_preset(&controls, preset);
        CHECK(port_controls_preset_of(&controls) == preset); /* (so no two are the same) */
        for (int action = 0; action < ACTION_COUNT; action++) {
            for (int slot = 0; slot < BINDING_SLOTS; slot++) {
                int binding = controls.bindings[action][slot], back;
                char text[64];

                port_controls_binding_text(binding, text, sizeof(text));
                CHECK(port_controls_binding_parse(text, &back) && back == binding);
                CHECK(binding == BINDING_NONE || (slot >= BINDING_PAD_SLOT) == (BINDING_KIND(binding) >= BINDING_PAD));
            }
        }
    }
}

static void json(void) {
    PortControls defaults = port_controls_defaults(), changed = defaults, back;
    cJSON *object;

    back = there_and_back(&defaults);
    CHECK(port_controls_same(&back, &defaults));
    object = port_controls_to_json(&defaults);
    CHECK(cJSON_GetArraySize(cJSON_GetObjectItem(object, "bindings")) == 0); /* only what differs */
    cJSON_Delete(object);

    port_controls_apply_preset(&changed, PLAY_PRESET_TYPE_C);
    changed.bindings[ACTION_ATTACK][1] = BINDING_KEY | SDL_SCANCODE_KP_0;
    changed.bindings[ACTION_CROSS][3] = BINDING_JOY | 17;
    changed.bindings[ACTION_FULLSCREEN][0] = BINDING_NONE;
    changed.trigger_press = 20;
    changed.stick_turn_speed = 150;
    changed.rumble = 0;
    changed.mouse_sensitivity = 2.5;
    changed.invert_y = 1;
    back = there_and_back(&changed);
    CHECK(port_controls_same(&back, &changed));
    CHECK(!port_controls_same(&back, &defaults));

    /* what is wrong is left out, the rest is taken */
    back = from_text("{\"trigger_press\": 500, \"stick_turn_speed\": \"fast\", \"mouse_sensitivity\": -1, \"rumble\": 3,"
                     " \"play_preset\": \"sideways\", \"invert_y\": true, \"bindings\": {\"no_such\": [\"key:A\"],"
                     " \"attack\": 5, \"cast\": [\"key:Nothing\", \"key:G\"], \"cross\": [\"key:H\"],"
                     " \"circle\": [\"none\", \"none\", \"none\", \"none\", \"key:A\"]}}");
    CHECK(back.trigger_press == defaults.trigger_press && back.stick_turn_speed == defaults.stick_turn_speed);
    CHECK(back.mouse_sensitivity == 1.0 && back.rumble == 1 && back.play_preset == PLAY_PRESET_DEFAULT);
    CHECK(back.invert_y == 1);
    CHECK(memcmp(back.bindings[ACTION_ATTACK], defaults.bindings[ACTION_ATTACK], sizeof(back.bindings[0])) == 0);
    CHECK(back.bindings[ACTION_CAST][0] == defaults.bindings[ACTION_CAST][0]);
    CHECK(back.bindings[ACTION_CAST][1] == (BINDING_KEY | SDL_SCANCODE_G));
    CHECK(back.bindings[ACTION_CROSS][0] == (BINDING_KEY | SDL_SCANCODE_H));
    CHECK(back.bindings[ACTION_CROSS][2] == BINDING_NONE); /* (fewer slots: the rest none) */
    back = from_text("[1, 2]");
    CHECK(port_controls_same(&back, &defaults));
}

/* The game's four layouts (its game_loop_c_set_render_masks): what each of these pad inputs does */
static void original_layouts(void) {
    enum { UP, DOWN, LEFT, RIGHT, L1, R1, L2, R2, INPUTS };
    static const int inputs[INPUTS] = {
        BINDING_PAD | SDL_GAMEPAD_BUTTON_DPAD_UP,       BINDING_PAD | SDL_GAMEPAD_BUTTON_DPAD_DOWN,
        BINDING_PAD | SDL_GAMEPAD_BUTTON_DPAD_LEFT,     BINDING_PAD | SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
        BINDING_PAD | SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, BINDING_PAD | SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,
        BINDING_TRIGGER | SDL_GAMEPAD_AXIS_LEFT_TRIGGER, BINDING_TRIGGER | SDL_GAMEPAD_AXIS_RIGHT_TRIGGER,
    };
    static const int does[4][INPUTS] = {
        {ACTION_WALK_FORWARD, ACTION_WALK_BACK, ACTION_TURN_LEFT, ACTION_TURN_RIGHT, ACTION_STRAFE_LEFT,
         ACTION_STRAFE_RIGHT, ACTION_LOOK_UP, ACTION_LOOK_DOWN},
        {ACTION_WALK_FORWARD, ACTION_WALK_BACK, ACTION_TURN_LEFT, ACTION_TURN_RIGHT, ACTION_LOOK_UP,
         ACTION_STRAFE_RIGHT, ACTION_LOOK_DOWN, ACTION_STRAFE_LEFT},
        {ACTION_WALK_FORWARD, ACTION_WALK_BACK, ACTION_STRAFE_LEFT, ACTION_STRAFE_RIGHT, ACTION_TURN_LEFT,
         ACTION_TURN_RIGHT, ACTION_LOOK_UP, ACTION_LOOK_DOWN},
        {ACTION_WALK_FORWARD, ACTION_WALK_BACK, ACTION_STRAFE_LEFT, ACTION_STRAFE_RIGHT, ACTION_LOOK_UP,
         ACTION_TURN_RIGHT, ACTION_LOOK_DOWN, ACTION_TURN_LEFT},
    };

    for (int type = 0; type < 4; type++) {
        PortControls controls = port_controls_defaults();

        port_controls_apply_preset(&controls, PLAY_PRESET_TYPE_A + type);
        for (int i = 0; i < INPUTS; i++) {
            for (int action = PORT_ACTION_PLAY_FIRST; action < ACTION_COUNT; action++) {
                int bound = controls.bindings[action][2] == inputs[i] || controls.bindings[action][3] == inputs[i];

                CHECK(bound == (action == does[type][i]));
            }
        }
    }
}

static float amount_of(int binding, const void *devices) {
    return binding == *(const int *)devices ? 0.75f : 0.0f;
}

static void amounts(void) {
    PortControls controls = port_controls_defaults();
    int held = BINDING_STICK | STICK_HALF_LEFT_UP;
    float out[PLAY_ACTION_COUNT];

    play_action_amounts(&controls, amount_of, &held, out);
    for (int i = 0; i < PLAY_ACTION_COUNT; i++) {
        CHECK(out[i] == (i + PORT_ACTION_PLAY_FIRST == ACTION_WALK_FORWARD ? 0.75f : 0.0f));
    }
    CHECK(play_stick_amount(0, 1) == 0.0f && play_stick_amount(PLAY_STICK_DEAD_ZONE, 1) == 0.0f);
    CHECK(play_stick_amount(32767, 1) == 1.0f && play_stick_amount(-32768, 0) == 1.0f);
    CHECK(play_stick_amount(32767, 0) == 0.0f && play_stick_amount(-32768, 1) == 0.0f);
    CHECK(fabsf(play_stick_amount((32767 + PLAY_STICK_DEAD_ZONE) / 2, 1) - 0.5f) < 0.001f);
}

static SDL_Event key(SDL_Scancode code, int repeat) {
    SDL_Event event;

    SDL_zero(event);
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.scancode = code;
    event.key.repeat = repeat != 0;
    return event;
}

static SDL_Event axis(SDL_GamepadAxis which, int value) {
    SDL_Event event;

    SDL_zero(event);
    event.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
    event.gaxis.axis = (Uint8)which;
    event.gaxis.value = (Sint16)value;
    return event;
}

static void host_actions(void) {
    static const struct {
        SDL_Scancode code;
        int action;
    } keys[] = {
        {SDL_SCANCODE_F1, ACTION_PLAYER_MENU}, {SDL_SCANCODE_F2, ACTION_GAME_SAVE},  {SDL_SCANCODE_F4, ACTION_GAME_LOAD},
        {SDL_SCANCODE_F3, ACTION_SHOW_FPS},
        {SDL_SCANCODE_F5, ACTION_STATE_SAVE},  {SDL_SCANCODE_F7, ACTION_STATE_LOAD}, {SDL_SCANCODE_F11, ACTION_FULLSCREEN},
        {SDL_SCANCODE_W, -1}, /* (a play action's: not the port's) */
    };

    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
        SDL_Event down = key(keys[i].code, 0), again = key(keys[i].code, 1);

        CHECK(port_controls_host_action(&down) == keys[i].action);
        CHECK(port_controls_host_action(&again) == -1);
    }
}

static void listening(void) {
    SDL_Event event = key(SDL_SCANCODE_J, 0);
    int action, slot;

    CHECK(!port_controls_event(&event)); /* nobody waits */
    port_controls_listen(ACTION_ATTACK, 1);
    CHECK(port_controls_listening(&action, &slot) && action == ACTION_ATTACK && slot == 1);
    CHECK(port_controls_event(&event));
    CHECK(!port_controls_listening(NULL, NULL));
    CHECK(port_controls()->bindings[ACTION_ATTACK][1] == (BINDING_KEY | SDL_SCANCODE_J));

    /* a controller's slot takes no key, but a trigger or a stick pushed far enough */
    port_controls_listen(ACTION_CAST, 2);
    CHECK(port_controls_event(&event) && port_controls_listening(NULL, NULL));
    event = axis(SDL_GAMEPAD_AXIS_RIGHTX, 9000);
    CHECK(port_controls_event(&event) && port_controls_listening(NULL, NULL));
    event = axis(SDL_GAMEPAD_AXIS_RIGHTX, -30000);
    CHECK(port_controls_event(&event) && !port_controls_listening(NULL, NULL));
    CHECK(port_controls()->bindings[ACTION_CAST][2] == (BINDING_STICK | STICK_HALF_RIGHT_LEFT));

    /* F1 leaves the slot, Delete empties it */
    port_controls_listen(ACTION_CAST, 0);
    event = key(SDL_SCANCODE_F1, 0);
    CHECK(port_controls_event(&event) && !port_controls_listening(NULL, NULL));
    CHECK(port_controls()->bindings[ACTION_CAST][0] == (BINDING_MOUSE | 3));
    port_controls_listen(ACTION_CAST, 0);
    event = key(SDL_SCANCODE_DELETE, 0);
    CHECK(port_controls_event(&event));
    CHECK(port_controls()->bindings[ACTION_CAST][0] == BINDING_NONE);

    port_controls_set_binding(ACTION_COUNT, 0, 1); /* (out of the table: nothing) */
    port_controls_set_binding(ACTION_CAST, BINDING_SLOTS, 1);
}

int main(void) {
    names();
    json();
    original_layouts();
    amounts();
    host_actions();
    listening();
    if (failures == 0) {
        printf("controls: ok\n");
    }
    return failures != 0;
}
