/* STAND-IN until port/data exists: the game's data symbols keep their zeroed storage. */
#include "port/game_data.h"
#include "port/platform.h"

int port_data_init(PortDataRead read, void *disc) {
    (void)read;
    (void)disc;
    port_log("STAND-IN: the game's data tables are zeros (port/data is not in this build)");
    return 1;
}

const char *port_data_error(void) {
    return "";
}
