/* The sound's two clocks and its disc reader (sound_clock.h, sound_disc.h). The sound device is a thread of the test's
   that pulls; no real one is opened. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "sound_clock.h"
#include "sound_disc.h"
#include "sound_rig.h"
#include "sound_thread.h"

static int failures;
static int checks;

static void check(int ok, const char *what, double got, double want) {
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL: %s: got %g, want %g\n", what, got, want);
    }
}

#define FIELD(n) ((uint64_t)((n) * 800.8)) /* the game's vblanks: 48000 / 59.94 frames */

static uint32_t sum;
static uint64_t sunk;

static void sink(const int16_t *frames, int count) {
    sum = rig_crc(sum, frames, (size_t)count * 4);
    sunk += (uint64_t)count;
}

/* The game's clock: exactly the game's time, however the calls fall, and the same each time */
static uint32_t game_run(int calls) {
    int n;

    rig_start(&rig_port);
    sum = 0;
    sunk = 0;
    sound_clock_start(0, sink);
    for (n = 1; n <= 300; n++) {
        sound_clock_vblank(FIELD(n));
        if (calls && n % 3 == 0) {
            sound_clock_enter(FIELD(n) + 100);
            sound_clock_leave();
        }
    }
    check(sunk == FIELD(300) + (calls ? 100 : 0), "the game's clock: frames made", (double)sunk, (double)FIELD(300));
    return sum;
}

/* The device: a thread that pulls 1024 frames at a time with a millisecond's rest between, as the game's thread calls the driver */
static SoundLock device_lock = SOUND_LOCK_INIT;
static uint64_t pulled;
static uint64_t pulls_wanted;

static uint64_t pulls_left(void) {
    uint64_t left;

    sound_lock(&device_lock);
    left = pulls_wanted;
    sound_unlock(&device_lock);
    return left;
}

static void rest(int ms) {
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    nanosleep(&(struct timespec){0, ms * 1000000L}, NULL);
#endif
}

SOUND_THREAD_FUNCTION(fake_device, argument) {
    static int16_t frames[1024 * 2];

    (void)argument;
    while (pulls_left() > 0) {
        sound_clock_pull(frames, 1024);
        rest(1);
        sound_lock(&device_lock);
        pulled += 1024;
        pulls_wanted--;
        sound_unlock(&device_lock);
    }
    SOUND_THREAD_END;
}

static void test_device(void) {
    static int16_t frames[1024 * 2];
    SoundClockStats s;
    SoundThread thread;
    uint64_t before;
    int n;

    rig_start(&rig_port);
    sound_clock_start(1, NULL);
    before = sound_time();
    sound_clock_vblank(FIELD(1));
    sound_clock_enter(FIELD(2));
    sound_clock_leave();
    check(sound_time() == before, "the game's time does not move the device's", (double)sound_time(), (double)before);
    sound_clock_pull(frames, 1024);
    check(sound_time() == before + 1024, "a pull moves it by its frames", (double)sound_time(), (double)before + 1024);

    pulls_wanted = 200;
    check(sound_thread_start(&thread, fake_device, NULL), "a thread", 0, 1);
    n = 0;
    while (pulls_left() > 0) {
        sound_clock_enter(FIELD(3));
        rig_remote(0x10, 0, 0, 0, 0, 0);
        sound_clock_leave();
        if (++n % 20 == 0) {
            rest(1); /* the lock is not a fair one: calls without a pause would keep the device out */
        }
    }
    sound_thread_join(thread);
    check(sound_time() == before + 1024 + pulled, "calls while it pulls: no frame lost or made twice",
          (double)sound_time(), (double)(before + 1024 + pulled));
    sound_clock_stats(&s);
    check(s.device_clock && s.fallbacks == 0, "the device's clock is still in use", s.fallbacks, 0);

    before = sound_time();
    for (n = 0; n < 100; n++) {
        sound_clock_vblank(FIELD(n));
    }
    sound_clock_stats(&s);
    check(s.device_clock && sound_time() == before, "a burst of vblanks is not the device's end", s.fallbacks, 0);

    /* it stops asking: half a second later the game's clock takes over, from there; then it asks again */
    sound_clock_pull(frames, 1024);
    before = sound_time();
    rest(300);
    for (n = 10; n < 100; n++) {
        sound_clock_vblank(FIELD(n));
    }
    sound_clock_stats(&s);
    check(!s.device_clock && s.fallbacks == 1, "no device: the game's clock", s.fallbacks, 1);
    check(sound_time() == before + FIELD(99) - FIELD(40), "and the sound goes on by the game's time",
          (double)(sound_time() - before), (double)(FIELD(99) - FIELD(40)));
    before = sound_time();
    sound_clock_pull(frames, 1024);
    sound_clock_vblank(FIELD(200));
    sound_clock_stats(&s);
    check(s.device_clock && sound_time() == before + 1024, "the device is back", (double)sound_time(), (double)before + 1024);
}

/* Held (the player menu), the device gets silence and the sound's time stands still, but for the 480 frames of the fade
   each way */
static void test_hold(void) {
    static int16_t frames[1024 * 2];
    uint64_t before;
    int silent = 1;

    rig_start(&rig_port);
    sound_clock_start(1, NULL);
    sound_clock_pull(frames, 1024);
    before = sound_time();
    sound_clock_hold(1);
    sound_clock_pull(frames, 1024);
    check(sound_time() == before + 480, "held: only the fade is made", (double)(sound_time() - before), 480);
    for (int i = 480 * 2; i < 1024 * 2; i++) {
        silent = silent && frames[i] == 0;
    }
    memset(frames, 0x55, sizeof(frames));
    sound_clock_pull(frames, 1024);
    for (int i = 0; i < 1024 * 2; i++) {
        silent = silent && frames[i] == 0;
    }
    check(silent, "held: silence after the fade", silent, 1);
    check(sound_time() == before + 480, "held: the sound stands still", (double)(sound_time() - before), 480);
    /* a volume's tone: heard as loud as asked, the sound still standing; nothing at 0 */
    {
        int loudest[3] = {0, 0, 0};
        static const float gains[3] = {1.0f, 0.5f, 0.0f};

        for (int k = 0; k < 3; k++) {
            sound_clock_sample(gains[k]);
            for (int pull = 0; pull < 40; pull++) {
                sound_clock_pull(frames, 1024);
                for (int i = 0; i < 1024 * 2; i++) {
                    int size = abs(frames[i]);
                    int step = i < 2 ? 0 : abs(frames[i] - frames[i - 2]);

                    loudest[k] = size > loudest[k] ? size : loudest[k];
                    if (step > 1000) {
                        check(0, "the tone clicks: a step of", step, 1000);
                    }
                }
            }
            check(frames[2047] == 0, "the tone ends", frames[2047], 0);
        }
        check(loudest[0] > 5000 && loudest[0] < 10000, "the tone's loudest", loudest[0], 7000);
        check(abs(loudest[1] * 2 - loudest[0]) < loudest[0] / 20, "half of it", loudest[1], loudest[0] / 2);
        check(loudest[2] == 0, "none at 0", loudest[2], 0);
        check(sound_time() == before + 480, "the tone: the sound stands still", (double)(sound_time() - before), 480);
    }
    sound_clock_hold(0);
    sound_clock_sample(1.0f); /* (only while held) */
    sound_clock_pull(frames, 1024);
    check(sound_time() == before + 480 + 1024, "let go: it goes on from there", (double)(sound_time() - before), 1504);
}

/* The reader: any order of reads gives the disc's bytes, and one that goes on does not wait */
#define SECTORS 4000u

static int fake_read(uint32_t lsn, uint32_t sectors, void *buffer) {
    uint32_t i;

    if (lsn + sectors > SECTORS) {
        return 0;
    }
    for (i = 0; i < sectors; i++) {
        memset((uint8_t *)buffer + i * 2048u, (int)((lsn + i) * 7u & 0xFF), 2048);
        memcpy((uint8_t *)buffer + i * 2048u, &(uint32_t){lsn + i}, 4);
    }
    return 1;
}

static int right(uint32_t lsn, uint32_t sectors) {
    static uint8_t got[64 * 2048];
    static uint8_t want[64 * 2048];

    return sound_disc_ahead_read(lsn, sectors, got) && fake_read(lsn, sectors, want) &&
           memcmp(got, want, sectors * 2048u) == 0;
}

static void test_reader(void) {
    static uint8_t buffer[64 * 2048];
    uint32_t seed = 1;
    uint32_t lsn;
    int wrong = 0;
    int i;

    check(sound_disc_ahead_start(fake_read), "the reader starts", 0, 1);
    for (lsn = 100; lsn < 3900; lsn += 16) {
        wrong += !right(lsn, 16);
    }
    for (i = 0; i < 3000; i++) {
        seed = seed * 1103515245u + 12345u;
        wrong += !right((seed >> 8) % (SECTORS - 64), 1 + (seed >> 24) % 64);
    }
    check(wrong == 0, "reads that gave other bytes", wrong, 0);
    check(!sound_disc_ahead_read(SECTORS - 8, 16, buffer), "a read past the disc's end fails", 1, 0);
    check(right(SECTORS - 8, 8), "its last sectors do not", 0, 1);
    check(right(5, 3), "and it goes on after", 0, 1);
    sound_disc_ahead_stop();
}

int main(void) {
    uint32_t first = game_run(0);

    check(game_run(0) == first, "the game's clock: the same sound each time", 0, 0);
    game_run(1);
    test_device();
    test_hold();
    test_reader();
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
