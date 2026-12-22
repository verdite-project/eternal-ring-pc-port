/* What the port's own keys do (ACTION_* of port/include/port/controls.h): quick saves. The player menu's part of
   PortWindowMenu goes here as well. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/controls.h"
#include "port/host_keys.h"
#include "port/platform.h"
#include "port/quicksave.h"
#include "port/settings.h"
#include "port/window.h"

static int is_open(void) {
    return 0;
}

static int event(const void *sdl_event) {
    (void)sdl_event;
    return 0;
}

static void action(int action) {
    switch (action) {
    case ACTION_GAME_SAVE:
        port_quick_request_save(port_setting(SETTING_QUICK_SLOT));
        break;
    case ACTION_GAME_LOAD:
        port_quick_request_load(port_setting(SETTING_QUICK_SLOT));
        break;
    default:
        break;
    }
}

/* ---- --keys: the same, from the command line ------------------------------------------------------------------------ */
#define MOST_KEYS 1024
static struct {
    long long vblank;
    int action;
} keys[MOST_KEYS];
static int key_count, key_next;

int port_host_keys_script(const char *text) {
    while (*text != 0) {
        char name[32];
        char *end;
        long long vblank = strtoll(text, &end, 10);
        size_t length;

        if (end == text || *end != ':' || key_count == MOST_KEYS ||
            (key_count > 0 && vblank < keys[key_count - 1].vblank)) {
            return 0;
        }
        text = end + 1;
        length = strcspn(text, ",");
        snprintf(name, sizeof(name), "%.*s", (int)length, text);
        text += length + (text[length] == ',');
        keys[key_count].vblank = vblank;
        keys[key_count].action = port_controls_action_from_id(name);
        if (keys[key_count].action < PORT_ACTION_HOST_FIRST || keys[key_count].action >= PORT_ACTION_PLAY_FIRST) {
            return 0;
        }
        key_count++;
    }
    return 1;
}

void port_host_keys_vblank(void) {
    while (key_next < key_count && keys[key_next].vblank <= (long long)port_vblank_count()) {
        action(keys[key_next++].action);
    }
}

void port_host_keys_start(void) {
    static const PortWindowMenu menu = {is_open, event, action};

    port_window_set_menu(&menu);
}
