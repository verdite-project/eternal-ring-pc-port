/* The sound driver, sequencer and synthesizer against the disc's own (iop_oracle.h): the same calls to both, then every
   libsd call each made, with the frame it was made at, and the sound, compared to the bit.

     oracle_test <image.iso> [scenario]    without an image: skipped (77) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "iop_oracle.h"
#include "sd.h"
#include "spu2.h"
#include "spu2_internal.h"

/* ---- One run --------------------------------------------------------------------------------------------------------- */
typedef struct {
    char *text; /* "frame call\n" for each libsd call */
    size_t length;
    size_t room;
    unsigned lines;
    uint32_t crc;
    int peak;
} Run;

static void record(void *user, const char *line) {
    Run *r = user;
    char stamped[320];
    int n = snprintf(stamped, sizeof(stamped), "%llu %s\n", (unsigned long long)sound_time(), line);

    if (r->length + (size_t)n + 1 > r->room) {
        r->room = r->room * 2 + 65536;
        r->text = realloc(r->text, r->room);
        if (r->text == NULL) {
            exit(1);
        }
    }
    memcpy(r->text + r->length, stamped, (size_t)n + 1);
    r->length += (size_t)n;
    r->lines++;
}

static Run *running;

static void play(int fields) {
    static int16_t frames[801 * 2];
    int i;

    for (; fields > 0; fields--) {
        int32_t status[0x98 / 4 + 2] = {0};
        int count = 800 + fields % 2;

        rig_render(frames, count);
        running->crc = rig_crc(running->crc, frames, (size_t)count * 4);
        for (i = 0; i < count * 2; i++) {
            if (abs(frames[i]) > running->peak) {
                running->peak = abs(frames[i]);
            }
        }
        /* what the game asks each frame */
        status[0] = rig_remote(0x2010, 0, 0, 0, 0, 0);
        running->crc = rig_crc(running->crc, status, 4);
    }
}

/* ---- The scenarios ----------------------------------------------------------------------------------------------------- */
static void load_bank(const uint8_t *data, const RigBank *b, int port) {
    if (rig_load_bank(port, data + b->hd, b->hd_size, data + b->bd, b->bd_size) != 0) {
        fprintf(stderr, "a bank does not load\n");
        exit(1);
    }
}

static void music(int n) {
    uint32_t size;
    uint8_t *data = rig_read_entry(RIG_BGM_ENTRY + n, &size);
    RigFiles files;
    int slot;

    rig_find_files(data, size, &files);
    load_bank(data, &files.banks[0], RIG_PORT_BGM);
    for (slot = 0; slot < files.sq_count; slot++) {
        rig_load_sequence(slot, data + files.sq[slot], files.sq_size[slot]);
    }
    free(data);
    for (slot = 0; slot < files.sq_count; slot++) {
        int i;

        rig_play_sequence(slot, 127);
        play(900);
        rig_remote(0x2050, slot, 0, 0, 0, 0); /* pause, resume */
        play(20);
        rig_remote(0x2060, slot, 0, 0, 0, 0);
        play(200);
        for (i = 127; i > 0; i -= 4) { /* the fade */
            rig_remote(0x1060, slot, i, 0, 0, 0);
            play(1);
        }
        rig_remote(0x2040, slot, 0, 0, 0, 0);
        play(30);
    }
}

/* Each sequence to its end, and its start again, as the game replays it */
static void whole(int n) {
    uint32_t size;
    uint8_t *data = rig_read_entry(RIG_BGM_ENTRY + n, &size);
    RigFiles files;
    int slot;

    rig_find_files(data, size, &files);
    load_bank(data, &files.banks[0], RIG_PORT_BGM);
    for (slot = 0; slot < files.sq_count; slot++) {
        int fields = 0;

        rig_load_sequence(slot, data + files.sq[slot], files.sq_size[slot]);
        rig_play_sequence(slot, 127);
        while (rig_sequence_playing(slot) && fields++ < 600 * 60) {
            play(1);
        }
        rig_play_sequence(slot, 127);
        play(120);
        rig_remote(0x2040, slot, 0, 0, 0, 0);
        play(120);
    }
    free(data);
}

/* A pseudo-random stream for the effects, the same in both runs */
static uint32_t seed;
static int pick(int n) {
    seed = seed * 1103515245u + 12345u;
    return (int)(seed >> 16) % n;
}

/* Effects as the game plays them: up to 63 at once on the two banks, moved, bent, stopped, over the music */
static void effects(int stage) {
    uint32_t size;
    uint8_t *data = rig_read_entry(RIG_EFFECT_ENTRY, &size);
    RigFiles files;
    struct {
        int port, note, left;
    } keys[63] = {{0, 0, 0}};
    int i;
    int field;

    seed = 1;
    rig_find_files(data, size, &files);
    load_bank(data, &files.banks[0], RIG_PORT_EFFECTS);
    free(data);
    data = rig_read_entry(RIG_STAGE_ENTRY + stage, &size);
    rig_find_files(data, size, &files);
    load_bank(data, &files.banks[1], RIG_PORT_BGM);
    load_bank(data, &files.banks[0], RIG_PORT_STAGE_EFFECTS);
    rig_load_sequence(0, data + files.sq[0], files.sq_size[0]);
    free(data);
    rig_play_sequence(0, 100);
    for (field = 0; field < 1500; field++) {
        for (i = 0; i < 63; i++) {
            if (keys[i].left > 0) {
                if (--keys[i].left == 0) {
                    rig_note_off(keys[i].port, i, keys[i].note);
                } else if (i % 4 == 0) {
                    rig_note_control(keys[i].port, i, keys[i].note, 0, pick(128));
                    rig_note_control(keys[i].port, i, keys[i].note, 1, pick(128));
                    rig_note_control(keys[i].port, i, keys[i].note, 2, -pick(1200));
                }
            }
        }
        i = pick(63);
        if (keys[i].left == 0 && pick(3) != 0) {
            keys[i].port = pick(2) ? RIG_PORT_EFFECTS : RIG_PORT_STAGE_EFFECTS;
            keys[i].note = 48 + pick(32);
            keys[i].left = 20 + pick(200);
            rig_note_on(keys[i].port, i, pick(70), keys[i].note, 1 + pick(127), -pick(1000), pick(128));
        }
        if (field == 700) { /* the output off and on, as the option menu's mono switch does it */
            rig_remote(0x50, 0, 0, 0, 0, 0);
            play(2);
            rig_remote(0x40, 0, 0, 0, 0, 0);
        }
        play(1);
    }
    rig_remote(0x1030, 0, 0, 0, 0, 0);
    rig_remote(0x1030, 4, 0, 0, 0, 0);
    rig_remote(0x1030, 5, 0, 0, 0, 0);
    play(60);
}

/* Priorities and limits on the ports, with a bank of effects: voices stolen, and notes that wait */
static void limits(int stage) {
    rig_remote(0x1040, RIG_PORT_EFFECTS, 3, 0, 0, 0);
    rig_remote(0x1050, RIG_PORT_EFFECTS, 5, 0, 0, 0);
    rig_remote(0x1050, RIG_PORT_STAGE_EFFECTS, 12, 0, 0, 0);
    rig_remote(0xC0, 0, 0, 0, 0, 0);
    effects(stage);
}

static void streams(int first) {
    static uint32_t lsns[1024];
    int count = rig_stream_list(lsns, 1024);
    int i;

    for (i = first; i < first + 5 && i < count; i++) {
        if (rig_start_stream(lsns[i * 90 % count]) != 0) {
            fprintf(stderr, "a stream does not start\n");
            exit(1);
        }
        play(i == first ? 1400 : 90);
        if (i == first + 1) {
            rig_remote(0x50, 0, 0, 0, 0, 0);
            play(3);
            rig_remote(0x40, 0, 0, 0, 0, 0);
            play(60);
        }
        if (i == first + 2) {
            rig_remote(0x3070, 1, 0x4000, 0x2000, 0, 0);
            play(60);
        }
        rig_stop_stream();
        play(5);
    }
}

static const struct {
    const char *name;
    void (*run)(int argument);
    int first, last;
} scenarios[] = {{"music", music, 0, RIG_BGM_COUNT - 1},
                 {"whole", whole, 10, 10},
                 {"effects", effects, 0, 6},
                 {"limits", limits, 8, 11},
                 {"streams", streams, 0, 1}};

/* ---- libsd ------------------------------------------------------------------------------------------------------------- */
/* The port's libsd against the disc's LIBSD.IRX: sceSdNote2Pitch for every input the synthesizer can give it, and the
   registers sceSdInit and sceSdSetEffectAttr leave */
static uint16_t port_register(int halfword) {
    int byte = halfword * 2;

    if (byte >= 0x760) {
        return byte < 0x7B0 ? spu2_read_reg(byte >= 0x788, (unsigned)(byte >= 0x788 ? byte - 0x28 : byte)) : 0;
    }
    return spu2_shadow(byte >> 10, (unsigned)(byte & 0x3FF));
}

static int libsd(const SoundHost *host) {
    static uint16_t mine[0x400];
    unsigned pitches = 0;
    unsigned wrong = 0;
    unsigned registers = 0;
    int centre, fine, note, bend, r, mode;

    sound_init(host);
    sd_init(0);
    spu2_apply_pending();
    for (r = 0; r < 0x400; r++) {
        mine[r] = port_register(r);
    }
    if (!iop_oracle_libsd_start(host)) {
        return 0;
    }
    iop_oracle_libsd(4, 0, 0, 0, 0);
    for (r = 0; r < 0x400; r++) {
        /* what a write leaves behind in these is no state: key on and off, the transfer address and FIFO; and
           the port has no digital output */
        int in_core = r * 2 < 0x760 ? (r * 2) & 0x3FF : 0;

        if ((in_core >= 0x1A0 && in_core < 0x1B2) || in_core == 0x344 || in_core == 0x340 || in_core == 0x342 ||
            r * 2 >= 0x7B0) {
            continue;
        }
        if (mine[r] != oracle_registers[r]) {
            printf("  sceSdInit: register %03x is %04x, LIBSD's %04x\n", r * 2, mine[r], oracle_registers[r]);
            registers++;
        }
    }
    for (mode = 0; mode < 10; mode++) {
        spu2_sd_effect_attr attr = {1, mode, 0x2700, 0x1234, 0x28, 0x31};
        uint32_t at = 0x1000;

        if (mode == 7 || mode == 8) {
            continue; /* echo and delay, whose delay and feedback ico-audio leaves out: the game asks for mode 4 only */
        }
        sd_set_time_now();
        sd_set_effect_attr(1, &attr);
        spu2_apply_pending();
        memcpy(host->iop_ram + at, &attr, sizeof(attr));
        iop_oracle_libsd(23, 1, at, 0, 0);
        for (r = 0; r < 0x400; r++) {
            int byte = r * 2;

            if ((byte >= 0x6E0 && byte < 0x740) || (byte >= 0x788 && byte < 0x7B0)) {
                if (port_register(r) != oracle_registers[r]) {
                    printf("  sceSdSetEffectAttr, mode %d: register %03x is %04x, LIBSD's %04x\n", mode, byte,
                           port_register(r), oracle_registers[r]);
                    registers++;
                }
            }
        }
    }
    for (centre = 0; centre < 128; centre += 5) {
        for (fine = 0; fine < 128; fine += 9) {
            for (note = 0; note < 128; note++) {
                for (bend = -127; bend <= 1600; bend += 53) {
                    uint16_t a = sd_note2pitch((uint16_t)centre, (uint16_t)fine, (uint16_t)note, (int16_t)bend);
                    uint16_t b = (uint16_t)iop_oracle_libsd(13, (uint32_t)centre, (uint32_t)fine, (uint32_t)note,
                                                            (uint32_t)bend);

                    pitches++;
                    if (a != b && wrong++ < 5) {
                        printf("  sceSdNote2Pitch(%d, %d, %d, %d) is %04x, LIBSD's %04x\n", centre, fine, note, bend, a, b);
                    }
                }
            }
        }
    }
    printf("libsd        %u pitches, %u wrong; %u registers wrong%s\n", pitches, wrong, registers,
           iop_oracle_errors ? "  (the oracle had errors)" : "");
    return wrong == 0 && registers == 0 && iop_oracle_errors == 0;
}

/* ---- Comparing ------------------------------------------------------------------------------------------------------- */
static void show_difference(const Run *a, const Run *b) {
    size_t i = 0;
    size_t start = 0;

    while (a->text[i] != 0 && a->text[i] == b->text[i]) {
        if (a->text[i++] == '\n') {
            start = i;
        }
    }
    {
        int back = 0;

        while (start > 0 && back < 6) {
            start--;
            if (start == 0 || a->text[start - 1] == '\n') {
                back++;
            }
        }
    }
    printf("--- the port\n%.900s\n--- the disc's modules\n%.900s\n", a->text + start, b->text + start);
}

static int compare(int s, int argument) {
    Run runs[2];
    int same;
    int k;
    int errors;

    memset(runs, 0, sizeof(runs));
    for (k = 0; k < 2; k++) {
        runs[k].room = 1 << 20;
        runs[k].text = calloc(1, runs[k].room);
        running = &runs[k];
        sd_set_trace(record, running);
        rig_start(k == 0 ? &rig_port : &iop_oracle);
        scenarios[s].run(argument);
        sd_set_trace(NULL, NULL);
    }
    errors = iop_oracle_errors;
    same = runs[0].length == runs[1].length && memcmp(runs[0].text, runs[1].text, runs[0].length) == 0;
    printf("%-8s %2d  calls %6u %6u  peak %5d  %4llu million instructions  calls %s, sound %s%s\n", scenarios[s].name,
           argument, runs[0].lines, runs[1].lines, runs[0].peak, (unsigned long long)iop_oracle_instructions / 1000000, same ? "the same" : "DIFFER", runs[0].crc == runs[1].crc ? "the same" : "DIFFERS",
           errors ? "  (the oracle had errors)" : "");
    if (!same) {
        show_difference(&runs[0], &runs[1]);
    }
    if (getenv("ER_ORACLE_TRACE") != NULL) {
        for (k = 0; k < 2; k++) {
            char path[512];
            FILE *f;

            snprintf(path, sizeof(path), "%s.%d", getenv("ER_ORACLE_TRACE"), k);
            f = fopen(path, "wb");
            if (f != NULL) {
                fwrite(runs[k].text, 1, runs[k].length, f);
                fclose(f);
            }
        }
    }
    same = same && runs[0].crc == runs[1].crc && errors == 0 && runs[0].peak > 500;
    free(runs[0].text);
    free(runs[1].text);
    return same;
}

int main(int argc, char **argv) {
    int failed = 0;
    int s;

    if (argc < 2 || argv[1][0] == 0) {
        printf("no disc image: skipped\n");
        return 77;
    }
    if (!rig_open(argv[1])) {
        return 1;
    }
    for (s = 0; s < (int)(sizeof(scenarios) / sizeof(scenarios[0])); s++) {
        int i;

        if (argc > 2 && strcmp(argv[2], scenarios[s].name) != 0) {
            continue;
        }
        for (i = argc > 3 ? atoi(argv[3]) : scenarios[s].first; i <= (argc > 3 ? atoi(argv[3]) : scenarios[s].last); i++) {
            failed += !compare(s, i);
        }
    }
    if (argc < 3 || strcmp(argv[2], "libsd") == 0) {
        failed += !libsd(rig_host());
    }
    rig_close();
    printf(failed ? "%d FAILED\n" : "all the same\n", failed);
    return failed != 0;
}
