/* What the running game asked of the sound (a recording: ER_AUDIO_RECORD, sound_record.h), played again without the game.

     sound_replay IMAGE RECORDING                on the port's driver; with
        --log FILE     each request and what became of it, a line each (tools/sound_check.py reads it)
        --wav FILE     the sound, which must be the game's own ER_AUDIO_DUMP
     sound_replay IMAGE RECORDING --disc         on the disc's own driver as well (iop_oracle.h): every libsd call, the
                                                 frame it is made in, every answer to the game and every sample compared
        --disc-wav FILE   the sound of the disc's driver
     sound_replay IMAGE --streams                each voice line's first sector and length
        --only PART      with the volumes of the others at 0: music, effects, voice or movies
        --from V, --to V    only report the vblanks between (the run is always whole)

   The lines of --log, all times in frames of 48 kHz:
     vblank FRAME NUMBER
     text FRAME ...                                        the game's own words (port/dev/dev_sound.c)
     on FRAME PORT SLOT PROGRAM KEY VOLUME PAN BEND        an effect asked for
     off FRAME PORT SLOT KEY
     set FRAME PORT SLOT KEY volume|pan|bend VALUE
     lost FRAME PORT SLOT KEY                              asked for, and no voice was given to it
     voice START END PORT SLOT KEY CORE.VOICE LEFT RIGHT LOOPS KEYOFF HOW
                      a voice of the SPU2 that played; SLOT 255: music. LEFT, RIGHT: the loudest it got (0 to 16383).
                      KEYOFF: when its key was let go, 0 for never. HOW: ended, stolen (another note took it, sounding
                      at the level given after), running (when the recording ends)
     balance FRAME START PORT SLOT KEY LEFT RIGHT          each half second, the volumes of an effect's voice (to 0x3FFF)
     sequence FRAME PORT STATE                             of the four music ports: 1 stopped, 2 playing, 3 paused
     stream FRAME CHANNEL STATE                            0 closed, 2 ready, 3 playing, 4 stopped
     call FRAME FUNCTION RESULT ARGUMENTS                  the driver's other commands, by their numbers
     sd FRAME COMMAND RESULT ARGUMENTS
   Lines are in the order things ended or happened. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "csl.h"
#include "iop_oracle.h"
#include "sd.h"
#include "sound_internal.h"
#include "sound_rig.h"
#include "spu2.h"

/* What the port tells the game the driver's two buffers' addresses are (fsiopsnd.c) */
#define PORT_BUFFERS 0xF0000u
#define PORT_PACKET 0xF0400u
#define PORT_BUFFERS_END 0xF4400u

static FILE *file;
static FILE *log_file;
static int bad;

/* ---- The recording ----------------------------------------------------------------------------------------------- */
typedef struct {
    int kind;
    uint32_t length;
    uint8_t *data;
    uint32_t room;
} Record;

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint64_t rd64(const uint8_t *p) {
    return rd32(p) | (uint64_t)rd32(p + 4) << 32;
}

static int next_record(Record *r) {
    uint8_t head[5];

    if (fread(head, 1, 5, file) != 5) {
        return 0;
    }
    r->kind = head[0];
    r->length = rd32(head + 1);
    if (r->length > 0x400000) {
        fprintf(stderr, "the recording is damaged\n");
        exit(1);
    }
    if (r->length > r->room) {
        r->room = r->length + 4096;
        r->data = realloc(r->data, r->room);
        if (r->data == NULL) {
            exit(1);
        }
    }
    return fread(r->data, 1, r->length, file) == r->length;
}

/* ---- The IOP's heap: the addresses the game's own gave --------------------------------------------------------------- */
#define QUEUE 64
static int allocated[QUEUE][2];
static int alloc_in, alloc_out;
static uint8_t iop_ram[SOUND_IOP_RAM_SIZE];

static int replay_alloc(int size) {
    int address = 0;

    if (alloc_out == alloc_in) {
        fprintf(stderr, "the driver takes %d bytes that the recording's did not\n", size);
        bad++;
        return 0;
    }
    if (allocated[alloc_out % QUEUE][0] != size) {
        fprintf(stderr, "the driver takes %d bytes, the recording's took %d\n", size, allocated[alloc_out % QUEUE][0]);
        bad++;
    }
    address = allocated[alloc_out++ % QUEUE][1];
    return address;
}

static int replay_free(int address) {
    (void)address;
    return 0;
}

static void message(const char *line) {
    fprintf(stderr, "[sound] %s\n", line);
}

static const SoundHost host = {iop_ram, rig_disc_find, rig_disc_read, replay_alloc, replay_free, message};

/* ---- Watching the voices --------------------------------------------------------------------------------------------- */
typedef struct {
    int on;
    uint64_t start, key_off;
    ModhsynVoice what;
    int left, right; /* the loudest */
    int envelope;
    int stolen;      /* another note waits for it: the envelope it had */
} Life;
static Life lives[2][24];
static uint32_t keyed_on[2];
static uint32_t keyed_off[2];
static uint64_t vblank;
static uint64_t report_from, report_to = UINT64_MAX;

static int reporting(void) {
    return log_file != NULL && vblank >= report_from && vblank <= report_to;
}

static void watch_trace(void *user, const char *line) {
    unsigned entry, mask;

    (void)user;
    if (sscanf(line, "MODHSYN sceSdSetSwitch(0x%x, 0x%x)", &entry, &mask) == 2) {
        if ((entry & 0xFF00) == SPU2_SD_SWITCH_KON) {
            keyed_on[entry & 1] |= mask;
        } else if ((entry & 0xFF00) == SPU2_SD_SWITCH_KOFF) {
            keyed_off[entry & 1] |= mask;
        }
    }
}

static void life_ends(int core, int v, const char *how, int level) {
    Life *l = &lives[core][v];

    if (reporting()) {
        fprintf(log_file, "voice %llu %llu %d %d %d %d.%d %d %d %d %llu %s %d\n", (unsigned long long)l->start,
                (unsigned long long)spu2_time(), l->what.port, l->what.id, l->what.key, core, v, l->left, l->right,
                l->what.loops, (unsigned long long)l->key_off, how, level);
    }
    l->on = 0;
}

/* Each half second the volumes of the voices that sound, without their envelopes: where they are heard from */
static void tell_balance(void) {
    for (int core = 0; core < 2; core++) {
        for (int v = 0; v < 24; v++) {
            Life *l = &lives[core][v];
            unsigned r = SPU2_R_VP(v);

            if (l->on && l->envelope > 0 && l->what.port >= 4) {
                fprintf(log_file, "balance %llu %llu %d %d %d %d %d\n", (unsigned long long)spu2_time(),
                        (unsigned long long)l->start, l->what.port, l->what.id,
                        l->what.key, abs((int16_t)spu2_read_reg(core, r + SPU2_VP_VOLXL)),
                        abs((int16_t)spu2_read_reg(core, r + SPU2_VP_VOLXR)));
            }
        }
    }
}

/* After anything that may key voices on or off; `before`: the time it was done at */
static void watch_keys(uint64_t before) {
    for (int core = 0; core < 2; core++) {
        for (int v = 0; v < 24; v++) {
            Life *l = &lives[core][v];
            ModhsynVoice now;

            if (keyed_off[core] >> v & 1 && l->on && l->key_off == 0) {
                l->key_off = before;
            }
            if (!modhsyn_voice(core, v, &now)) {
                continue;
            }
            if (l->on && now.waiting && l->stolen < 0) {
                l->stolen = l->envelope;
            }
            if (keyed_on[core] >> v & 1) {
                if (l->on) {
                    life_ends(core, v, l->stolen >= 0 ? "stolen" : l->envelope > 0 ? "cut" : "ended",
                              l->stolen >= 0 ? l->stolen : l->envelope);
                }
                memset(l, 0, sizeof(*l));
                l->on = 1;
                l->stolen = -1;
                l->start = before;
                l->what = now;
            }
        }
        keyed_on[core] = keyed_off[core] = 0;
    }
}

static void watch_levels(void) {
    for (int core = 0; core < 2; core++) {
        for (int v = 0; v < 24; v++) {
            Life *l = &lives[core][v];
            unsigned r = SPU2_R_VP(v);
            int left, right;

            if (!l->on) {
                continue;
            }
            l->envelope = spu2_read_reg(core, r + SPU2_VP_ENVX);
            left = abs((int16_t)spu2_read_reg(core, r + SPU2_VP_VOLXL)) * (l->envelope >> 1) >> 14;
            right = abs((int16_t)spu2_read_reg(core, r + SPU2_VP_VOLXR)) * (l->envelope >> 1) >> 14;
            l->left = left > l->left ? left : l->left;
            l->right = right > l->right ? right : l->right;
            if (l->envelope == 0 && spu2_time() > l->start + 64) {
                life_ends(core, v, l->stolen >= 0 ? "stolen" : "ended", l->stolen >= 0 ? l->stolen : 0);
            }
        }
    }
}

static void watch_states(void) {
    static SoundStatus was;
    SoundStatus now;

    sound_status(&now);
    for (int i = 0; i < 4 && reporting(); i++) {
        if (now.sequence[i] != was.sequence[i]) {
            fprintf(log_file, "sequence %llu %d %d\n", (unsigned long long)spu2_time(), i, now.sequence[i]);
        }
        if (i < 2 && now.stream[i] != was.stream[i]) {
            fprintf(log_file, "stream %llu %d %d\n", (unsigned long long)spu2_time(), i, now.stream[i]);
        }
    }
    was = now;
}

/* The list of effects, as text */
static void log_effects(const uint8_t *p) {
    uint32_t length = rd32(p);
    const uint8_t *end = p + 4 + (length > 0x3FC ? 0x3FC : length);
    unsigned long long at = spu2_time();

    p += 4;
    while (p + 3 <= end && *p == 0xFF) {
        int port = p[1];
        const uint8_t *m = p + 3;
        const uint8_t *last = m + p[2];
        int program = -1, volume = -1, pan = -1, bend = 0;

        p = last;
        while (m < last) {
            if ((*m & 0xF0) == 0xC0) {
                program = m[1];
                m += 2;
            } else if (*m == 0xF9) {
                if (m[1] == 0) {
                    volume = m[3];
                } else if (m[1] == 1) {
                    pan = m[3];
                } else {
                    bend = (m[3] | m[4] << 7) - 0x2000;
                }
                m += 5;
            } else if (*m == 0xFD) {
                static const char *const kinds[] = {"volume", "pan", "bend"};

                if (m[1] == 0x10 && m[5] != 0) {
                    fprintf(log_file, "on %llu %d %d %d %d %d %d %d\n", at, port, m[4], program, m[3], volume, pan, bend);
                } else if (m[1] == 0x10) {
                    fprintf(log_file, "off %llu %d %d %d\n", at, port, m[4], m[3]);
                } else if (m[1] < 3) {
                    fprintf(log_file, "set %llu %d %d %d %s %d\n", at, port, m[4], m[3], kinds[m[1]],
                            m[1] == 2 ? (m[5] | m[6] << 7) - 0x2000 : m[5]);
                }
                m += 7;
            } else {
                fprintf(log_file, "unknown %llu %d %#x\n", at, port, *m);
                break;
            }
        }
    }
}

/* ---- One run ----------------------------------------------------------------------------------------------------------- */
typedef struct {
    const RigTarget *target;
    uint32_t *lines; /* a hash of each libsd call and answer */
    size_t count, room;
    uint32_t *sums; /* of each block of the sound */
    size_t sum_count, sum_room;
    char recent[12][320];
    uint64_t show; /* the line to stop at and show, with those before it */
    int shown;
    FILE *wav;
    uint32_t wav_frames;
} Run;
static Run *run;

static void add(uint32_t **list, size_t *count, size_t *room, uint32_t value) {
    if (*count == *room) {
        *room = *room * 2 + 65536;
        *list = realloc(*list, *room * sizeof(**list));
        if (*list == NULL) {
            exit(1);
        }
    }
    (*list)[(*count)++] = value;
}

static uint32_t hash(const char *text) {
    uint32_t h = 2166136261u;

    while (*text != 0) {
        h = (h ^ (uint8_t)*text++) * 16777619u;
    }
    return h;
}

static void compare_trace(void *user, const char *line) {
    Run *r = user;
    char *text = r->recent[r->count % 12];

    snprintf(text, sizeof(r->recent[0]), "%llu %s", (unsigned long long)spu2_time(), line);
    if (r->count == r->show) {
        r->shown = 1;
        printf("--- vblank %llu, %s\n", (unsigned long long)vblank,
               r->target == &rig_port ? "the port's driver" : "the disc's driver");
        for (int i = 11; i >= 0; i--) {
            if (r->count >= (size_t)i) {
                printf("  %s\n", r->recent[(r->count - (size_t)i) % 12]);
            }
        }
    }
    add(&r->lines, &r->count, &r->room, hash(text));
}

static void render_to(uint64_t frame) {
    static int16_t out[1024 * 2];

    while (spu2_time() < frame) {
        uint64_t before = spu2_time();
        uint64_t left = frame - before;
        int n = log_file != NULL ? 32 : 800;

        n = left < (uint64_t)n ? (int)left : n;
        run->target->render(out, n);
        if (run->wav != NULL) {
            fwrite(out, 4, (size_t)n, run->wav);
            run->wav_frames += (uint32_t)n;
        }
        if (log_file != NULL) {
            watch_keys(before);
            watch_levels();
            watch_states();
        } else {
            add(&run->sums, &run->sum_count, &run->sum_room, rig_crc(0, out, (size_t)n * 4));
        }
    }
}

static void play(const RigTarget *target) {
    Record r = {0};
    char tag[8];
    uint32_t effects = PORT_BUFFERS, packet = PORT_PACKET; /* where this driver has its buffers */
    uint32_t answers_checked = 0;
    uint8_t answer[0x1000];

    rewind(file);
    if (fread(tag, 1, 8, file) != 8 || memcmp(tag, "ERSNDRC1", 8) != 0) {
        fprintf(stderr, "not a recording\n");
        exit(1);
    }
    vblank = 0;
    alloc_in = alloc_out = 0;
    memset(iop_ram, 0, sizeof(iop_ram));
    memset(lives, 0, sizeof(lives));
    target->init(&host);
    while (next_record(&r)) {
        if (r.kind == 'V') {
            render_to(rd64(r.data));
            vblank = rd64(r.data + 8);
            if (reporting()) {
                fprintf(log_file, "vblank %llu %llu\n", (unsigned long long)rd64(r.data), (unsigned long long)vblank);
                if (vblank % 30 == 0) {
                    tell_balance();
                }
            }
        } else if (r.kind == 'W') {
            uint32_t at = rd32(r.data);

            if (at >= PORT_PACKET && at < PORT_BUFFERS_END) {
                at = at - PORT_PACKET + packet;
            } else if (at >= PORT_BUFFERS && at < PORT_PACKET) {
                at = at - PORT_BUFFERS + effects;
            }
            memcpy(iop_ram + at, r.data + 4, r.length - 4);
        } else if (r.kind == 'A') {
            allocated[alloc_in % QUEUE][0] = (int)rd32(r.data);
            allocated[alloc_in++ % QUEUE][1] = (int)rd32(r.data + 4);
        } else if (r.kind == 'C') {
            uint32_t function = rd32(r.data + 8), sent = rd32(r.data + 12), answered = rd32(r.data + 16);
            const uint8_t *send = r.data + 20, *expected = send + sent;
            uint32_t word;

            render_to(rd64(r.data));
            if (answered > sizeof(answer)) {
                exit(1);
            }
            if (reporting()) {
                if (function == 0x1080) {
                    log_effects(iop_ram + effects);
                } else if (function != 0x81020 && function != 0x2010 && function != 0x30B0) {
                    fprintf(log_file, "call %llu %x %d", (unsigned long long)spu2_time(), function, (int)rd32(expected));
                    for (int i = 1; i < 6; i++) {
                        fprintf(log_file, " %d", (int)rd32(send + i * 4));
                    }
                    fputc('\n', log_file);
                }
            }
            memset(answer, 0, sizeof(answer));
            target->call(function, send, (int)sent, answer, (int)answered);
            if (log_file != NULL) {
                watch_keys(spu2_time());
                watch_states();
            }
            word = rd32(answer);
            if (function == 0x10) {
                effects = word;
            } else if (function == 0xA0) {
                packet = word;
            } else if (function == 0x81020 ? memcmp(answer, expected, 0x98) != 0 : answered != 0 && word != rd32(expected)) {
                if (bad++ < 10) {
                    printf("vblank %llu: command %x answers %d, the game was told %d\n", (unsigned long long)vblank, function,
                           (int)word, (int)rd32(expected));
                }
            }
            answers_checked++;
            alloc_out = alloc_in;
        } else if (r.kind == 'S') {
            int32_t args[6];
            int result;

            render_to(rd64(r.data));
            for (int i = 0; i < 6; i++) {
                args[i] = (int32_t)rd32(r.data + 12 + i * 4);
            }
            result = sound_sd_call((int)rd32(r.data + 8), args);
            if (result != (int)rd32(r.data + 36) && bad++ < 10) {
                printf("vblank %llu: sceSdRemote %x answers %d, the game was told %d\n", (unsigned long long)vblank,
                       rd32(r.data + 8), result, (int)rd32(r.data + 36));
            }
            if (reporting() && rd32(r.data + 8) != 0x8100) {
                fprintf(log_file, "sd %llu %x %d %x %x %x %x\n", (unsigned long long)spu2_time(), rd32(r.data + 8), result,
                        (unsigned)args[0], (unsigned)args[1], (unsigned)args[2], (unsigned)args[3]);
            }
        } else if (r.kind == 'T') {
            if (reporting()) {
                fprintf(log_file, "text %llu %.*s\n", (unsigned long long)spu2_time(), (int)r.length, (const char *)r.data);
            }
        } else if (r.kind == 'L') {
            printf("vblank %llu: a save state was loaded; the recording is played up to it\n", (unsigned long long)vblank);
            break;
        }
    }
    for (int i = 0; i < 48 && log_file != NULL; i++) {
        if (lives[i / 24][i % 24].on) {
            life_ends(i / 24, i % 24, "running", lives[i / 24][i % 24].envelope);
        }
    }
    printf("%s: %llu vblanks, %.1f s, %u calls\n", target == &rig_port ? "the port's driver" : "the disc's driver",
           (unsigned long long)vblank, (double)spu2_time() / SOUND_RATE, answers_checked);
    free(r.data);
}

static void wav_header(FILE *f, uint32_t frames) {
    uint8_t header[44] = "RIFF\0\0\0\0WAVEfmt \x10\0\0\0\x01\0\x02\0\0\0\0\0\0\0\0\0\x04\0\x10\0data";
    uint32_t fields[4][2] = {{4, 36 + frames * 4}, {24, SOUND_RATE}, {28, SOUND_RATE * 4}, {40, frames * 4}};

    for (int i = 0; i < 16; i++) {
        header[fields[i / 4][0] + (uint32_t)(i % 4)] = (uint8_t)(fields[i / 4][1] >> (i % 4 * 8));
    }
    rewind(f);
    fwrite(header, 1, sizeof(header), f);
}

static FILE *disc_wav;

static int with_disc(void) {
    static Run runs[2];
    size_t line = 0, block = 0;

    iop_oracle_half_ring = 0x10000 / 2 / SOUND_SECTOR_SIZE; /* half of the game's ring (Sound_StartStreamSlot) */
    for (int k = 0; k < 2; k++) {
        run = &runs[k];
        run->target = k == 0 ? &rig_port : &iop_oracle;
        run->show = UINT64_MAX;
        run->wav = k == 1 ? disc_wav : NULL;
        if (run->wav != NULL) {
            wav_header(run->wav, 0);
        }
        sd_set_trace(compare_trace, run);
        play(run->target);
        if (run->wav != NULL) {
            wav_header(run->wav, run->wav_frames);
            fclose(run->wav);
            run->wav = NULL;
        }
    }
    while (line < runs[0].count && line < runs[1].count && runs[0].lines[line] == runs[1].lines[line]) {
        line++;
    }
    while (block < runs[0].sum_count && block < runs[1].sum_count && runs[0].sums[block] == runs[1].sums[block]) {
        block++;
    }
    printf("libsd calls: %zu and %zu, the same up to %zu; blocks of sound: %zu and %zu, the same up to %zu; %d errors of the "
           "interpreter\n",
           runs[0].count, runs[1].count, line, runs[0].sum_count, runs[1].sum_count, block, iop_oracle_errors);
    if (line == runs[0].count && line == runs[1].count && block == runs[0].sum_count && block == runs[1].sum_count) {
        return iop_oracle_errors == 0;
    }
    for (int k = 0; k < 2 && line < runs[k].count; k++) {
        run = &runs[k];
        run->count = run->sum_count = 0;
        run->show = line;
        sd_set_trace(compare_trace, run);
        play(run->target);
    }
    return 0;
}

int main(int argc, char **argv) {
    int disc = 0;
    static Run alone;

    if (argc == 3 && strcmp(argv[2], "--streams") == 0 && rig_open(argv[1])) {
        static uint32_t lsns[1024];
        int count = rig_stream_list(lsns, 1024);

        for (int i = 0; i < count && i < 1024; i++) {
            uint8_t sector[SOUND_SECTOR_SIZE];

            if (rig_disc_read(lsns[i], 1, sector)) {
                printf("stream sector %u bytes %u\n", lsns[i], rd32(sector + 0x24));
            }
        }
        return 0;
    }
    if (argc < 3 || !rig_open(argv[1]) || (file = fopen(argv[2], "rb")) == NULL) {
        fprintf(stderr, "sound_replay IMAGE RECORDING [--log FILE] [--wav FILE] [--disc] [--from V] [--to V]\n");
        return 1;
    }
    for (int i = 3; i < argc; i++) {
        if (strcmp(argv[i], "--disc") == 0) {
            disc = 1;
        } else if (i + 1 < argc && strcmp(argv[i], "--log") == 0) {
            log_file = fopen(argv[++i], "w");
        } else if (i + 1 < argc && strcmp(argv[i], "--wav") == 0) {
            alone.wav = fopen(argv[++i], "wb");
        } else if (i + 1 < argc && strcmp(argv[i], "--disc-wav") == 0) {
            disc_wav = fopen(argv[++i], "wb");
        } else if (i + 1 < argc && strcmp(argv[i], "--only") == 0) {
            static const char *const parts[] = {"music", "effects", "voice", "movies"};
            static const SoundVolume volumes[] = {SOUND_MUSIC, SOUND_EFFECTS, SOUND_VOICE, SOUND_MOVIE};

            i++;
            for (int k = 0; k < 4; k++) {
                sound_set_volume(volumes[k], strcmp(argv[i], parts[k]) == 0 ? 1.0f : 0.0f);
            }
        } else if (i + 1 < argc && strcmp(argv[i], "--from") == 0) {
            report_from = strtoull(argv[++i], NULL, 10);
        } else if (i + 1 < argc && strcmp(argv[i], "--to") == 0) {
            report_to = strtoull(argv[++i], NULL, 10);
        } else {
            fprintf(stderr, "what is %s?\n", argv[i]);
            return 1;
        }
    }
    if (log_file != NULL || alone.wav != NULL || !disc) {
        run = &alone;
        run->target = &rig_port;
        if (run->wav != NULL) {
            wav_header(run->wav, 0);
        }
        sd_set_trace(watch_trace, NULL);
        play(&rig_port);
        if (run->wav != NULL) {
            wav_header(run->wav, run->wav_frames);
            fclose(run->wav);
        }
        if (log_file != NULL) {
            fclose(log_file);
            log_file = NULL;
        }
    }
    if (disc && !with_disc()) {
        bad++;
    }
    printf(bad ? "%d DIFFERENCES\n" : "all the same\n", bad);
    return bad != 0;
}
