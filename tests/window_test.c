/* The window (port/platform/window_sdl.c) on SDL's dummy video driver, which shows nothing: it opens, takes pictures of
   any size, gives the port's menu its events and actions, and closes. Then the devices, from there to what the game's
   player code gets (port/platform/play_input.c): keys, the mouse, and a gamepad that SDL makes up. The events are put
   in SDL's queue; no device and no key of the machine is used, and SDL's drivers for real controllers are off. */
#include <SDL3/SDL.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/controls.h"
#include "port/host.h"
#include "port/input.h"
#include "port/menu_mouse.h"
#include "port/platform.h"
#include "port/play_input.h"
#include "port/settings.h"
#include "port/window.h"
#include "port/window_size.h"
#include "cJSON.h"

/* (kernel.c is not here) */
double port_step_due(void) {
    return port_wall_seconds();
}

/* the program's, which the window calls */
void port_log(const char *format, ...) {
    va_list args;

    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputc('\n', stderr);
}

void port_fatal(const char *file, int line, const char *format, ...) {
    (void)format;
    fprintf(stderr, "%s:%d: a fatal error\n", file, line);
    exit(1);
}

void port_gs_shutdown(void) {
}

/* settings.json's object "window" */
static cJSON *kept;

const cJSON *port_settings_object(const char *name) {
    (void)name;
    return kept;
}

void port_settings_set_object(const char *name, cJSON *object) {
    (void)name;
    cJSON_Delete(kept);
    kept = object;
}

static int failures;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                \
        }                                                              \
    } while (0)

static int open_now, take_events, events, draws, last_action = -1;

static int is_open(void) {
    return open_now;
}

static int event_for_menu(const void *sdl_event) {
    const SDL_Event *event = sdl_event;

    if (event->type != SDL_EVENT_KEY_DOWN) {
        return 0;
    }
    events++;
    return take_events;
}

static void action_for_menu(int action) {
    last_action = action;
}

/* where the game's picture, all white, is in the window */
static int look_at_picture;
static SDL_Rect lit;

static int is_lit(SDL_Surface *seen, int x, int y) {
    Uint8 r, g, b, a;

    CHECK(SDL_ReadSurfacePixel(seen, x, y, &r, &g, &b, &a));
    CHECK((r == 255 && g == 255 && b == 255) || (r == 0 && g == 0 && b == 0));
    return r == 255;
}

static void measure(SDL_Surface *seen) {
    int left = 0, right = seen->w, top = 0, bottom = seen->h;

    while (left < right && !is_lit(seen, left, seen->h / 2)) {
        left++;
    }
    while (right > left && !is_lit(seen, right - 1, seen->h / 2)) {
        right--;
    }
    while (top < bottom && !is_lit(seen, seen->w / 2, top)) {
        top++;
    }
    while (bottom > top && !is_lit(seen, seen->w / 2, bottom - 1)) {
        bottom--;
    }
    lit = (SDL_Rect){left, top, right - left, bottom - top};
}

static void draw_menu(void *sdl_renderer) {
    int width = 0, height = 0;

    CHECK(SDL_GetCurrentRenderOutputSize(sdl_renderer, &width, &height) && width > 0 && height > 0);
    draws++;
    if (look_at_picture) {
        SDL_Surface *seen = SDL_RenderReadPixels(sdl_renderer, NULL);

        CHECK(seen != NULL && seen->w == width && seen->h == height);
        if (seen != NULL) {
            measure(seen);
            SDL_DestroySurface(seen);
        }
    }
}

static void press(SDL_Scancode code) {
    SDL_Event event;

    SDL_zero(event);
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.scancode = code;
    event.key.down = true;
    CHECK(SDL_PushEvent(&event));
}

/* ---- Play: what the devices give the game ------------------------------------------------------------------------ */
static PortGsFrame picture;
static long long vblank;
static unsigned buttons;
static PortPlayMove move;

/* one vblank and one pass of the game's loop, in play or in one of its menus */
static int step(int playing) {
    int ours;

    port_window_present(&picture);
    vblank++;
    port_input_state(vblank);
    port_play_capture(vblank);
    buttons = 0xDEAD;
    ours = port_play_frame(playing, &buttons);
    CHECK(port_play_move(&move));
    return ours;
}

static void key(SDL_Scancode code, bool down) {
    SDL_Event event;

    SDL_zero(event);
    event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    event.key.scancode = code;
    event.key.down = down;
    CHECK(SDL_PushEvent(&event));
    /* (an event put in the queue does not change what SDL says is held: the array it hands out is the real one) */
    ((bool *)SDL_GetKeyboardState(NULL))[code] = down;
}

static void mouse(float dx, float dy) {
    SDL_Event event;

    SDL_zero(event);
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.xrel = dx;
    event.motion.yrel = dy;
    CHECK(SDL_PushEvent(&event));
}

uint64_t port_vblank_count(void) {
    return (uint64_t)vblank;
}

/* ---- The mouse in the game's menus (port/include/port/menu_mouse.h) ---- */
static void mouse_at(double x, double y, Uint8 pressed) {
    SDL_Event event;

    SDL_zero(event);
    event.type = pressed ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_MOTION;
    if (pressed) {
        event.button.button = pressed;
        event.button.down = true;
        event.button.x = (float)x;
        event.button.y = (float)y;
    } else {
        event.motion.x = (float)x;
        event.motion.y = (float)y;
    }
    CHECK(SDL_PushEvent(&event));
}

static unsigned menu_of_two(int cursor) {
    vblank++;
    port_window_events();
    port_menu_mouse_lines(1, cursor);
    port_menu_mouse_line(0, 0, 0, 160, 0, 320, 112);
    port_menu_mouse_line(1, 0, 1, 160, 112, 320, 112);
    return port_menu_mouse_press();
}

/* The lines are in the middle half of the picture's 4:3 middle: found there in pictures of any shape */
static void menus(void) {
    static const float shapes_of[] = {4.0f / 3.0f, 16.0f / 9.0f, 32.0f / 9.0f};
    int width = 0, height = 0;

    CHECK(SDL_GetWindowSize(port_window_handle(), &width, &height) && width > 0 && height > 0);
    for (int i = 0; i < 3; i++) {
        double high = (double)width / shapes_of[i] < height ? (double)width / shapes_of[i] : height;
        double quarter = high * 4.0 / 3.0 / 4.0;

        port_window_picture_shape = shapes_of[i];
        mouse_at(width / 2.0, height / 2.0 - high * 0.7, 0);
        (void)menu_of_two(0);
        CHECK(menu_of_two(0) == 0);
        mouse_at(width / 2.0 - quarter + 3.0, height / 2.0 + high / 2.0 - 3.0, 0);
        CHECK(menu_of_two(0) == PAD_DOWN);
        CHECK(menu_of_two(1) == 0);
        mouse_at(width / 2.0 - quarter - 3.0, height / 2.0 - 3.0, SDL_BUTTON_LEFT); /* (beside it) */
        CHECK(menu_of_two(1) == 0);
        mouse_at(width / 2.0 + quarter - 3.0, height / 2.0 - 3.0, SDL_BUTTON_LEFT);
        CHECK(menu_of_two(1) == PAD_UP);
        CHECK(menu_of_two(0) == PAD_CROSS);
        mouse_at(width / 2.0, height / 2.0, SDL_BUTTON_RIGHT);
        CHECK(menu_of_two(0) == PAD_CIRCLE);
        CHECK(menu_of_two(0) == 0);
        CHECK(port_window_test_input("mouse:wheeldown", 1));
        CHECK(menu_of_two(0) == PAD_DOWN);
        CHECK(menu_of_two(1) == 0);
        CHECK((port_input_host_state().buttons & (PAD_L2 | PAD_R2)) == 0); /* (the wheel is the menu's alone) */
    }
    port_window_picture_shape = 4.0f / 3.0f;
}

static int near(double a, double b) {
    return a - b < 1e-4 && b - a < 1e-4;
}

static void keys_and_mouse(void) {
    const double pixel = 0.15 * 3.14159265358979 / 180.0;
    PortControls controls = port_controls_defaults();

    port_controls_set(&controls);
    CHECK(step(1) == 1 && buttons == 0 && move.forward == 0.0f && move.ring_choice == -1);
    key(SDL_SCANCODE_W, true);
    CHECK(step(1) == 1 && buttons == PAD_UP && move.forward == 1.0f && move.side == 0.0f);
    key(SDL_SCANCODE_D, true);
    step(1);
    CHECK(near(move.forward, 0.70710678) && near(move.side, 0.70710678));
    key(SDL_SCANCODE_W, false);
    key(SDL_SCANCODE_D, false);
    step(1);
    CHECK(move.forward == 0.0f && move.side == 0.0f);

    /* the window holds the mouse in play, and its motion turns the view by its distance */
    CHECK(SDL_GetWindowRelativeMouseMode(port_window_handle()));
    mouse(100.0f, 0.0f);
    mouse(-40.0f, -10.0f);
    step(1);
    CHECK(near(move.mouse_turn, 60.0 * pixel) && near(move.mouse_look, 10.0 * pixel));
    step(1);
    CHECK(move.mouse_turn == 0.0f && move.mouse_look == 0.0f);

    /* a menu of the game's: the pad's own buttons, the mouse free; the key that opened it does not work in it */
    key(SDL_SCANCODE_ESCAPE, true);
    CHECK(step(1) == 1 && (buttons & PAD_START) != 0);
    CHECK(step(0) == 1 && buttons == 0); /* (the pass that leaves play) */
    CHECK(step(0) == 0 && port_input_last().buttons == 0);
    CHECK(!SDL_GetWindowRelativeMouseMode(port_window_handle()));
    key(SDL_SCANCODE_ESCAPE, false);
    step(0);
    key(SDL_SCANCODE_ESCAPE, true);
    step(0);
    CHECK((port_input_last().buttons & PAD_CIRCLE) != 0);

    /* and the key that closed it does not work in play */
    CHECK(step(1) == 1 && buttons == 0);
    CHECK(step(1) == 1 && buttons == 0);
    key(SDL_SCANCODE_ESCAPE, false);
    step(1);
    key(SDL_SCANCODE_ESCAPE, true);
    step(1);
    CHECK(buttons == PAD_START);
    key(SDL_SCANCODE_ESCAPE, false);
    step(1);

    /* the port's menu: nothing reaches the game */
    open_now = 1;
    key(SDL_SCANCODE_W, true);
    mouse(100.0f, 0.0f);
    step(1);
    step(1);
    CHECK(buttons == 0 && move.forward == 0.0f && move.mouse_turn == 0.0f);
    CHECK(!SDL_GetWindowRelativeMouseMode(port_window_handle()));
    open_now = 0;
    key(SDL_SCANCODE_W, false);
    step(1);
}

static struct {
    int calls;
    Uint16 strong, weak;
} rumbled;

static bool SDLCALL rumble(void *data, Uint16 strong, Uint16 weak) {
    (void)data;
    rumbled.calls++;
    rumbled.strong = strong;
    rumbled.weak = weak;
    return true;
}

static SDL_JoystickID plug_in(void) {
    SDL_VirtualJoystickDesc desc;
    SDL_JoystickID id;

    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.name = "made up";
    desc.Rumble = rumble;
    id = SDL_AttachVirtualJoystick(&desc);
    CHECK(id != 0);
    return id;
}

static void gamepad(void) {
    SDL_JoystickID first, second;
    SDL_Joystick *stick;
    int count = 0;

    SDL_free(SDL_GetJoysticks(&count));
    CHECK(count == 0); /* (none of the machine's) */
    first = plug_in();
    step(1);
    stick = SDL_GetJoystickFromID(first);
    if (stick == NULL) {
        CHECK(!"the gamepad was opened");
        return;
    }
    /* the triggers rest at the low end of a made-up one's axes */
    SDL_SetJoystickVirtualAxis(stick, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, -32768);
    SDL_SetJoystickVirtualAxis(stick, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, -32768);
    SDL_SetJoystickVirtualAxis(stick, SDL_GAMEPAD_AXIS_LEFTY, -32768);
    SDL_SetJoystickVirtualAxis(stick, SDL_GAMEPAD_AXIS_RIGHTX, 32767);
    step(1);
    step(1);
    CHECK(near(move.forward, 1.0) && move.side == 0.0f);
    CHECK(near(move.turn, 2.0 * 0.026) && move.look == 0.0f); /* (twice the game's own speed: the default) */

    /* half way through what lies past the dead zone */
    SDL_SetJoystickVirtualAxis(stick, SDL_GAMEPAD_AXIS_LEFTY, -(8000 + (32767 - 8000) / 2));
    SDL_SetJoystickVirtualAxis(stick, SDL_GAMEPAD_AXIS_RIGHTX, 7000);
    step(1);
    CHECK(move.forward > 0.49f && move.forward < 0.51f);
    step(1);
    CHECK(move.turn == 0.0f);
    SDL_SetJoystickVirtualAxis(stick, SDL_GAMEPAD_AXIS_LEFTY, 0);
    SDL_SetJoystickVirtualAxis(stick, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 32767);
    SDL_SetJoystickVirtualButton(stick, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, true);
    step(1);
    CHECK((buttons & PAD_TRIANGLE) != 0 && move.ring_step == 1);
    step(1);
    CHECK((buttons & PAD_TRIANGLE) != 0 && move.ring_step == 0); /* (held is not pressed again) */

    /* the motors: a change at once, a menu stops them */
    port_input_host_rumble(0.5f, 0.25f);
    CHECK(rumbled.calls == 1 && rumbled.strong > 32000 && rumbled.strong < 33000 && rumbled.weak > 16000);
    port_input_host_rumble(0.5f, 0.25f);
    CHECK(rumbled.calls == 1);
    open_now = 1;
    port_input_host_rumble(0.5f, 0.25f);
    CHECK(rumbled.calls == 2 && rumbled.strong == 0 && rumbled.weak == 0);
    open_now = 0;

    /* pulled out while its stick is pushed; the other one takes its place, and then none */
    SDL_SetJoystickVirtualAxis(stick, SDL_GAMEPAD_AXIS_LEFTY, -32768);
    step(1);
    step(1);
    CHECK(near(move.forward, 1.0));
    second = plug_in();
    step(1);
    CHECK(SDL_DetachVirtualJoystick(first));
    step(1);
    step(1);
    CHECK(move.forward == 0.0f && buttons == 0);
    stick = SDL_GetJoystickFromID(second);
    CHECK(stick != NULL);
    if (stick != NULL) {
        SDL_SetJoystickVirtualAxis(stick, SDL_GAMEPAD_AXIS_LEFTY, 32767);
        step(1);
        step(1);
        CHECK(near(move.forward, -1.0));
        CHECK(SDL_DetachVirtualJoystick(second));
    }
    step(1);
    step(1);
    CHECK(move.forward == 0.0f && buttons == 0);
    port_input_host_rumble(1.0f, 1.0f); /* (no gamepad: nothing) */
}

/* The picture is as large as fits in 4:3, in the middle, whatever the window's shape and the picture's own size */
static void shapes(void) {
    static uint32_t white[640 * 448];
    static const struct {
        int width, height;
        SDL_Rect picture;
    } cases[] = {
        {640, 480, {0, 0, 640, 480}},     {1920, 1080, {240, 0, 1440, 1080}}, {800, 1200, {0, 300, 800, 600}},
        {320, 240, {0, 0, 320, 240}},     {3440, 1440, {760, 0, 1920, 1440}},
    };
    PortGsFrame frame;

    memset(&frame, 0, sizeof(frame));
    memset(white, 0xFF, sizeof(white));
    frame.rgba = white;
    look_at_picture = 1;
    for (size_t i = 0; i < SDL_arraysize(cases); i++) {
        const SDL_Rect *want = &cases[i].picture;

        CHECK(SDL_SetWindowSize(port_window_handle(), cases[i].width, cases[i].height));
        CHECK(SDL_SyncWindow(port_window_handle()));
        frame.width = 640;
        frame.height = i % 2 == 0 ? 448 : 224;
        port_window_present(&frame);
        if (abs(lit.x - want->x) > 1 || abs(lit.y - want->y) > 1 || abs(lit.w - want->w) > 1 ||
            abs(lit.h - want->h) > 1) {
            fprintf(stderr, "a window of %dx%d: the picture is at %d,%d, %dx%d\n", cases[i].width, cases[i].height,
                    lit.x, lit.y, lit.w, lit.h);
            failures++;
        }
    }
    look_at_picture = 0;
}

/* Another window comes to the front and goes again: the game gets nothing, and what was held is let go first */
static void focus(void) {
    key(SDL_SCANCODE_W, true);
    key(SDL_SCANCODE_F, true);
    step(1);
    CHECK(move.forward == 1.0f && (buttons & PAD_CROSS) != 0);
    CHECK(SDL_HideWindow(port_window_handle())); /* (the dummy driver's way to lose the keyboard) */
    CHECK(SDL_GetKeyboardFocus() == NULL);
    mouse(50.0f, 0.0f);
    step(1);
    step(1);
    CHECK(move.forward == 0.0f && move.mouse_turn == 0.0f && buttons == 0);
    CHECK(!SDL_GetWindowRelativeMouseMode(port_window_handle()));
    CHECK(SDL_ShowWindow(port_window_handle()));
    CHECK(SDL_GetKeyboardFocus() == port_window_handle());
    ((bool *)SDL_GetKeyboardState(NULL))[SDL_SCANCODE_F] = true;
    step(1);
    step(1);
    CHECK(move.forward == 0.0f && buttons == 0);
    key(SDL_SCANCODE_F, false);
    step(1);
    key(SDL_SCANCODE_F, true);
    step(1);
    CHECK((buttons & PAD_CROSS) != 0);
    key(SDL_SCANCODE_F, false);
    step(1);
}

/* Alt and Enter is F11, once, and Enter is then not the game's */
static void alt_enter(void) {
    SDL_Event event;

    SDL_zero(event);
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.scancode = SDL_SCANCODE_RETURN;
    event.key.down = true;
    event.key.mod = SDL_KMOD_LALT;
    last_action = -1;
    CHECK(SDL_PushEvent(&event));
    ((bool *)SDL_GetKeyboardState(NULL))[SDL_SCANCODE_RETURN] = true;
    step(0);
    step(0);
    CHECK(last_action == ACTION_FULLSCREEN && port_input_last().buttons == 0);
    last_action = -1;
    event.key.repeat = true;
    CHECK(SDL_PushEvent(&event));
    step(0);
    CHECK(last_action == -1);
    key(SDL_SCANCODE_RETURN, false);
    step(0);
    key(SDL_SCANCODE_RETURN, true);
    step(0);
    CHECK(last_action == -1 && port_input_last().buttons != 0);
    key(SDL_SCANCODE_RETURN, false);
    step(1);
}

/* none of SDL's drivers for real controllers */
static void no_real_controllers(void) {
    static const char *const hints[] = {
        SDL_HINT_JOYSTICK_HIDAPI,   SDL_HINT_XINPUT_ENABLED, SDL_HINT_JOYSTICK_DIRECTINPUT,
        SDL_HINT_JOYSTICK_RAWINPUT, SDL_HINT_JOYSTICK_WGI,   SDL_HINT_JOYSTICK_GAMEINPUT,
    };

    for (size_t i = 0; i < SDL_arraysize(hints); i++) {
        CHECK(SDL_SetHintWithPriority(hints[i], "0", SDL_HINT_OVERRIDE));
    }
    CHECK(SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_DEVICE, "/nowhere", SDL_HINT_OVERRIDE));
}

/* Opens the window on the dummy driver, or not at all. SDL forgets its hints when it quits, so they are given again
   each time: without them the machine's own driver would show a window. */
static int open_unseen(void) {
    const char *driver;

    /* in the environment too, by SDL3's name and SDL2's, which SDL_Quit does not touch */
    if (SDL_setenv_unsafe("SDL_VIDEO_DRIVER", "dummy", 1) != 0 ||
        SDL_setenv_unsafe("SDL_VIDEODRIVER", "dummy", 1) != 0) {
        fprintf(stderr, "the environment cannot be set\n");
        exit(1);
    }
    if (!SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE) ||
        (driver = SDL_GetHint(SDL_HINT_VIDEO_DRIVER)) == NULL || strcmp(driver, "dummy") != 0) {
        fprintf(stderr, "no dummy video driver to ask for\n");
        exit(1);
    }
    no_real_controllers();
    CHECK(SDL_SetHintWithPriority(SDL_HINT_RENDER_DRIVER, "software", SDL_HINT_OVERRIDE)); /* (no graphics card's driver) */
    if (!port_window_open(0)) {
        return 0;
    }
    CHECK(strcmp(SDL_GetCurrentVideoDriver(), "dummy") == 0);
    return 1;
}

int main(void) {
    static const PortWindowMenu menu = {is_open, event_for_menu, action_for_menu, draw_menu};
    static uint32_t pixels[640 * 480];
    PortGsFrame frame;
    PortPadState pad;

    CHECK(!port_window_is_open());
    if (!open_unseen()) {
        return 1;
    }
    CHECK(port_window_is_open() && port_window_handle() != NULL);

    memset(&frame, 0, sizeof(frame));
    port_window_present(&frame); /* nothing scanned out yet */
    frame.rgba = pixels;
    frame.width = 640;
    frame.height = 448;
    port_window_present(&frame);
    frame.height = 224; /* another size: another texture */
    port_window_present(&frame);

    /* without a menu the port's keys do nothing */
    press(SDL_SCANCODE_F1);
    port_window_present(&frame);
    port_window_set_menu(&menu);
    press(SDL_SCANCODE_F1);
    port_window_present(&frame);
    CHECK(events == 1 && last_action == ACTION_PLAYER_MENU);

    /* what the menu takes presses nothing */
    last_action = -1;
    take_events = 1;
    press(SDL_SCANCODE_F2);
    port_window_present(&frame);
    CHECK(events == 2 && last_action == -1);

    /* a slot that waits for a key has it before the menu */
    port_controls_listen(ACTION_ATTACK, 0);
    press(SDL_SCANCODE_F2);
    port_window_present(&frame);
    CHECK(events == 2 && port_controls()->bindings[ACTION_ATTACK][0] == (BINDING_KEY | SDL_SCANCODE_F2));

    take_events = 0;
    press(SDL_SCANCODE_F11);
    port_window_present(&frame);
    CHECK(last_action == ACTION_FULLSCREEN);
    CHECK(!port_window_fullscreen());
    port_window_set_fullscreen(1);
    CHECK(SDL_SyncWindow(port_window_handle()));
    port_window_present(&frame);
    CHECK(port_window_fullscreen());
    port_window_set_fullscreen(0);
    CHECK(SDL_SyncWindow(port_window_handle()));
    CHECK(port_window_refresh_rate() >= 1.0);

    /* a size from the menu, or the largest of its shape the screen has room for; not in fullscreen */
    {
        int width = 0, height = 0;

        port_window_resize(800, 600);
        CHECK(SDL_SyncWindow(port_window_handle()));
        port_window_present(&frame);
        CHECK(SDL_GetWindowSize(port_window_handle(), &width, &height) && width == 800 && height == 600);
        port_window_resize(8000, 4500);
        CHECK(SDL_SyncWindow(port_window_handle()));
        port_window_present(&frame);
        port_window_size(&width, &height);
        CHECK(width < 8000 && abs(width * 9 - height * 16) <= 16);
        port_window_set_fullscreen(1);
        CHECK(SDL_SyncWindow(port_window_handle()));
        port_window_resize(800, 600);
        port_window_present(&frame);
        port_window_size(&width, &height);
        CHECK(port_window_fullscreen() && width != 800);
        port_window_set_fullscreen(0);
        CHECK(SDL_SyncWindow(port_window_handle()));
        port_window_present(&frame);
    }

    /* the menu is drawn over each picture, over the last one again when there is no new one */
    draws = 0;
    memset(&frame, 0, sizeof(frame));
    port_window_present(&frame);
    CHECK(draws == 1);

    open_now = 1;
    pad = port_input_host_state();
    CHECK(pad.buttons == 0 && pad.lx == 0x80 && pad.ly == 0x80 && pad.rx == 0x80 && pad.ry == 0x80);

    open_now = 0;
    picture = frame;
    keys_and_mouse();
    (void)step(0);
    menus();
    (void)step(1);
    (void)step(1);
    focus();
    alt_enter();
    shapes();
    gamepad();

    port_window_set_menu(NULL);
    /* the size is kept, but not that of fullscreen */
    CHECK(SDL_SetWindowSize(port_window_handle(), 1000, 700));
    port_window_present(&frame);
    port_window_set_fullscreen(1);
    CHECK(SDL_SyncWindow(port_window_handle()));
    port_window_present(&frame);
    port_window_close();
    CHECK(!port_window_is_open());
    CHECK(port_window_kept_size().width == 1000 && port_window_kept_size().height == 700);
    CHECK(open_unseen());
    if (port_window_is_open()) {
        int width = 0, height = 0;

        CHECK(SDL_GetWindowSize(port_window_handle(), &width, &height) && width == 1000 && height == 700);
        port_window_close();
    }
    port_settings_set_object("window", NULL);
    if (failures == 0) {
        printf("window: ok\n");
    }
    return failures != 0;
}
