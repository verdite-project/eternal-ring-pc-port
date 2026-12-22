/* --card-fault (port/include/port/mc_fault.h) */
#include <stdlib.h>
#include <string.h>

#include "port/mc_fault.h"

PortMcFault port_mc_fault = {0, -1, -1, 0, 0, 0};

/* a whole number from 0, or -1 */
static int number_of(const char *text) {
    char *end;
    long value = strtol(text, &end, 10);

    return end != text && *end == '\0' && value >= 0 && value <= 0x7FFFFFFF ? (int)value : -1;
}

int port_mc_fault_parse(const char *text) {
    if (strcmp(text, "ok") == 0) {
        port_mc_fault = (PortMcFault){0, -1, -1, 0, 0, 0};
        return 1;
    }
    if (strcmp(text, "changed") == 0) {
        port_mc_fault.changed = 1;
        return 1;
    }
    if (strcmp(text, "unformatted") == 0) {
        port_mc_fault.unformatted = 1;
        return 1;
    }
    if (strcmp(text, "none") == 0) {
        port_mc_fault.no_card = 1;
        return 1;
    }
    if (strcmp(text, "close") == 0) {
        port_mc_fault.close_fails = 1;
        return 1;
    }
    if (strncmp(text, "free:", 5) == 0) {
        port_mc_fault.free_kb = number_of(text + 5);
        return port_mc_fault.free_kb >= 0;
    }
    if (strncmp(text, "write:", 6) == 0) {
        port_mc_fault.write_bytes = number_of(text + 6);
        return port_mc_fault.write_bytes >= 0;
    }
    return 0;
}
