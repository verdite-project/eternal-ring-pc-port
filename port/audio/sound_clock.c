/* The sound's two clocks (sound_clock.h) */
#include "sound_clock.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "sound_thread.h"

#define CHUNK 512
/* The device is gone when this many vblanks pass (half a second of the game's time) without its asking, and this many
   seconds: after a pause the game may run a burst of vblanks at once */
#define SILENT_VBLANKS 30
#define SILENT_SECONDS 0.25

static SoundLock lock = SOUND_LOCK_INIT;
static SoundSink sink;
static int has_device;
static int device_clock;
static int silent_vblanks;
static double last_pull;
static int64_t offset; /* the sound's frame at the game's frame 0 */
static SoundClockStats counts;
#define FADE 480 /* frames: 10 ms */
static int16_t tail[FADE * 2]; /* what the sound before a load would have gone on with */
static int tail_left;
static int held;
static int fade = FADE; /* FADE: as loud as it is; 0: silent */

static double now_seconds(void) {
#ifdef _WIN32
    LARGE_INTEGER ticks;
    LARGE_INTEGER rate;

    QueryPerformanceCounter(&ticks);
    QueryPerformanceFrequency(&rate);
    return (double)ticks.QuadPart / (double)rate.QuadPart;
#else
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
#endif
}

/* The sound's next frames; after a save state was loaded the sound before it runs out over the first of them */
static void make(int16_t *out, int frames) {
    sound_render(out, frames);
    for (int i = 0; i < frames && tail_left > 0; i++, tail_left--) {
        const int16_t *old = tail + (FADE - tail_left) * 2;

        for (int side = 0; side < 2; side++) {
            out[2 * i + side] = (int16_t)((old[side] * tail_left + out[2 * i + side] * (FADE - tail_left)) / FADE);
        }
    }
}

/* On the game's clock: makes the sound up to its present time */
static void catch_up(uint64_t game_frame) {
    static int16_t chunk[CHUNK * 2];
    int64_t left = (int64_t)game_frame + offset - (int64_t)sound_time();

    while (left > 0) {
        int n = left < CHUNK ? (int)left : CHUNK;

        make(chunk, n);
        if (sink != NULL) {
            sink(chunk, n);
        }
        left -= n;
    }
}

void sound_clock_start(int with_device, SoundSink to) {
    sound_lock(&lock);
    sink = to;
    has_device = device_clock = with_device;
    silent_vblanks = 0;
    last_pull = now_seconds();
    offset = 0;
    tail_left = 0;
    memset(&counts, 0, sizeof(counts));
    sound_unlock(&lock);
}

void sound_clock_device(void) {
    sound_lock(&lock);
    has_device = 1;
    sound_unlock(&lock);
}

void sound_clock_vblank(uint64_t game_frame) {
    sound_lock(&lock);
    if (device_clock && ++silent_vblanks > SILENT_VBLANKS && now_seconds() - last_pull > SILENT_SECONDS) {
        device_clock = 0;
        offset = (int64_t)sound_time() - (int64_t)game_frame;
        counts.fallbacks++;
    }
    if (!device_clock) {
        catch_up(game_frame);
    }
    sound_unlock(&lock);
}

void sound_clock_enter(uint64_t game_frame) {
    sound_lock(&lock);
    if (!device_clock) {
        catch_up(game_frame);
    }
}

void sound_clock_leave(void) {
    sound_unlock(&lock);
}

/* ---- The menu's sounds: the game's effects, made while its sound stands still ----------------------------------------- */
#define CUE_FRAMES SOUND_RATE /* the longest */
static struct {
    int16_t *frames;
    int count; /* 0: not made in this hold */
} cues[SOUND_CUES];
static SoundRest cue_rest;
static int making; /* the volumes are not the player's meanwhile (sound_effect_alone) */
static struct {
    int which, at, left; /* left: frames until it is silent, when another one has begun; FADE: it goes on */
} sounding[SOUND_CUES];

/* The sound's, unused while it is held: no lock, so that the device goes on meanwhile */
static void make_cue(int which, const void *list, int size) {
    int16_t *to = cues[which].frames;
    int count = CUE_FRAMES;

    if (to == NULL) {
        to = cues[which].frames = malloc(CUE_FRAMES * 2 * sizeof(*to));
    }
    if (to == NULL || !sound_effect_alone(list, size, to, CUE_FRAMES, &cue_rest)) {
        return;
    }
    while (count > FADE && to[2 * count - 1] == 0 && to[2 * count - 2] == 0) {
        count--;
    }
    for (int i = 0; i < FADE; i++) { /* (one that is longer) */
        to[2 * (count - 1 - i)] = (int16_t)(to[2 * (count - 1 - i)] * i / FADE);
        to[2 * (count - 1 - i) + 1] = (int16_t)(to[2 * (count - 1 - i) + 1] * i / FADE);
    }
    cues[which].count = count;
}

int sound_clock_cue(int which, const void *list, int size) {
    int ready;
    int free_one = 0;

    sound_lock(&lock);
    if (!held || !device_clock || (unsigned)which >= SOUND_CUES) {
        sound_unlock(&lock);
        return 1;
    }
    if (fade > 0) {
        sound_unlock(&lock);
        return 0;
    }
    ready = cues[which].count > 0;
    for (int i = 0; i < SOUND_CUES && !ready; i++) {
        if (sounding[i].which == which) { /* (from before this hold: its frames are made anew) */
            sounding[i].left = 0;
        }
    }
    making = !ready;
    sound_unlock(&lock);
    if (!ready) {
        make_cue(which, list, size);
    }
    sound_lock(&lock);
    making = 0;
    for (int i = 0; i < SOUND_CUES; i++) {
        sounding[i].left -= sounding[i].left == FADE;
        free_one = sounding[i].left < sounding[free_one].left ? i : free_one;
    }
    sounding[free_one].which = which;
    sounding[free_one].at = 0;
    sounding[free_one].left = cues[which].count > 0 ? FADE : 0;
    sound_unlock(&lock);
    return 1;
}

static void add_cues(int16_t *out, int frames) {
    static float gain, wanted;

    if (!making) {
        wanted = sound_get_volume(SOUND_MASTER) * sound_get_volume(SOUND_EFFECTS);
    }
    for (int i = 0; i < frames; i++) {
        gain += (wanted - gain) * 0.01f;
        for (int k = 0; k < SOUND_CUES; k++) {
            const int16_t *from;

            if (sounding[k].left <= 0) {
                continue;
            }
            from = cues[sounding[k].which].frames + 2 * sounding[k].at;
            for (int side = 0; side < 2; side++) {
                float all = (float)out[2 * i + side] + (float)from[side] * gain * (float)sounding[k].left / FADE;

                out[2 * i + side] = (int16_t)(all > 32767.0f ? 32767.0f : all < -32768.0f ? -32768.0f : all);
            }
            sounding[k].left -= sounding[k].left < FADE;
            if (++sounding[k].at >= abs(cues[sounding[k].which].count)) {
                sounding[k].left = 0;
            }
        }
    }
}

void sound_clock_hold(int on) {
    sound_lock(&lock);
    if (on && !held) { /* (another place's effects may be loaded by now) */
        for (int i = 0; i < SOUND_CUES; i++) {
            if (cues[i].count > 0) {
                cues[i].count = -cues[i].count; /* one that still sounds has its frames until it is made anew */
            }
        }
        free(cue_rest.frames);
        memset(&cue_rest, 0, sizeof(cue_rest));
    }
    held = on;
    sound_unlock(&lock);
}

/* ---- The volumes' sample: a fifth, made here ------------------------------------------------------------------------- */
#define TONE_LEVEL 0.16f        /* of full scale at gain 1, about as loud as the game's effects */
#define TONE_RISE (1.0f / 240)  /* 5 ms */
#define TONE_FALL 0.99965f      /* a frame: to a hundredth in 0.27 s */
#define TONE_END 0.003f
static struct {
    int rising;
    float loud, gain, gain_wanted;
    float phase; /* of the note an octave under the lower one, whole turns: 0 to 1 */
} tone;

void sound_clock_sample(float gain) {
    sound_lock(&lock);
    if (held) {
        tone.rising = 1;
        tone.gain_wanted = gain;
        if (tone.loud <= 0.0f) {
            tone.gain = gain;
            tone.phase = 0.0f;
        }
    }
    sound_unlock(&lock);
}

static void add_tone(int16_t *out, int frames) {
    for (int i = 0; i < frames && (tone.rising || tone.loud > 0.0f); i++) {
        float turn = 6.2831853f * tone.phase, value;

        if (tone.rising) {
            tone.loud += TONE_RISE;
            tone.rising = tone.loud < 1.0f;
        } else {
            tone.loud = tone.loud > TONE_END ? tone.loud * TONE_FALL : 0.0f;
        }
        tone.gain += (tone.gain_wanted - tone.gain) * 0.01f;
        value = (sinf(2.0f * turn) + 0.5f * sinf(3.0f * turn) + 0.2f * sinf(4.0f * turn)) * tone.loud * tone.gain *
                TONE_LEVEL * 32767.0f;
        for (int side = 0; side < 2; side++) {
            float all = (float)out[2 * i + side] + value;

            out[2 * i + side] = (int16_t)(all > 32767.0f ? 32767.0f : all < -32768.0f ? -32768.0f : all);
        }
        tone.phase += 220.0f / (float)SOUND_RATE;
        tone.phase -= tone.phase >= 1.0f ? 1.0f : 0.0f;
    }
}

/* The next frames of the sound, or of the fade to silence, or silence. How many were made. */
static int render(int16_t *out, int frames) {
    if (held && fade == 0) {
        memset(out, 0, (size_t)frames * 2 * sizeof(*out));
        return frames;
    }
    if (held && frames > fade) {
        frames = fade; /* (the sound after it is kept for later) */
    }
    make(out, frames);
    for (int i = 0; i < frames && (held || fade < FADE); i++) {
        fade += held ? -1 : 1;
        out[2 * i] = (int16_t)(out[2 * i] * fade / FADE);
        out[2 * i + 1] = (int16_t)(out[2 * i + 1] * fade / FADE);
    }
    return frames;
}

void sound_clock_pull(int16_t *out, int frames) {
    double start = now_seconds();
    double busy;
    int all = frames;

    sound_lock(&lock);
    if (counts.pulls > 0 && start - last_pull > counts.longest_gap) {
        counts.longest_gap = start - last_pull;
    }
    sound_unlock(&lock);
    /* a chunk at a time, so that a call of the game's never waits long */
    while (frames > 0) {
        int n = frames < CHUNK ? frames : CHUNK;

        sound_lock(&lock);
        silent_vblanks = 0;
        last_pull = start;
        device_clock = has_device;
        n = render(out, n);
        add_tone(out, n);
        add_cues(out, n);
        sound_unlock(&lock);
        out += n * 2;
        frames -= n;
    }
    busy = all > 0 ? (now_seconds() - start) * SOUND_RATE / all : 0.0;
    sound_lock(&lock);
    counts.pulls++;
    counts.frames += (uint64_t)all;
    counts.late += busy > 1.0;
    if (busy > counts.busiest) {
        counts.busiest = busy;
    }
    sound_unlock(&lock);
}

void sound_clock_stats(SoundClockStats *stats) {
    sound_lock(&lock);
    *stats = counts;
    stats->device_clock = device_clock;
    sound_unlock(&lock);
}

void sound_clock_load_enter(void) {
    static int16_t next[FADE * 2];

    sound_lock(&lock);
    make(next, FADE);
    memcpy(tail, next, sizeof(tail));
    tail_left = held ? 0 : FADE;
}

void sound_clock_load_leave(uint64_t game_frame) {
    offset = (int64_t)sound_time() - (int64_t)game_frame;
    sound_unlock(&lock);
}
