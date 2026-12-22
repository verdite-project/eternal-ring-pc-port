/* gs_replay: a GS recording (port/include/port/gs_stream.h, --record-gs) played into a renderer without the game, to
   dump its pictures, compare two renderers, time one, cut a short recording out of a long one, or find what drew a
   pixel. After Citadel's tool of the same name. docs/SOFT_RENDERER.md shows its use. */
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "gs_soft.h"
#include "port/gs_backend.h"
#include "port/gs_stream.h"
#include "port/png.h"

extern const PortGsRenderer port_gs_soft;
extern int port_gs_soft_threads;
#ifdef HAVE_PARALLEL
extern const PortGsRenderer port_gs_parallel;
#endif

static int usage(void) {
    fprintf(stderr,
            "usage: gs_replay FILE [options]\n"
            "  --renderer NAME   what draws (soft"
#ifdef HAVE_PARALLEL
            ", gs"
#endif
            "); soft if not said\n"
            "  --compare NAME    a second renderer given the same: how far apart the pictures are is printed\n"
            "  --dump DIR        the pictures as DIR/frame_NNNNNN_NAME.png\n"
            "  --from V --to V --every N\n"
            "                    which vblanks are looked at: V counts from 0; all when not said\n"
            "  --memory          with --compare: the 4 MB of GS memory is compared too (and with --dump written as\n"
            "                    DIR/memory_NNNNNN_NAME.png, 1024 by 1024 of PSMCT32, alpha left out)\n"
            "  --threads N       the software renderer's\n"
            "  --hash            prints a number made of all the pictures and the memory at the end (soft only)\n"
            "  --trim OUT        writes --from to --to as a recording of its own (soft only; no picture is made)\n"
            "  --explain X,Y     every primitive that reached this pixel of the picture during vblank --from (soft only)\n");
    return 2;
}

static double seconds(void) {
    struct timespec t;

    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

static const PortGsRenderer *by_name(const char *name) {
    if (strcmp(name, "soft") == 0) {
        return &port_gs_soft;
    }
#ifdef HAVE_PARALLEL
    if (strcmp(name, "gs") == 0) {
        return &port_gs_parallel;
    }
#endif
    fprintf(stderr, "gs_replay: no renderer named %s here\n", name);
    exit(2);
}

static void dump_as(const char *dir, const char *what, long long v, const char *name, const PortGsFrame *f) {
    char path[4096];

    snprintf(path, sizeof(path), "%s/%s_%06lld_%s.png", dir, what, v, name);
    if (!port_png_write(path, f->rgba, f->width, f->height)) {
        fprintf(stderr, "gs_replay: %s not written\n", path);
    }
}

static void dump(const char *dir, long long v, const char *name, const PortGsFrame *f) {
    dump_as(dir, "frame", v, name, f);
}

static void compare(long long v, const char *what, const uint32_t *a, const uint32_t *b, size_t pixels, int channels) {
    uint64_t any = 0, over_2 = 0, over_8 = 0, over_32 = 0, sum = 0;

    for (size_t i = 0; i < pixels; i++) {
        int worst = 0;

        for (int c = 0; c < channels; c++) {
            int d = abs((int)(a[i] >> (8 * c) & 0xFF) - (int)(b[i] >> (8 * c) & 0xFF));

            sum += (uint64_t)d;
            worst = d > worst ? d : worst;
        }
        any += worst > 0;
        over_2 += worst > 2;
        over_8 += worst > 8;
        over_32 += worst > 32;
    }
    printf("vsync %lld %s: %.3f%% differ, %.3f%% by more than 2, %.3f%% 8, %.3f%% 32; mean %.4f\n", v, what,
           100.0 * (double)any / (double)pixels, 100.0 * (double)over_2 / (double)pixels,
           100.0 * (double)over_8 / (double)pixels, 100.0 * (double)over_32 / (double)pixels,
           (double)sum / (double)(pixels * (size_t)channels));
}

/* All of the memory, as the game could read it: a local to host transfer of 1024 by 1024 words */
static int read_memory(const PortGsRenderer *r, uint32_t *out) {
    const size_t bytes = GS_SOFT_VRAM_BYTES;
    uint64_t packet[10] = {
        4 | 1ull << 15 | 1ull << 60, 0xE, /* four registers, A+D */
        16ull << 16, 0x50,                /* BITBLTBUF: from block 0, 1024 wide, CT32 */
        0, 0x51,
        1024 | 1024ull << 32, 0x52,
        1, 0x53,
    };

    if (r->read_back == NULL) {
        return 0;
    }
    r->gif(3, packet, sizeof(packet));
    return r->read_back(out, bytes) == bytes;
}

static uint64_t hashed(uint64_t h, const void *data, size_t bytes) { /* FNV-1a */
    const uint8_t *p = data;

    for (size_t i = 0; i < bytes; i++) {
        h = (h ^ p[i]) * 0x100000001B3ull;
    }
    return h;
}

/* ---- --trim ------------------------------------------------------------------------------------ */
static void write_packet(void *ctx, int path, const void *data, size_t bytes) {
    gs_stream_gif(ctx, path, data, bytes);
}

static int trim(GsStreamReader *in, const char *out_path, long long from, long long to) {
    GsSoft *gs = gs_soft_create(0);
    GsStreamWriter *out = NULL;
    GsStreamRecord rec;
    long long v = 0;
    int got = 0, ok;

    if (gs == NULL) {
        return 1;
    }
    while ((to < 0 || v <= to) && (got = gs_stream_next(in, &rec)) == 1) {
        if (out == NULL && v >= from) {
            out = gs_stream_create(out_path);
            if (out == NULL) {
                break;
            }
            if (!gs_soft_snapshot(gs, write_packet, out)) {
                fprintf(stderr, "gs_replay: a transfer is under way at vblank %lld: begin at another\n", v);
                gs_stream_close(out);
                remove(out_path);
                gs_soft_destroy(gs);
                return 1;
            }
        }
        if (rec.kind == GS_STREAM_GIF) {
            if (out != NULL) {
                gs_stream_gif(out, (int)rec.a, rec.data, rec.bytes);
            } else {
                gs_soft_gif(gs, (int)rec.a, rec.data, rec.bytes);
            }
        } else {
            if (out != NULL) {
                gs_stream_vsync(out, (const uint64_t *)rec.data, (int)rec.a);
            }
            v++;
        }
    }
    ok = out != NULL && got >= 0;
    ok &= gs_stream_close(out);
    if (ok) {
        printf("%s: vblanks %lld to %lld\n", out_path, from, v - 1);
    } else {
        fprintf(stderr, "gs_replay: nothing, or not all of it, was written\n");
    }
    gs_soft_destroy(gs);
    return !ok;
}

/* ---- --explain --------------------------------------------------------------------------------- */
static void tell(void *ctx, const GsSoftTouch *t) {
    static const char *const types[] = {"point", "line", "line", "triangle", "triangle", "triangle", "sprite"};
    static const char *const ends[] = {"drew", "failed the alpha test", "failed the destination alpha test",
                                       "failed the depth test"};
    const int corners = t->type == 0 ? 1 : t->type == 3 ? 3 : 2;

    (void)ctx;
    printf("#%" PRIu32 " %s %s; frame %08" PRIX32 " -> %08" PRIX32 ", shaded %08" PRIX32 ", z %08" PRIX32 " over %08" PRIX32 "\n",
           t->primitive, types[t->type], ends[t->outcome], t->before, t->after, t->shaded, t->z, t->z_before);
    printf("    at");
    for (int i = 0; i < corners; i++) {
        printf(" (%.4f, %.4f)", t->vertex_x[i] / 16.0, t->vertex_y[i] / 16.0);
    }
    printf("; texel %.4f, %.4f\n", t->u / 16.0, t->v / 16.0);
    printf("    PRIM %03" PRIX64 " FRAME %016" PRIX64 " ZBUF %09" PRIX64 " TEST %05" PRIX64 " ALPHA %010" PRIX64 "\n",
           t->prim, t->frame, t->zbuf, t->test, t->alpha);
    printf("    TEX0 %016" PRIX64 " TEX1 %011" PRIX64 " CLAMP %011" PRIX64 "\n", t->tex0, t->tex1, t->clamp);
}

static int explain(GsStreamReader *in, long long from, uint32_t x, uint32_t y) {
    GsSoft *gs = gs_soft_create(0);
    GsStreamRecord rec;
    long long v = 0;
    int got;

    if (gs == NULL) {
        return 1;
    }
    printf("pixel (%" PRIu32 ", %" PRIu32 ") of every frame buffer drawn to before vblank %lld\n", x, y, from);
    if (from == 0) {
        gs_soft_probe(gs, GS_SOFT_PROBE_ANY_FRAME, x, y, tell, NULL);
    }
    while (v <= from && (got = gs_stream_next(in, &rec)) == 1) {
        if (rec.kind == GS_STREAM_GIF) {
            gs_soft_gif(gs, (int)rec.a, rec.data, rec.bytes);
        } else {
            gs_soft_vram(gs); /* draws what waits */
            if (v == from) {
                const uint64_t *p = (const uint64_t *)rec.data;

                printf("PMODE %04" PRIX64 " DISPFB1 %014" PRIX64 " DISPLAY1 %014" PRIX64 " DISPFB2 %014" PRIX64
                       " DISPLAY2 %014" PRIX64 "\n", p[0], p[0x70 / 8], p[0x80 / 8], p[0x90 / 8], p[0xA0 / 8]);
            }
            if (++v == from) {
                gs_soft_probe(gs, GS_SOFT_PROBE_ANY_FRAME, x, y, tell, NULL);
            }
        }
    }
    gs_soft_destroy(gs);
    if (v <= from) {
        fprintf(stderr, "gs_replay: the recording ends before vblank %lld\n", from);
    }
    return v <= from;
}

/* ---- */
int main(int argc, char **argv) {
    const PortGsRenderer *r = NULL, *other = NULL;
    const char *dir = NULL, *trimmed = NULL;
    long long every = 1, from = 0, to = -1, v = 0;
    int memory = 0, hash = 0, explained = 0, got = 0, failed = 0;
    uint32_t x = 0, y = 0;
    uint64_t h = 0xCBF29CE484222325ull;
    GsStreamReader *in;
    GsStreamRecord rec;
    PortGsFrame f = {0}, g = {0};
    double drawing = 0.0;

    if (argc < 2) {
        return usage();
    }
    for (int i = 2; i < argc; i++) {
        const char *option = argv[i], *next = i + 1 < argc ? argv[i + 1] : NULL;

        if (strcmp(option, "--memory") == 0) {
            memory = 1;
            continue;
        }
        if (strcmp(option, "--hash") == 0) {
            hash = 1;
            continue;
        }
        if (next == NULL) {
            return usage();
        }
        i++;
        if (strcmp(option, "--renderer") == 0) {
            r = by_name(next);
        } else if (strcmp(option, "--compare") == 0) {
            other = by_name(next);
        } else if (strcmp(option, "--dump") == 0) {
            dir = next;
        } else if (strcmp(option, "--every") == 0) {
            every = strtoll(next, NULL, 10);
        } else if (strcmp(option, "--from") == 0) {
            from = strtoll(next, NULL, 10);
        } else if (strcmp(option, "--to") == 0) {
            to = strtoll(next, NULL, 10);
        } else if (strcmp(option, "--threads") == 0) {
            port_gs_soft_threads = atoi(next);
        } else if (strcmp(option, "--trim") == 0) {
            trimmed = next;
        } else if (strcmp(option, "--explain") == 0 && sscanf(next, "%" SCNu32 ",%" SCNu32, &x, &y) == 2) {
            explained = 1;
        } else {
            return usage();
        }
    }
    r = r != NULL ? r : &port_gs_soft;
    if (every < 1 || r == other || (hash && r != &port_gs_soft)) {
        return usage();
    }
    in = gs_stream_open(argv[1]);
    if (in == NULL) {
        return 1;
    }
    if (trimmed != NULL || explained) {
        int result = trimmed != NULL ? trim(in, trimmed, from, to) : explain(in, from, x, y);

        gs_stream_close_reader(in);
        return result;
    }

    f.rgba = malloc((size_t)PORT_GS_FRAME_PIXELS * 4);
    g.rgba = malloc((size_t)PORT_GS_FRAME_PIXELS * 4);
    f.want = g.want = PORT_GS_PIXELS;
    if (f.rgba == NULL || g.rgba == NULL || !r->open(PORT_GS_PICTURE_SAME_VBLANK, 1, 1) ||
        (other != NULL && !other->open(PORT_GS_PICTURE_SAME_VBLANK, 1, 1))) {
        return 1;
    }
    while ((to < 0 || v <= to) && (got = gs_stream_next(in, &rec)) == 1) {
        double start = seconds();
        int looked, a, b;

        if (rec.kind == GS_STREAM_GIF) {
            r->gif((int)rec.a, rec.data, rec.bytes);
            drawing += seconds() - start;
            if (other != NULL) {
                other->gif((int)rec.a, rec.data, rec.bytes);
            }
            continue;
        }
        looked = v >= from && (v - from) % every == 0;
        a = r->vsync((const uint64_t *)rec.data, (int)rec.a, looked ? &f : NULL);
        drawing += seconds() - start;
        b = other != NULL && other->vsync((const uint64_t *)rec.data, (int)rec.a, looked ? &g : NULL);
        if (looked && a && dir != NULL) {
            dump(dir, v, r->name, &f);
        }
        if (looked && b && dir != NULL) {
            dump(dir, v, other->name, &g);
        }
        if (looked && a && hash) {
            h = hashed(h, f.rgba, (size_t)f.width * f.height * 4);
        }
        if (looked && a && b) {
            if (f.width == g.width && f.height == g.height) {
                compare(v, "picture", f.rgba, g.rgba, (size_t)f.width * f.height, 3);
            } else {
                printf("vsync %lld: %" PRIu32 "x%" PRIu32 " against %" PRIu32 "x%" PRIu32 "\n", v, f.width, f.height,
                       g.width, g.height);
            }
        }
        if (looked && other != NULL && memory) {
            if (read_memory(r, f.rgba) && read_memory(other, g.rgba)) {
                compare(v, "memory", f.rgba, g.rgba, GS_SOFT_VRAM_BYTES / 4, 4);
                f.width = f.height = g.width = g.height = 1024;
                if (dir != NULL) {
                    dump_as(dir, "memory", v, r->name, &f);
                    dump_as(dir, "memory", v, other->name, &g);
                }
            } else {
                fprintf(stderr, "gs_replay: a renderer's memory cannot be read\n");
                failed = 1;
            }
        }
        v++;
    }
    printf("%lld vsyncs, %s: %.2f s (%.1f a second)\n", v, r->name, drawing, drawing > 0 ? (double)v / drawing : 0.0);
    if (got < 0) {
        fprintf(stderr, "gs_replay: the recording is cut short after vsync %lld\n", v);
        failed = 1;
    }
    if (hash && read_memory(r, f.rgba)) {
        printf("hash %016" PRIx64 "\n", hashed(h, f.rgba, GS_SOFT_VRAM_BYTES));
    }
    r->close();
    if (other != NULL) {
        other->close();
    }
    gs_stream_close_reader(in);
    free(f.rgba);
    free(g.rgba);
    return failed;
}
