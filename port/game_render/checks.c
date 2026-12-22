/* Checks for the developers: which of the game's model data changes between two draws, and who draws it. */
#include <stdlib.h>
#include <string.h>

#include "bridge.h"
#include "port/platform.h"

int bridge_checks;

/* The data at an address and what it hashed to when it was drawn last. A table that forgets on a collision: a change
 * may be missed, none is made up. */
enum { SEEN = 1 << 14, CHANGERS = 64 };
static struct {
    const void *data;
    uint64_t key;
} seen[SEEN];

static struct {
    const char *tag;
    uint32_t draws, changed;
} changers[CHANGERS];

void native_checks(int on) {
    bridge_checks = on;
    memset(seen, 0, sizeof seen);
    memset(changers, 0, sizeof changers);
}

void bridge_check_change(const char *tag, const void *data, uint64_t key) {
    uint32_t i = (uint32_t)((uintptr_t)data >> 4) * 2654435761u >> 18, c;

    if (!bridge_checks) {
        return;
    }
    for (c = 0; c < CHANGERS - 1 && changers[c].tag != NULL && strcmp(changers[c].tag, tag) != 0; c++) {
    }
    changers[c].tag = c < CHANGERS - 1 ? tag : "(others)";
    changers[c].draws++;
    if (seen[i].data == data && seen[i].key != key) {
        changers[c].changed++;
        bridge_stats.changed++;
    }
    seen[i].data = data;
    seen[i].key = key;
}

void native_say_changes(void) {
    for (int c = 0; c < CHANGERS && changers[c].tag != NULL; c++) {
        if (changers[c].changed) {
            port_log("native: %s: the model's data was another at %u of %u draws", changers[c].tag,
                     (unsigned)changers[c].changed, (unsigned)changers[c].draws);
        }
    }
}
