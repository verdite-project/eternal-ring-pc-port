/* What SDL knows of the screens, the window, the sound and the controllers, for a problem report
   (port_window_describe). After Holyland's port/report/system_facts.cpp (github.com/verdite-project/holyland, MIT). */
#include <SDL3/SDL.h>
#include <stdarg.h>
#include <stdio.h>

#include "port/window.h"

typedef struct {
    char *at;
    size_t left;
} Text;

static void put(Text *t, const char *format, ...) __attribute__((format(printf, 2, 3)));
static void put(Text *t, const char *format, ...) {
    va_list args;
    int n;

    va_start(args, format);
    n = vsnprintf(t->at, t->left, format, args);
    va_end(args);
    if (n > 0) {
        size_t used = (size_t)n < t->left ? (size_t)n : t->left - 1;

        t->at += used;
        t->left -= used;
    }
}

static const char *or_unknown(const char *text) {
    return text != NULL ? text : "?";
}

static void screens(Text *t) {
    int count = 0;
    SDL_DisplayID *ids = SDL_GetDisplays(&count);

    for (int i = 0; ids != NULL && i < count; i++) {
        const SDL_DisplayMode *mode = SDL_GetCurrentDisplayMode(ids[i]);

        put(t, "Screen %d: %s", i + 1, or_unknown(SDL_GetDisplayName(ids[i])));
        if (mode != NULL) {
            put(t, ", %d x %d at %.2f Hz", mode->w, mode->h, (double)mode->refresh_rate);
        }
        put(t, ", scale %.2f%s\n", (double)SDL_GetDisplayContentScale(ids[i]),
            ids[i] == SDL_GetPrimaryDisplay() ? " (the main one)" : "");
    }
    SDL_free(ids);
}

static void windows(Text *t) {
    int count = 0;
    SDL_Window **all = SDL_GetWindows(&count);

    for (int i = 0; all != NULL && i < count; i++) {
        int width = 0, height = 0;
        SDL_WindowFlags flags = SDL_GetWindowFlags(all[i]);

        SDL_GetWindowSizeInPixels(all[i], &width, &height);
        put(t, "Window: %d x %d pixels, on %s, %s%s\n", width, height,
            or_unknown(SDL_GetDisplayName(SDL_GetDisplayForWindow(all[i]))),
            flags & SDL_WINDOW_FULLSCREEN ? "fullscreen" : "windowed", flags & SDL_WINDOW_MAXIMIZED ? ", maximized" : "");
    }
    SDL_free(all);
    put(t, "Window system: %s\n", or_unknown(SDL_GetCurrentVideoDriver()));
}

static void sound(Text *t) {
    SDL_AudioSpec spec;
    int frames = 0;

    put(t, "Sound: %s", or_unknown(SDL_GetCurrentAudioDriver()));
    if (SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, &frames)) {
        put(t, ", %d Hz, %d channels, %d frames at a time", spec.freq, spec.channels, frames);
    }
    put(t, "\n");
}

static void controllers(Text *t) {
    int count = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&count);

    for (int i = 0; ids != NULL && i < count; i++) {
        put(t, "Controller %d: %s (%s, %04x:%04x)\n", i + 1, or_unknown(SDL_GetGamepadNameForID(ids[i])),
            or_unknown(SDL_GetGamepadStringForType(SDL_GetGamepadTypeForID(ids[i]))),
            SDL_GetGamepadVendorForID(ids[i]), SDL_GetGamepadProductForID(ids[i]));
    }
    if (count == 0) {
        put(t, "Controllers: none\n");
    }
    SDL_free(ids);
}

void port_window_describe(char *out, size_t size) {
    Text t = {out, size};
    const int version = SDL_GetVersion();

    if (size == 0) {
        return;
    }
    out[0] = 0;
    put(&t, "SDL: %d.%d.%d\n", SDL_VERSIONNUM_MAJOR(version), SDL_VERSIONNUM_MINOR(version), SDL_VERSIONNUM_MICRO(version));
    screens(&t);
    windows(&t);
    sound(&t);
    controllers(&t);
}

int port_window_open_link(const char *link) {
    return !port_window_unseen() && SDL_OpenURL(link);
}
