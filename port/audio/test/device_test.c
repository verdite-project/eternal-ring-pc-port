/* The port's sound as the program starts it (sound_iop.c), without the game: which device is opened, and what the game's
   calls do. SDL's dummy driver stands for the sound device: it asks for sound at a device's pace and plays none; the
   test makes sure that no other can be opened.
   SDL's "disk" driver, which writes a file at a device's pace, stands for one that cannot be opened at first.
     device_test none | dummy | other | late FILE */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef ER_HAVE_SDL
#include <SDL3/SDL.h>
#endif

#include "port/platform.h"
#include "port/sound_iop.h"
#include "sound.h"
#include "sound_clock.h"

/* main_host.c's */
PortOptions port_options;

void port_log(const char *fmt, ...) {
    va_list args;

    va_start(args, fmt);
    vprintf(fmt, args);
    va_end(args);
    putchar('\n');
}

static int failures;

static void check(int ok, const char *what, double got, double want) {
    if (!ok) {
        failures++;
        printf("FAIL: %s: got %g, want %g\n", what, got, want);
    }
}

static int no_device(void) {
#ifdef ER_HAVE_SDL
    return SDL_WasInit(SDL_INIT_AUDIO) == 0;
#else
    return 1;
#endif
}

/* --headless and --no-audio: no device; the game's calls work all the same */
static void test_none(void) {
    int32_t args[6] = {0};

    port_sound_init(0);
    check(no_device(), "no part of SDL's audio is started", 1, 0);
    port_sound_vblank();
    check(port_sd_remote(0x8010, args) >= 0, "a libsd call", port_sd_remote(0x8010, args), 0);
    port_sound_volume(PORT_SOUND_MUSIC, 0.5f);
    check(sound_get_volume(SOUND_MUSIC) == 0.5f, "a volume", sound_get_volume(SOUND_MUSIC), 0.5);
}

#ifdef ER_HAVE_SDL
static void test_dummy(void) {
    SoundClockStats before;
    SoundClockStats s;
    double begin;
    double seconds;
    double rate;

    SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "dummy", SDL_HINT_OVERRIDE);
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO) || strcmp(SDL_GetCurrentAudioDriver(), "dummy") != 0) {
        printf("skipped: SDL has no dummy driver\n");
        exit(77);
    }
    port_sound_init(1);
    port_sleep(0.3);
    sound_clock_stats(&before);
    begin = port_wall_seconds();
    port_sleep(2.0);
    sound_clock_stats(&s);
    seconds = port_wall_seconds() - begin;
    rate = (double)(s.frames - before.frames) / seconds;
    printf("%.0f frames a second, %.0f a time; the slowest answer took %.1f%% of its time\n", rate,
           (double)s.frames / (double)s.pulls, 100 * s.busiest);
    check(s.device_clock == 1, "the device's clock is in use", s.device_clock, 1);
    /* the dummy keeps its time by sleeping, so it is a little slow */
    check(rate > SOUND_RATE * 0.8 && rate < SOUND_RATE * 1.05, "frames a second", rate, SOUND_RATE);
}

/* The device's own rate and channels are others than the sound's: as many frames are made all the same */
static void test_other(void) {
    SDL_AudioSpec other = {SDL_AUDIO_F32LE, 6, 96000};
    SDL_AudioDeviceID opened;

    SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "dummy", SDL_HINT_OVERRIDE);
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO) || strcmp(SDL_GetCurrentAudioDriver(), "dummy") != 0) {
        printf("skipped: SDL has no dummy driver\n");
        exit(77);
    }
    /* (who opens a device first says what it is) */
    opened = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &other);
    check(SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &other, NULL) && other.freq == 96000 &&
              other.channels == 6,
          "a device of 96000 Hz and six channels", other.freq, 96000);
    test_dummy();
    SDL_CloseAudioDevice(opened);
}

/* No device at the start, and one that is plugged in later */
static void test_late(const char *path) {
    SDL_Event event = {0};
    SoundClockStats s;

    SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "disk", SDL_HINT_OVERRIDE);
    SDL_SetHintWithPriority(SDL_HINT_AUDIO_DISK_OUTPUT_FILE, "no such folder/no such folder/x", SDL_HINT_OVERRIDE);
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO) || strcmp(SDL_GetCurrentAudioDriver(), "disk") != 0) {
        printf("skipped: SDL has no disk driver\n");
        exit(77);
    }
    port_sound_init(1);
    port_sound_vblank();
    port_sleep(0.1);
    sound_clock_stats(&s);
    check(s.device_clock == 0 && s.pulls == 0, "no device: the game's clock", s.device_clock, 0);

    SDL_SetHintWithPriority(SDL_HINT_AUDIO_DISK_OUTPUT_FILE, path, SDL_HINT_OVERRIDE);
    port_sound_vblank();
    sound_clock_stats(&s);
    check(s.pulls == 0, "nothing is tried without a word of SDL's", (double)s.pulls, 0);
    event.type = SDL_EVENT_AUDIO_DEVICE_ADDED;
    SDL_PushEvent(&event);
    port_sound_vblank();
    port_sleep(0.3);
    port_sound_vblank();
    sound_clock_stats(&s);
    check(s.device_clock == 1 && s.frames > 4800, "it is opened and asks", (double)s.frames, 0.3 * SOUND_RATE);
    SDL_Quit(); /* closes the file */
    remove(path);
}
#endif

int main(int argc, char **argv) {
    const char *part = argc > 1 ? argv[1] : "";

    if (strcmp(part, "none") == 0) {
        test_none();
#ifdef ER_HAVE_SDL
    } else if (strcmp(part, "dummy") == 0) {
        test_dummy();
    } else if (strcmp(part, "other") == 0) {
        test_other();
    } else if (strcmp(part, "late") == 0 && argc > 2) {
        test_late(argv[2]);
#endif
    } else {
        printf("skipped: %s needs SDL\n", part);
        return 77;
    }
    printf("%s: %d failed\n", part, failures);
    return failures != 0;
}
