/* The disc's own sound, measured: what a person would notice at once if it were wrong. Silent.
     disc_sound_test <image.iso> music | effects | streams [i n]: the i-th of n shares
   music:   every sequence of the packs and the stages played to its end: as many notes, and as long, as a second reading of its data (here, not the
            driver's code) says; it sounds, with no offset
   effects: every program of the effect bank and of the stages' banks sounds, with no offset
   streams: the streams' lengths, and that what is heard is the PCM on the disc
   Exits 77 (skipped) without an image. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sound_rig.h"

#define BLOCK 256
static int failures;
static int checks;
static int only_i = 0;
static int only_n = 1;

static void check(int ok, const char *who, const char *what, double got, double want) {
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL: %s: %s: got %g, want %g\n", who, what, got, want);
    }
}

static int mine(int i) {
    return i % only_n == only_i;
}

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* ---- A sequence read on its own -------------------------------------------------------------------------------------- */
typedef struct {
    unsigned notes;
    double seconds;
    unsigned tempos;
    unsigned loops;
} Song;

static uint32_t number(const uint8_t **p) {
    uint32_t v = 0;

    do {
        v = v << 7 | (**p & 0x7F);
    } while (*(*p)++ & 0x80);
    return v;
}

/* 0 if it is not understood */
static int read_song(const uint8_t *sq, uint32_t size, Song *song) {
    const uint8_t *midi = sq + rd32(sq + rd32(sq + 8) + 0x14);
    const uint8_t *block = midi + rd32(midi + 0x10);
    unsigned division = (unsigned)(block[4] | block[5] << 8);
    unsigned table = rd32(block) >= 0xC && block[6] == 1 && block[7] == 0 ? (unsigned)(block[8] | block[9] << 8) : 0;
    const uint8_t *p = block + rd32(block);
    double us_per_beat = 500000;
    double us = 0;
    int status = 0;

    memset(song, 0, sizeof(*song));
    us += number(&p) * us_per_beat / division;
    while (p < sq + size) {
        int last = 0;
        int kind;

        if (*p & 0x80) {
            status = *p++;
        }
        kind = status & 0xF0;
        if (status == 0xFF) {
            int type = *p++;
            uint32_t length = number(&p);

            if (type == 0x2F) {
                song->seconds = us / 1e6;
                return 1;
            }
            if (type == 0x51) {
                us_per_beat = p[0] << 16 | p[1] << 8 | p[2];
                song->tempos++;
            }
            p += length;
        } else if (kind == 0xF0) {
            return 0;
        } else if (kind == 0x80 || kind == 0xC0 || kind == 0xD0 || (kind == 0xA0 && table != 0)) {
            last = *p++;
            if (kind == 0xA0) {
                unsigned at = (unsigned)((status & 15) | (last & 0xF0)) * 2;

                if (at < table && (block[10 + at] & 0xF0) == 0x90) {
                    song->notes++;
                }
            }
        } else {
            int first = *p++;

            last = *p++ | (first & 0x80);
            if (kind == 0x90 && (last & 0x7F) != 0) {
                song->notes++;
            }
            if (kind == 0xB0 && (first & 0x7F) == 0x26) {
                song->loops++;
            }
        }
        if (!(last & 0x80)) {
            us += number(&p) * us_per_beat / division;
        }
    }
    return 0;
}

/* ---- Levels over a long sound ------------------------------------------------------------------------------------------ */
typedef struct {
    double sum;
    double square;
    uint64_t count;
    int peak;
    uint32_t clipped;
} Levels;

static void levels_add(Levels *l, const int16_t *frames, int count) {
    int i;

    for (i = 0; i < count * 2; i++) {
        int s = frames[i];

        l->sum += s;
        l->square += (double)s * s;
        l->peak = abs(s) > l->peak ? abs(s) : l->peak;
        l->clipped += abs(s) >= 32764; /* the mixer's limit, less the master volume of 0x3FFF / 0x4000 */
    }
    l->count += (uint64_t)count * 2;
}

static void levels_print(const char *who, const Levels *l) {
    printf("%-26s %7.2f s  peak %5d  rms %6.0f  offset %6.1f  at the limit %u\n", who,
           (double)l->count / 2 / SOUND_RATE, l->peak, sqrt(l->square / (double)l->count), l->sum / (double)l->count,
           (unsigned)l->clipped);
}

/* ---- The parts ----------------------------------------------------------------------------------------------------------- */
static void music(void) {
    int entry;
    int n = 0;

    for (entry = RIG_BGM_ENTRY; entry < RIG_STAGE_ENTRY + 0x64; entry++) {
        uint32_t size;
        uint8_t *data;
        RigFiles files;
        int slot;

        if (entry == RIG_BGM_ENTRY + RIG_BGM_COUNT) {
            check(n == RIG_BGM_COUNT, "music", "pieces with sequences", n, RIG_BGM_COUNT);
            entry = RIG_STAGE_ENTRY;
        }
        data = rig_read_entry(entry, &size);
        if (data == NULL) {
            continue;
        }
        rig_find_files(data, size, &files);
        if (files.sq_count == 0 || !mine(n++)) {
            free(data);
            continue;
        }
        for (slot = 0; slot < files.sq_count; slot++) {
            static int16_t frames[BLOCK * 2];
            const RigBank *b = &files.banks[files.bank_count - 1]; /* a stage's effects are before its music */
            char who[40];
            Levels l = {0};
            Song song;
            SoundStatus s;
            double seconds;
            uint64_t begin;

            snprintf(who, sizeof(who), "music %#x, sequence %d", (unsigned)entry, slot);
            check(read_song(data + files.sq[slot], files.sq_size[slot], &song), who, "its data reads", 0, 1);
            check(song.loops == 0, who, "loops inside it (not counted here)", song.loops, 0);
            rig_start(&rig_port);
            check(rig_load_bank(RIG_PORT_BGM, data + b->hd, b->hd_size, data + b->bd, b->bd_size) == 0, who,
                  "its bank loads", 0, 1);
            check(rig_load_sequence(slot, data + files.sq[slot], files.sq_size[slot]) == 0, who, "it loads", 0, 1);
            rig_play_sequence(slot, 127);
            begin = sound_time();
            do {
                rig_render(frames, BLOCK);
                levels_add(&l, frames, BLOCK);
                sound_status(&s);
            } while (s.sequence[slot] == 2 && l.count < 1200ull * 2 * SOUND_RATE);
            /* the sequencer is told of 4167 us in each of the timer's periods, which are longer */
            seconds = (double)(sound_time() - begin) / (SOUND_TICK_NUM / (double)SOUND_TICK_DEN) * 0.004167;
            check(s.notes == song.notes, who, "notes", (double)s.notes, song.notes);
            check(fabs(seconds - song.seconds) < 0.02, who, "seconds", seconds, song.seconds);
            check(l.square / (double)l.count > 100.0 * 100.0, who, "loudness", sqrt(l.square / (double)l.count), 100);
            check(fabs(l.sum / (double)l.count) < 0.015 * sqrt(l.square / (double)l.count), who, "offset",
                  l.sum / (double)l.count, 0);
            printf("%u notes, %u tempos; ", song.notes, song.tempos);
            levels_print(who, &l);
        }
        free(data);
    }
}

/* The programs that have splits (after the offsets at +0x10 of the program chunk) */
static int programs(const uint8_t *hd, int *list) {
    const uint8_t *chunk = hd + rd32(hd + 0x10 + 0x14);
    int count = 0;
    uint32_t i;

    for (i = 0; i <= rd32(chunk + 0xC) && i < 128; i++) {
        uint32_t at = rd32(chunk + 0x10 + i * 4);

        if (at != 0xFFFFFFFFu && chunk[at + 4] != 0) {
            list[count++] = (int)i;
        }
    }
    return count;
}

static void effect(const uint8_t *data, const RigBank *b, int entry, int program) {
    static int16_t frames[SOUND_RATE * 2];
    const uint8_t *hd = data + b->hd;
    const uint8_t *chunk = hd + rd32(hd + 0x10 + 0x14);
    const uint8_t *prog = chunk + rd32(chunk + 0x10 + (uint32_t)program * 4);
    const uint8_t *split = prog + rd32(prog);
    int low = split[2] & 0x7F;
    int high = split[4] & 0x7F;
    Levels l = {0};
    char who[40];

    snprintf(who, sizeof(who), "effect %#x/%d", (unsigned)entry, program);
    rig_start(&rig_port);
    check(rig_load_bank(RIG_PORT_EFFECTS, hd, b->hd_size, data + b->bd, b->bd_size) == 0, who, "its bank loads", 0, 1);
    rig_note_on(RIG_PORT_EFFECTS, 0, program, 60 < low ? low : 60 > high ? high : 60, 127, 0, 63);
    rig_render(frames, SOUND_RATE);
    levels_add(&l, frames, SOUND_RATE);
    check(l.peak > 50, who, "loudest sample", l.peak, 50);
    levels_print(who, &l);
}

static void effects(void) {
    int entry;
    int n = 0;

    for (entry = 0; entry < RIG_ENTRIES; entry++) {
        uint32_t size;
        uint8_t *data;
        RigFiles files;
        int list[128];
        int count;
        int i;

        if (entry != RIG_EFFECT_ENTRY && (entry < RIG_STAGE_ENTRY || entry >= RIG_STAGE_ENTRY + 0x64)) {
            continue;
        }
        data = rig_read_entry(entry, &size);
        if (data == NULL) {
            continue;
        }
        rig_find_files(data, size, &files);
        count = files.bank_count > 0 ? programs(data + files.banks[0].hd, list) : 0;
        for (i = 0; i < count; i++) {
            if (mine(n++)) {
                effect(data, &files.banks[0], entry, list[i]);
            }
        }
        free(data);
    }
    check(n > 70, "effects", "programs found", n, 70);
}

/* What a stream plays against its PCM on the disc: the delay and the gain that fit best, and what is left over */
static void streams(void) {
    static uint32_t lsns[1024];
    static uint8_t body[16 * 2048];
    static int16_t heard[SOUND_RATE * 2];
    int count = rig_stream_list(lsns, 1024);
    int n;

    check(count == 472, "streams", "how many", count, 472);
    for (n = 0; n < count; n++) {
        uint8_t header[2048];
        uint32_t size;
        uint32_t frames;
        SoundStatus s;
        Levels l = {0};
        char who[32];
        double best = 0;
        int best_delay = -1;
        int delay;
        int ch;

        if (!mine(n)) {
            continue;
        }
        snprintf(who, sizeof(who), "stream %d", n);
        rig_disc_read(lsns[n], 1, header);
        size = rd32(header + 0x24);
        rig_disc_read(lsns[n] + 1, 16, body);
        rig_start(&rig_port);
        check(rig_start_stream(lsns[n]) == 0, who, "it starts", 0, 1);
        rig_render(heard, SOUND_RATE);
        levels_add(&l, heard, SOUND_RATE);
        for (ch = 0; ch < 2; ch++) {
            /* 8000 frames of the disc's: channel blocks of 512 bytes, 256 samples */
            double silent = 0;
            int i;

            best = 0;
            for (delay = 0; delay < 2048; delay++) {
                double xy = 0;
                double xx = 0;
                double yy = 0;

                for (i = 0; i < 8000; i += 3) {
                    int at = (i / 256 * 2 + ch) * 512 + i % 256 * 2;
                    double x = (int16_t)(body[at] | body[at + 1] << 8);
                    double y = heard[(i + delay) * 2 + ch];

                    xy += x * y;
                    xx += x * x;
                    yy += y * y;
                }
                silent = xx;
                if (xx > 0 && yy > 0 && xy / sqrt(xx * yy) > best) {
                    best = xy / sqrt(xx * yy);
                    best_delay = delay;
                }
            }
            if (silent > 2667 * 20.0 * 20.0) {
                check(best > 0.9, who, ch ? "right: likeness to the disc's PCM" : "left: likeness to the disc's PCM", best,
                      0.9);
            }
        }
        for (frames = SOUND_RATE; frames < 600 * SOUND_RATE; frames += BLOCK) {
            sound_status(&s);
            if (s.stream[1] != 3) {
                break;
            }
            rig_render(heard, BLOCK);
            levels_add(&l, heard, BLOCK);
        }
        /* the driver ends it by what the SPU2 has taken, up to two of its half buffers (256 frames) ahead of what is heard,
           or when its last ring block has been played: up to a ring (64 KB, 0.34 s) late */
        check((frames == SOUND_RATE || frames >= size / 4 - 512) && frames < size / 4 + 0x10000 / 4 + SOUND_RATE, who,
              "frames", frames, size / 4);
        check(l.peak > 1000, who, "loudest sample", l.peak, 1000);
        printf("likeness %.4f at %d; ", best, best_delay);
        levels_print(who, &l);
    }
}

int main(int argc, char **argv) {
    const char *part = argc > 2 ? argv[2] : "";

    if (argc < 2 || argv[1][0] == 0) {
        printf("skipped: no disc image\n");
        return 77;
    }
    if (!rig_open(argv[1])) {
        return 1;
    }
    if (argc > 4) {
        only_i = atoi(argv[3]);
        only_n = atoi(argv[4]) > 0 ? atoi(argv[4]) : 1;
    }
    if (strcmp(part, "music") == 0) {
        music();
    } else if (strcmp(part, "effects") == 0) {
        effects();
    } else if (strcmp(part, "streams") == 0) {
        streams();
    } else {
        printf("no part %s\n", part);
        failures++;
    }
    rig_close();
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
