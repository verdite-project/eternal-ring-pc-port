/* This run's data folder (port_data_dir, port/include/port/platform.h). */
#include <stdlib.h>

#include "port/data_dir.h"
#include "port/host.h"
#include "port/platform.h"

static const char *read_env(const char *name) {
    return getenv(name);
}

const char *port_data_dir(void) {
    static char folder[4096];

    if (folder[0] == 0 && !data_dir_resolve(data_dir_this_system(), read_env, folder, sizeof(folder))) {
        PORT_FATAL("the data folder's name is too long");
    }
    return folder;
}
