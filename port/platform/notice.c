/* Notices (port/include/port/notice.h) */
#include <stdarg.h>
#include <stdio.h>

#include "port/notice.h"
#include "port/platform.h"

static char line[256];
static double shown_at;

void port_notice(const char *format, ...) {
    va_list args;
    uint32_t mode = port_host_float_begin(); /* (printf rounds as MXCSR says) */

    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    port_host_float_end(mode);
    shown_at = port_wall_seconds();
    port_log("notice: %s", line);
}

const char *port_notice_now(double now, double *age) {
    if (line[0] == 0 || now - shown_at >= PORT_NOTICE_SECONDS) {
        return NULL;
    }
    *age = now > shown_at ? now - shown_at : 0.0;
    return line;
}
