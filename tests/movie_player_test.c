/* The player (port/movie/movie_player.c) with a disc, a GS and an SPU2 made up here: every movie ends, whole, stopped or
   damaged; its length is the pictures' and the sound's; the IOP's memory is given back. The movies are movie_make.h's. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "movie_gs.h"
#include "movie_make.h"
#include "port/iop.h"
#include "port/movie.h"
#include "port/native.h"
#include "port/platform.h"
#include "port/sound_iop.h"

static int failures;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                \
        }                                                              \
    } while (0)

static Make file, video;

/* ---- What the port gives the player ------------------------------------------------------------------------- */
int port_native_on, port_native_packets_too;

static struct {
    int vblanks;
    int uploads;         /* packets with a picture */
    int native_pictures;
    int heap;            /* the IOP memory there is; 0: none */
    int given;           /* and what of it is out */
    int spu;             /* 0: nothing plays the sound */
    int playing;
    uint32_t ring, ring_size;
    double at;           /* bytes played */
    double owed;         /* bytes of time gone by that were not a whole block yet */
    int stall_at;        /* the vblank after which the game stands still, and for how long */
    double stall;
    int volume, volume_changes;
    int heard_silence, heard_level, heard_other; /* samples */
    int bad_sectors;
} fake;

static uint8_t iop_ram[0x200000];

uint8_t *port_iop_ram(void) {
    return iop_ram;
}

void port_iop_written(uint32_t iop_address, uint32_t size) {
    CHECK(iop_address + size <= sizeof(iop_ram));
}

int sceSifAllocIopHeap(int size);
int sceSifFreeIopHeap(int address);

int sceSifAllocIopHeap(int size) {
    if (size > fake.heap) {
        return 0;
    }
    fake.given++;
    return 0x10000;
}

int sceSifFreeIopHeap(int address) {
    CHECK(address == 0x10000);
    CHECK(!fake.playing); /* (nothing reads it any more) */
    fake.given--;
    return 0;
}

static void play_for(double seconds) {
    double end = fake.at + fake.owed + seconds * 192000;

    /* (a block at a time, as the SPU2 takes them) */
    while (fake.playing && fake.at + 1024 <= end) {
        const uint8_t *block = iop_ram + fake.ring + (uint32_t)fake.at % fake.ring_size;
        int sample = (int16_t)(block[0] | block[1] << 8);

        *(sample == 0 ? &fake.heard_silence : sample == 1000 ? &fake.heard_level : &fake.heard_other) += 256;
        fake.at += 1024;
    }
    fake.owed = fake.playing ? end - fake.at : 0;
}

int port_sd_remote(int command, const int32_t args[6]) {
    switch (command) {
    case 0x80E0:
        if (args[1] == 0x10) {
            fake.playing = fake.spu;
            fake.ring = (uint32_t)args[2];
            fake.ring_size = (uint32_t)args[3];
            fake.at = 0;
            CHECK(fake.ring_size % 1024 == 0);
        } else if (args[0] == 0) {
            fake.playing = 0;
        }
        return 0;
    case 0x8100:
        return fake.playing ? (int)(fake.ring + (uint32_t)fake.at % fake.ring_size) : 0;
    case 0x8010:
        if (args[0] == 0xF80) {
            fake.volume = args[1];
            fake.volume_changes++;
        }
        return 0;
    default:
        return 0;
    }
}

void port_vsync(void) {
    fake.vblanks++;
    play_for(1001.0 / 60000 + (fake.vblanks == fake.stall_at ? fake.stall : 0));
    if (fake.vblanks > 100000) {
        fprintf(stderr, "the movie never ends\n");
        exit(1);
    }
}

int port_disc_find(const char *name, uint32_t *lsn, uint32_t *size) {
    *lsn = 100;
    *size = (uint32_t)file.size;
    return strcmp(name, "MADE") == 0;
}

int port_disc_read(uint32_t lsn, uint32_t sectors, void *buffer) {
    size_t at = (size_t)(lsn - 100) * 2048, size = (size_t)sectors * 2048;

    if (fake.bad_sectors != 0 && lsn + sectors > 100u + (uint32_t)fake.bad_sectors) {
        return 0;
    }
    memset(buffer, 0, size);
    memcpy(buffer, file.bytes + at, size < file.size - at ? size : file.size - at);
    return 1;
}

void port_gs_gif(int path, const void *data, size_t bytes) {
    CHECK(path == 3 && data != NULL && bytes % 16 == 0);
    CHECK(bytes <= MOVIE_GS_PACKET_BYTES);
    fake.uploads += bytes > 1000;
}

void port_native_movie_picture(const uint32_t *rgba, int width, int height) {
    CHECK(rgba != NULL && width == MAKE_SIZE && height == MAKE_SIZE);
    fake.native_pictures++;
}

PortOptions port_options;

void port_log(const char *format, ...) {
    (void)format;
}

/* ---- Runs ------------------------------------------------------------------------------------------------------- */
static void reset(void) {
    CHECK(fake.given == 0 && !fake.playing);
    memset(&fake, 0, sizeof(fake));
    fake.heap = 0x100000;
    fake.spu = 1;
}

static int asked;

static int stop_at_30(unsigned pictures) {
    asked++;
    CHECK(port_movie_is_playing() && port_movie_state_busy() != NULL);
    return pictures >= 30;
}

int main(void) {
    int length;

    /* 200 pictures, 6.67 s, and as much sound: 400 vblanks, each picture shown once, then the last's two fields */
    make_movie(&file, &video, 50, 1250, 1000);
    reset();
    CHECK(port_movie_play("MADE", NULL) == PORT_MOVIE_ENDED);
    CHECK(!port_movie_is_playing() && port_movie_state_busy() == NULL);
    CHECK(fake.vblanks >= 398 && fake.vblanks <= 404);
    CHECK(fake.uploads == 200 + 2 && fake.native_pictures == 0);
    CHECK(fake.volume == 0x7FFF);
    CHECK(fake.heard_other == 0 && fake.heard_level >= 1248 * 256);
    length = fake.vblanks;

    /* nothing plays the sound, or there is no memory for it: the same length */
    reset();
    fake.spu = 0;
    CHECK(port_movie_play("MADE", NULL) == PORT_MOVIE_ENDED);
    CHECK(abs(fake.vblanks - length) <= 4 && fake.uploads == 202);
    reset();
    fake.heap = 0;
    CHECK(port_movie_play("MADE", NULL) == PORT_MOVIE_ENDED);
    CHECK(abs(fake.vblanks - length) <= 4);
    /* the game stands still for a while, for less than the ring lasts and for more: it goes on from there, and ends */
    for (int tenths = 2; tenths <= 30; tenths += 4) {
        reset();
        fake.stall_at = 100;
        fake.stall = tenths / 10.0;
        CHECK(port_movie_play("MADE", NULL) == PORT_MOVIE_ENDED);
        CHECK(fake.vblanks > length - 48 && fake.vblanks <= length + 4);
        CHECK(fake.uploads > 200 - 24 && fake.uploads <= 202 && fake.heard_other == 0);
    }
    /* little memory: a small ring, and all of the sound */
    reset();
    fake.heap = 0x7000;
    CHECK(port_movie_play("MADE", NULL) == PORT_MOVIE_ENDED);
    CHECK(fake.heard_other == 0 && fake.heard_level >= 1248 * 256);

    /* the native renderer: its pictures, and the GS's only when they are compared */
    reset();
    port_native_on = 1;
    CHECK(port_movie_play("MADE", NULL) == PORT_MOVIE_ENDED);
    CHECK(fake.native_pictures == 200 && fake.uploads == 0);
    port_native_packets_too = 1;
    reset();
    CHECK(port_movie_play("MADE", NULL) == PORT_MOVIE_ENDED);
    CHECK(fake.native_pictures == 200 && fake.uploads == 202);
    port_native_on = port_native_packets_too = 0;

    /* stopped: at once but for the sound's few steps down */
    reset();
    CHECK(port_movie_play("MADE", stop_at_30) == PORT_MOVIE_STOPPED);
    CHECK(fake.vblanks >= 58 && fake.vblanks <= 66 && asked >= 56);
    CHECK(fake.volume == 0 && fake.volume_changes >= 4);

    /* sound longer than the pictures by a second is heard to its end; silence is not waited for */
    make_movie(&file, &video, 15, 375 + 188, 1000);
    reset();
    CHECK(port_movie_play("MADE", NULL) == PORT_MOVIE_ENDED);
    CHECK(fake.vblanks >= 178 && fake.vblanks <= 186);
    CHECK(fake.heard_level >= 562 * 256 && fake.heard_other == 0);
    make_movie(&file, &video, 15, 375 + 188, 0);
    reset();
    CHECK(port_movie_play("MADE", NULL) == PORT_MOVIE_ENDED);
    CHECK(fake.vblanks >= 118 && fake.vblanks <= 124);
    /* sound that ends early: the pictures go on in real time */
    make_movie(&file, &video, 15, 100, 1000);
    reset();
    CHECK(port_movie_play("MADE", NULL) == PORT_MOVIE_ENDED);
    CHECK(fake.vblanks >= 118 && fake.vblanks <= 124 && fake.heard_other == 0);

    /* not there, not a movie, unreadable from the start and further on */
    reset();
    CHECK(port_movie_play("OTHER", NULL) == PORT_MOVIE_FAILED && fake.vblanks == 0);
    fake.bad_sectors = 1;
    CHECK(port_movie_play("MADE", NULL) == PORT_MOVIE_FAILED && fake.vblanks == 0);
    make_movie(&file, &video, 50, 1250, 1000);
    reset();
    fake.bad_sectors = 300;
    CHECK(port_movie_play("MADE", NULL) == PORT_MOVIE_ENDED);
    CHECK(fake.vblanks > 100 && fake.vblanks < length);
    memset(file.bytes, 0x55, file.size);
    reset();
    CHECK(port_movie_play("MADE", NULL) == PORT_MOVIE_FAILED && fake.vblanks == 0);
    CHECK(!port_movie_is_playing());

    reset(); /* (that nothing was left) */
    if (failures) {
        fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    puts("movie player: ok");
    return 0;
}
