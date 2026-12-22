/* What the port's own keys do (ACTION_* of port/include/port/controls.h): the player menu, quick saves, fullscreen. And
   the same from the command line (--keys), which can also move about in the menu and take pictures of it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/controls.h"
#include "port/hold.h"
#include "port/host_keys.h"
#include "port/platform.h"
#include "port/quicksave.h"
#include "port/savestate.h"
#include "port/settings.h"
#include "port/shots.h"
#include "port/ui.h"
#include "port/window.h"

static void action(int action) {
    switch (action) {
    case ACTION_PLAYER_MENU:
        port_ui_toggle();
        break;
    case ACTION_FULLSCREEN:
        port_setting_choose(SETTING_FULLSCREEN, !port_window_fullscreen()); /* (settings_apply.c does it) */
        break;
    case ACTION_SHOW_FPS:
        port_setting_choose(SETTING_SHOW_FPS, !port_setting(SETTING_SHOW_FPS));
        break;
    case ACTION_GAME_SAVE:
        port_quick_request_save(port_setting(SETTING_QUICK_SLOT));
        break;
    case ACTION_GAME_LOAD:
        port_quick_request_load(port_setting(SETTING_QUICK_SLOT));
        break;
    case ACTION_STATE_SAVE:
        port_state_request_save(0);
        break;
    case ACTION_STATE_LOAD:
        port_state_request_load(0);
        break;
    default:
        break;
    }
}

/* ---- --keys: the same, from the command line ------------------------------------------------------------------------ */
/* Times count the pictures of a held game too (hold.h): the script goes on in a menu that holds it. */
#define MOST_KEYS 1024
#define MENU_INPUT "menu." /* port_ui_input's */
#define SHOT "shot"        /* or shot=NAME */
static struct {
    long long vblank;
    int action;    /* or -1: */
    char name[40]; /* a menu input or a shot */
} keys[MOST_KEYS];
static int key_count, key_next;

static int is_shot(const char *name) {
    return strcmp(name, SHOT) == 0 || (strncmp(name, SHOT "=", strlen(SHOT "=")) == 0 && name[strlen(SHOT "=")] != 0);
}

int port_host_keys_script(const char *text) {
    if (key_next == key_count) { /* (all are done: a loaded state may have taken the time back before them) */
        key_next = key_count = 0;
    }
    while (*text != 0) {
        char *name;
        char *end;
        long long vblank = strtoll(text, &end, 10);
        size_t length;

        if (end == text || *end != ':' || key_count == MOST_KEYS ||
            (key_count > 0 && vblank < keys[key_count - 1].vblank)) {
            return 0;
        }
        text = end + 1;
        length = strcspn(text, ",");
        name = keys[key_count].name;
        if (length >= sizeof(keys[0].name)) {
            return 0;
        }
        memcpy(name, text, length);
        name[length] = 0;
        text += length + (text[length] == ',');
        keys[key_count].vblank = vblank;
        keys[key_count].action = port_controls_action_from_id(name);
        if (keys[key_count].action < PORT_ACTION_HOST_FIRST || keys[key_count].action >= PORT_ACTION_PLAY_FIRST) {
            keys[key_count].action = -1;
            if (!is_shot(name) && !(strncmp(name, MENU_INPUT, strlen(MENU_INPUT)) == 0 &&
                                    port_ui_input_known(name + strlen(MENU_INPUT)))) {
                return 0;
            }
        }
        key_count++;
    }
    return 1;
}

void port_host_keys_vblank(void) {
    while (key_next < key_count && keys[key_next].vblank <= (long long)port_vblank_count() + port_held_pictures()) {
        const char *name = keys[key_next].name;

        if (keys[key_next].action >= 0) {
            action(keys[key_next].action);
        } else if (is_shot(name)) {
            char number[32];

            snprintf(number, sizeof(number), "shot_%06lld", keys[key_next].vblank);
            port_shots_take(name[strlen(SHOT)] == '=' ? name + strlen(SHOT "=") : number);
        } else {
            port_ui_input(name + strlen(MENU_INPUT));
        }
        key_next++;
    }
}

int port_host_keys_left(void) {
    return key_count - key_next;
}

void port_host_keys_start(void) {
    static const PortWindowMenu menu = {port_ui_is_open, port_ui_event, action, port_ui_draw_sdl};

    port_window_set_menu(&menu);
}
