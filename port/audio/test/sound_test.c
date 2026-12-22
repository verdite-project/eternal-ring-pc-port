/* The sound with no disc and no device, on a bank and sequences made here: the timer's period, the music's tempo and
   notes, the envelopes, loop points, pitch, pan, the player's volumes, save states. Silent. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "spu2.h"
#include "sound_clock.h"
#include "sound_rig.h"
#include "sound_thread.h"
#undef near /* (windows.h's) */

static int failures;
static int checks;

static void check(int ok, const char *what, double got, double want) {
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL: %s: got %g, want %g\n", what, got, want);
    }
}

static void near(const char *what, double got, double want, double by) {
    check(fabs(got - want) <= by, what, got, want);
}

/* ---- A bank ------------------------------------------------------------------------------------------------------------ */
static void p16(uint8_t *p, unsigned v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}
static void p32(uint8_t *p, uint32_t v) {
    p16(p, v & 0xFFFF);
    p16(p + 2, v >> 16);
}
static void chunk(uint8_t *p, const char *tag, uint32_t size) {
    int i;

    memcpy(p, "IECS", 4);
    for (i = 0; i < 4; i++) {
        p[4 + i] = (uint8_t)tag[3 - i];
    }
    p32(p + 8, size);
}

/* Program 0: one sample, a sine of 100 points at 48 kHz that loops, its envelope adsr1/adsr2; dry only */
#define SINE_POINTS 700 /* 7 periods, 25 blocks of 28 */
static uint8_t bank_hd[0x200];
static uint8_t bank_bd[16 + SINE_POINTS / 28 * 16];

static void make_bank(unsigned adsr1, unsigned adsr2) {
    uint8_t *h = bank_hd;
    int block;

    memset(bank_hd, 0, sizeof(bank_hd));
    memset(bank_bd, 0, sizeof(bank_bd));
    chunk(h, "Vers", 0x10);
    chunk(h + 0x10, "Head", 0x40);
    p32(h + 0x10 + 0xC, sizeof(bank_hd));
    p32(h + 0x10 + 0x10, sizeof(bank_bd));
    p32(h + 0x10 + 0x14, 0x60);
    p32(h + 0x10 + 0x18, 0xC0);
    p32(h + 0x10 + 0x1C, 0xE0);
    p32(h + 0x10 + 0x20, 0x140);
    chunk(h + 0x60, "Prog", 0x60);
    p32(h + 0x70, 0x14);
    {
        uint8_t *p = h + 0x60 + 0x14;

        p32(p, 0x24);
        p[4] = 1;
        p[5] = 0x14;
        p[6] = 0x80;
        p[7] = 0x40;
        p = p + 0x24; /* the split: all keys */
        p[4] = 0x7F;
        p16(p + 6, 256); /* two semitones of bend */
        p16(p + 8, 256);
        p[0x10] = 0x80;
        p[0x11] = 0x40;
    }
    chunk(h + 0xC0, "Sset", 0x20);
    p32(h + 0xD0, 0x14);
    h[0xC0 + 0x16] = 0x7F;
    h[0xC0 + 0x17] = 1;
    chunk(h + 0xE0, "Smpl", 0x40);
    p32(h + 0xF0, 0x14);
    {
        uint8_t *m = h + 0xE0 + 0x14;

        m[4] = 0x7F;
        m[0xB] = 60;
        m[0xD] = 0x40;
        m[0x10] = 0x80;
        p16(m + 0x12, adsr1);
        p16(m + 0x14, adsr2);
        m[0x29] = 3;
    }
    chunk(h + 0x140, "Vagi", 0x20);
    p32(h + 0x150, 0x14);
    p16(h + 0x140 + 0x14 + 4, 48000);
    h[0x140 + 0x14 + 6] = 1;

    /* the samples, coded with no filter at shift 0, and dithered by carrying the rounding error on */
    for (block = 0; block < SINE_POINTS / 28; block++) {
        uint8_t *b = bank_bd + 16 + block * 16;
        int i;

        b[0] = 0;
        b[1] = (uint8_t)((block == 0 ? 4 : 0) | (block == SINE_POINTS / 28 - 1 ? 3 : 2));
        for (i = 0; i < 28; i++) {
            double s = 6.0 * sin(6.283185307179586 * (block * 28 + i) / 100.0);
            int n = (int)lround(s) & 15;

            b[2 + i / 2] |= (uint8_t)(i % 2 ? n << 4 : n);
        }
    }
    p32(h + 0x140 + 0x14, 16);
}

/* ---- A sequence -------------------------------------------------------------------------------------------------------- */
static uint8_t sq[0x4000];
static uint32_t sq_size;
static uint8_t *sq_at;

static void put(int byte) {
    *sq_at++ = (uint8_t)byte;
}
static void put_time(unsigned t) {
    if (t >= 128) {
        put(0x80 | t >> 7);
    }
    put(t & 0x7F);
}
static void sq_begin(unsigned division) {
    memset(sq, 0, sizeof(sq));
    chunk(sq, "Vers", 0x10);
    chunk(sq + 0x10, "Sequ", 0x20);
    p32(sq + 0x20, 0xFFFFFFFFu);
    p32(sq + 0x24, 0x30);
    chunk(sq + 0x30, "Midi", 0x1000);
    p32(sq + 0x40, 0x14);
    p32(sq + 0x44, 6);
    p16(sq + 0x48, division);
    sq_at = sq + 0x4A;
    put_time(0);
    put(0xC0); /* the bank's only program: a channel has none until it is told */
    put(0);
    put_time(0);
}
static void sq_tempo(unsigned us) {
    put(0xFF);
    put(0x51);
    put(3);
    put((int)(us >> 16));
    put((int)(us >> 8) & 0xFF);
    put((int)us & 0xFF);
}
static void sq_end(void) {
    put(0xFF);
    put(0x2F);
    put(0);
    sq_size = (uint32_t)(sq_at - sq + 15) & ~15u;
}

/* ---- Rendering ---------------------------------------------------------------------------------------------------------- */
static int16_t take[SOUND_RATE * 20 * 2];

static void start(unsigned adsr1, unsigned adsr2, int port) {
    rig_start(&rig_port);
    make_bank(adsr1, adsr2);
    check(rig_load_bank(port, bank_hd, sizeof(bank_hd), bank_bd, sizeof(bank_bd)) == 0, "the bank loads", 0, 0);
    if (port != RIG_PORT_BGM) {
        rig_load_bank(RIG_PORT_BGM, bank_hd, sizeof(bank_hd), bank_bd, sizeof(bank_bd));
    }
}

static int envelope(void) {
    int most = 0;
    int core;
    int v;

    for (core = 0; core < 2; core++) {
        for (v = 0; v < 24; v++) {
            int e = spu2_read_reg(core, SPU2_R_VP(v) + SPU2_VP_ENVX);

            most = e > most ? e : most;
        }
    }
    return most;
}

/* ---- The tests -------------------------------------------------------------------------------------------------------------- */
#define SUSTAIN_FULL 0x000F /* attack 0 (linear, the fastest), decay 0, sustain level full */
#define HOLD 0x1FC0         /* sustain: linear, never moving; release 0 */

/* The driver's timer: 66 lines of 15734.2657 Hz */
static void test_timer(void) {
    SoundStatus s;

    start(SUSTAIN_FULL, HOLD, RIG_PORT_EFFECTS);
    rig_render(take, SOUND_RATE * 10);
    sound_status(&s);
    near("driver interrupts in 10 s", (double)s.ticks, 10.0 * 4500000.0 / 286.0 / 66.0, 1.0);
}

/* Notes at a tempo, a tempo change among them: when each keys on, how many, and when the sequence says it is over. The
   sequencer counts 4167 us in each interrupt, and an event waits for the next one. */
static void test_tempo(void) {
    static const unsigned tempos[2] = {500000, 731000};
    const double tick = SOUND_TICK_NUM / (double)SOUND_TICK_DEN;
    double due[17];
    double at = 0;
    uint64_t begin;
    SoundStatus s;
    int n;
    int heard = 0;
    int over = -1;
    int i;

    sq_begin(480);
    for (n = 0; n < 16; n++) {
        if (n % 8 == 0) {
            sq_tempo(tempos[n / 8]);
            put_time(0);
        }
        due[n] = at;
        put(0x90);
        put(60 + n % 5);
        put(100);
        put_time(200);
        put(0x80);
        put(60 + n % 5);
        put_time(40);
        at += 240.0 / 480.0 * tempos[n / 8];
    }
    due[16] = at;
    sq_end();
    start(SUSTAIN_FULL, HOLD, RIG_PORT_EFFECTS);
    check(rig_load_sequence(0, sq, sq_size) == 0, "the sequence loads", 0, 0);
    rig_render(take, 777);
    rig_play_sequence(0, 127);
    begin = sound_time();
    for (i = 0; i < SOUND_RATE * 8 && over < 0; i++) {
        double us;

        rig_render(take, 1);
        sound_status(&s);
        us = (double)(sound_time() - begin) / tick * 4167.0;
        if ((int)s.notes > heard) {
            check((int)s.notes == heard + 1, "one note at a time", (double)s.notes, heard + 1);
            /* the first interrupt handles time 4167 us already */
            check(us > due[heard] - 4167.0 && us < due[heard] + 2 * 4167.0, "a note's time (us)", us, due[heard]);
            heard = (int)s.notes;
        }
        if (s.sequence[0] != 2) {
            over = i;
            check(us > due[16] - 4167.0 && us < due[16] + 2 * 4167.0, "the sequence's end (us)", us, due[16]);
        }
    }
    check(heard == 16, "notes played", heard, 16);
    check((int)s.key_ons == 16, "voices keyed on", (double)s.key_ons, 16);
    check(over >= 0, "the sequence ends", over, 0);
}

/* Attack and release times against the SPU2's rates as published (psx-spx, "SPU Volume and ADSR Generator"): a linear
   rise adds (7 - step) << (11 - shift) each frame (each 2^(shift - 11) frames past shift 11); an exponential release
   takes 8 << (11 - shift) of the level's 32768ths */
static void test_envelope(void) {
    static const int shifts[] = {5, 9, 12};
    unsigned i;

    for (i = 0; i < 3; i++) {
        int shift = shifts[i];
        double add = 7.0 * pow(2.0, 11 - shift);
        double want = 32767.0 / add;
        int frames = 0;

        start((unsigned)(shift << 2) << 8 | 0x000F, HOLD | 0x20 | 9, RIG_PORT_EFFECTS);
        rig_note_on(RIG_PORT_EFFECTS, 1, 0, 60, 127, 0, 63);
        while (envelope() == 0 && frames < SOUND_RATE) {
            rig_render(take, 1);
            frames++;
        }
        check(frames < 210, "a note starts within a tick (frames)", frames, 201);
        frames = 1;
        while (envelope() < 32767 && frames < SOUND_RATE * 10) {
            rig_render(take, 1);
            frames++;
        }
        near("attack time (frames)", frames, want, want * 0.002 + 2);
        rig_note_off(RIG_PORT_EFFECTS, 1, 60);
        while (envelope() == 32767 && frames < SOUND_RATE * 20) {
            rig_render(take, 1);
            frames++;
        }
        frames = 0;
        while (envelope() > 32767 / 8 && frames < SOUND_RATE * 10) {
            rig_render(take, 1);
            frames++;
        }
        /* release rate 9, exponential: the level falls by 8 * 2^(11 - 9) / 32768 of itself a frame */
        /* rounded down, so by half a step more on average: dL = -(L / 1024 + 1/2) */
        want = 1024 * log((32767 + 512.0) / (32767 / 8 + 512.0));
        near("release to an eighth (frames)", frames, want, want * 0.005);
    }
}

/* A looped sine: no step at the loop point larger than the wave's own, no offset, the right pitch */
static void test_loop(void) {
    RigLevels all;
    int crossings = 0;
    int i;

    start(SUSTAIN_FULL, HOLD, RIG_PORT_EFFECTS);
    rig_note_on(RIG_PORT_EFFECTS, 1, 0, 60, 127, 0, 63);
    rig_render(take, 4800);
    rig_render(take, SOUND_RATE * 2);
    rig_measure(take, SOUND_RATE * 2, &all);
    check(all.peak > 5000, "the note sounds (peak)", all.peak, 5000);
    /* the coded sine moves by one step of 4096 in 24576 at most between samples */
    check(all.max_step <= all.peak / 5, "the largest step across 137 loops", all.max_step, all.peak / 5);
    /* (the SPU2 rounds each product down: the interpolation's four, the envelope's, the volumes') */
    near("the offset", all.dc, 0, 8);
    for (i = 1; i < SOUND_RATE * 2; i++) {
        crossings += take[i * 2 - 2] < 0 && take[i * 2] >= 0;
    }
    near("480 Hz for two seconds (periods)", crossings, 960, 1);

    /* an octave up, then two semitones down by the bend */
    rig_note_off(RIG_PORT_EFFECTS, 1, 60);
    rig_render(take, 4800);
    rig_note_on(RIG_PORT_EFFECTS, 2, 0, 72, 127, -8192 / 1, 63);
    rig_render(take, 4800);
    rig_render(take, SOUND_RATE * 2);
    for (crossings = 0, i = 1; i < SOUND_RATE * 2; i++) {
        crossings += take[i * 2 - 2] < 0 && take[i * 2] >= 0;
    }
    near("960 Hz bent two semitones down (periods)", crossings, 1920 * pow(2, -2 / 12.0), 3);
}

static double side(int which, int frames) {
    double sum = 0;
    int i;

    for (i = 0; i < frames; i++) {
        sum += abs(take[i * 2 + which]);
    }
    return sum / frames;
}

static void test_pan(void) {
    double left;
    double right;

    start(SUSTAIN_FULL, HOLD, RIG_PORT_EFFECTS);
    rig_note_on(RIG_PORT_EFFECTS, 1, 0, 60, 127, 0, 0);
    rig_render(take, 4800);
    left = side(0, 4800);
    right = side(1, 4800);
    check(left > 100 && right < left / 5, "pan 0 is left (the right side)", right, 0);
    rig_note_control(RIG_PORT_EFFECTS, 1, 60, 1, 127);
    rig_render(take, 4800);
    rig_render(take, 4800);
    left = side(0, 4800);
    right = side(1, 4800);
    /* the game's reverb takes in all of core 0 and crosses the sides: a little is heard on the left */
    check(right > 100 && left < right / 5, "pan 127 is right (the left side)", left, 0);
}

/* The player's volumes: at 1 the sound is as made; each quiets its own part; a change makes no step */
static int with_effect = 1;

static uint32_t volume_run(int which, float gain, RigLevels *levels) {
    int i;

    for (i = 0; i < SOUND_VOLUMES; i++) {
        sound_set_volume((SoundVolume)i, 1.0f);
    }
    sq_begin(480);
    put(0x90);
    put(48);
    put(100);
    put_time(480 * 20);
    sq_end();
    start(SUSTAIN_FULL, HOLD, RIG_PORT_EFFECTS);
    rig_load_sequence(0, sq, sq_size);
    if (which >= 0) {
        sound_set_volume((SoundVolume)which, gain);
    }
    rig_render(take, 4800); /* the ramp */
    rig_play_sequence(0, 127);
    rig_render(take, 9600);
    if (with_effect) {
        rig_note_on(RIG_PORT_EFFECTS, 1, 0, 67, 127, 0, 63);
    }
    rig_render(take + 9600 * 2, 9600);
    rig_measure(take + 2400 * 2, 4800, &levels[0]);  /* the music alone */
    rig_measure(take + 12000 * 2, 4800, &levels[1]); /* and an effect */
    return rig_crc(0, take, 19200 * 4);
}

static void test_volumes(void) {
    RigLevels full[2];
    RigLevels l[2];
    RigLevels ramp;
    uint32_t music;
    uint32_t as_made = volume_run(-1, 1, full);

    check(full[0].peak > 1000, "the music sounds (peak)", full[0].peak, 1000);
    check(volume_run(SOUND_MASTER, 1.0f, l) == as_made, "every volume at 1: the same to the bit", 0, 0);
    volume_run(SOUND_MUSIC, 0.0f, l);
    check(l[0].peak == 0, "no music with its volume at 0", l[0].peak, 0);
    check(l[1].peak > 1000, "effects without the music", l[1].peak, 1000);
    with_effect = 0;
    music = volume_run(-1, 1, l);
    with_effect = 1;
    check(volume_run(SOUND_EFFECTS, 0.0f, l) == music, "effects at 0: as if none were played, to the bit", 0, 0);
    volume_run(SOUND_MASTER, 0.5f, l);
    near("half the master volume", l[0].rms, full[0].rms / 2, full[0].rms * 0.001);
    volume_run(SOUND_VOICE, 0.0f, l);
    check(l[1].peak == full[1].peak, "the voices' volume leaves the rest", l[1].peak, full[1].peak);

    volume_run(-1, 1, full);
    rig_render(take, 4800);
    rig_measure(take, 4800, &full[0]);
    sound_set_volume(SOUND_MASTER, 0.0f);
    rig_render(take, 4800);
    rig_measure(take, 4800, &ramp);
    check(ramp.max_step <= full[0].max_step + full[0].peak / 40, "the largest step while the volume falls", ramp.max_step,
          full[0].max_step);
    rig_render(take, 480);
    rig_measure(take, 480, &ramp);
    check(ramp.peak == 0, "and silence after", ramp.peak, 0);
    sound_set_volume(SOUND_MASTER, 1.0f);
}

/* More than 16 bits hold: at full volume it is cut, as on the PS2; turned down it is whole */
static int cut_samples(int limit) {
    int count = 0;
    int i;

    for (i = 0; i < 9600 * 2; i++) {
        count += abs(take[i]) >= limit - 8 && abs(take[i]) <= limit + 8;
    }
    return count;
}

static void test_loud(void) {
    RigLevels full[2];
    RigLevels half[2];
    int cut;

    /* (the piece of music and the effect of test_volumes together: take holds them from frame 9600 on) */
    volume_run(-1, 1, full);
    memmove(take, take + 9600 * 2, 9600 * 2 * sizeof(take[0]));
    cut = cut_samples(32767);
    check(full[1].peak >= 32700 && cut > 100, "music and an effect are cut at full volume (samples)", cut, 100);
    volume_run(SOUND_MASTER, 0.5f, half);
    memmove(take, take + 9600 * 2, 9600 * 2 * sizeof(take[0]));
    check(half[1].peak > 17000, "at half the volume the mix is not cut before it is lowered (peak)", half[1].peak, 17000);
    check(cut_samples(16383) < cut / 4, "nor flat where the cut would be (samples)", cut_samples(16383), cut / 4);
    check(half[1].rms > full[1].rms / 2, "and louder than half of the cut one", half[1].rms, full[1].rms / 2);
    sound_set_volume(SOUND_MASTER, 1.0f);
}

/* A state saved and put back plays on the same */
static uint8_t *saved;
static size_t saved_size;
static size_t saved_at;
static int loading;

static void state_bytes(void *user, void *data, size_t size) {
    (void)user;
    if (saved_at + size > saved_size) {
        saved_size = (saved_at + size) * 2;
        saved = realloc(saved, saved_size);
        if (saved == NULL) {
            exit(1);
        }
    }
    if (loading) {
        memcpy(data, saved + saved_at, size);
    } else {
        memcpy(saved + saved_at, data, size);
    }
    saved_at += size;
}

static void test_state(void) {
    RigLevels l[2];
    uint32_t first;
    size_t length;

    volume_run(-1, 1, l);
    sound_state(state_bytes, NULL);
    length = saved_at;
    rig_render(take, SOUND_RATE);
    first = rig_crc(0, take, SOUND_RATE * 4);
    rig_note_on(RIG_PORT_EFFECTS, 3, 0, 80, 127, 0, 63);
    rig_render(take, SOUND_RATE);
    loading = 1;
    saved_at = 0;
    sound_state(state_bytes, NULL);
    check(saved_at == length, "a state's size", (double)saved_at, (double)length);
    rig_render(take, SOUND_RATE);
    check(rig_crc(0, take, SOUND_RATE * 4) == first, "after a state is put back: the same to the bit", 0, 0);
    free(saved);
    saved = NULL;
    saved_size = 0;
}

/* A save state that is loaded in the middle of a sound: the step from one to the other is no click, on either clock, and
   a hundredth of a second later the sound is as if it had not been left */
static void test_load(void) {
    static int16_t want[4096 * 2];
    RigLevels l;
    int without = 0;

    for (int shift = 0; shift < 8; shift++) {
        int16_t *joint = take + 4096 * 2;

        start(SUSTAIN_FULL, HOLD, RIG_PORT_EFFECTS);
        sound_clock_start(1, NULL);
        sound_clock_pull(take, 1024);
        loading = 0;
        saved_at = 0;
        sound_state(state_bytes, NULL); /* silence */
        sound_clock_pull(want, 4096);
        rig_note_on(RIG_PORT_EFFECTS, 1, 0, 60, 127, 0, 63);
        sound_clock_pull(take, 4096 + shift * 13);
        sound_clock_pull(take, 4096);
        without = abs(joint[-1]) > without ? abs(joint[-1]) : without;
        loading = 1;
        saved_at = 0;
        sound_clock_load_enter();
        sound_state(state_bytes, NULL);
        sound_clock_load_leave(0);
        sound_clock_pull(joint, 4096);
        rig_measure(take, 8192, &l);
        check(l.max_step <= l.peak / 5, "the largest step where a state is loaded", l.max_step, l.peak / 5);
        check(memcmp(joint + 480 * 2, want + 480 * 2, (4096 - 480) * 4) == 0, "the loaded sound after the joint", shift, 0);
    }
    check(without > 3000, "(the sound was cut where it was loud)", without, 3000);
}

/* A sound of the menu's while the game's is held: the effect alone, as it sounds in the game, though music was on; the
   held sound is not changed by it, and the effect sounds on when the hold ends */
/* a byte count, then the port, a length and what rig_note_on sends */
static const uint8_t cue_list[] = {27, 0, 0, 0, 0xFF, RIG_PORT_EFFECTS, 24, 0xC0, 0, 0xF9, 1, 0, 63, 0, 0xF9, 2, 0, 0, 64,
                                   0xF9, 0, 0, 127, 0, 0xFD, 0x10, 0, 60, 125, 0x7F, 0};

static void test_cue(void) {
    static int16_t frames[48000 * 2], with[48000 * 2], without[48000 * 2];
    RigLevels l;
    uint64_t before;
    int wrong = 0;

    for (int pass = 0; pass < 2; pass++) { /* what the sound does when nobody asked for a cue, and when one did */
        start(SUSTAIN_FULL, HOLD, RIG_PORT_EFFECTS);
        rig_note_on(RIG_PORT_BGM, 1, 0, 72, 100, 0, 63); /* (it sounds on and on) */
        sound_clock_start(1, NULL);
        sound_clock_pull(frames, 4800);
        sound_clock_hold(1);
        check(sound_clock_cue(1, cue_list, sizeof(cue_list)) == 0, "not before the sound has faded", 1, 0);
        sound_clock_pull(frames, 1024);
        before = sound_time();
        if (pass == 1) {
            check(sound_clock_cue(1, cue_list, sizeof(cue_list)) == 1, "a cue", 0, 1);
            check(sound_time() == before, "the sound stands still while a cue is made", 0, 0);
            sound_clock_pull(frames, 9600);
            rig_measure(frames + 4800, 4800, &l);
            check(l.peak > 1000, "the cue is heard", l.peak, 1000);
            sound_set_volume(SOUND_EFFECTS, 0.0f);
            sound_clock_pull(frames, 9600);
            rig_measure(frames + 9600, 4800, &l);
            check(l.peak < 8, "at the player's volume", l.peak, 0);
            sound_set_volume(SOUND_EFFECTS, 1.0f);
            sound_clock_pull(frames, 48000); /* (it is over by now) */
        }
        sound_clock_hold(0);
        sound_clock_pull(pass == 1 ? with : without, 48000);
    }
    for (int i = 0; i < 48000 * 2; i++) {
        wrong += with[i] != without[i];
    }
    check(wrong == 0, "the held sound goes on as if there had been no cue", wrong, 0);
}

/* The device's thread goes on while the next cue is made, which takes some time: with the sound off, all stays silent */
static volatile int pulling;
static double loudest;
SOUND_THREAD_FUNCTION(pull_on, unused) {
    static int16_t frames[64 * 2];
    RigLevels l;

    (void)unused;
    while (pulling) {
        sound_clock_pull(frames, 64);
        rig_measure(frames, 64, &l);
        loudest = l.peak > loudest ? l.peak : loudest;
    }
    SOUND_THREAD_END;
}

static void test_cue_muted(void) {
    static int16_t frames[1024 * 2];
    SoundThread device;

    start(SUSTAIN_FULL, HOLD, RIG_PORT_EFFECTS);
    sound_set_volume(SOUND_MASTER, 0.0f);
    sound_clock_start(1, NULL);
    sound_clock_pull(frames, 1024);
    sound_clock_hold(1);
    sound_clock_pull(frames, 1024);
    loudest = 0;
    check(sound_clock_cue(1, cue_list, sizeof(cue_list)) == 1, "a cue", 0, 1);
    pulling = 1;
    check(sound_thread_start(&device, pull_on, NULL), "a thread", 0, 1);
    check(sound_clock_cue(2, cue_list, sizeof(cue_list)) == 1, "another", 0, 1);
    pulling = 0;
    sound_thread_join(device);
    check(loudest < 8, "a cue is not heard with the sound off", loudest, 0);
    sound_clock_hold(0);
    sound_set_volume(SOUND_MASTER, 1.0f);
}

/* Calls the game should never make: refused, and nothing breaks */
static void test_refusals(void) {
    start(SUSTAIN_FULL, HOLD, RIG_PORT_EFFECTS);
    check(rig_remote(0x9999, 0, 0, 0, 0, 0) == -1, "an unknown command", 0, -1);
    check(rig_remote(0x3020, 1, 0, 0, 0, 0) == -1, "a stream that is not set up", 0, -1);
    check(rig_remote(0x2000, 1, 0x1F0000, 0, 0, 0) != 0, "a sequence that is none", 0, 1);
    check(rig_remote(0x1010, 4, 0x6000, 0x1F0000, 0, 0) != 0, "a bank that is none", 0, 1);
    rig_note_on(RIG_PORT_EFFECTS, 1, 99, 60, 127, 0, 63);
    rig_note_on(9, 1, 0, 60, 127, 0, 63);
    rig_render(take, 4800);
}

int main(void) {
    test_timer();
    test_tempo();
    test_envelope();
    test_loop();
    test_pan();
    test_volumes();
    test_loud();
    test_state();
    test_load();
    test_cue();
    test_cue_muted();
    test_refusals();
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
