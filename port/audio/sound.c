/* The sound as one library (sound.h): the host, the driver's timer and the player's volumes round the driver
   (fsiopsnd.c) and the SPU2 (third_party/ico-audio). */
#include "sound.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "csl.h"
#include "sd.h"
#include "sound_internal.h"
#include "spu2.h"

/* The volumes move in steps of this many frames, a step at most GAIN_STEP: from 0 to 1 in 43 ms */
#define GAIN_FRAMES 32
#define GAIN_ONE 0x10000
#define GAIN_STEP (GAIN_ONE / 64)

/* The synthesizer ports the four sequences play on; the others are the sound effects' */
#define MUSIC_PORTS 4

static const SoundHost *host;
static uint64_t tick_due; /* the driver's next tick, in 1/SOUND_TICK_DEN of a frame */
static int was_running;
static uint64_t ticks;

static int32_t gain_target[SOUND_VOLUMES] = {GAIN_ONE, GAIN_ONE, GAIN_ONE, GAIN_ONE, GAIN_ONE};
static int32_t gain_now[SOUND_VOLUMES] = {GAIN_ONE, GAIN_ONE, GAIN_ONE, GAIN_ONE, GAIN_ONE};

/* ---- The host --------------------------------------------------------------------------------------------------- */
uint8_t *sound_iop_ptr(uint32_t iop_address) {
    return host->iop_ram + (iop_address & (SOUND_IOP_RAM_SIZE - 1));
}

int sound_disc_find(const char *name, uint32_t *lsn, uint32_t *size) {
    return host->disc_find != NULL && host->disc_find(name, lsn, size);
}

int sound_disc_read(uint32_t lsn, uint32_t sectors, void *buffer) {
    return host->disc_read != NULL && host->disc_read(lsn, sectors, buffer);
}

int sound_iop_alloc(int size) {
    return host->iop_alloc != NULL ? host->iop_alloc(size) : 0;
}

void sound_iop_free(int address) {
    if (host->iop_free != NULL) {
        host->iop_free(address);
    }
}

void sound_log(const char *fmt, ...) {
    char line[256];
    va_list args;

    if (host == NULL || host->log == NULL) {
        return;
    }
    va_start(args, fmt);
    vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    host->log(line);
}

/* ---- The volumes ------------------------------------------------------------------------------------------------- */
void sound_set_volume(SoundVolume which, float gain) {
    if ((unsigned)which < SOUND_VOLUMES) {
        gain_target[which] = !(gain > 0.0f) ? 0 : gain >= 1.0f ? GAIN_ONE : (int32_t)lrintf(gain * (float)GAIN_ONE);
    }
}

float sound_get_volume(SoundVolume which) {
    return (unsigned)which < SOUND_VOLUMES ? (float)gain_target[which] / (float)GAIN_ONE : 0.0f;
}

/* Each voice has the volume of the port that keyed it on: after everything that may key one on, as a voice that starts
   with its last owner's volume would be heard */
static void gains_assign(void) {
    int core;
    int v;

    for (core = 0; core < 2; core++) {
        for (v = 0; v < 24; v++) {
            int port = modhsyn_voice_port(core, v);

            spu2_set_voice_gain(core, v, gain_now[port >= 0 && port < MUSIC_PORTS ? SOUND_MUSIC : SOUND_EFFECTS]);
        }
    }
    spu2_set_memin_gain(0, gain_now[SOUND_MOVIE]);
    spu2_set_memin_gain(1, gain_now[SOUND_VOICE]);
}

/* One step of the volumes towards their targets */
static void gains_step(void) {
    int i;

    for (i = 0; i < SOUND_VOLUMES; i++) {
        int32_t left = gain_target[i] - gain_now[i];

        gain_now[i] += left > GAIN_STEP ? GAIN_STEP : left < -GAIN_STEP ? -GAIN_STEP : left;
    }
    gains_assign();
}

/* The next frames at the master volume. The SPU2 cuts a loud mix at 16 bits, and at full volume so do we, to the bit.
   Below it the mix is lowered before it is cut: turned down, a loud moment is whole and not a cut one made quieter. */
static void render_at_master(int16_t *out, int frames) {
    static int32_t wide[GAIN_FRAMES * 2];
    int32_t gain = gain_now[SOUND_MASTER];
    int i;

    if (gain == GAIN_ONE) {
        spu2_render(out, frames);
        return;
    }
    spu2_render_wide(out, wide, frames);
    for (i = 0; i < frames * 2; i++) {
        int64_t v = wide[i] * (int64_t)gain / GAIN_ONE;

        out[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
}

/* ---- The library ----------------------------------------------------------------------------------------------- */
void sound_init(const SoundHost *sound_host) {
    host = sound_host;
    spu2_reset();
    libsd_tables_load();
    sd_reset();
    fsiopsnd_reset();
    tick_due = 0;
    was_running = 0;
    ticks = 0;
}

/* The timer starts with the driver: its first interrupt comes a period later */
static void watch_timer(void) {
    int running = fsiopsnd_running();

    if (running && !was_running) {
        tick_due = spu2_time() * SOUND_TICK_DEN + SOUND_TICK_NUM;
    }
    was_running = running;
}

int sound_call(uint32_t function, const void *send, int send_size, void *receive, int receive_size) {
    int size;

    sd_set_time_now();
    size = fsiopsnd_call(function, send, send_size, receive, receive_size);
    watch_timer();
    gains_assign();
    return size;
}

void sound_render(int16_t *out, int frames) {
    while (frames > 0) {
        uint64_t now = spu2_time();
        int count = GAIN_FRAMES - (int)(now % GAIN_FRAMES);

        if (was_running) {
            /* the first frame at or after the time it falls due */
            uint64_t due = (tick_due + SOUND_TICK_DEN - 1) / SOUND_TICK_DEN;

            if (due <= now) {
                fsiopsnd_tick();
                ticks++;
                tick_due += SOUND_TICK_NUM;
                watch_timer();
                gains_assign();
                continue;
            }
            if (due - now < (uint64_t)count) {
                count = (int)(due - now);
            }
        }
        if (now % GAIN_FRAMES == 0) {
            gains_step();
        }
        if (count > frames) {
            count = frames;
        }
        render_at_master(out, count);
        out += count * 2;
        frames -= count;
    }
}

uint64_t sound_time(void) {
    return spu2_time();
}

void sound_status(SoundStatus *status) {
    int core;
    int v;

    memset(status, 0, sizeof(*status));
    for (core = 0; core < 2; core++) {
        for (v = 0; v < 24; v++) {
            status->voices += spu2_read_reg(core, SPU2_R_VP(v) + SPU2_VP_ENVX) != 0;
        }
    }
    status->notes = fsiopsnd_status(status->sequence, status->stream);
    status->ticks = ticks;
    status->key_ons = sd_key_ons();
}

void sound_state(SoundStateFn bytes, void *user) {
    spu2_state(bytes, user);
    sd_state(bytes, user);
    modmidi_state(bytes, user);
    modhsyn_state(bytes, user);
    fsiopsnd_state(bytes, user);
    SOUND_STATE(tick_due);
    SOUND_STATE(was_running);
    SOUND_STATE(ticks);
}

/* ---- An effect by itself ----------------------------------------------------------------------------------------- */
typedef struct {
    uint8_t *bytes;
    size_t at, size;
    int back;
} Kept;

static void keep(void *user, void *data, size_t size) {
    Kept *k = user;

    if (k->back) {
        memcpy(data, k->bytes + k->at, size);
    } else if (k->bytes != NULL) {
        memcpy(k->bytes + k->at, data, size);
    } else {
        k->size += size;
    }
    k->at += size;
}

/* All of it, the driver's memory with it: the first call sizes, the second fills, those after put back */
static void everything(Kept *k) {
    k->at = 0;
    sound_state(keep, k);
    keep(k, gain_target, sizeof(gain_target));
    keep(k, gain_now, sizeof(gain_now));
    keep(k, host->iop_ram, SOUND_IOP_RAM_SIZE);
}

/* The effects at full volume, everything else silent */
static void effects_only(void) {
    for (int i = 0; i < SOUND_VOLUMES; i++) {
        gain_target[i] = gain_now[i] = i == SOUND_MASTER || i == SOUND_EFFECTS ? GAIN_ONE : 0;
    }
    gains_assign();
}

int sound_effect_alone(const void *list, int size, int16_t *out, int frames, SoundRest *rest) {
    Kept k = {0};
    int32_t reply;

    if (size <= 0 || size > SE_STREAM_SIZE) {
        return 0;
    }
    everything(&k);
    k.bytes = malloc(k.size);
    if (k.bytes == NULL) {
        return 0;
    }
    everything(&k);
    k.back = 1;
    if (rest->frames == NULL || rest->count != frames) {
        free(rest->frames);
        rest->count = frames;
        rest->frames = malloc((size_t)frames * 2 * sizeof(*out));
        if (rest->frames == NULL) {
            free(k.bytes);
            return 0;
        }
        effects_only();
        sound_render(rest->frames, frames);
        everything(&k);
    }
    effects_only();
    memcpy(sound_iop_ptr(SE_STREAM_ADDR), list, (size_t)size);
    sound_call(0x1080, NULL, 0, &reply, sizeof(reply));
    sound_render(out, frames);
    everything(&k);
    free(k.bytes);
    for (int i = 0; i < frames * 2; i++) {
        int alone = out[i] - rest->frames[i];

        out[i] = (int16_t)(alone > 32767 ? 32767 : alone < -32768 ? -32768 : alone);
    }
    return 1;
}

/* ---- SDRDRV.IRX ---------------------------------------------------------------------------------------------------
   The IOP end of libsdr: sceSdRemote runs libsd's calls on the IOP by number. The movie player plays a movie's sound
   through it, on core 0's sound data input; the game also sets core volumes with it. */
int sound_sd_call(int command, const int32_t args[6]) {
    const char *module = sd_trace_module("SDRDRV");
    uint16_t entry = (uint16_t)args[0];
    int result = 0;

    sd_set_time_now();
    switch (command) {
    case 0x8000:
        result = sd_init((int)args[0]);
        break;
    case 0x8010:
        sd_set_param(entry, (uint16_t)args[1]);
        break;
    case 0x8020:
        result = sd_get_param(entry);
        break;
    case 0x8030:
        sd_set_switch(entry, (uint32_t)args[1]);
        break;
    case 0x8040:
        result = (int)sd_get_switch(entry);
        break;
    case 0x8050:
        sd_set_addr(entry, (uint32_t)args[1]);
        break;
    case 0x8060:
        result = (int)sd_get_addr(entry);
        break;
    case 0x8070:
        sd_set_core_attr(entry, (uint16_t)args[1]);
        break;
    case 0x8080:
        result = sd_get_core_attr(entry);
        break;
    case 0x80D0:
        result = sd_voice_trans((int16_t)args[0], (uint16_t)args[1], (uint32_t)args[2], (uint32_t)args[3],
                                (uint32_t)args[4]);
        break;
    case 0x80E0:
        result = sd_block_trans((int16_t)args[0], (uint16_t)args[1], (uint32_t)args[2], (uint32_t)args[3]);
        break;
    case 0x80F0:
        result = sd_voice_trans_status((int16_t)args[0], (int16_t)args[1]);
        break;
    case 0x8100:
        result = (int)sd_block_trans_status((int16_t)args[0], (int16_t)args[1]);
        break;
    case 0xE620:
        break; /* turns SDRDRV's callbacks to the EE on, for transfers' ends the port reports at once */
    default:
        sound_log("sceSdRemote: command 0x%X is not supported", (unsigned)command);
        break;
    }
    sd_trace_module(module);
    return result;
}
