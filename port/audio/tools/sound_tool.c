/* sound_tool: the disc's sound, for developers. It lists the banks, the sequences and the voice streams, and renders
   any of them to a WAV file with the port's own driver, synthesizer and SPU2. It opens no sound device. What it writes
   is the game's content: keep it out of the repository.

     sound_tool <image.iso> list                            everything, with what the headers say
     sound_tool <image.iso> music <n> <out.wav> [seconds] [slot]    pack n (0-26); slot: one of its sequences
     sound_tool <image.iso> effect <entry> <program> <out.wav> [note]    entry 2, or a stage's files (0x76C on)
     sound_tool <image.iso> effects <entry> <out folder>    every program of the bank, a file each
     sound_tool <image.iso> voice <row> <column> <out.wav>  a stream by the game's table (row: the stage)
     sound_tool <image.iso> stream <n> <out.wav>            the nth stream of the file
     sound_tool <image.iso> time <n>                        how long pack n takes to make, 1024 frames at a time
     sound_tool <image.iso> check                           renders everything, writes nothing: levels in one table */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "sound_clock.h"
#include "sound_rig.h"

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* ---- What a header says ------------------------------------------------------------------------------------------ */
/* The programs a bank has: its program chunk's offset is at 0x14 of the header chunk; the chunk has its last number at
   0xC and then an offset each, -1 for none */
static int bank_programs(const uint8_t *hd, int *programs, int max) {
    const uint8_t *chunk = hd + rd32(hd + 0x10 + 0x14);
    int count = 0;
    uint32_t i;

    for (i = 0; i <= rd32(chunk + 0xC) && i < 128; i++) {
        if (rd32(chunk + 0x10 + i * 4) != 0xFFFFFFFFu && count < max) {
            programs[count++] = (int)i;
        }
    }
    return count;
}

/* ---- Rendering --------------------------------------------------------------------------------------------------- */
#define BLOCK 800 /* a field, near enough: the game's calls come this often */

typedef struct {
    int16_t *frames;
    uint32_t count;
    uint32_t room;
} Take;

static void take_render(Take *t, uint32_t frames) {
    if (t->count + frames > t->room) {
        t->room = (t->count + frames) * 2;
        t->frames = realloc(t->frames, (size_t)t->room * 4);
        if (t->frames == NULL) {
            fprintf(stderr, "out of memory\n");
            exit(1);
        }
    }
    rig_render(t->frames + (size_t)t->count * 2, (int)frames);
    t->count += frames;
}

/* Renders until nothing sounds for a quarter of a second, or `most` seconds */
static void take_tail(Take *t, double most) {
    uint32_t quiet = 0;
    uint32_t end = t->count + (uint32_t)(most * SOUND_RATE);

    while (quiet < SOUND_RATE / 4 && t->count < end) {
        uint32_t i;
        int silent = 1;

        take_render(t, BLOCK);
        for (i = t->count - BLOCK; i < t->count; i++) {
            if (abs(t->frames[i * 2]) > 2 || abs(t->frames[i * 2 + 1]) > 2) {
                silent = 0;
            }
        }
        quiet = silent ? quiet + BLOCK : 0;
    }
}

static int take_finish(Take *t, const char *name, const char *path) {
    RigLevels l;
    SoundStatus s;
    int ok = 1;

    rig_measure(t->frames, t->count, &l);
    sound_status(&s);
    printf("%-22s %8.2f s  peak %5d  rms %7.1f  dc %6.1f  step %5d  clipped %6u  notes %llu  keys %llu\n", name,
           t->count / (double)SOUND_RATE, l.peak, l.rms, l.dc, l.max_step, (unsigned)l.clipped,
           (unsigned long long)s.notes, (unsigned long long)s.key_ons);
    if (path != NULL) {
        ok = rig_write_wav(path, t->frames, t->count);
    }
    free(t->frames);
    memset(t, 0, sizeof(*t));
    return ok;
}

static int load_bank(const uint8_t *data, const RigBank *b, int port) {
    return rig_load_bank(port, data + b->hd, b->hd_size, data + b->bd, b->bd_size);
}

static int render_music(int n, int only, double seconds, const char *path) {
    uint32_t size;
    uint8_t *data = rig_read_entry(RIG_BGM_ENTRY + n, &size);
    RigFiles files;
    Take t = {0};
    char name[32];
    int slot;

    if (data == NULL) {
        return 0;
    }
    rig_find_files(data, size, &files);
    for (slot = 0; slot < files.sq_count; slot++) {
        if (only >= 0 && slot != only) {
            continue;
        }
        rig_start(&rig_port);
        if (load_bank(data, &files.banks[0], RIG_PORT_BGM) != 0 ||
            rig_load_sequence(slot, data + files.sq[slot], files.sq_size[slot]) != 0) {
            fprintf(stderr, "music %d: it does not load\n", n);
            free(data);
            return 0;
        }
        rig_play_sequence(slot, 127);
        while (t.count < seconds * SOUND_RATE && rig_sequence_playing(slot)) {
            take_render(&t, BLOCK);
        }
        take_tail(&t, 5);
        snprintf(name, sizeof(name), "music %d, slot %d", n, slot);
        if (!take_finish(&t, name, path)) {
            free(data);
            return 0;
        }
        if (path != NULL) {
            break;
        }
    }
    free(data);
    return 1;
}

static int render_effect(int entry, int bank, int program, int note, const char *path) {
    uint32_t size;
    uint8_t *data = rig_read_entry(entry, &size);
    RigFiles files;
    Take t = {0};
    char name[32];

    if (data == NULL) {
        return 0;
    }
    rig_find_files(data, size, &files);
    rig_start(&rig_port);
    if (files.bank_count <= bank || load_bank(data, &files.banks[bank], RIG_PORT_EFFECTS) != 0) {
        fprintf(stderr, "entry %#x: no bank, or it does not load\n", entry);
        free(data);
        return 0;
    }
    rig_note_on(RIG_PORT_EFFECTS, 0, program, note, 127, 0, 63);
    take_render(&t, SOUND_RATE);
    take_tail(&t, 4);
    rig_note_off(RIG_PORT_EFFECTS, 0, note);
    take_tail(&t, 4);
    snprintf(name, sizeof(name), "effect %#x/%d", entry, program);
    free(data);
    return take_finish(&t, name, path);
}

static int render_effects(int entry, const char *folder) {
    uint32_t size;
    uint8_t *data = rig_read_entry(entry, &size);
    RigFiles files;
    int programs[128];
    char path[1024];
    int count;
    int i;

    if (data == NULL) {
        return 0;
    }
    rig_find_files(data, size, &files);
    count = files.bank_count > 0 ? bank_programs(data + files.banks[0].hd, programs, 128) : 0;
    free(data);
    for (i = 0; i < count; i++) {
        snprintf(path, sizeof(path), "%s/effect_%03x_%03d.wav", folder != NULL ? folder : "", (unsigned)entry,
                 programs[i]);
        if (!render_effect(entry, 0, programs[i], 60, folder != NULL ? path : NULL)) {
            return 0;
        }
    }
    return 1;
}

static int render_stream(uint32_t lsn, const char *name, const char *path) {
    Take t = {0};
    SoundStatus s;

    rig_start(&rig_port);
    if (rig_start_stream(lsn) != 0) {
        fprintf(stderr, "%s: it does not start\n", name);
        return 0;
    }
    do {
        take_render(&t, BLOCK);
        sound_status(&s);
    } while (s.stream[1] == 3 && t.count < 600 * SOUND_RATE);
    rig_stop_stream();
    return take_finish(&t, name, path);
}

static int list(void) {
    static uint32_t lsns[1024];
    int streams = rig_stream_list(lsns, 1024);
    int entry;
    int row;
    int i;

    for (entry = 0; entry < RIG_ENTRIES; entry++) {
        uint32_t size;
        uint8_t *data = rig_read_entry(entry, &size);
        RigFiles files;

        if (data == NULL) {
            continue;
        }
        rig_find_files(data, size, &files);
        for (i = 0; i < files.bank_count; i++) {
            const RigBank *b = &files.banks[i];
            int programs[128];

            printf("entry %#05x  bank      at %#8x  header %5u  samples %6u  programs %d\n", entry, b->hd, b->hd_size,
                   b->bd_size, bank_programs(data + b->hd, programs, 128));
        }
        for (i = 0; i < files.sq_count; i++) {
            printf("entry %#05x  sequence  at %#8x  %u bytes\n", entry, files.sq[i], files.sq_size[i]);
        }
        free(data);
    }
    for (i = 0; i < streams; i++) {
        uint8_t sector[2048];

        if (rig_disc_read(lsns[i], 1, sector)) {
            printf("stream %3d  sector %u  %u Hz  %u channels  %.2f s\n", i, lsns[i], rd32(sector + 0xC),
                   rd32(sector + 0x10), rd32(sector + 0x24) / 4 / (double)SOUND_RATE);
        }
    }
    for (row = 0; row < 128; row++) {
        for (i = 0; i < RIG_STREAM_COLUMNS; i++) {
            uint32_t lsn;
            int n;

            if (!rig_stream_sector(row, i, &lsn)) {
                break;
            }
            for (n = 0; n < streams && lsns[n] != lsn; n++) {
            }
            if (n < streams && n != 0) {
                printf("voice row %d column %d: stream %d\n", row, i, n);
            }
        }
    }
    return 1;
}

/* How long the sound device's thread needs for its 1024 frames, all of a music with an effect twice a second and a
   voice stream over it: the longest, and on average */
static int time_music(int n) {
    static int16_t frames[1024 * 2];
    static uint32_t lsns[1024];
    uint32_t size;
    uint8_t *data = rig_read_entry(RIG_BGM_ENTRY + n, &size);
    RigFiles files;
    SoundClockStats s;
    clock_t start;
    int i;

    if (data == NULL || rig_stream_list(lsns, 1024) == 0) {
        free(data);
        return 0;
    }
    rig_find_files(data, size, &files);
    rig_start(&rig_port);
    load_bank(data, &files.banks[0], RIG_PORT_BGM);
    load_bank(data, &files.banks[0], RIG_PORT_EFFECTS);
    rig_load_sequence(files.sq_count > 1, data + files.sq[files.sq_count > 1], files.sq_size[files.sq_count > 1]);
    rig_play_sequence(files.sq_count > 1, 127);
    rig_start_stream(lsns[0]);
    sound_clock_start(1, NULL);
    start = clock();
    for (i = 0; i < 60 * SOUND_RATE / 1024; i++) {
        if (i % 24 == 0) {
            rig_note_on(RIG_PORT_EFFECTS, i / 24 % 100, 0, 48 + i % 24, 127, 0, 63);
        }
        sound_clock_pull(frames, 1024);
    }
    sound_clock_stats(&s);
    printf("music %d: 1024 frames (%.1f ms) take %.2f ms on average, %.2f ms at most\n", n, 1024000.0 / SOUND_RATE,
           (double)(clock() - start) * 1000 / CLOCKS_PER_SEC / i, s.busiest * 1024000.0 / SOUND_RATE);
    free(data);
    return 1;
}

static int check(void) {
    static uint32_t lsns[1024];
    int streams = rig_stream_list(lsns, 1024);
    char name[32];
    int i;

    for (i = 0; i < RIG_BGM_COUNT; i++) {
        if (!render_music(i, -1, 600, NULL)) {
            return 0;
        }
    }
    if (!render_effects(RIG_EFFECT_ENTRY, NULL)) {
        return 0;
    }
    for (i = RIG_STAGE_ENTRY; i < RIG_STAGE_ENTRY + 0x64; i++) {
        uint32_t size;
        uint8_t *data = rig_read_entry(i, &size);
        RigFiles files = {0};

        if (data != NULL) {
            rig_find_files(data, size, &files);
            free(data);
        }
        if (files.bank_count > 0 && !render_effects(i, NULL)) {
            return 0;
        }
    }
    for (i = 0; i < streams; i++) {
        snprintf(name, sizeof(name), "stream %d", i);
        if (!render_stream(lsns[i], name, NULL)) {
            return 0;
        }
    }
    return 1;
}

int main(int argc, char **argv) {
    const char *what = argc > 2 ? argv[2] : "";
    int ok = 0;

    if (argc < 3 || !rig_open(argv[1])) {
        fprintf(stderr, "usage: sound_tool <image.iso> list | music | effect | effects | voice | stream | time | check ... "
                        "(see the top of port/audio/tools/sound_tool.c)\n");
        return 2;
    }
    if (strcmp(what, "list") == 0) {
        ok = list();
    } else if (strcmp(what, "check") == 0) {
        ok = check();
    } else if (strcmp(what, "time") == 0 && argc > 3) {
        ok = time_music(atoi(argv[3]));
    } else if (strcmp(what, "music") == 0 && argc > 4) {
        ok = render_music(atoi(argv[3]), argc > 6 ? atoi(argv[6]) : -1, argc > 5 ? atof(argv[5]) : 600, argv[4]);
    } else if (strcmp(what, "effect") == 0 && argc > 5) {
        ok = render_effect((int)strtol(argv[3], NULL, 0), 0, atoi(argv[4]), argc > 6 ? atoi(argv[6]) : 60, argv[5]);
    } else if (strcmp(what, "effects") == 0 && argc > 4) {
        ok = render_effects((int)strtol(argv[3], NULL, 0), argv[4]);
    } else if (strcmp(what, "voice") == 0 && argc > 5) {
        uint32_t lsn;

        ok = rig_stream_sector(atoi(argv[3]), atoi(argv[4]), &lsn) && render_stream(lsn, "voice", argv[5]);
    } else if (strcmp(what, "stream") == 0 && argc > 4) {
        static uint32_t lsns[1024];
        int n = atoi(argv[3]);

        ok = n >= 0 && n < rig_stream_list(lsns, 1024) && render_stream(lsns[n], "stream", argv[4]);
    }
    rig_close();
    if (!ok) {
        fprintf(stderr, "failed\n");
    }
    return ok ? 0 : 1;
}
