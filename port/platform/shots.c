/* Pictures of the window's contents without a window (port/include/port/shots.h) */
#include "port/shots.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/gs_backend.h"
#include "port/native.h"
#include "port/platform.h"
#include "port/png.h"
#include "port/ui.h"
#include "port/window.h"

#define MOST_SIZES 16
#define MOST_SIDE 16384

static const char *folder;
static struct {
    int width, height;
} sizes[MOST_SIZES] = {{1280, 720}};
static int size_count = 1;

int port_shots_options(const char *dir, const char *text) {
    folder = dir;
    if (text == NULL) {
        return 1;
    }
    size_count = 0;
    while (*text != 0) {
        char *end;
        long width = strtol(text, &end, 10), height;

        if (end == text || *end != 'x') {
            return 0;
        }
        text = end + 1;
        height = strtol(text, &end, 10);
        if (end == text || (*end != ',' && *end != 0) || width < 1 || width > MOST_SIDE || height < 1 ||
            height > MOST_SIDE || size_count == MOST_SIZES) {
            return 0;
        }
        sizes[size_count].width = (int)width;
        sizes[size_count++].height = (int)height;
        text = *end == ',' ? end + 1 : end;
    }
    return size_count > 0;
}

int port_shots_on(void) {
    return folder != NULL;
}

void port_shots_first_size(int *width, int *height) {
    *width = folder != NULL ? sizes[0].width : 0;
    *height = folder != NULL ? sizes[0].height : 0;
}

/* A GS renderer's picture as the window has it: 4:3, as large as fits, smoothed, black around it */
static void put_picture(const PortGsFrame *frame, uint32_t *out, int width, int height) {
    int w = width, h = width * 3 / 4, left, top;

    if (h > height) {
        h = height;
        w = height * 4 / 3;
    }
    left = (width - w) / 2;
    top = (height - h) / 2;
    for (int i = 0; i < width * height; i++) {
        out[i] = 0xFF000000u;
    }
    if (frame->width == 0 || frame->height == 0) {
        return;
    }
    for (int y = 0; y < h; y++) {
        float sy = ((float)y + 0.5f) * (float)frame->height / (float)h - 0.5f;
        int y0 = sy < 0.0f ? 0 : (int)sy;
        int y1 = y0 + 1 < (int)frame->height ? y0 + 1 : y0;
        float fy = sy < 0.0f ? 0.0f : sy - (float)y0;

        for (int x = 0; x < w; x++) {
            float sx = ((float)x + 0.5f) * (float)frame->width / (float)w - 0.5f;
            int x0 = sx < 0.0f ? 0 : (int)sx;
            int x1 = x0 + 1 < (int)frame->width ? x0 + 1 : x0;
            float fx = sx < 0.0f ? 0.0f : sx - (float)x0;
            const uint32_t *a = frame->rgba + (size_t)y0 * frame->width, *b = frame->rgba + (size_t)y1 * frame->width;
            uint32_t pixel = 0xFF000000u;

            for (int c = 0; c < 24; c += 8) {
                float upper = (float)(a[x0] >> c & 0xFF) * (1.0f - fx) + (float)(a[x1] >> c & 0xFF) * fx;
                float lower = (float)(b[x0] >> c & 0xFF) * (1.0f - fx) + (float)(b[x1] >> c & 0xFF) * fx;

                pixel |= (uint32_t)(upper * (1.0f - fy) + lower * fy + 0.5f) << c;
            }
            out[(size_t)(top + y) * (size_t)width + (size_t)(left + x)] = pixel;
        }
    }
}

int port_shots_newest(const char *path) {
    const int most = 720;
    int width = most * 4 / 3, height = most, written = 0;
    uint32_t *pixels;

    if (port_native_on && !port_native_picture_within(most, NULL, &width, &height)) {
        return 0;
    }
    pixels = malloc((size_t)width * (size_t)height * sizeof(uint32_t));
    if (pixels != NULL) {
        PortGsFrame frame = port_gs_last_picture();

        if (port_native_on) {
            written = port_native_picture_within(most, pixels, &width, &height);
        } else if (frame.width != 0) {
            put_picture(&frame, pixels, width, height);
            written = 1;
        }
    }
    written = written && port_png_write(path, pixels, (uint32_t)width, (uint32_t)height);
    free(pixels);
    return written;
}

void port_shots_take(const char *name) {
    if (folder == NULL || port_window_is_open()) { /* (the window's own renderer has the menu's textures) */
        port_log("shots: %s: there is no --shots folder, or there is a window", name);
        return;
    }
    for (int i = 0; i < size_count; i++) {
        int width = sizes[i].width, height = sizes[i].height;
        uint32_t *pixels = malloc((size_t)width * (size_t)height * sizeof(uint32_t));
        char path[4096];
        int n = snprintf(path, sizeof(path), "%s/%s_%dx%d.png", folder, name, width, height);
        int good = pixels != NULL && n > 0 && (size_t)n < sizeof(path);

        if (good && port_native_on) {
            good = port_native_window_picture(pixels, width, height);
        } else if (good) {
            PortGsFrame frame = port_gs_last_picture();

            put_picture(&frame, pixels, width, height);
            port_ui_draw_pixels(pixels, width, height);
        }
        if (!good || !port_png_write(path, pixels, (uint32_t)width, (uint32_t)height)) {
            port_log("shots: %s was not made", path);
        }
        free(pixels);
    }
}
