/* gs_replay and gs_compare run as programs on made-up recordings and pictures; and the PNG reader. Arguments: the two
   programs and a folder to write in. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../tools/png_read.h"
#include "png_samples.h"
#include "port/gs_stream.h"
#include "port/png.h"

static int failures;
static char output[65536];
static const char *replay, *compare, *folder;

#define CHECK(cond)                                                                                              \
    do {                                                                                                         \
        if (!(cond)) {                                                                                           \
            fprintf(stderr, "%s:%d: %s\n  the program said: %s\n", __func__, __LINE__, #cond, output);           \
            failures++;                                                                                          \
        }                                                                                                        \
    } while (0)

/* The program's exit code; what it printed is in output */
static int run(const char *program, const char *arguments) {
    char line[4096];
    size_t n;
    FILE *p;
    int code;

    fflush(NULL);
#ifdef _WIN32
    snprintf(line, sizeof(line), "\"\"%s\" %s 2>&1\"", program, arguments); /* (cmd takes the outer quotes off) */
#else
    snprintf(line, sizeof(line), "\"%s\" %s 2>&1", program, arguments);
#endif
    p = popen(line, "r");
    if (p == NULL) {
        return -1;
    }
    n = fread(output, 1, sizeof(output) - 1, p);
    output[n] = 0;
    code = pclose(p);
#ifndef _WIN32
    code = code >> 8 & 0xFF;
#endif
    return code;
}

static const char *in_folder(const char *name) {
    static char paths[4][1024];
    static int next;
    char *path = paths[next++ & 3];

    snprintf(path, sizeof(paths[0]), "%s/%s", folder, name);
    return path;
}

static void write_file(const char *path, const void *data, size_t size) {
    FILE *f = fopen(path, "wb");

    if (f == NULL || fwrite(data, 1, size, f) != size || fclose(f) != 0) {
        fprintf(stderr, "cannot write %s\n", path);
        exit(1);
    }
}

/* ---- Reading PNG -------------------------------------------------------------------------------- */
static void check_pattern(const unsigned char *png, size_t size) {
    const char *path = in_folder("sample.png"), *why = "";
    uint32_t w = 0, h = 0, *p;

    write_file(path, png, size);
    p = png_read(path, &w, &h, &why);
    CHECK(p != NULL && w == 16 && h == 10);
    for (uint32_t i = 0; p != NULL && i < w * h; i++) {
        uint32_t x = i % w, y = i / w;

        CHECK((p[i] & 0xFFFFFF) == (((x * 13 + y * 5) & 255) | (x * y & 255) << 8 | ((200 - x * 3) & 255) << 16));
    }
    free(p);
}

static void reading(void) {
    static const uint32_t colours[] = {0x030201, 0x060504, 0x090807};
    static const int places[] = {0, 1, 2, 1, 2, 2, 0, 0};
    const char *path = in_folder("sample.png"), *why = "";
    uint32_t w = 0, h = 0, *p;

    check_pattern(sample_own_codes, sizeof(sample_own_codes));
    check_pattern(sample_fixed_codes, sizeof(sample_fixed_codes));
    write_file(path, sample_palette, sizeof(sample_palette));
    p = png_read(path, &w, &h, &why);
    CHECK(p != NULL && w == 4 && h == 2);
    for (int i = 0; p != NULL && i < 8; i++) {
        CHECK((p[i] & 0xFFFFFF) == colours[places[i]]);
    }
    free(p);
    /* cut short, at every length: refused or read, never out of bounds (the sanitizers' builds see to that) */
    for (size_t n = 0; n < sizeof(sample_own_codes); n++) {
        write_file(path, sample_own_codes, n);
        free(png_read(path, &w, &h, &why));
    }
    CHECK(png_read(in_folder("not there.png"), &w, &h, &why) == NULL);
}

/* ---- gs_compare ---------------------------------------------------------------------------------- */
static uint32_t a[64 * 48], b[64 * 48];

static void comparing(void) {
    char line[4096], diff[1024];
    const char *why = "";
    uint32_t w = 0, h = 0, *d;

    for (int i = 0; i < 64 * 48; i++) {
        a[i] = b[i] = 0x406080;
    }
    snprintf(line, sizeof(line), "\"%s\" \"%s\"", in_folder("one/frame_000001_soft.png"), in_folder("two/frame_000001_gs.png"));
    port_png_write(in_folder("one/frame_000001_soft.png"), a, 64, 48);
    port_png_write(in_folder("two/frame_000001_gs.png"), b, 64, 48);
    CHECK(run(compare, line) == 0);
    CHECK(strstr(output, "0 pixels (0.000%)") != NULL);

    /* an area of 3 by 2 off by 20 in green, a pixel far away off by 100 in red, and one off by 5 */
    for (int i = 0; i < 6; i++) {
        b[(10 + i / 3) * 64 + 20 + i % 3] += 20 << 8;
    }
    b[40 * 64 + 60] -= 100;
    b[0] += 5 << 16;
    port_png_write(in_folder("two/frame_000001_gs.png"), b, 64, 48);
    CHECK(run(compare, line) == 1);
    CHECK(strstr(output, "7 pixels (0.228%) over 8") != NULL);
    CHECK(strstr(output, "0: 8  1: 8  2: 8  4: 8  8: 7  16: 7  32: 1  64: 1") != NULL);
    CHECK(strstr(output, "worst: 100 at (60, 40), 806040 and 1C6040") != NULL);
    CHECK(strstr(output, "area (20, 10) to (22, 11): 6 pixels") != NULL);
    CHECK(strstr(output, "area (60, 40) to (60, 40): 1 pixels") != NULL);

    snprintf(diff, sizeof(diff), "%s", in_folder("diff.png"));
    snprintf(line, sizeof(line), "\"%s\" \"%s\" --most 1 --boxes 1 --gain 2 --diff \"%s\"",
             in_folder("one/frame_000001_soft.png"), in_folder("two/frame_000001_gs.png"), diff);
    CHECK(run(compare, line) == 0);
    CHECK(strstr(output, "and 1 smaller") != NULL);
    d = png_read(diff, &w, &h, &why);
    CHECK(d != NULL && w == 64 && h == 48);
    if (d != NULL) {
        CHECK((d[10 * 64 + 20] & 0xFFFFFF) == 40 << 8);
        CHECK((d[0] & 0xFFFFFF) == 10 << 16);
        CHECK((d[1] & 0xFFFFFF) == 0);
    }
    free(d);

    /* folders: paired by the frame's number; one that is alone is told */
    port_png_write(in_folder("one/frame_000002_soft.png"), a, 64, 48);
    port_png_write(in_folder("two/frame_000002_gs.png"), a, 64, 48);
    port_png_write(in_folder("one/frame_000003_soft.png"), a, 64, 48);
    snprintf(line, sizeof(line), "\"%s\" \"%s\"", in_folder("one"), in_folder("two"));
    CHECK(run(compare, line) == 1);
    CHECK(strstr(output, "2 compared, 1 do not pass, 1 only in the first folder") != NULL);
    /* sizes that differ do not pass */
    port_png_write(in_folder("two/frame_000001_gs.png"), b, 32, 48);
    CHECK(run(compare, line) == 1);
    CHECK(strstr(output, "sizes differ: 64x48 and 32x48") != NULL);
    CHECK(run(compare, "\"nothing.png\" \"nothing.png\"") == 2);
}

/* ---- gs_replay ----------------------------------------------------------------------------------- */
/* Three vblanks: a frame of 64 by 32 filled with a colour, and a square moved a pixel along at each */
static void record(const char *path) {
    GsStreamWriter *w = gs_stream_create(path);
    uint64_t privileged[GS_STREAM_PRIVILEGED_BYTES / 8] = {0};

    if (w == NULL) {
        exit(1);
    }
    privileged[0x00 / 8] = 1 | 1 << 5 | 0xFF << 8;
    privileged[0x70 / 8] = 1ull << 9;
    privileged[0x80 / 8] = 63ull << 32 | 31ull << 44;
    for (uint64_t v = 0; v < 3; v++) {
        const uint64_t setup[] = {
            5 | 1ull << 60, 0xE, /* five registers as A+D */
            1ull << 16, 0x4C, 64 | 1ull << 32, 0x4E, 63ull << 16 | 31ull << 48, 0x40, 3ull << 16, 0x47, 0, 0x18,
        };
        const uint64_t draw[] = {
            1 | 1ull << 46 | 6ull << 47 | 1ull << 58 | 6ull << 60, 0x551551, /* REGLIST: RGBAQ, XYZ2, XYZ2, twice */
            0x80402010, 0, 1024 | 512ull << 16, 0x800000FF, (8 + v) * 16 | 8ull << 20, (16 + v) * 16 | 16ull << 20,
        };
        const uint64_t prim[] = {1 | 1ull << 60, 0xE, 6, 0x00};

        if (v == 0) {
            gs_stream_gif(w, 3, setup, sizeof(setup));
        }
        gs_stream_gif(w, 2, prim, sizeof(prim));
        gs_stream_gif(w, 1, draw, sizeof(draw));
        gs_stream_vsync(w, privileged, (int)(v & 1));
    }
    if (!gs_stream_close(w)) {
        exit(1);
    }
}

static void replaying(void) {
    char line[4096], first[1024];
    const char *why = "";
    uint32_t w = 0, h = 0, *p;

    record(in_folder("made up.er"));
    snprintf(line, sizeof(line), "\"%s\" --dump \"%s\"", in_folder("made up.er"), folder);
    CHECK(run(replay, line) == 0);
    p = png_read(in_folder("frame_000002_soft.png"), &w, &h, &why);
    CHECK(p != NULL && w == 64 && h == 32);
    if (p != NULL) {
        CHECK((p[0] & 0xFFFFFF) == 0x402010);
        CHECK((p[8 * 64 + 9] & 0xFFFFFF) == 0x402010);
        CHECK((p[8 * 64 + 10] & 0xFFFFFF) == 0x0000FF);
        CHECK((p[15 * 64 + 17] & 0xFFFFFF) == 0x0000FF);
        CHECK((p[15 * 64 + 18] & 0xFFFFFF) == 0x402010);
    }
    free(p);

    /* the last two vblanks as a recording of their own end the same */
    snprintf(line, sizeof(line), "\"%s\" --from 2 --hash", in_folder("made up.er"));
    CHECK(run(replay, line) == 0 && strstr(output, "hash ") != NULL);
    snprintf(first, sizeof(first), "%.21s", strstr(output, "hash ") != NULL ? strstr(output, "hash ") : "");
    snprintf(line, sizeof(line), "\"%s\" --from 1 --trim \"%s\"", in_folder("made up.er"), in_folder("cut.er"));
    CHECK(run(replay, line) == 0);
    snprintf(line, sizeof(line), "\"%s\" --from 1 --hash --threads 3", in_folder("cut.er"));
    CHECK(run(replay, line) == 0);
    CHECK(strstr(output, "2 vsyncs") != NULL && strstr(output, first) != NULL);

    snprintf(line, sizeof(line), "\"%s\" --from 1 --explain 9,8", in_folder("made up.er"));
    CHECK(run(replay, line) == 0);
    CHECK(strstr(output, "#2 sprite drew") != NULL && strstr(output, "#3 sprite drew") != NULL);
    CHECK(strstr(output, "#1 ") == NULL && strstr(output, "#4 ") == NULL);
    CHECK(strstr(output, "at (9.0000, 8.0000) (17.0000, 16.0000)") != NULL);
    CHECK(run(replay, "nothing.er") == 1);
}

int main(int argc, char **argv) {
    if (argc != 4) {
        return 2;
    }
    replay = argv[1];
    compare = argv[2];
    folder = argv[3];
    reading();
    comparing();
    replaying();
    if (failures == 0) {
        printf("all pass\n");
    }
    return failures != 0;
}
