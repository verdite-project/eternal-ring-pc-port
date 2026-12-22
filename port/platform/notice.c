/* Notices (port/include/port/notice.h) */
#include <stdarg.h>
#include <stdio.h>

#include "port/notice.h"
#include "port/platform.h"

static char line[256];
static double shown_at, stays;

static void show(double seconds, const char *format, va_list args) {
    uint32_t mode = port_host_float_begin(); /* (printf rounds as MXCSR says) */

    vsnprintf(line, sizeof(line), format, args);
    port_host_float_end(mode);
    shown_at = port_wall_seconds();
    stays = seconds;
    port_log("notice: %s", line);
}

void port_notice(const char *format, ...) {
    va_list args;

    va_start(args, format);
    show(PORT_NOTICE_SECONDS, format, args);
    va_end(args);
}

void port_notice_for(double seconds, const char *format, ...) {
    va_list args;

    va_start(args, format);
    show(seconds, format, args);
    va_end(args);
}

const char *port_notice_now(double now, double *age) {
    if (line[0] == 0 || now - shown_at >= stays) {
        return NULL;
    }
    *age = now > shown_at ? now - shown_at : 0.0;
    return line;
}
