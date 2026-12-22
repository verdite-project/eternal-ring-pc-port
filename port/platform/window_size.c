/* The window's size at the start (port/include/port/window_size.h). */
#include "port/window_size.h"

#include "cJSON.h"
#include "port/settings.h"

#define FIRST_WIDTH 1280
#define FIRST_HEIGHT 960
#define ROOM_SHARE 0.9f /* of the screen: the title bar and borders come on top */
#define LEAST 160
#define MOST 32768

PortWindowSize port_window_first_size(int room_width, int room_height, float scale, PortWindowSize kept) {
    PortWindowSize size = kept;

    if (kept.width == 0 || kept.height == 0) {
        float fit = scale >= 0.5f && scale <= 8.0f ? scale : 1.0f;

        if (room_width > 0 && fit * FIRST_WIDTH > ROOM_SHARE * (float)room_width) {
            fit = ROOM_SHARE * (float)room_width / FIRST_WIDTH;
        }
        if (room_height > 0 && fit * FIRST_HEIGHT > ROOM_SHARE * (float)room_height) {
            fit = ROOM_SHARE * (float)room_height / FIRST_HEIGHT;
        }
        size.width = (int)(fit * FIRST_WIDTH + 0.5f);
        size.height = (int)(fit * FIRST_HEIGHT + 0.5f);
        return size;
    }
    if (room_width > 0 && size.width > room_width) {
        size.width = room_width;
    }
    if (room_height > 0 && size.height > room_height) {
        size.height = room_height;
    }
    return size;
}

PortWindowSize port_window_fitting_size(int room_width, int room_height, int width, int height) {
    PortWindowSize size = {width, height, 0};
    double fit = 1.0;

    if (room_width > 0 && fit * width > room_width) {
        fit = (double)room_width / width;
    }
    if (room_height > 0 && fit * height > room_height) {
        fit = (double)room_height / height;
    }
    size.width = (int)(fit * width + 0.5);
    size.height = (int)(fit * height + 0.5);
    return size;
}

static int number_of(const cJSON *object, const char *name) {
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, name);

    return cJSON_IsNumber(item) && item->valuedouble >= LEAST && item->valuedouble <= MOST ? (int)item->valuedouble : 0;
}

PortWindowSize port_window_kept_size(void) {
    const cJSON *object = port_settings_object("window");
    PortWindowSize size = {number_of(object, "width"), number_of(object, "height"),
                           cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(object, "maximized"))};

    if (size.width == 0 || size.height == 0) {
        size.width = size.height = 0;
    }
    return size;
}

void port_window_keep_size(PortWindowSize size) {
    PortWindowSize kept = port_window_kept_size();
    cJSON *object;

    if (size.width == kept.width && size.height == kept.height && size.maximized == kept.maximized) {
        return;
    }
    object = cJSON_CreateObject();
    if (object == NULL || cJSON_AddNumberToObject(object, "width", size.width) == NULL ||
        cJSON_AddNumberToObject(object, "height", size.height) == NULL ||
        cJSON_AddBoolToObject(object, "maximized", size.maximized) == NULL) {
        cJSON_Delete(object);
        return; /* (out of memory: the size is not kept) */
    }
    port_settings_set_object("window", object);
}
