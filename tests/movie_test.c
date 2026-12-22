/* The movies' files, pictures and clock (port/movie), on movies made up here (movie_make.h): what the decoder gives,
   the order pictures are shown in, damaged and cut files, the clock's cadence, and woven pictures taken apart. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "movie_clock.h"
#include "movie_make.h"
#include "movie_picture.h"
#include "movie_stream.h"
#include "pss.h"

static int failures;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                \
        }                                                              \
    } while (0)

static Make file, video;

/* ---- The file's packets ---------------------------------------------------------------------------------- */
static void test_packets(void) {
    /* (after Citadel's tests/pss_test.c) a pack header with 2 stuffing bytes, a system header, a video packet, padding,
       the sound, the end code */
    static const uint8_t stream[] = {
        0, 0, 1, 0xBA, 0x44, 0, 4, 0, 4, 1, 1, 0x89, 0xC3, 0xFA, 0xFF, 0xFF, 0, 0, 1, 0xBB, 0, 3, 1, 2, 3,
        0, 0, 1, 0xE0, 0, 8, 0x81, 0x80, 2, 0xAA, 0xBB, 0x10, 0x20, 0x30, 0, 0, 1, 0xBE, 0, 2, 0xFF, 0xFF,
        0, 0, 1, 0xBD, 0, 10, 0x81, 0x00, 0, 0xFF, 0xA0, 0, 0, 0x53, 0x53, 0x68, 0, 0, 1, 0xB9};
    static const uint8_t garbage[] = {1, 2, 3, 4, 5, 6};
    static const uint8_t long_header[] = {0, 0, 1, 0xE0, 0, 3, 0x81, 0x80, 9};
    static const uint8_t short_private[] = {0, 0, 1, 0xBD, 0, 5, 0x81, 0x80, 0, 0xFF, 0xA0};
    PssPacket packet;
    size_t at = 0;

    CHECK(pss_next_packet(stream, sizeof(stream), &at, &packet) == PSS_PACKET);
    CHECK(packet.stream_id == PSS_VIDEO_STREAM && packet.size == 3 && packet.payload[0] == 0x10);
    CHECK(pss_next_packet(stream, sizeof(stream), &at, &packet) == PSS_PACKET);
    CHECK(packet.sub_id == PSS_AUDIO_SUB_ID && packet.size == 3 && memcmp(packet.payload, "SSh", 3) == 0);
    CHECK(pss_next_packet(stream, sizeof(stream), &at, &packet) == PSS_END);
    for (size_t cut = 0; cut < 39; cut++) {
        at = 0;
        CHECK(pss_next_packet(stream, cut, &at, &packet) == PSS_NEED_MORE);
        CHECK(at <= 25);
    }
    at = 0;
    CHECK(pss_next_packet(garbage, sizeof(garbage), &at, &packet) == PSS_BAD);
    CHECK(pss_next_packet(long_header, sizeof(long_header), &at, &packet) == PSS_BAD);
    at = 0;
    CHECK(pss_next_packet(short_private, sizeof(short_private), &at, &packet) == PSS_BAD);
    at = 1;
    CHECK(!pss_find_pack(stream, sizeof(stream), &at) && at == sizeof(stream) - 3);
    at = 0;
    CHECK(pss_find_pack(stream, sizeof(stream), &at) && at == 0);
}

/* ---- The movie -------------------------------------------------------------------------------------------- */
typedef struct {
    const uint8_t *bytes;
    size_t size;
    uint32_t bad_from;
    unsigned reads;
} Disc;

static int read_disc(void *ctx, uint32_t sector, uint32_t count, void *buffer) {
    Disc *d = ctx;
    size_t at = (size_t)sector * MOVIE_SECTOR_BYTES, size = (size_t)count * MOVIE_SECTOR_BYTES;

    d->reads++;
    if (sector + count > d->bad_from) {
        return 0;
    }
    memset(buffer, 0, size);
    if (at < d->size) {
        memcpy(buffer, d->bytes + at, size < d->size - at ? size : d->size - at);
    }
    return 1;
}

static int luma(const Mpeg2Frame *f, int x, int y) {
    return f->y[y * MAKE_SIZE + x];
}

static int source_x(int x) {
    return x < 16 ? x + 2 : x;
}

static void test_pictures(void) {
    Disc disc = {file.bytes, 0, UINT32_MAX, 0};
    MovieSource source = {read_disc, &disc, 0};
    MovieStream *movie;
    MovieInfo info;
    MovieDamage damage;
    static uint8_t blocks[64 * 1024];
    size_t sound = 0;

    make_movie(&file, &video, 3, 20, 0x1234);
    disc.size = file.size;
    source.bytes = (uint32_t)file.size;
    movie = movie_stream_open(&source);
    CHECK(movie != NULL);
    if (movie == NULL) {
        return;
    }
    movie_stream_info(movie, &info);
    CHECK(info.width == MAKE_SIZE && info.height == MAKE_SIZE && info.stride == MAKE_SIZE);
    CHECK(info.rate_num == 30 && info.rate_den == 1 && info.has_sound);
    for (int picture = 0; picture < 12; picture++) {
        const Mpeg2Frame *f = movie_stream_next(movie);
        int shade = picture / 4 * 4, wrong = 0;

        CHECK(f != NULL);
        if (f == NULL) {
            break;
        }
        for (int y = 0; y < MAKE_SIZE; y++) {
            for (int x = 0; x < MAKE_SIZE; x++) {
                int here = make_luma(x, y, shade), moved = make_luma(source_x(x), y, shade);
                int on = make_luma(x < 16 ? x + 1 : x, y, shade);
                /* shown: the intra picture, its mean with the last, itself half a pixel on, and the last */
                int expected[4] = {here, (here + moved + 1) / 2, (here + on + 1) / 2, moved};

                wrong += luma(f, x, y) != expected[picture % 4];
            }
        }
        CHECK(wrong == 0);
        for (int y = 0; picture % 4 == 0 && y < MAKE_SIZE / 2; y++) {
            for (int x = 0; x < MAKE_SIZE / 2; x++) {
                wrong += f->cb[y * MAKE_SIZE / 2 + x] != make_chroma(x, y, 0);
                wrong += f->cr[y * MAKE_SIZE / 2 + x] != make_chroma(x, y, 1);
            }
        }
        CHECK(wrong == 0);
        if (picture == 1) {
            sound = movie_stream_sound(movie, blocks, 5000); /* (whole blocks only) */
            CHECK(sound == 4096 && blocks[0] == 0x34 && blocks[4095] == 0x12);
        }
    }
    CHECK(movie_stream_next(movie) == NULL);
    CHECK(movie_stream_next(movie) == NULL);
    sound += movie_stream_sound(movie, blocks, sizeof(blocks));
    CHECK(sound == 20 * 1024);
    CHECK(movie_stream_sound(movie, blocks, sizeof(blocks)) == 0);
    movie_stream_damage(movie, &damage);
    CHECK(damage.pictures == 12 && damage.pictures_left_out == 0 && damage.macroblocks_lost == 0);
    CHECK(damage.bad_places == 0 && damage.read_errors == 0 && !damage.cut_short);
    movie_stream_close(movie);
}

/* Reads a movie to its end, however damaged; the pictures it gave */
static unsigned read_through(Disc *disc) {
    MovieSource source = {read_disc, disc, (uint32_t)disc->size};
    MovieStream *movie = movie_stream_open(&source);
    static uint8_t blocks[4096];
    unsigned pictures = 0;

    if (movie == NULL) {
        return 0;
    }
    while (movie_stream_next(movie) != NULL) {
        pictures++;
        (void)movie_stream_sound(movie, blocks, sizeof(blocks));
    }
    while (movie_stream_sound(movie, blocks, sizeof(blocks)) != 0) {
    }
    movie_stream_close(movie);
    return pictures;
}

static void test_damage(void) {
    static uint8_t damaged[MAKE_MOST];
    Disc disc = {damaged, 0, UINT32_MAX, 0};
    uint32_t random = 1;
    size_t whole;

    make_movie(&file, &video, 3, 6, 100);
    whole = file.size;
    memcpy(damaged, file.bytes, whole);
    disc.size = whole;
    CHECK(read_through(&disc) == 12);
    /* cut at every place */
    for (size_t cut = 0; cut < whole; cut += 7) {
        disc.size = cut;
        CHECK(read_through(&disc) <= 12);
    }
    disc.size = whole;
    /* a sector that cannot be read */
    disc.bad_from = 1;
    CHECK(read_through(&disc) <= 12);
    disc.bad_from = UINT32_MAX;
    /* bytes changed: one, then many at once. A start code made by the damage may add a picture. */
    for (int i = 0; i < 3000; i++) {
        int changes = i % 3 == 0 ? 1 : i % 40;

        memcpy(damaged, file.bytes, whole);
        while (changes-- > 0) {
            random = random * 1664525u + 1013904223u;
            damaged[(random >> 8) % whole] = (uint8_t)(random >> 3);
        }
        CHECK(read_through(&disc) <= 16);
    }
    /* a file of noise, and one of zeros */
    for (size_t i = 0; i < whole; i++) {
        random = random * 1664525u + 1013904223u;
        damaged[i] = (uint8_t)(random >> 24);
    }
    CHECK(read_through(&disc) == 0);
    memset(damaged, 0, whole);
    CHECK(read_through(&disc) == 0);
    /* an end code in the middle, as the very last bytes that were read: 32 sectors at a time */
    {
        static uint8_t early[32 * MOVIE_SECTOR_BYTES + MAKE_MOST];
        const size_t part = 32 * MOVIE_SECTOR_BYTES;
        Disc ended = {early, part + whole, UINT32_MAX, 0};
        size_t at = 14;

        memcpy(early, file.bytes, at); /* (a pack's header, then padding) */
        while (at < part - 4) {
            size_t size = part - 4 - at < 30000 ? part - 4 - at : 20000;

            memcpy(early + at, "\0\0\1\xBE", 4);
            early[at + 4] = (uint8_t)((size - 6) >> 8);
            early[at + 5] = (uint8_t)(size - 6);
            at += size;
        }
        memcpy(early + at, "\0\0\1\xB9", 4);
        memcpy(early + part, file.bytes, whole);
        CHECK(read_through(&ended) == 12);
    }
}

/* ---- The clock --------------------------------------------------------------------------------------------- */
typedef struct {
    int shown, dropped;
    int held[8];     /* how many pictures were held for so many vblanks */
    int64_t worst;   /* the furthest a picture was shown from its time */
} Cadence;

/* `ahead`: how far the sound's clock runs before the game's, in ppm; `step`: the samples a device takes at once */
static Cadence run_clock(int rate_num, int rate_den, int vblanks, int sound, int ahead, int step) {
    MovieClock clock;
    Cadence c = {0, 0, {0}, 0};
    int held = 0;

    movie_clock_start(&clock, rate_num, rate_den);
    for (int v = 1; v <= vblanks; v++) {
        MovieClockStep what;

        movie_clock_vblank(&clock);
        held++;
        if (sound) {
            int64_t samples = (int64_t)v * 8008 / 10;

            samples += samples * ahead / 1000000;
            movie_clock_heard(&clock, samples / step * step);
        }
        while ((what = movie_clock_step(&clock)) == MOVIE_CLOCK_DROP) {
            c.shown++;
            c.dropped++;
        }
        if (what == MOVIE_CLOCK_SHOW) {
            int64_t due = (int64_t)(c.shown + 1) * MOVIE_CLOCK_SECOND * rate_den / rate_num;
            int64_t off = (int64_t)v * MOVIE_CLOCK_VBLANK - due;

            c.shown++;
            c.held[held < 7 ? held : 7]++;
            held = 0;
            off = off < 0 ? -off : off;
            c.worst = off > c.worst ? off : c.worst;
        }
    }
    return c;
}

static void test_clock(void) {
    /* 100 seconds at 30: 3000 pictures, no more than a vblank off, nearly all held two vblanks */
    Cadence c = run_clock(30, 1, 5994, 0, 0, 1);

    CHECK(c.shown >= 2999 && c.shown <= 3001 && c.dropped == 0);
    CHECK(c.worst < MOVIE_CLOCK_VBLANK);
    CHECK(c.held[2] >= 2990 && c.held[1] >= 5 && c.held[1] <= 7 && c.held[3] == 0);
    /* the same with sound that comes 1024 samples at a time */
    c = run_clock(30, 1, 5994, 1, 0, 1024);
    CHECK(c.shown >= 2998 && c.shown <= 3001 && c.dropped == 0);
    CHECK(c.held[2] >= 2980 && c.held[3] <= 2 && c.held[4] == 0);
    /* a device whose clock runs a little fast or slow: the pictures go with it */
    c = run_clock(30, 1, 5994, 1, 2000, 480);
    CHECK(c.shown >= 3004 && c.shown <= 3007 && c.dropped == 0);
    c = run_clock(30, 1, 5994, 1, -2000, 480);
    CHECK(c.shown >= 2992 && c.shown <= 2995 && c.dropped == 0);
    /* 29.97: two vblanks each, always; 24: two and three; 60 fields a second: one each but for a few left out */
    c = run_clock(30000, 1001, 6000, 0, 0, 1);
    CHECK(c.shown == 3000 && c.held[2] == 3000);
    c = run_clock(24, 1, 5994, 0, 0, 1);
    CHECK(c.shown >= 2399 && c.shown <= 2401 && c.held[2] + c.held[3] >= 2399 && c.worst < MOVIE_CLOCK_VBLANK);
    c = run_clock(60, 1, 5994, 0, 0, 1);
    CHECK(c.shown >= 5999 && c.shown <= 6001 && c.dropped >= 5 && c.dropped <= 7);
}

/* The game stood still for a second: the pictures are at the sound again at once, the late ones left out. */
static void test_clock_jump(void) {
    MovieClock clock;
    int dropped = 0;

    movie_clock_start(&clock, 30, 1);
    for (int v = 0; v < 60; v++) {
        movie_clock_vblank(&clock);
        while (movie_clock_step(&clock) == MOVIE_CLOCK_DROP) {
            dropped++;
        }
    }
    CHECK(dropped == 0);
    movie_clock_vblank(&clock);
    movie_clock_heard(&clock, 2 * 48000);
    while (movie_clock_step(&clock) == MOVIE_CLOCK_DROP) {
        dropped++;
    }
    CHECK(dropped >= 28 && dropped <= 31);
}

/* ---- Pictures made fit to show ------------------------------------------------------------------------------- */
#define W 64
#define H 48

/* A bright box 16 wide at `left` on a still background */
static int box(int x, int y, int left) {
    return x >= left && x < left + 16 && y >= 8 && y < 40 ? 200 : 60 + x / 4 * 4 % 64;
}

static void weave(Mpeg2Frame *f, int odd_left, int even_left) {
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            f->y[y * W + x] = (uint8_t)box(x, y, y & 1 ? odd_left : even_left);
        }
    }
    memset(f->cb, 128, W * H / 4);
    memset(f->cr, 128, W * H / 4);
}

static void test_fields(void) {
    static Mpeg2Frame before, now, after, out;
    int wrong;

    /* the box goes 4 pixels a field: the odd lines first, then the even */
    weave(&before, 8, 12);
    weave(&now, 16, 20);
    weave(&after, 24, 28);
    CHECK(movie_picture_combing(&now, &before, W, H, W) > 150);
    for (int field = 1; field >= 0; field--) {
        movie_picture_field(&before, &now, &after, field, W, H, W, &out);
        wrong = 0;
        for (int y = 0; y < H; y++) {
            for (int x = 0; x < W; x++) {
                wrong += abs(out.y[y * W + x] - box(x, y, field ? 16 : 20)) > 12;
            }
        }
        /* (the box's top or bottom line may be off by one, being in the other field) */
        CHECK(wrong <= 2 * 24);
        CHECK(movie_picture_combing(&out, &before, W, H, W) < 60);
    }
    /* nothing moves: each field is the picture itself, every line of it */
    weave(&before, 16, 16);
    before.y[10 * W + 20] = 90; /* (a detail one line high) */
    now = before;
    after = before;
    for (int field = 1; field >= 0; field--) {
        movie_picture_field(&before, &now, &after, field, W, H, W, &out);
        CHECK(memcmp(out.y, now.y, W * H) == 0);
    }
    /* and at the movie's ends, where there is no picture before or after */
    movie_picture_field(NULL, &now, NULL, 1, W, H, W, &out);
    CHECK(memcmp(out.y, now.y, W * H) == 0);
    /* a picture drawn whole that moves is not combed */
    weave(&before, 8, 8);
    CHECK(movie_picture_combing(&now, &before, W, H, W) < 60);
}

static void test_colours(void) {
    static Mpeg2Frame f;
    static uint32_t rgba[16 * 16];

    /* black, white and the primaries of BT.601 */
    static const struct {
        int y, cb, cr;
        uint32_t rgb;
    } colours[] = {{16, 128, 128, 0x000000}, {235, 128, 128, 0xFFFFFF}, {81, 90, 240, 0x0000FF},
                   {145, 54, 34, 0x00FF00},  {41, 240, 110, 0xFF0000}};

    for (size_t i = 0; i < sizeof(colours) / sizeof(colours[0]); i++) {
        memset(f.y, colours[i].y, 256);
        memset(f.cb, colours[i].cb, 64);
        memset(f.cr, colours[i].cr, 64);
        for (int colour = MOVIE_COLOUR_IPU; colour <= MOVIE_COLOUR_SMOOTH; colour++) {
            movie_picture_rgba(&f, 16, 16, 16, (MovieColour)colour, rgba);
            for (int c = 0; c < 24; c += 8) {
                int got = (int)(rgba[100] >> c & 0xFF), want = (int)(colours[i].rgb >> c & 0xFF);

                CHECK(abs(got - want) <= 3);
            }
            CHECK(rgba[0] >> 24 == 0x80 && rgba[0] == rgba[255]);
        }
    }
    /* chroma that changes along the line: the IPU's in steps of two pixels, the smooth one between the samples */
    memset(f.y, 128, 256);
    memset(f.cb, 128, 64);
    for (int i = 0; i < 64; i++) {
        f.cr[i] = (uint8_t)(100 + i % 8 * 8);
    }
    movie_picture_rgba(&f, 16, 16, 16, MOVIE_COLOUR_IPU, rgba);
    CHECK((rgba[4] & 0xFF) == (rgba[5] & 0xFF) && (rgba[5] & 0xFF) < (rgba[6] & 0xFF));
    movie_picture_rgba(&f, 16, 16, 16, MOVIE_COLOUR_SMOOTH, rgba);
    CHECK((rgba[4] & 0xFF) < (rgba[5] & 0xFF) && (rgba[5] & 0xFF) < (rgba[6] & 0xFF));
}

int main(void) {
    test_packets();
    test_pictures();
    test_damage();
    test_clock();
    test_clock_jump();
    test_fields();
    test_colours();
    if (failures) {
        fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    puts("movie: ok");
    return 0;
}
