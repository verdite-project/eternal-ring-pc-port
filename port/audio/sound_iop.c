/* The port's sound (port/include/port/sound_iop.h): the sound library (sound.h) tied to the port's IOP, disc and
   options, its clock (sound_clock.h), and the sound device, by SDL3. */
#include "port/sound_iop.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/disc_image.h"
#include "port/iop.h"
#include "port/platform.h"
#include "port/savestate.h"
#include "port/thread_name.h"
#include "sound.h"
#include "sound_clock.h"
#include "sound_disc.h"
#include "sound_record.h"

#ifdef ER_HAVE_SDL
#include <SDL3/SDL.h>
#endif

/* The IOP's heap (port/sdk/sif.c), as the game's SDK declares it */
int sceSifAllocIopHeap(int size);
int sceSifFreeIopHeap(int address);

/* 147.456 MHz / 48 kHz */
#define EE_CYCLES_PER_FRAME (EE_BUS_HZ / SOUND_RATE)

static uint64_t game_frame(void) {
    return port_ee_cycles() / EE_CYCLES_PER_FRAME;
}

/* ---- What the library asks of the port ----------------------------------------------------------------------------- */
/* The image, opened a second time: the port's own reader (port/platform/disc.c) is the game's thread's */
static DiscImage *image;

static int read_image(uint32_t lsn, uint32_t sectors, void *buffer) {
    return disc_image_read(image, lsn, sectors, buffer) == sectors;
}

static void open_image(void) {
    FILE *file = port_options.disc != NULL ? fopen(port_options.disc, "rb") : NULL;

    if (file == NULL || disc_image_open(file, &image) != DISC_IMAGE_OK) {
        image = NULL;
        port_log("sound: the disc image cannot be opened again: no voice streams");
        return;
    }
    if (!sound_disc_ahead_start(read_image)) {
        port_log("sound: no thread for the voice streams' reading; the sound's own does it");
    }
}

static int host_disc_read(uint32_t lsn, uint32_t sectors, void *buffer) {
    return image != NULL && sound_disc_ahead_read(lsn, sectors, buffer);
}

static void host_log(const char *line) {
    port_log("sound: %s", line);
}

static int host_alloc(int size) {
    int address = sceSifAllocIopHeap(size);

    sound_record_alloc(size, address);
    return address;
}

static SoundHost host = {NULL, port_disc_find, host_disc_read, host_alloc, sceSifFreeIopHeap, host_log};

/* What the game knows of its sounds, for a recording (port/dev/dev_sound.c) */
void (*port_sound_describe)(void (*line)(const char *text));

/* ---- The game's calls ------------------------------------------------------------------------------------------------ */
/* The game's threads compute with the EE's rounding; the sound's own arithmetic is the host's */
static void driver(uint32_t function, const void *send, int send_size, void *receive, int receive_size) {
    uint32_t saved = port_host_float_begin();

    if (sound_record_on() && function == 0x1080 && port_sound_describe != NULL) {
        port_sound_describe(sound_record_text);
    }
    sound_clock_enter(game_frame());
    sound_call(function, send, send_size, receive, receive_size);
    sound_record_call(sound_time(), function, send, send_size, receive, receive_size);
    sound_clock_leave();
    port_host_float_end(saved);
}

int port_sd_remote(int command, const int32_t args[6]) {
    uint32_t saved = port_host_float_begin();
    int result;

    sound_clock_enter(game_frame());
    result = sound_sd_call(command, args);
    sound_record_sd(sound_time(), command, args, result);
    sound_clock_leave();
    port_host_float_end(saved);
    return result;
}

void port_sound_volume(PortSoundVolume which, float gain) {
    uint32_t saved = port_host_float_begin();

    sound_clock_enter(game_frame());
    sound_set_volume((SoundVolume)which, gain);
    sound_clock_leave();
    port_host_float_end(saved);
}

/* ---- The WAV dump (ER_AUDIO_DUMP=path): what is made, on the game's clock --------------------------------------------- */
static FILE *wav;
static uint32_t wav_frames;

static void wav_header(void) {
    uint8_t header[44] = "RIFF\0\0\0\0WAVEfmt \x10\0\0\0\x01\0\x02\0\0\0\0\0\0\0\0\0\x04\0\x10\0data";
    uint32_t fields[4][2] = {{4, 36 + wav_frames * 4}, {24, SOUND_RATE}, {28, SOUND_RATE * 4}, {40, wav_frames * 4}};
    int i;
    int k;

    for (i = 0; i < 4; i++) {
        for (k = 0; k < 4; k++) {
            header[fields[i][0] + (uint32_t)k] = (uint8_t)(fields[i][1] >> (k * 8));
        }
    }
    fseek(wav, 0, SEEK_SET);
    fwrite(header, 1, sizeof(header), wav);
}

static void wav_write(const int16_t *frames, int count) {
    fwrite(frames, 4, (size_t)count, wav);
    wav_frames += (uint32_t)count;
}

static void wav_open(const char *path) {
    wav = fopen(path, "wb");
    if (wav == NULL) {
        port_log("sound: cannot write %s", path);
        return;
    }
    wav_header();
}

/* ---- The device ---------------------------------------------------------------------------------------------------------- */
#ifdef ER_HAVE_SDL
/* The device's buffer: 21 ms, the delay between a sound's start and its being heard, on top of the system's own.
   (SDL_AUDIO_DEVICE_SAMPLE_FRAMES in the environment asks for another.) */
#define DEVICE_FRAMES "1024"

static SDL_AudioStream *device;

static void SDLCALL device_callback(void *user, SDL_AudioStream *stream, int wanted, int total) {
    static int named;
    int16_t chunk[512 * 2];

    (void)user;
    (void)total;
    if (!named) {
        named = 1;
        port_name_thread("er-sound");
    }
    while (wanted > 0) {
        int frames = (wanted + 3) / 4;

        if (frames > 512) {
            frames = 512;
        }
        sound_clock_pull(chunk, frames);
        SDL_PutAudioStreamData(stream, chunk, frames * 4);
        wanted -= frames * 4;
    }
}

/* only_dummy: SDL's driver without a device, or nothing */
static int device_open(int only_dummy) {
    SDL_AudioSpec spec = {SDL_AUDIO_S16LE, 2, SOUND_RATE};

    if (only_dummy) {
        SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "dummy", SDL_HINT_OVERRIDE);
    }

    SDL_SetHintWithPriority(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, DEVICE_FRAMES, SDL_HINT_DEFAULT);
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        port_log("sound: none: %s", SDL_GetError());
        return 0;
    }
    if (only_dummy && strcmp(SDL_GetCurrentAudioDriver(), "dummy") != 0) {
        port_log("sound: ER_AUDIO_DUMMY: SDL took another driver");
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return 0;
    }
    /* it opens paused; the stream converts to the device's own rate and format, if they differ */
    device = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, device_callback, NULL);
    if (device == NULL) {
        port_log("sound: no device: %s", SDL_GetError());
        return 0;
    }
    if (getenv("ER_AUDIO_STATS") != NULL) {
        SDL_AudioSpec own = {0};
        int frames = 0;

        SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(device), &own, &frames);
        port_log("sound: %s, %d Hz, %d channels, %d frames at a time", SDL_GetCurrentAudioDriver(), own.freq,
                 own.channels, frames);
    }
    return 1;
}
#endif

/* A device that is lost, or the system's choice of another, is SDL's affair: it moves the stream there, and meanwhile asks
   for sound as before. Without any at the start, one that is plugged in later is opened at the next vblank. */
#ifdef ER_HAVE_SDL
static SDL_AtomicInt device_came;

static bool SDLCALL device_event(void *user, SDL_Event *event) {
    (void)user;
    if (event->type == SDL_EVENT_AUDIO_DEVICE_ADDED && !event->adevice.recording) {
        SDL_SetAtomicInt(&device_came, 1);
    }
    return true;
}

static void device_late(void) {
    if (device == NULL && SDL_CompareAndSwapAtomicInt(&device_came, 1, 0) && device_open(0)) {
        port_log("sound: a device was plugged in");
        sound_clock_device();
        SDL_ResumeAudioStreamDevice(device);
    }
}
#endif

/* The device is closed before the program goes away under its thread */
static void finish(void) {
#ifdef ER_HAVE_SDL
    /* (the window's end may have ended all of SDL, the stream with it) */
    if (device != NULL && SDL_WasInit(SDL_INIT_AUDIO) != 0) {
        SDL_DestroyAudioStream(device);
    }
    device = NULL;
#endif
    if (getenv("ER_AUDIO_STATS") != NULL) {
        SoundClockStats s;

        sound_clock_stats(&s);
        port_log("sound: the device asked %llu times for %llu frames, at most %.1f ms apart; the slowest answer took "
                 "%.1f%% of its time, %u were late; %u fallbacks, %u reads waited for",
                 (unsigned long long)s.pulls, (unsigned long long)s.frames, 1000.0 * s.longest_gap, 100.0 * s.busiest, s.late,
                 s.fallbacks, sound_disc_ahead_waits());
    }
    sound_disc_ahead_stop();
    sound_record_close();
    if (wav != NULL) {
        wav_header();
        fclose(wav);
        wav = NULL;
    }
}

/* ---- The port's calls ------------------------------------------------------------------------------------------------------ */
void port_sound_init(int with_device) {
    const char *dump = getenv("ER_AUDIO_DUMP");
    const char *record = getenv("ER_AUDIO_RECORD");
    /* (developers) as on a device, --headless too, but with SDL's driver that plays nothing */
    int only_dummy = getenv("ER_AUDIO_DUMMY") != NULL;
    int on_device = 0;
    uint32_t saved = port_host_float_begin();

    open_image();
    host.iop_ram = port_iop_ram();
    sound_init(&host);
    if (dump != NULL && *dump != 0) {
        wav_open(dump);
    }
    if (record != NULL && *record != 0) {
        if (sound_record_open(record)) {
            port_iop_watch(sound_record_write);
        } else {
            port_log("sound: cannot write %s", record);
        }
    }
#ifdef ER_HAVE_SDL
    /* with --fast the game's time runs ahead of any device's */
    if ((with_device || only_dummy) && !port_options.fast && wav == NULL) {
        on_device = device_open(only_dummy);
        if (!on_device && !only_dummy && SDL_WasInit(SDL_INIT_AUDIO) != 0) {
            SDL_AddEventWatch(device_event, NULL);
        }
    }
#else
    (void)with_device;
    (void)only_dummy;
#endif
    sound_clock_start(on_device, wav != NULL ? wav_write : NULL);
    atexit(finish);
#ifdef ER_HAVE_SDL
    if (on_device) {
        SDL_ResumeAudioStreamDevice(device);
    }
#endif
    port_iop_register(SOUND_IOP_SERVICE, driver);
    port_host_float_end(saved);
}

void port_sound_hold(int on) {
    sound_clock_hold(on);
}

void port_sound_sample(float gain) {
    sound_clock_sample(gain);
}

int port_sound_cue(int which, const void *list, int size) {
    uint32_t saved = port_host_float_begin();
    int done = sound_clock_cue(which, list, size);

    port_host_float_end(saved);
    return done;
}

void port_sound_vblank(void) {
    uint32_t saved = port_host_float_begin();

#ifdef ER_HAVE_SDL
    device_late();
#endif
    sound_clock_vblank(game_frame());
    if (sound_record_on()) {
        sound_clock_enter(game_frame());
        sound_record_vblank(sound_time(), port_vblank_count());
        sound_clock_leave();
    }
    port_host_float_end(saved);
}

/* ---- Save states ------------------------------------------------------------------------------------------------------------- */
static void state_bytes(void *io, void *data, size_t size) {
    port_state_bytes(io, data, size);
}

void port_sound_state(PortStateIo *io) {
    if (io->loading) {
        sound_clock_load_enter();
        sound_state(state_bytes, io);
        sound_record_load();
        sound_clock_load_leave(game_frame());
        return;
    }
    sound_clock_enter(game_frame());
    sound_state(state_bytes, io);
    sound_clock_leave();
}
