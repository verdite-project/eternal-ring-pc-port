/* The window's first size (port/platform/window_size.c): suits the screen, or is the one that was kept. */
#include "port/window_size.h"

#include <stdio.h>
#include <string.h>

#include "cJSON.h"
#include "port/settings.h"

static int failures;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                \
        }                                                              \
    } while (0)

/* settings.json's object "window", as the settings keep it */
static cJSON *kept;
static int writes;

const cJSON *port_settings_object(const char *name) {
    CHECK(strcmp(name, "window") == 0);
    return kept;
}

void port_settings_set_object(const char *name, cJSON *object) {
    CHECK(strcmp(name, "window") == 0);
    cJSON_Delete(kept);
    kept = object;
    writes++;
}

static int is(PortWindowSize size, int width, int height, int maximized) {
    return size.width == width && size.height == height && size.maximized == maximized;
}

static void file_says(const char *text) {
    cJSON_Delete(kept);
    kept = cJSON_Parse(text);
    CHECK(kept != NULL);
}

int main(void) {
    const PortWindowSize none = {0, 0, 0}, wide = {1920, 1000, 1};

    /* none kept: 1280x960 at the system's scale, or what fits, always 4:3 */
    CHECK(is(port_window_first_size(1920, 1080, 1.0f, none), 1280, 960, 0));
    CHECK(is(port_window_first_size(3840, 2100, 1.5f, none), 1920, 1440, 0));
    CHECK(is(port_window_first_size(1366, 728, 1.0f, none), 874, 655, 0));
    CHECK(is(port_window_first_size(1000, 2000, 1.0f, none), 900, 675, 0));
    CHECK(is(port_window_first_size(0, 0, 0.0f, none), 1280, 960, 0));

    /* kept: as it was, cut to a smaller screen */
    CHECK(is(port_window_first_size(2560, 1400, 2.0f, wide), 1920, 1000, 1));
    CHECK(is(port_window_first_size(1366, 728, 1.0f, wide), 1366, 728, 1));

    /* the file */
    CHECK(is(port_window_kept_size(), 0, 0, 0));
    port_window_keep_size(wide);
    CHECK(writes == 1 && is(port_window_kept_size(), 1920, 1000, 1));
    port_window_keep_size(wide); /* nothing new: not written again */
    CHECK(writes == 1);
    file_says("{\"width\": 1e30, \"height\": 700}");
    CHECK(is(port_window_kept_size(), 0, 0, 0));
    file_says("{\"width\": \"wide\", \"height\": -5, \"maximized\": 3}");
    CHECK(is(port_window_kept_size(), 0, 0, 0));
    file_says("[]");
    CHECK(is(port_window_kept_size(), 0, 0, 0));
    cJSON_Delete(kept);
    if (failures == 0) {
        printf("window_size: ok\n");
    }
    return failures != 0;
}
