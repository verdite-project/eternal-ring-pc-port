/* A movie's sound (movie_sound.h). */
#include "movie_sound.h"

#include <string.h>

#include "port/iop.h"
#include "port/platform.h"
#include "port/sound_iop.h"

/* The IOP's heap (port/sdk/sif.c), as the game's SDK declares it */
int sceSifAllocIopHeap(int size);
int sceSifFreeIopHeap(int address);

#define RING_BYTES 0x20000u      /* 0.7 s: how long the game may stand still before the sound repeats itself */
#define RING_BYTES_LEAST 0x6000u /* the game's own */

/* libsd's calls and names (libsd.h's), as the game's player uses them */
#define SD_SET_PARAM 0x8010
#define SD_BLOCK_TRANS 0x80E0
#define SD_BLOCK_TRANS_STATUS 0x8100
#define SD_TRANS_LOOP 0x10
#define SD_TRANS_STOP 2
#define INPUT_LEFT_0 0xF80 /* the sound input's volume in core 0's mix; 0x1080 the right's */
#define INPUT_RIGHT_0 0x1080
#define FULL 0x7FFF
#define FADE_STEPS 4 /* vblanks */

/* The SPU2 has up to two blocks of its own it has taken and not played; one and a half as a rule */
#define SPU_AHEAD_BYTES (MOVIE_SOUND_BLOCK * 3 / 2)
/* Below this a sample is not heard: the recordings' last second is noise of a few steps */
#define SILENCE 16

static int sd(int command, int32_t a, int32_t b, int32_t c, int32_t d) {
    const int32_t args[6] = {a, b, c, d, 0, 0};

    return port_sd_remote(command, args);
}

static void set_volume(int volume) {
    (void)sd(SD_SET_PARAM, INPUT_LEFT_0, volume, 0, 0);
    (void)sd(SD_SET_PARAM, INPUT_RIGHT_0, volume, 0, 0);
}

/* Where in a block of sound the last sample that can be heard ends, in bytes of both channels; 0: none */
static uint32_t heard_until(const uint8_t *block) {
    for (uint32_t i = MOVIE_SOUND_BLOCK / 4; i > 0; i--) {
        for (uint32_t channel = 0; channel < 2; channel++) {
            const uint8_t *p = block + channel * (MOVIE_SOUND_BLOCK / 2) + (i - 1) * 2;
            int sample = (int16_t)(p[0] | p[1] << 8);

            if (sample > SILENCE || sample < -SILENCE) {
                return i * 4;
            }
        }
    }
    return 0;
}

/* Puts the next `size` bytes (whole blocks) at the ring's writing end */
static void put(MovieSound *s, uint32_t size) {
    while (size != 0) {
        uint32_t at = (uint32_t)((s->written + s->lost) % s->size);
        uint32_t run = s->size - at < size ? s->size - at : size;
        uint8_t *to = port_iop_ram() + s->ring + at;
        uint32_t got = s->end < 0 ? (uint32_t)movie_stream_sound(s->stream, to, run) : 0;

        if (got < run) {
            if (s->end < 0) {
                s->end = s->written + got;
            }
            memset(to + got, 0, run - got);
        }
        port_iop_written(s->ring + at, run);
        for (uint32_t i = 0; i < got; i += MOVIE_SOUND_BLOCK) {
            uint32_t heard = heard_until(to + i);

            if (heard != 0) {
                s->end_heard = s->written + i + heard;
            }
        }
        s->written += run;
        size -= run;
    }
}

void movie_sound_start(MovieSound *s, MovieStream *stream) {
    MovieInfo info;
    int ring = 0;
    uint32_t size;

    memset(s, 0, sizeof(*s));
    s->stream = stream;
    s->end = -1;
    movie_stream_info(stream, &info);
    if (!info.has_sound) {
        return;
    }
    for (size = RING_BYTES; size >= RING_BYTES_LEAST; size -= size / 4 / MOVIE_SOUND_BLOCK * MOVIE_SOUND_BLOCK) {
        ring = sceSifAllocIopHeap((int)size);
        if (ring > 0) {
            break;
        }
    }
    if (ring <= 0) {
        port_log("movie: no IOP memory for its sound");
        return;
    }
    s->ring = (uint32_t)ring;
    s->size = size;
    put(s, size);
    /* the game's own settings (MovieAudio_Start): the input at full volume into core 0's mix, that into core 1, and
       both cores' voices out of it */
    s->volume = FULL;
    set_volume(FULL);
    (void)sd(SD_SET_PARAM, 0xD81, FULL, 0, 0);
    (void)sd(SD_SET_PARAM, 0xE81, FULL, 0, 0);
    (void)sd(SD_SET_PARAM, 0x800, 0xC0, 0, 0);
    (void)sd(SD_SET_PARAM, 0x801, 0xC, 0, 0);
    (void)sd(SD_BLOCK_TRANS, 0, SD_TRANS_LOOP, ring, (int32_t)size);
}

void movie_sound_feed(MovieSound *s) {
    uint32_t status, at;
    int64_t room;

    if (s->size == 0) {
        return;
    }
    status = (uint32_t)sd(SD_BLOCK_TRANS_STATUS, 0, 0, 0, 0) & 0xFFFFFFu;
    if (status < s->ring || status > s->ring + s->size) {
        return; /* nothing plays it (port/standin/sound_none.c) */
    }
    at = (status - s->ring) % s->size;
    s->read += (at + s->size - s->read_at) % s->size;
    s->read_at = at;
    if (s->read > s->written + s->lost) {
        /* the game stood still: the sound goes on from where it was, not from where it would be */
        int64_t old = s->read - (s->written + s->lost);

        s->lost += (old + MOVIE_SOUND_BLOCK - 1) / MOVIE_SOUND_BLOCK * MOVIE_SOUND_BLOCK;
    }
    /* a block is left free, so that a full ring and an empty one are not the same */
    room = (int64_t)s->size - MOVIE_SOUND_BLOCK - (s->written + s->lost - s->read);
    if (room >= (int64_t)MOVIE_SOUND_BLOCK) {
        put(s, (uint32_t)(room / MOVIE_SOUND_BLOCK * MOVIE_SOUND_BLOCK));
    }
}

int64_t movie_sound_samples(const MovieSound *s) {
    int64_t played = s->read - s->lost - SPU_AHEAD_BYTES;

    if (s->read == 0) {
        return -1;
    }
    return played > 0 ? played / MOVIE_SOUND_FRAME_BYTES : 0;
}

int movie_sound_goes_on(const MovieSound *s) {
    return s->read != 0 && s->read - s->lost < s->end_heard;
}

int movie_sound_fade(MovieSound *s) {
    if (s->size == 0 || s->volume == 0) {
        return 0;
    }
    s->volume -= FULL / FADE_STEPS;
    if (s->volume < FULL / FADE_STEPS) {
        s->volume = 0;
    }
    set_volume(s->volume);
    return 1;
}

void movie_sound_stop(MovieSound *s) {
    if (s->size == 0) {
        return;
    }
    /* as MovieAudio_Reset: both cores silent, both inputs stopped (Sound_ResetSpuAndReinit brings the volumes back) */
    (void)sd(SD_SET_PARAM, 0x980, 0, 0, 0);
    (void)sd(SD_SET_PARAM, 0xA80, 0, 0, 0);
    (void)sd(SD_SET_PARAM, 0x981, 0, 0, 0);
    (void)sd(SD_SET_PARAM, 0xA81, 0, 0, 0);
    (void)sd(SD_BLOCK_TRANS, 0, SD_TRANS_STOP, 0, 0);
    (void)sd(SD_BLOCK_TRANS, 1, SD_TRANS_STOP, 0, 0);
    (void)sceSifFreeIopHeap((int)s->ring);
    s->size = 0;
}
