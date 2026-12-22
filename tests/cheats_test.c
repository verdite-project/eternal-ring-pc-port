/* port/platform/cheats.c: what the menu asks for is there once, together, and in its latest form */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "port/cheats.h"
#include "port/notice.h"

static int failures, notices;

void port_notice(const char *format, ...) {
    (void)format;
    notices++;
}

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond);                                                 \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

int main(void) {
    int stage = -1, entrance = -1;

    CHECK(port_cheat_message() == NULL && !port_cheat_invincible);
    CHECK(port_cheat_take_things() == 0 && !port_cheat_take_place(&stage, &entrance) && stage == -1);
    port_cheat_give(PORT_CHEAT_RINGS);
    port_cheat_give(PORT_CHEAT_GEMS | 0x100); /* (two rows before the menu is closed) */
    CHECK(port_cheat_message() != NULL && notices == 0);
    CHECK(port_cheat_take_things() == (PORT_CHEAT_RINGS | PORT_CHEAT_GEMS));
    CHECK(port_cheat_take_things() == 0);
    port_cheat_go(5, 1);
    port_cheat_go(0, 2); /* (stage 0 is a place as well) */
    CHECK(port_cheat_take_place(&stage, &entrance) && stage == 0 && entrance == 2);
    CHECK(!port_cheat_take_place(&stage, &entrance));
    port_cheat_said("done");
    CHECK(strcmp(port_cheat_message(), "done") == 0 && notices == 1);
    printf(failures == 0 ? "cheats: all passed\n" : "cheats: %d failed\n", failures);
    return failures != 0;
}
