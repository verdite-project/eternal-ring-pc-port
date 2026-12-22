/* What the menu's page Cheats asked for (port/include/port/cheats.h). No game code: tests have none. */
#include "port/cheats.h"

#include <stddef.h>
#include <stdio.h>

#include "port/notice.h"

int port_cheat_invincible;
int (*port_cheat_stages)(const PortCheatStage **stages);

static int things_wanted, stage_wanted = -1, entrance_wanted;
static char message[128];

static void wait(void) {
    snprintf(message, sizeof(message), "Done once you are in play: not in a menu, a message or a scene.");
}

void port_cheat_give(int things) {
    things_wanted |= things & PORT_CHEAT_ALL;
    wait();
}

void port_cheat_go(int stage, int entrance) {
    stage_wanted = stage;
    entrance_wanted = entrance;
    wait();
}

const char *port_cheat_message(void) {
    return message[0] != 0 ? message : NULL;
}

int port_cheat_take_things(void) {
    int things = things_wanted;

    things_wanted = 0;
    return things;
}

int port_cheat_take_place(int *stage, int *entrance) {
    if (stage_wanted < 0) {
        return 0;
    }
    *stage = stage_wanted;
    *entrance = entrance_wanted;
    stage_wanted = -1;
    return 1;
}

void port_cheat_said(const char *text) {
    snprintf(message, sizeof(message), "%s", text);
    port_notice("%s", text);
}
