/* FSIOPSND, FromSoftware's sound driver on the IOP (RPC service 0x1010), on the PC.

   From Holyland's port/audio/fsiopsnd.c (github.com/verdite-project/holyland, MIT), written from King's Field IV's
   build of the driver; Eternal Ring's is an earlier one, and what it does otherwise was read off the disc's
   FSIOPSND.IRX, which kept its symbol table: the names below are its own. docs/SOUND.md has the commands.

   It drives Sony's CSL modules (csl.h) and libsd (sd.h): sequences on four MIDI ports, a synthesizer with sixteen
   ports fed by the sequences and by the game's sound-effect messages, and streams from the disc on each core's sound
   data input.

   The IOP ran it as threads; here each thread is the code it ran between two waits, run when the PS2 would have woken
   it, all on the SPU2's time:
   - the RPC thread: fsiopsnd_call, at the present frame;
   - the tick thread: woken by a hardware timer, it runs the sequencer, the synthesizer and the song ends
     (fsiopsnd_tick, called from sound_render at the frames where the timer falls due);
   - the stream thread: woken by the sound data input each time it has read half of a stream's ring, it refills that
     half from the disc (ads_proc, from inside the SPU2's render);
   - the stream set-up thread: one pass each time the game polls 0x30B0 (ads_set_proc).

   The replies are the PS2's, the IOP addresses given to the game included in kind: the driver's two buffers sit in IOP
   memory below the heap. */
#include <string.h>

#include "csl.h"
#include "sd.h"
#include "sound_internal.h"

/* What the driver tells both modules its period is, and what they count time by. Its timer's true period, 66 lines of
   the video signal (SOUND_TICK_NUM / SOUND_TICK_DEN frames), is 0.7% longer: the music is that much slower than
   written, on the PS2 and here. */
#define TICK_USEC 4167

/* The driver's buffers, whose addresses the game is given and sends data to: any place the IOP's heap does not use */
#define SE_STREAM_ADDR 0xF0000u /* gSeStreamBf: the sound-effect messages */
#define SE_STREAM_SIZE 0x400
#define PACKET_ADDR 0xF0400u /* gPacket: headers and sequences on their way to a heap block */
#define PACKET_SIZE 0x4000

/* seqState: the low nibble is the port's state, 0x10 makes its pans centre */
enum { SEQ_EMPTY, SEQ_STOPPED, SEQ_PLAYING, SEQ_PAUSED };
#define SEQ_STATE_MASK 0x0F
#define SEQ_FORCE_MONO 0x10

enum { TICK_BLOCKED, TICK_RUN, TICK_QUIT };

/* ---- Streams (.ADS data: "SShd", a 0x28-byte header, then the samples) ---------------------------------------- */
enum {
    ADS_CLOSED = 0,
    ADS_OPENED = 1,
    ADS_PRESET = 2, /* both halves of the ring are full */
    ADS_PLAYING = 3,
    ADS_STOPPED = 4,
    ADS_PAUSED = 5,
    ADS_HDRDONE = 6,
};
#define ADS_ASYNC 0x10
#define ADS_SET_PENDING (ADS_ASYNC | ADS_OPENED)
#define ADS_SET_PRELOAD (ADS_ASYNC | ADS_HDRDONE)

#define ADSF_PAUSE_REQ 0x0001
#define ADSF_VOL_REQ 0x0002
#define ADSF_STOP_REQ 0x0004
#define ADSF_LOOP 0x0080
#define ADSF_DRAIN 0x0100
#define ADSF_HALF_DONE 0x8000

typedef struct {
    uint8_t header[0x28]; /* format at +8, sample rate +0xC, channels +0x10, body size at +0x24 */
    uint32_t buf;         /* the ring's IOP address: two halves of `half` bytes */
    int32_t half;
    int32_t pos;          /* body bytes read so far */
    uint32_t lsn;         /* the header's sector; the body starts at the next one */
    int32_t state;
    int32_t flags;
    uint16_t volL;
    uint16_t volR;
} Ads;

static int32_t ads_body_size(const Ads *a) {
    int32_t v;

    memcpy(&v, a->header + 0x24, 4);
    return v;
}

/* ---- The driver's state (FSIOPSND's gSndMng and the rest of its .bss) ------------------------ */
static struct {
    CslCtx midiCtx;
    CslBuffGrp midiGrp[2];
    CslBuffCtx midiIn[8];
    CslBuffCtx midiOut[4];
    MidiEnv midiPort[4];
    int32_t loopCount[4]; /* -1: stop at the end; 0: loop for ever; n: n more plays */
    uint8_t seqState[4];

    CslCtx hsynCtx;
    CslBuffGrp hsynGrp[1];
    CslBuffCtx hsynIn[32];
    HSynEnv hsynPort[16];
    CslMidiStream stream[16];

    uint64_t notes;   /* note-ons the sequences sent so far (for sound_status) */
    int initialised;  /* the timer is running */
    int tickState;
    int adsDrainChannel; /* the stream thread is waiting out a channel's last half (-1: not) */
    int adsLast;         /* the channel it served last */
    int adsSetThread;    /* the set-up thread exists */
    int adsSetActive;    /* and has not exited */
    uint16_t masterVol;
    uint16_t stereo;

    Ads ads[2];
    HSynVoiceStat voiceStat; /* gVoiStat */
    uint8_t rpcArg[0x100];   /* gRpcArg: what the call sent */
    int32_t ret;
} w;

static uint8_t *ads_half(const Ads *a, int index) {
    return sound_iop_ptr(a->buf + (uint32_t)(a->half * index));
}

/* The body's next n bytes into the ring */
static void ads_read(Ads *a, uint8_t *out, int32_t n) {
    uint8_t sector[SOUND_SECTOR_SIZE];

    while (n > 0) {
        uint32_t lsn = a->lsn + 1 + (uint32_t)a->pos / SOUND_SECTOR_SIZE;
        uint32_t offset = (uint32_t)a->pos % SOUND_SECTOR_SIZE;
        uint32_t chunk;

        if (offset == 0 && (uint32_t)n >= SOUND_SECTOR_SIZE) {
            chunk = (uint32_t)n / SOUND_SECTOR_SIZE * SOUND_SECTOR_SIZE;
            if (!sound_disc_read(lsn, chunk / SOUND_SECTOR_SIZE, out)) {
                sound_log("FSIOPSND: a stream's sectors at %u could not be read", (unsigned)lsn);
                memset(out, 0, chunk);
            }
        } else {
            chunk = SOUND_SECTOR_SIZE - offset;
            if (chunk > (uint32_t)n) {
                chunk = (uint32_t)n;
            }
            if (!sound_disc_read(lsn, 1, sector)) {
                sound_log("FSIOPSND: a stream's sector at %u could not be read", (unsigned)lsn);
                memset(sector, 0, sizeof(sector));
            }
            memcpy(out, sector + offset, chunk);
        }
        a->pos += (int32_t)chunk;
        out += chunk;
        n -= (int32_t)chunk;
    }
}

/* ---- The tick ----------------------------------------------------------------------------------- */
/* After the sequencer and synthesizer: a song that reached its end stops, or starts again */
static void fsSnd_ATick(void) {
    int port;

    w.tickState = TICK_BLOCKED;
    for (port = 3; port >= 0; port--) {
        int ended = (w.midiPort[port].status & MIDI_ST_DATAEND) != 0;

        if (w.loopCount[port] != -1) {
            if (!ended) {
                continue;
            }
            if (w.loopCount[port] == 1) {
                sceMidi_MidiPlaySwitch(&w.midiCtx, (unsigned)port, 0);
                w.seqState[port] = (uint8_t)((w.seqState[port] & 0xF0) | SEQ_STOPPED);
                w.loopCount[port] = -1;
            } else {
                sceMidi_SelectMidi(&w.midiCtx, (unsigned)port, 0);
                sceMidi_MidiSetLocation(&w.midiCtx, (unsigned)port, 0);
                sceMidi_MidiPlaySwitch(&w.midiCtx, (unsigned)port, 1);
                if (w.loopCount[port] >= 2) {
                    w.loopCount[port]--;
                }
            }
        } else if ((w.seqState[port] & SEQ_STATE_MASK) == SEQ_PLAYING && ended) {
            w.seqState[port] = (uint8_t)((w.seqState[port] & 0xF0) | SEQ_STOPPED);
        }
    }
    w.tickState = TICK_RUN;
}

int fsiopsnd_running(void) {
    return w.initialised;
}

/* One interrupt of the driver's timer: it wakes the tick thread only while the state is RUN */
void fsiopsnd_tick(void) {
    if (w.tickState == TICK_QUIT) {
        w.initialised = 0;
        return;
    }
    if (w.tickState != TICK_RUN) {
        return;
    }
    sd_set_time_now();
    sceMidi_ATick(&w.midiCtx);
    sceHSyn_ATick(&w.hsynCtx);
    fsSnd_ATick();
}

/* modmidi's channel-message callbacks: pans are centred when the output is mono or the port is
   marked for it */
static uint32_t chMsgFilter(int port, uint32_t msg) {
    if ((msg & 0xF0) == 0x90 && (msg >> 16 & 0x7F) != 0) {
        w.notes++;
    }
    if (w.stereo != 0 && !(w.seqState[port] & SEQ_FORCE_MONO)) {
        return msg;
    }
    if ((msg & 0xFFF0) == 0x0AB0) {
        msg = (msg & 0xFFFF) + 0x3F0000;
    }
    return msg;
}

static uint32_t chMsgCB0(uint32_t msg, void *priv) {
    (void)priv;
    return chMsgFilter(0, msg);
}

static uint32_t chMsgCB1(uint32_t msg, void *priv) {
    (void)priv;
    return chMsgFilter(1, msg);
}

static uint32_t chMsgCB2(uint32_t msg, void *priv) {
    (void)priv;
    return chMsgFilter(2, msg);
}

static uint32_t chMsgCB3(uint32_t msg, void *priv) {
    (void)priv;
    return chMsgFilter(3, msg);
}

/* ---- The ADS stream thread ---------------------------------------------------------------------- */
static void ads_dma_off(int ch) {
    sd_block_trans(ch, SD_TRANS_STOP, 0, 0);
    sd_set_param((uint16_t)(ch | SD_PARAM_BVOLL), 0);
    sd_set_param((uint16_t)(ch | SD_PARAM_BVOLR), 0);
}

static int ads_pick(int last) {
    int p0 = (w.ads[0].flags & ADSF_HALF_DONE) != 0;
    int p1 = (w.ads[1].flags & ADSF_HALF_DONE) != 0;

    if (p0 && last != 0) {
        return 0;
    }
    if (p1 && last != 1) {
        return 1;
    }
    if (p0) {
        return 0;
    }
    if (p1) {
        return 1;
    }
    return -1;
}

/* One wakeup of the stream thread: refill the half of a ring that has just been read */
static void ads_proc(void) {
    int ch;
    int idx;
    int32_t remain;
    Ads *a;

    if (w.adsDrainChannel >= 0) {
        /* the wakeup the thread waited for after queueing a stream's last, zero-padded half */
        ch = w.adsDrainChannel;
        w.adsDrainChannel = -1;
        ads_dma_off(ch);
        w.ads[ch].state = ADS_STOPPED;
        w.ads[ch].flags = 0;
        return;
    }
    ch = ads_pick(w.adsLast);
    if (ch < 0) {
        return;
    }
    w.adsLast = ch;
    a = &w.ads[ch];
    a->flags &= ~ADSF_HALF_DONE;
    /* the half the input is on now is in bits 24 and up: refill the other one */
    idx = 1 - (int)(sd_block_trans_status(ch, 0) >> 24);

    if (a->flags & ADSF_STOP_REQ) {
        ads_dma_off(ch);
        a->state = ADS_STOPPED;
        a->flags = 0;
        return;
    }
    if (a->flags & ADSF_DRAIN) {
        w.adsDrainChannel = ch;
        return;
    }
    if (a->flags & ADSF_VOL_REQ) {
        sd_set_param((uint16_t)(ch | SD_PARAM_BVOLL), a->volL);
        sd_set_param((uint16_t)(ch | SD_PARAM_BVOLR), a->volR);
        a->flags &= ~ADSF_VOL_REQ;
    }

    /* The PS2's driver reads whole sectors here, up to one more than the half holds; the bytes past it are left out. */
    remain = ads_body_size(a) - a->pos;
    if (a->half < remain) {
        ads_read(a, ads_half(a, idx), a->half);
    } else {
        ads_read(a, ads_half(a, idx), remain);
        if (a->flags & ADSF_LOOP) {
            a->pos = 0;
            ads_read(a, ads_half(a, idx) + remain, a->half - remain);
        } else {
            memset(ads_half(a, idx) + remain, 0, (size_t)(a->half - remain));
            a->flags |= ADSF_HALF_DONE | ADSF_DRAIN;
        }
    }
    if (a->flags & ADSF_PAUSE_REQ) {
        ads_dma_off(ch);
        a->state = ADS_PAUSED;
        a->flags &= ~ADSF_PAUSE_REQ;
    }
}

/* The core's transfer callbacks: the input has read half of the ring */
static int ads_wakeup(int ch) {
    w.ads[ch].flags |= ADSF_HALF_DONE;
    ads_proc();
    return 1;
}

static int adsCB0(void *data) {
    (void)data;
    return ads_wakeup(0);
}

static int adsCB1(void *data) {
    (void)data;
    return ads_wakeup(1);
}

/* ---- Stream commands ------------------------------------------------------------------------------------------ */
/* Fills the ring from the start of the body */
static int adsPreset(int ch) {
    Ads *a = &w.ads[ch];
    int32_t size = ads_body_size(a);

    if (a->state == ADS_CLOSED || a->buf == 0) {
        return -1;
    }
    a->pos = 0;
    if (size > a->half * 2) {
        size = a->half * 2;
    }
    memset(ads_half(a, 0), 0, (size_t)(a->half * 2));
    ads_read(a, ads_half(a, 0), size);
    a->state = ADS_PRESET;
    return 0;
}

/* 0x30C0: a stream by its first sector, through a ring of `size` bytes. The set-up goes on in the 0x30B0 polls. */
static int adsSetWithLsn(int ch, uint32_t lsn, int size) {
    Ads *a = &w.ads[ch];
    int address;

    if (a->state != ADS_CLOSED || size <= 0) {
        return -1;
    }
    /* AllocSysMemory: from the IOP's heap, as the game's own sceSifAllocIopHeap */
    address = sound_iop_alloc(size);
    if (address <= 0) {
        a->buf = 0;
        return -1;
    }
    a->buf = (uint32_t)address;
    a->half = size >> 1;
    a->lsn = lsn;
    a->pos = 0;
    a->flags = 0;
    a->state = ADS_SET_PENDING;
    /* The PS2 sets it unless the last stream's header, still there, had a certain format: always set, it can only be
       right, and is after a restart of the driver, which clears it. */
    sd_set_trans_callback(ch, ch == 0 ? adsCB0 : adsCB1);
    w.adsSetThread = 1;
    w.adsSetActive = 1;
    return 0;
}

/* One pass of the set-up thread over both channels */
static void ads_set_proc(void) {
    uint8_t sector[SOUND_SECTOR_SIZE];
    int i;

    if (!(w.ads[0].state & ADS_ASYNC) && !(w.ads[1].state & ADS_ASYNC)) {
        w.adsSetActive = 0;
        return;
    }
    for (i = 0; i < 2; i++) {
        Ads *a = &w.ads[i];

        if (a->state == ADS_SET_PENDING) {
            if (!sound_disc_read(a->lsn, 1, sector) || memcmp(sector, "SShd", 4) != 0 ||
                memcmp(sector + 0x20, "SSbd", 4) != 0) {
                /* (the PS2 does not look) an empty body: the stream is over as soon as it starts */
                sound_log("FSIOPSND: no stream at sector %u", (unsigned)a->lsn);
                memset(sector, 0, sizeof(sector));
            }
            memcpy(a->header, sector, sizeof(a->header));
            a->state = ADS_SET_PRELOAD;
        } else if (a->state == ADS_SET_PRELOAD) {
            adsPreset(i);
        }
    }
}

/* 0x30B0: 0 while a stream is being set up, 1 after */
static int adsSync(void) {
    if (w.adsSetThread && w.adsSetActive) {
        ads_set_proc();
        return 0;
    }
    w.adsSetThread = 0;
    return 1;
}

static int adsStart(int ch, int loop) {
    Ads *a = &w.ads[ch];

    switch (a->state) {
    case ADS_PRESET:
    case ADS_PAUSED:
        break;
    case ADS_PLAYING:
    case ADS_STOPPED:
        ads_dma_off(ch);
        a->flags = 0;
        if (adsPreset(ch) != 0) {
            return -1;
        }
        break;
    default:
        return -1;
    }
    sd_block_trans(ch, SD_TRANS_WRITE | SD_TRANS_LOOP, a->buf, (uint32_t)(a->half * 2));
    sd_set_param((uint16_t)(ch | SD_PARAM_BVOLL), a->volL);
    sd_set_param((uint16_t)(ch | SD_PARAM_BVOLR), a->volR);
    a->state = ADS_PLAYING;
    if (loop == 1) {
        a->flags |= ADSF_LOOP;
    }
    return 0;
}

static int adsPause(int ch) {
    Ads *a = &w.ads[ch];

    if (a->state != ADS_PLAYING) {
        return -1;
    }
    a->flags |= ADSF_PAUSE_REQ;
    return 0;
}

static int adsStop(int ch) {
    Ads *a = &w.ads[ch];

    switch (a->state) {
    case ADS_PLAYING:
        a->flags |= ADSF_STOP_REQ;
        /* fall through */
    case ADS_PAUSED:
        ads_dma_off(ch);
        a->state = ADS_STOPPED;
        a->flags = 0;
        return 0;
    case ADS_CLOSED:
    case ADS_OPENED:
    case ADS_PRESET:
    case ADS_STOPPED:
        return -1;
    default:
        return 0;
    }
}

static int adsClose(int ch) {
    Ads *a = &w.ads[ch];

    sd_set_param((uint16_t)(ch | SD_PARAM_BVOLL), 0);
    sd_set_param((uint16_t)(ch | SD_PARAM_BVOLR), 0);
    if (a->state == ADS_PLAYING) {
        /* the PS2 waits here for the stream's end; the game always stops it first */
        ads_dma_off(ch);
    }
    if (w.adsDrainChannel == ch) {
        w.adsDrainChannel = -1;
    }
    if (a->buf != 0) {
        sound_iop_free((int)a->buf);
        a->buf = 0;
    }
    a->state = ADS_CLOSED;
    a->flags = 0;
    if (w.ads[0].state == ADS_CLOSED && w.ads[1].state == ADS_CLOSED) {
        w.adsSetActive = 0;
        w.adsSetThread = 0;
    }
    return 0;
}

static int adsVolume(int ch, uint16_t l, uint16_t r) {
    Ads *a = &w.ads[ch];

    a->volL = l;
    a->volR = r;
    if (a->state == ADS_PLAYING) {
        a->flags |= ADSF_VOL_REQ;
    }
    return 0;
}

/* ---- Sound-effect messages (0x1080) ------------------------------------------------------------- */
/* The game's list in gSeStreamBf: a byte count, then records {0xFF, stream, n, n bytes of MIDI
   messages}, appended to the synthesizer's input streams */
static int seFlush(void) {
    uint8_t *buffer = sound_iop_ptr(SE_STREAM_ADDR);
    int32_t length;

    w.tickState = TICK_BLOCKED;
    memcpy(&length, buffer, 4);
    if (length != 0) {
        uint8_t *p = buffer + 4;
        uint8_t *end = buffer + 4 + (length > SE_STREAM_SIZE - 4 ? SE_STREAM_SIZE - 4 : length);

        while (p < end) {
            CslMidiStream *s;
            int n;

            if (*p++ != 0xFF) {
                break;
            }
            s = &w.stream[*p++ & 15];
            n = *p++;
            /* retail checks against buffsize, which counts the header: up to 8 bytes past data[]
               fit, and are dropped here */
            if (s->buffsize < s->validsize + (uint32_t)n) {
                break;
            }
            if (s->validsize + (uint32_t)n > CSL_STREAM_DATA) {
                sound_log("FSIOPSND: sound-effect stream %d overflows by %u bytes", (int)(s - w.stream),
                           (unsigned)(s->validsize + (uint32_t)n - CSL_STREAM_DATA));
                break;
            }
            memcpy(s->data + s->validsize, p, (size_t)n);
            s->validsize += (uint32_t)n;
            p += n;
        }
        length = 0;
        memcpy(buffer, &length, 4);
    }
    /* RUN afterwards even if the tick had not started yet */
    w.tickState = TICK_RUN;
    return 0;
}

/* ---- Sound bank headers (.hd) -------------------------------------------------------------------- */
static uint32_t rd32(const uint8_t *p, uint32_t offset) {
    uint32_t v;

    memcpy(&v, p + offset, 4);
    return v;
}

static uint16_t rd16(const uint8_t *p, uint32_t offset) {
    uint16_t v;

    memcpy(&v, p + offset, 2);
    return v;
}

/* The samples of a program: calls visit(sample) for each sample its splits reach */
typedef void (*SampleVisit)(uint8_t *sample, void *arg);

static void hd_walk_program(uint8_t *hd, uint32_t prog, SampleVisit visit, void *arg) {
    uint8_t *header = hd + 0x10;
    uint8_t *programs = hd + rd32(header, 0x14);
    uint8_t *sets = hd + rd32(header, 0x18);
    uint8_t *samples = hd + rd32(header, 0x1C);
    int32_t offset = (int32_t)rd32(programs, 0x10 + prog * 4);
    uint8_t *p;
    uint8_t *split;
    int k;

    if (offset == -1) {
        return;
    }
    p = programs + offset;
    if (p[4] == 0) {
        return;
    }
    split = p + rd32(p, 0);
    for (k = p[4]; k > 0; k--, split += 0x14) {
        uint16_t set_index = rd16(split, 0);
        uint8_t *set;
        int j;

        if (rd32(sets, 0x0C) < set_index) {
            continue;
        }
        set = sets + rd32(sets, 0x10 + set_index * 4u);
        for (j = 0; j < set[3]; j++) {
            uint16_t sample = rd16(set, 4 + (uint32_t)j * 2);

            if (rd32(samples, 0x0C) >= sample) {
                visit(samples + rd32(samples, 0x10 + sample * 4u), arg);
            }
        }
    }
}

static void centre_pan(uint8_t *sample, void *arg) {
    (void)arg;
    sample[0x0D] = 0x3F;
}

/* 0x1070: copies a header and centres every pan in the copy */
static int makeMonoHD(uint8_t *dst, const uint8_t *src, int size) {
    uint8_t *programs;
    uint32_t i;

    memmove(dst, src, (size_t)(size > 0 ? size : 0));
    programs = dst + rd32(dst + 0x10, 0x14);
    for (i = 0; i <= rd32(programs, 0x0C); i++) {
        int32_t offset = (int32_t)rd32(programs, 0x10 + i * 4);
        uint8_t *p;
        uint8_t *split;
        int k;

        if (offset == -1) {
            continue;
        }
        p = programs + offset;
        if (p[4] == 0) {
            continue;
        }
        p[7] = 0x3F;
        p[10] = 0;
        split = p + rd32(p, 0);
        for (k = p[4]; k > 0; k--, split += 0x14) {
            split[0x11] = 0x3F;
        }
        hd_walk_program(dst, i, centre_pan, NULL);
    }
    return 0;
}

static int fsSnd_Init(void);

/* ---- The RPC server -------------------------------------------------------------------------------- */
#define ARG(n) a[n]

static const void *fsSndrFunc(unsigned int fno, void *data) {
    int32_t a[0x40];
    CslCtx *midi = &w.midiCtx;
    CslCtx *hsyn = &w.hsynCtx;
    int port;
    int i;

    memcpy(a, data, sizeof(a));
    w.ret = 0;
    switch (fno & 0xFFFF0) {
    case 0x10:
        w.ret = fsSnd_Init();
        break;
    case 0x20:
        w.tickState = TICK_QUIT;
        break;
    case 0x30:
        w.masterVol = (uint16_t)ARG(1);
        sd_set_param(0 | SD_PARAM_MVOLL, 0x3FFF);
        sd_set_param(0 | SD_PARAM_MVOLR, 0x3FFF);
        sd_set_param(1 | SD_PARAM_MVOLL, w.masterVol);
        sd_set_param(1 | SD_PARAM_MVOLR, w.masterVol);
        break;
    case 0x40:
        for (port = 3; port >= 0; port--) {
            if ((w.seqState[port] & SEQ_STATE_MASK) == SEQ_PLAYING) {
                sceMidi_MidiPlaySwitch(midi, (unsigned)port, 1);
            }
        }
        if (w.tickState == TICK_BLOCKED) {
            w.tickState = TICK_RUN;
            fsiopsnd_tick();
        }
        for (i = 1; i >= 0; i--) {
            if (w.ads[i].state == ADS_PLAYING) {
                sd_block_trans(i, SD_TRANS_WRITE | SD_TRANS_LOOP, w.ads[i].buf, (uint32_t)(w.ads[i].half * 2));
                sd_set_param((uint16_t)(i | SD_PARAM_BVOLL), w.ads[i].volL);
                sd_set_param((uint16_t)(i | SD_PARAM_BVOLR), w.ads[i].volR);
            }
            sd_set_param((uint16_t)(i | SD_PARAM_MVOLL), i != 0 ? w.masterVol : 0x3FFF);
            sd_set_param((uint16_t)(i | SD_PARAM_MVOLR), i != 0 ? w.masterVol : 0x3FFF);
        }
        break;
    case 0x50:
        for (i = 1; i >= 0; i--) {
            sd_set_param((uint16_t)(i | SD_PARAM_MVOLL), 0xFFFF);
            sd_set_param((uint16_t)(i | SD_PARAM_MVOLR), 0xFFFF);
            sd_block_trans(i, SD_TRANS_STOP, 0, 0);
            sd_set_param((uint16_t)(i | SD_PARAM_BVOLL), 0);
            sd_set_param((uint16_t)(i | SD_PARAM_BVOLR), 0);
        }
        for (port = 3; port >= 0; port--) {
            if ((w.seqState[port] & SEQ_STATE_MASK) == SEQ_PLAYING) {
                sceMidi_MidiPlaySwitch(midi, (unsigned)port, 0);
            }
        }
        break;
    case 0x80:
        w.ret = sd_voice_trans_status((int16_t)ARG(1), (int16_t)ARG(2));
        break;
    case 0x90:
        w.ret = sd_voice_trans((int16_t)ARG(1), (uint16_t)ARG(2), (uint32_t)ARG(3), (uint32_t)ARG(4),
                               (uint32_t)ARG(5));
        break;
    case 0xA0:
        w.ret = (int32_t)PACKET_ADDR;
        break;
    case 0xB0:
        if (ARG(2) > 0) {
            memmove(sound_iop_ptr((uint32_t)ARG(1)), sound_iop_ptr(PACKET_ADDR),
                    (size_t)(ARG(2) < PACKET_SIZE ? ARG(2) : PACKET_SIZE));
        }
        break;
    case 0xC0:
        w.stereo = (uint16_t)ARG(1);
        sceHSyn_SetOutputMode(w.stereo == 1 ? 1 : 0);
        break;
    case 0xD0:
        sd_set_param((uint16_t)ARG(1), (uint16_t)ARG(2));
        break;
    case 0xE0:
        w.ret = sd_block_trans((int16_t)ARG(1), (uint16_t)ARG(2), (uint32_t)ARG(3), (uint32_t)ARG(4));
        break;
    case 0xF0:
        w.ret = (int32_t)sd_block_trans_status((int16_t)ARG(1), (int16_t)ARG(2));
        break;
    case 0x100:
        sd_set_core_attr((uint16_t)ARG(1), (uint16_t)ARG(2));
        break;
    case 0x1000:
        w.ret = sceHSyn_VoiceTrans((short)ARG(1), (uint32_t)ARG(2), (uint32_t)ARG(3), (unsigned)ARG(4));
        break;
    case 0x1010:
        w.ret = sceHSyn_Load(hsyn, (unsigned)ARG(1), (uint32_t)ARG(2),
                             ARG(3) != 0 ? sound_iop_ptr((uint32_t)ARG(3)) : NULL, (unsigned)ARG(4));
        break;
    case 0x81020:
        return &w.voiceStat;
    case 0x1030:
        w.ret = sceHSyn_AllNoteOff(hsyn, (unsigned)ARG(1));
        break;
    case 0x1040:
        w.hsynPort[ARG(1) & 15].priority = (uint8_t)ARG(2);
        break;
    case 0x1050:
        w.hsynPort[ARG(1) & 15].maxPolyphony = (uint8_t)ARG(2);
        break;
    case 0x1060: {
        int v = ARG(2);

        if (v != 0) {
            v = (v * 2) | 0xF;
        }
        w.ret = sceHSyn_SetVolume(hsyn, (unsigned)ARG(1), (unsigned short)v);
        break;
    }
    case 0x1070:
        w.ret = makeMonoHD(sound_iop_ptr((uint32_t)ARG(1)), sound_iop_ptr((uint32_t)ARG(2)), ARG(3));
        break;
    case 0x1080:
        w.ret = seFlush();
        break;
    case 0x2000:
        port = ARG(1) & 3;
        w.midiIn[2 * port].buff = sound_iop_ptr((uint32_t)ARG(2));
        w.stream[port].validsize = 0;
        if (sceMidi_Load(midi, (unsigned)port) != 0 || sceMidi_SelectMidi(midi, (unsigned)port, 0) != 0 ||
            sceMidi_MidiSetLocation(midi, (unsigned)port, 0) != 0) {
            w.ret = 1;
        } else {
            w.seqState[port] = SEQ_STOPPED;
            if (w.stereo == 0) {
                w.seqState[port] |= SEQ_FORCE_MONO;
            }
        }
        break;
    case 0x2010: {
        int s = w.seqState[ARG(1) & 3] & SEQ_STATE_MASK;

        w.ret = s < 2 ? 0 : 1;
        break;
    }
    case 0x2030: {
        MidiEnv *env;

        port = ARG(1) & 3;
        w.loopCount[port] = ARG(2);
        env = &w.midiPort[port];
        if (env->status & (MIDI_ST_INPLAY | MIDI_ST_DATAEND)) {
            sceMidi_MidiPlaySwitch(midi, (unsigned)port, 0);
            if (sceMidi_SelectMidi(midi, (unsigned)port, 0) != 0 ||
                sceMidi_MidiSetLocation(midi, (unsigned)port, 0) != 0) {
                w.ret = 1;
                break;
            }
        }
        sceHSyn_ResetAllControler(hsyn, (unsigned)port);
        w.ret = sceMidi_MidiPlaySwitch(midi, (unsigned)port, 1);
        w.seqState[port] = (uint8_t)((w.seqState[port] & 0xF0) | SEQ_PLAYING);
        break;
    }
    case 0x2040:
        port = ARG(1) & 3;
        w.ret = sceMidi_MidiPlaySwitch(midi, (unsigned)port, 0);
        if (sceMidi_SelectMidi(midi, (unsigned)port, 0) != 0 || sceMidi_MidiSetLocation(midi, (unsigned)port, 0) != 0) {
            w.ret = 1;
        } else {
            w.seqState[port] = (uint8_t)((w.seqState[port] & 0xF0) | SEQ_STOPPED);
        }
        break;
    case 0x2050:
        port = ARG(1) & 3;
        w.ret = sceMidi_MidiPlaySwitch(midi, (unsigned)port, 0);
        w.seqState[port] = (uint8_t)((w.seqState[port] & 0xF0) | SEQ_PAUSED);
        break;
    case 0x2060:
        port = ARG(1) & 3;
        w.ret = sceMidi_MidiPlaySwitch(midi, (unsigned)port, 1);
        w.seqState[port] = (uint8_t)((w.seqState[port] & 0xF0) | SEQ_PLAYING);
        break;
    case 0x2070:
        port = ARG(1);
        w.ret = sceHSyn_Load(hsyn, (unsigned)port, (uint32_t)ARG(2),
                             ARG(3) != 0 ? sound_iop_ptr((uint32_t)ARG(3)) : NULL, (unsigned)ARG(4));
        /* retail indexes the four sequence ports' states with a synthesizer port */
        if (port >= 0 && port < 4) {
            if (ARG(5) == 0) {
                w.seqState[port] |= SEQ_FORCE_MONO;
            } else {
                w.seqState[port] &= 0x0F;
            }
        } else {
            sound_log("FSIOPSND: 0x2070 with port %d writes past the sequence states on the PS2", port);
        }
        break;
    case 0x3010:
        w.ret = adsPreset(ARG(1) & 1);
        break;
    case 0x3020:
        w.ret = adsStart(ARG(1) & 1, ARG(2));
        break;
    case 0x3030:
        w.ret = adsClose(ARG(1) & 1);
        break;
    case 0x3050:
        w.ret = adsStop(ARG(1) & 1);
        break;
    case 0x3060:
        w.ret = adsPause(ARG(1) & 1);
        break;
    case 0x3070:
        w.ret = adsVolume(ARG(1) & 1, (uint16_t)ARG(2), (uint16_t)ARG(3));
        break;
    case 0x3080:
        sd_set_param((uint16_t)((fno & 1) | SD_PARAM_MMIX), ARG(1) == 1 ? 0xFFC : 0xFCC);
        break;
    case 0x3090: {
        int s = w.ads[ARG(1) & 1].state & 0xF;

        w.ret = (s >= 1 && s <= 3) || (s >= 5 && s <= 6);
        break;
    }
    case 0x30B0:
        w.ret = adsSync();
        break;
    case 0x30C0:
        w.ret = adsSetWithLsn(ARG(1) & 1, (uint32_t)ARG(2), ARG(3));
        break;
    case 0x3000:
    case 0x3040:
    case 0x30A0:
        /* streams from a file of their own: no code of the game reaches these */
        sound_log("FSIOPSND: command 0x%X (a stream by file name) is not supported", fno);
        w.ret = -1;
        break;
    case 0x40070: {
        HSynEffectAttr attr;

        /* both cores' master volumes go down while the effect's work area is cleared */
        for (i = 1; i >= 0; i--) {
            sd_set_param((uint16_t)(i | SD_PARAM_MVOLL), 0);
            sd_set_param((uint16_t)(i | SD_PARAM_MVOLR), 0);
            sd_block_trans(i, SD_TRANS_STOP, 0, 0);
        }
        memcpy(&attr, w.rpcArg, sizeof(attr));
        w.ret = sceHSyn_SetEffectAttr(&attr);
        for (i = 1; i >= 0; i--) {
            sd_set_param((uint16_t)(i | SD_PARAM_MVOLL), i != 0 ? w.masterVol : 0x3FFF);
            sd_set_param((uint16_t)(i | SD_PARAM_MVOLR), i != 0 ? w.masterVol : 0x3FFF);
            if (w.ads[i].state == ADS_PLAYING) {
                sd_block_trans(i, SD_TRANS_WRITE | SD_TRANS_LOOP, w.ads[i].buf, (uint32_t)(w.ads[i].half * 2));
            }
        }
        break;
    }
    default:
        sound_log("FSIOPSND: unknown command 0x%X", fno);
        w.ret = -1;
        break;
    }
    return &w.ret;
}

/* 0x10: libsd and the SPU2's mix, the two CSL modules, the ADS channels, then the timer */
static int fsSnd_Init(void) {
    static const MidiChMsgCallBack callbacks[4] = {chMsgCB0, chMsgCB1, chMsgCB2, chMsgCB3};
    int i;
    int j;

    sd_init(0);
    sd_set_addr(SPU2_SD_ADDR_EEA | 1, 0x1FFFFF);
    sd_set_param(SD_PARAM_MMIX | 1, 0xFCF);
    for (i = 0; i < 2; i++) {
        sd_set_param((uint16_t)(i | SD_PARAM_EVOLL), 0);
        sd_set_param((uint16_t)(i | SD_PARAM_EVOLR), 0);
        sd_set_param((uint16_t)(i | SD_PARAM_BVOLL), 0);
        sd_set_param((uint16_t)(i | SD_PARAM_BVOLR), 0);
    }
    sd_clear_effect_work_area(1, 0, 7 /* SD_EFFECT_MODE_ECHO */);
    w.masterVol = 0x3FFF;

    w.midiCtx.extmod = NULL;
    w.midiCtx.callBack = NULL;
    w.midiCtx.buffGrpNum = 2;
    w.midiCtx.buffGrp = w.midiGrp;
    w.midiGrp[0].buffNum = 8;
    w.midiGrp[0].buffCtx = w.midiIn;
    w.midiGrp[1].buffNum = 4;
    w.midiGrp[1].buffCtx = w.midiOut;
    for (i = 0; i < 4; i++) {
        w.midiIn[2 * i].sema = 0;
        w.midiIn[2 * i].buff = NULL;
        w.midiIn[2 * i + 1].sema = 0;
        w.midiIn[2 * i + 1].buff = &w.midiPort[i];
        w.midiOut[i].sema = 0;
        w.midiOut[i].buff = &w.stream[i];
        w.loopCount[i] = -1;
        w.seqState[i] = 0;
    }
    if (sceMidi_Init(&w.midiCtx, TICK_USEC) != 0) {
        return -1;
    }
    for (i = 0; i < 4; i++) {
        w.midiPort[i].excOutPort = (uint16_t)(1 << i);
        for (j = 0; j < 16; j++) {
            w.midiPort[i].outPort[j] = (uint16_t)(1 << i);
        }
        w.midiPort[i].chMsgCallBack = callbacks[i];
        w.midiPort[i].chMsgCallBackPrivateData = &w.stream[i];
        w.midiPort[i].metaMsgCallBackPrivateData = &w.stream[i];
        w.midiPort[i].repeatCallBackPrivateData = &w.stream[i];
    }
    w.stereo = 1;

    w.hsynCtx.extmod = NULL;
    w.hsynCtx.callBack = NULL;
    w.hsynCtx.buffGrpNum = 1;
    w.hsynCtx.buffGrp = w.hsynGrp;
    w.hsynGrp[0].buffNum = 0x20;
    w.hsynGrp[0].buffCtx = w.hsynIn;
    for (i = 15; i >= 0; i--) {
        w.hsynIn[2 * i].sema = 0;
        w.hsynIn[2 * i].buff = &w.stream[i];
        w.hsynIn[2 * i + 1].sema = 0;
        w.hsynIn[2 * i + 1].buff = &w.hsynPort[i];
        w.hsynPort[i].priority = 0;
        w.hsynPort[i].maxPolyphony = 0;
        w.hsynPort[i].lfoWaveTbl = NULL;
        w.hsynPort[i].lfoWaveNum = 0;
        w.hsynPort[i].velocityMapTbl = NULL;
        w.hsynPort[i].velocityMapNum = 0;
    }
    if (sceHSyn_Init(&w.hsynCtx, TICK_USEC) != 0) {
        return -1;
    }
    for (i = 15; i >= 0; i--) {
        sceHSyn_SetVolume(&w.hsynCtx, (unsigned)i, 0x20F);
        sceHSyn_ResetAllControler(&w.hsynCtx, (unsigned)i);
    }
    sceHSyn_SetVoiceStatBuffer(&w.voiceStat);
    for (i = 15; i >= 0; i--) {
        w.stream[i].buffsize = 0x408;
        w.stream[i].validsize = 0;
    }

    for (i = 1; i >= 0; i--) {
        w.ads[i].buf = 0;
        w.ads[i].half = 0;
        w.ads[i].flags = 0;
        w.ads[i].state = ADS_CLOSED;
        w.ads[i].volR = 0x7FFF;
        w.ads[i].volL = 0x7FFF;
    }

    w.initialised = 1;
    w.tickState = TICK_BLOCKED;
    w.adsDrainChannel = -1;
    w.adsSetActive = 0;
    w.adsSetThread = 0;
    return (int)SE_STREAM_ADDR;
}

void fsiopsnd_reset(void) {
    memset(&w, 0, sizeof(w));
    w.adsDrainChannel = -1;
}

int fsiopsnd_call(uint32_t function, const void *send, int send_size, void *receive, int receive_size) {
    const void *reply;
    int size = 4;

    memset(w.rpcArg, 0, sizeof(w.rpcArg));
    if (send != NULL && send_size > 0) {
        memcpy(w.rpcArg, send, (size_t)send_size < sizeof(w.rpcArg) ? (size_t)send_size : sizeof(w.rpcArg));
    }
    reply = fsSndrFunc(function, w.rpcArg);
    if (reply == &w.voiceStat) {
        size = sizeof(w.voiceStat);
    }
    if (receive == NULL || receive_size <= 0) {
        return 0;
    }
    memset(receive, 0, (size_t)receive_size);
    if (size > receive_size) {
        size = receive_size;
    }
    memcpy(receive, reply, (size_t)size);
    return size;
}

/* What is playing, for sound_status */
uint64_t fsiopsnd_status(int sequence[4], int stream[2]) {
    int i;

    for (i = 0; i < 4; i++) {
        sequence[i] = w.seqState[i] & SEQ_STATE_MASK;
    }
    for (i = 0; i < 2; i++) {
        stream[i] = w.ads[i].state;
    }
    return w.notes;
}

/* The two modules' contexts and streams are in it too */
void fsiopsnd_state(SoundStateFn bytes, void *user) {
    SOUND_STATE(w);
}
