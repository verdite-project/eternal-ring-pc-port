/* libsd for the sound driver and modhsyn (sd.h): the calls go to ico-audio's front end, at the SPU2's present frame.
   From Holyland's port/audio/sd.c (github.com/verdite-project/holyland, MIT); the disc's LIBSD.IRX here is an older
   build ("1600"), compared with KF4's function by function (docs/SOUND.md).

   The sound data input (sceSdBlockTrans in loop mode). The SPU2 reads its input from a ring of two 0x400-byte halves
   (spu2_memin_*); libsd's DMA keeps that ring filled from the caller's IOP ring, which is larger (FSIOPSND's is
   0x10000 bytes), and calls the transfer callback each time it has read one half of the IOP ring. Here the SPU2's
   half-done callback copies the next 0x400 bytes of the IOP ring into the half it finished, and when that read
   completes a half of the IOP ring, the transfer callback runs, as libsd's interrupt handler does. Both rings hold
   0x200 bytes of left samples then 0x200 of right ones, in turn. */
#include "sd.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "sound_internal.h"
#include "spu2.h"
#include "spu2_internal.h"

#define MEMIN_HALF 0x400u

/* ---- The trace ---------------------------------------------------------------------------------- */
static SdTraceFn trace;
static void *trace_user;
static const char *trace_module = "FSIOPSND";

void sd_set_trace(SdTraceFn sink, void *user) {
    trace = sink;
    trace_user = user;
}

const char *sd_trace_module(const char *module) {
    const char *previous = trace_module;

    trace_module = module;
    return previous;
}

static void trace_call(uint32_t result, const char *name, int count, ...) {
    char line[256];
    int at;
    va_list args;
    int i;

    if (trace == NULL) {
        return;
    }
    at = snprintf(line, sizeof(line), "%s %s(", trace_module, name);
    va_start(args, count);
    for (i = 0; i < count; i++) {
        at += snprintf(line + at, sizeof(line) - (size_t)at, i ? ", 0x%x" : "0x%x", va_arg(args, unsigned int));
    }
    va_end(args);
    snprintf(line + at, sizeof(line) - (size_t)at, ") = 0x%x", result);
    trace(trace_user, line);
}

#define TRACE(result, name, ...) trace_call((uint32_t)(result), name, (int)(sizeof((unsigned int[]){__VA_ARGS__}) / sizeof(unsigned int)), __VA_ARGS__)

/* ---- Time ----------------------------------------------------------------------------------------
   The calls happen at the SPU2's present frame. modhsyn waits 21 us between keying a voice on and keying it off, so
   that the SPU2 sees both: here such a key-off, and the calls after it, land two frames after the key-on. */
static uint64_t call_time;
static uint64_t keyed_on_at[2][24];
static uint64_t key_ons;

void sd_set_time_now(void) {
    call_time = spu2_time();
    spu2_sd_set_time(call_time);
}

static void key_timing(uint16_t entry, uint32_t mask) {
    int core = entry & 1;
    int v;

    if ((entry & 0xFF00) == SPU2_SD_SWITCH_KON) {
        for (v = 0; v < 24; v++) {
            if (mask >> v & 1) {
                keyed_on_at[core][v] = call_time + 1; /* 0: never */
                key_ons++;
            }
        }
    } else if ((entry & 0xFF00) == SPU2_SD_SWITCH_KOFF) {
        for (v = 0; v < 24; v++) {
            if ((mask >> v & 1) && keyed_on_at[core][v] != 0 && call_time < keyed_on_at[core][v] + 1) {
                call_time = keyed_on_at[core][v] + 1;
            }
        }
        spu2_sd_set_time(call_time);
    }
}

/* sceSdNote2Pitch's two tables: 0x8000 * 2^(i/12) and 0x8000 * 2^(i/1536), rounded down */
static uint16_t semitone_ratio[12];
static uint16_t fine_ratio[128];

static void note2pitch_init(void) {
    int i;

    for (i = 0; i < 12; i++) {
        semitone_ratio[i] = (uint16_t)(32768.0 * pow(2.0, i / 12.0));
    }
    for (i = 0; i < 128; i++) {
        fine_ratio[i] = (uint16_t)(32768.0 * pow(2.0, i / 1536.0));
    }
}

int sd_init(int flag) {
    TRACE(0, "sceSdInit", (unsigned)flag);
    spu2_sd_init(flag);
    note2pitch_init();
    return 0;
}

void sd_set_param(uint16_t entry, uint16_t value) {
    TRACE(0, "sceSdSetParam", entry, value);
    spu2_sd_set_param(entry, value);
}

uint16_t sd_get_param(uint16_t entry) {
    uint16_t value = spu2_sd_get_param(entry);

    TRACE(value, "sceSdGetParam", entry);
    return value;
}

void sd_set_switch(uint16_t entry, uint32_t value) {
    TRACE(0, "sceSdSetSwitch", entry, value);
    key_timing(entry, value);
    spu2_sd_set_switch(entry, value);
}

uint32_t sd_get_switch(uint16_t entry) {
    uint32_t value = spu2_sd_get_switch(entry);

    TRACE(value, "sceSdGetSwitch", entry);
    return value;
}

void sd_set_addr(uint16_t entry, uint32_t value) {
    TRACE(0, "sceSdSetAddr", entry, value);
    spu2_sd_set_addr(entry, value);
}

uint32_t sd_get_addr(uint16_t entry) {
    uint32_t value = spu2_sd_get_addr(entry);

    TRACE(value, "sceSdGetAddr", entry);
    return value;
}

void sd_set_core_attr(uint16_t entry, uint16_t value) {
    TRACE(0, "sceSdSetCoreAttr", entry, value);
    spu2_sd_set_core_attr(entry, value);
}

uint16_t sd_get_core_attr(uint16_t entry) {
    uint16_t value = spu2_sd_get_core_attr(entry);

    TRACE(value, "sceSdGetCoreAttr", entry);
    return value;
}

int sd_set_effect_attr(int core, const spu2_sd_effect_attr *attr) {
    int result = spu2_sd_set_effect_attr(core, attr);

    TRACE(result, "sceSdSetEffectAttr", (unsigned)core, (unsigned)attr->mode, (unsigned)(uint16_t)attr->depth_L,
          (unsigned)(uint16_t)attr->depth_R, (unsigned)attr->delay, (unsigned)attr->feedback);
    return result;
}

/* The tables' product, two octaves below the result, shifted down with rounding to the octave. (A fine of -128 or less
   makes the module read outside its tables; the synthesizer never asks for one.) */
uint16_t sd_note2pitch(uint16_t centre_note, uint16_t centre_fine, uint16_t note, int16_t fine) {
    int32_t f = fine + centre_fine;
    int32_t semitones = f >= 0 ? f / 128 : -((127 - f) / 128);
    int32_t n = (int16_t)(note + semitones - centre_note);
    int32_t octave = (n >= 0 ? n / 12 : -((11 - n) / 12)) - 2;
    int32_t r = (int32_t)((uint32_t)semitone_ratio[n - (octave + 2) * 12] * fine_ratio[f - semitones * 128] >> 16);

    if (octave < 0) {
        int shift = octave < -31 ? 31 : -octave;

        r = (int32_t)(((uint32_t)r + (1u << (shift - 1))) >> shift);
    } else {
        r = 0x3FFF; /* two octaves up or more: the SPU2's limit */
    }
    TRACE((uint16_t)r, "sceSdNote2Pitch", centre_note, centre_fine, note, (unsigned)(uint16_t)fine);
    return (uint16_t)r;
}

/* sceSdClearEffectWorkArea: zeroes the work area of effect mode `mode` below the core's end
   address, by DMA on `channel` (done at once here). */
int sd_clear_effect_work_area(int core, int channel, int mode) {
    static const uint8_t zero[1024];
    const spu2_reverb_preset *preset;
    uint32_t end;
    uint32_t start;
    uint32_t done;

    TRACE(0, "sceSdClearEffectWorkArea", (unsigned)core, (unsigned)channel, (unsigned)mode);
    (void)channel;
    core &= 1;
    if (mode < 0 || mode > 9) {
        return -1;
    }
    preset = spu2_reverb_get_preset(mode);
    if (preset == NULL || preset->size == 0) {
        return 0;
    }
    end = ((uint32_t)(spu2_shadow(core, SPU2_R_EEA) & 0xF) << 17) | 0x1FFFFu;
    start = end + 1u - preset->size;
    for (done = 0; done < preset->size; done += sizeof zero) {
        uint32_t n = preset->size - done < sizeof zero ? preset->size - done : (uint32_t)sizeof zero;

        spu2_dma_write(start + done, zero, n);
    }
    return 0;
}

/* ---- Voice transfers ------------------------------------------------------------------------- */
int sd_voice_trans(int channel, uint16_t mode, uint32_t iop, uint32_t spu, uint32_t size) {
    uint32_t rounded = (size + 63u) & ~63u;
    int result;

    channel &= 1;
    if (iop + rounded > SOUND_IOP_RAM_SIZE) {
        rounded = SOUND_IOP_RAM_SIZE - iop;
    }
    result = spu2_sd_voice_trans(channel, mode, sound_iop_ptr(iop), spu, rounded);
    TRACE(result < 0 ? (uint32_t)result : size, "sceSdVoiceTrans", (unsigned)channel, mode, iop, spu, size);
    return result < 0 ? result : (int)size;
}

/* flag 0 polls, 1 waits. A poll of a busy channel finishes the transfer: the game would otherwise
   spin on it at one EE time, which does not move while it does (the IOP's DMA would have finished
   it in well under a frame). */
int sd_voice_trans_status(int channel, int flag) {
    channel &= 1;
    if (spu2_voice_trans_busy(channel)) {
        spu2_voice_trans_wait(channel);
    }
    TRACE(1, "sceSdVoiceTransStatus", (unsigned)channel, (unsigned)flag);
    return 1;
}

/* ---- The sound data input --------------------------------------------------------------------- */
typedef struct {
    int running;
    uint32_t ring;           /* the IOP ring's address and size */
    uint32_t size;
    uint32_t read;           /* the next byte of the IOP ring the DMA reads */
    int half;                /* the half of the IOP ring being read (libsd's BlockTransBuff) */
    uint8_t memin[2 * MEMIN_HALF];
    sd_trans_callback callback;
} AutoDma;

static AutoDma auto_dma[2];

/* Reads the next 0x400 bytes of the IOP ring into a half of the SPU2's ring. */
static void dma_fill(AutoDma *dma, int memin_half) {
    memcpy(dma->memin + memin_half * MEMIN_HALF, sound_iop_ptr(dma->ring + dma->read), MEMIN_HALF);
    dma->read += MEMIN_HALF;
    if (dma->read % (dma->size / 2) == 0) {
        dma->half ^= 1;
        if (dma->read == dma->size) {
            dma->read = 0;
        }
        if (dma->callback != NULL) {
            sd_set_time_now();
            dma->callback(NULL);
        }
    }
}

static void memin_done(int core, int half, void *user) {
    AutoDma *dma = &auto_dma[core];

    (void)user;
    if (dma->running) {
        dma_fill(dma, half);
    }
}

int sd_block_trans(int channel, uint16_t mode, uint32_t iop, uint32_t size) {
    AutoDma *dma = &auto_dma[channel & 1];
    int core = channel & 1;

    TRACE(0, "sceSdBlockTrans", (unsigned)channel, mode, iop, size);
    if ((mode & 3) == SD_TRANS_STOP) {
        dma->running = 0;
        spu2_memin_stop(core);
        return 0;
    }
    if ((mode & 3) != SD_TRANS_WRITE || !(mode & SD_TRANS_LOOP) || size < 2 * MEMIN_HALF ||
        size % (2 * MEMIN_HALF) != 0) {
        /* one-shot and read transfers: nothing in the game makes any */
        return -1;
    }
    dma->ring = iop;
    dma->size = size;
    dma->read = 0;
    dma->half = 0;
    dma->running = 1;
    dma_fill(dma, 0);
    dma_fill(dma, 1);
    spu2_memin_start(core, dma->memin, memin_done, NULL);
    return 0;
}

uint32_t sd_block_trans_status(int channel, int flag) {
    AutoDma *dma = &auto_dma[channel & 1];

    uint32_t status = 0;

    if (dma->running) {
        /* the IOP DMA's MADR: the next byte of the ring it reads (the movie player keeps its writes
           behind it) */
        status = ((uint32_t)dma->half << 24) | ((dma->ring + dma->read) & 0xFFFFFFu);
    }
    TRACE(status, "sceSdBlockTransStatus", (unsigned)channel, (unsigned)flag);
    return status;
}

void sd_set_trans_callback(int channel, sd_trans_callback callback) {
    TRACE(0, "sceSdSetTransCallback", (unsigned)channel, callback != NULL);
    auto_dma[channel & 1].callback = callback;
}

void sd_reset(void) {
    memset(auto_dma, 0, sizeof(auto_dma));
    memset(keyed_on_at, 0, sizeof(keyed_on_at));
    call_time = 0;
    key_ons = 0;
}

uint64_t sd_key_ons(void) {
    return key_ons;
}

void sd_state(SoundStateFn bytes, void *user) {
    SOUND_STATE(auto_dma);
    SOUND_STATE(call_time);
    SOUND_STATE(keyed_on_at);
    SOUND_STATE(key_ons);
    spu2_sd_state(bytes, user);
    note2pitch_init(); /* (a state loaded before the game started the sound finds the tables empty) */
}
