/* The sound's disc reader (sound_disc.h). The sectors [first, first + count) are in a ring, `ring_start` its first one's
   place. A read moves the window on to its own first sector; one outside the window starts a new one. */
#include "sound_disc.h"

#include <string.h>

#include "sound_thread.h"

#define SECTOR 2048u
#define BATCH 16u /* the sectors read at a time, with the lock released */

static SoundLock lock = SOUND_LOCK_INIT;
static SoundCondition changed = SOUND_CONDITION_INIT;
static SoundThread thread;
static int running;
static int stopping;
static SoundDiscReadFn read_sectors;

static uint8_t ring[SOUND_DISC_AHEAD][SECTOR];
static uint32_t ring_start;
static uint32_t first;
static uint32_t count;
static int wanted;      /* there is something to read ahead of */
static int failed;      /* the sector after the window could not be read */
static uint32_t window; /* counts new windows: a batch read for an old one is dropped */
static unsigned waits;

SOUND_THREAD_FUNCTION(reader, argument) {
    static uint8_t batch[BATCH * SECTOR];

    (void)argument;
    sound_lock(&lock);
    while (!stopping) {
        uint32_t lsn = first + count;
        uint32_t of = window;
        uint32_t n = BATCH;
        uint32_t i;
        int ok;

        if (!wanted || failed || SOUND_DISC_AHEAD - count < BATCH) {
            sound_wait(&changed, &lock);
            continue;
        }
        sound_unlock(&lock);
        ok = read_sectors(lsn, n, batch);
        if (!ok) {
            /* the disc's last sectors, perhaps */
            n = 1;
            ok = read_sectors(lsn, 1, batch);
        }
        sound_lock(&lock);
        if (of != window) {
            continue;
        }
        if (ok) {
            for (i = 0; i < n; i++) {
                memcpy(ring[(ring_start + count + i) % SOUND_DISC_AHEAD], batch + i * SECTOR, SECTOR);
            }
            count += n;
        } else {
            failed = 1;
        }
        sound_wake(&changed);
    }
    sound_unlock(&lock);
    SOUND_THREAD_END;
}

int sound_disc_ahead_start(SoundDiscReadFn read) {
    sound_disc_ahead_stop();
    read_sectors = read;
    count = 0;
    wanted = failed = stopping = 0;
    waits = 0;
    running = sound_thread_start(&thread, reader, NULL);
    return running;
}

void sound_disc_ahead_stop(void) {
    if (running) {
        sound_lock(&lock);
        stopping = 1;
        sound_wake(&changed);
        sound_unlock(&lock);
        sound_thread_join(thread);
        running = 0;
    }
}

int sound_disc_ahead_read(uint32_t lsn, uint32_t sectors, void *buffer) {
    uint8_t *out = buffer;
    int waited = 0;

    if (!running) {
        return read_sectors != NULL && read_sectors(lsn, sectors, buffer);
    }
    sound_lock(&lock);
    if (!wanted || lsn < first || lsn > first + count) {
        first = lsn;
        count = 0;
        failed = 0;
        wanted = 1;
        window++;
        sound_wake(&changed);
    }
    while (sectors > 0) {
        if (lsn < first + count) {
            uint32_t skip = lsn - first;

            memcpy(out, ring[(ring_start + skip) % SOUND_DISC_AHEAD], SECTOR);
            /* what is before this sector is not needed again */
            ring_start = (ring_start + skip) % SOUND_DISC_AHEAD;
            first += skip;
            count -= skip;
            out += SECTOR;
            lsn++;
            sectors--;
            continue;
        }
        if (failed) {
            sound_unlock(&lock);
            return 0;
        }
        /* nothing of the window is needed any more: the reader must have room, or both would wait for each other */
        ring_start = (ring_start + count) % SOUND_DISC_AHEAD;
        first += count;
        count = 0;
        if (!waited) {
            waited = 1;
            waits++;
        }
        sound_wake(&changed);
        sound_wait(&changed, &lock);
    }
    sound_wake(&changed);
    sound_unlock(&lock);
    return 1;
}

unsigned sound_disc_ahead_waits(void) {
    unsigned n;

    sound_lock(&lock);
    n = waits;
    sound_unlock(&lock);
    return n;
}
