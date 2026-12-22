/* gs_compare: how far two pictures, or two folders of frames, are from each other. docs/SOFT_RENDERER.md shows its
   use. */
#include <dirent.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "png_read.h"
#include "port/png.h"

#define TILE 8 /* differing pixels are gathered into areas by squares of this many pixels */

static int over = 8, box_count = 3, gain = 8;
static double most = 0.0; /* percent */

static int usage(void) {
    fprintf(stderr,
            "usage: gs_compare A.png B.png [options]     or     gs_compare FOLDER_A FOLDER_B [options]\n"
            "  --over N      a pixel is counted as different when a channel is off by more than N (8)\n"
            "  --most P      the pictures pass when at most P percent of pixels are (0)\n"
            "  --boxes N     how many of the largest differing areas are listed (3)\n"
            "  --diff OUT    writes the difference: a PNG, or for folders a folder that exists\n"
            "  --gain N      how much brighter than it is the difference is drawn (8)\n"
            "Folders: files of the same name are compared, or whose names are the same up to the last '_'\n"
            "(frame_000100_soft.png and frame_000100_gs.png). Exit: 0 all pass, 1 some do not, 2 not compared.\n");
    return 2;
}

static int distance(uint32_t a, uint32_t b) {
    int worst = 0;

    for (int c = 0; c < 24; c += 8) {
        int d = abs((int)(a >> c & 0xFF) - (int)(b >> c & 0xFF));

        worst = d > worst ? d : worst;
    }
    return worst;
}

typedef struct {
    uint32_t x0, y0, x1, y1;
    uint64_t pixels;
} Box;

static int larger(const void *a, const void *b) {
    const Box *p = a, *q = b;

    return p->pixels != q->pixels ? (p->pixels < q->pixels ? 1 : -1) : p->y0 != q->y0 ? (p->y0 > q->y0 ? 1 : -1)
                                                                                      : (p->x0 > q->x0) - (p->x0 < q->x0);
}

/* The areas of touching squares that hold a pixel over the limit, largest count first */
static Box *find_boxes(const uint32_t *a, const uint32_t *b, uint32_t w, uint32_t h, size_t *found) {
    uint32_t across = (w + TILE - 1) / TILE, down = (h + TILE - 1) / TILE;
    size_t tiles = (size_t)across * down, count = 0;
    Box *tile = calloc(tiles, sizeof(*tile)), *boxes = calloc(tiles, sizeof(*boxes));
    size_t *stack = malloc(tiles * sizeof(*stack)); /* a square is put on it once at most */
    uint8_t *reached = calloc(tiles, 1);

    if (tile == NULL || boxes == NULL || stack == NULL || reached == NULL) {
        fprintf(stderr, "gs_compare: no memory\n");
        exit(2);
    }
    for (uint32_t y = 0; y < h; y++) {
        for (uint32_t x = 0; x < w; x++) {
            size_t i = (size_t)y * w + x;
            Box *t = &tile[(size_t)(y / TILE) * across + x / TILE];

            if (distance(a[i], b[i]) > over) {
                if (t->pixels++ == 0) {
                    *t = (Box){x, y, x, y, 1};
                }
                t->x0 = x < t->x0 ? x : t->x0;
                t->x1 = x > t->x1 ? x : t->x1;
                t->y1 = y;
            }
        }
    }
    for (size_t i = 0; i < tiles; i++) {
        size_t depth = 0;
        Box box = tile[i];

        if (box.pixels == 0 || reached[i]) {
            continue;
        }
        box.pixels = 0;
        reached[i] = 1;
        stack[depth++] = i;
        while (depth > 0) {
            size_t at = stack[--depth];
            uint32_t tx = (uint32_t)(at % across), ty = (uint32_t)(at / across);
            const Box *t = &tile[at];

            box.x0 = t->x0 < box.x0 ? t->x0 : box.x0;
            box.y0 = t->y0 < box.y0 ? t->y0 : box.y0;
            box.x1 = t->x1 > box.x1 ? t->x1 : box.x1;
            box.y1 = t->y1 > box.y1 ? t->y1 : box.y1;
            box.pixels += t->pixels;
            for (int dy = -1; dy <= 1; dy++) {
                for (int dx = -1; dx <= 1; dx++) {
                    int64_t nx = (int64_t)tx + dx, ny = (int64_t)ty + dy;
                    size_t next = (size_t)ny * across + (size_t)nx;

                    if (nx < 0 || ny < 0 || nx >= across || ny >= down || tile[next].pixels == 0 ||
                        reached[next]) {
                        continue;
                    }
                    reached[next] = 1;
                    stack[depth++] = next;
                }
            }
        }
        boxes[count++] = box;
    }
    qsort(boxes, count, sizeof(*boxes), larger);
    free(tile);
    free(stack);
    free(reached);
    *found = count;
    return boxes;
}

/* 0 when they pass, 1 when not, 2 when not compared */
static int compare(const char *name, const char *path_a, const char *path_b, const char *diff) {
    static const int limits[] = {0, 1, 2, 4, 8, 16, 32, 64};
    enum { LIMITS = sizeof(limits) / sizeof(limits[0]) };
    uint32_t wa, ha, wb, hb, worst_x = 0, worst_y = 0;
    uint64_t counts[LIMITS] = {0}, counted = 0, sum = 0;
    const char *why = "";
    uint32_t *a = png_read(path_a, &wa, &ha, &why), *b;
    int worst = -1, result;
    size_t pixels, boxes_found = 0;
    Box *boxes;

    if (a == NULL) {
        fprintf(stderr, "gs_compare: %s: %s\n", path_a, why);
        return 2;
    }
    b = png_read(path_b, &wb, &hb, &why);
    if (b == NULL) {
        fprintf(stderr, "gs_compare: %s: %s\n", path_b, why);
        free(a);
        return 2;
    }
    if (wa != wb || ha != hb) {
        printf("%s: sizes differ: %" PRIu32 "x%" PRIu32 " and %" PRIu32 "x%" PRIu32 "\n", name, wa, ha, wb, hb);
        free(a);
        free(b);
        return 1;
    }
    pixels = (size_t)wa * ha;
    for (size_t i = 0; i < pixels; i++) {
        int d = distance(a[i], b[i]);

        for (int c = 0; c < 24; c += 8) {
            sum += (uint64_t)abs((int)(a[i] >> c & 0xFF) - (int)(b[i] >> c & 0xFF));
        }
        for (int l = 0; l < LIMITS; l++) {
            counts[l] += d > limits[l];
        }
        counted += d > over;
        if (d > worst) {
            worst = d;
            worst_x = (uint32_t)(i % wa);
            worst_y = (uint32_t)(i / wa);
        }
    }
    result = 100.0 * (double)counted > most * (double)pixels;
    printf("%s: %" PRIu32 "x%" PRIu32 ", %" PRIu64 " pixels (%.3f%%) over %d, mean %.4f: %s\n", name, wa, ha, counted,
           100.0 * (double)counted / (double)pixels, over, (double)sum / (double)(pixels * 3), result ? "DIFFERENT" : "pass");
    if (worst > 0) {
        size_t i = (size_t)worst_y * wa + worst_x;

        printf("  off by more than");
        for (int l = 0; l < LIMITS; l++) {
            printf("  %d: %" PRIu64, limits[l], counts[l]);
        }
        printf("\n  worst: %d at (%" PRIu32 ", %" PRIu32 "), %02X%02X%02X and %02X%02X%02X\n", worst, worst_x, worst_y,
               a[i] & 0xFFu, a[i] >> 8 & 0xFFu, a[i] >> 16 & 0xFFu, b[i] & 0xFFu, b[i] >> 8 & 0xFFu, b[i] >> 16 & 0xFFu);
    }
    boxes = find_boxes(a, b, wa, ha, &boxes_found);
    for (size_t i = 0; i < boxes_found && i < (size_t)box_count; i++) {
        printf("  area (%" PRIu32 ", %" PRIu32 ") to (%" PRIu32 ", %" PRIu32 "): %" PRIu64 " pixels\n", boxes[i].x0,
               boxes[i].y0, boxes[i].x1, boxes[i].y1, boxes[i].pixels);
    }
    if (boxes_found > (size_t)box_count) {
        printf("  and %zu smaller\n", boxes_found - (size_t)box_count);
    }
    free(boxes);
    if (diff != NULL) {
        for (size_t i = 0; i < pixels; i++) {
            uint32_t d = 0;

            for (int c = 0; c < 24; c += 8) {
                int v = abs((int)(a[i] >> c & 0xFF) - (int)(b[i] >> c & 0xFF)) * gain;

                d |= (uint32_t)(v > 255 ? 255 : v) << c;
            }
            a[i] = d;
        }
        if (!port_png_write(diff, a, wa, ha)) {
            result = 2;
        }
    }
    free(a);
    free(b);
    return result;
}

/* ---- Folders ---------------------------------------------------------------------------------- */
typedef struct {
    char **names;
    size_t count;
} Names;

static int by_text(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static Names list(const char *folder) {
    Names n = {NULL, 0};
    DIR *d = opendir(folder);
    struct dirent *e;

    while (d != NULL && (e = readdir(d)) != NULL) {
        size_t length = strlen(e->d_name);
        char **more;

        if (length < 4 || strcmp(e->d_name + length - 4, ".png") != 0) {
            continue;
        }
        more = realloc(n.names, (n.count + 1) * sizeof(*more));
        if (more == NULL || (more[n.count] = malloc(length + 1)) == NULL) {
            fprintf(stderr, "gs_compare: no memory\n");
            exit(2);
        }
        n.names = more;
        memcpy(n.names[n.count++], e->d_name, length + 1);
    }
    if (d != NULL) {
        closedir(d);
    }
    if (n.count > 0) {
        qsort(n.names, n.count, sizeof(*n.names), by_text);
    }
    return n;
}

static void let_go(Names *n) {
    for (size_t i = 0; i < n->count; i++) {
        free(n->names[i]);
    }
    free(n->names);
}

static size_t stem(const char *name) {
    const char *end = strrchr(name, '_');

    return end != NULL ? (size_t)(end - name) : strlen(name);
}

static int compare_folders(const char *folder_a, const char *folder_b, const char *diff) {
    Names a = list(folder_a), b = list(folder_b);
    size_t compared = 0, failed = 0, alone = 0;
    int result = 0;

    for (size_t i = 0; i < a.count; i++) {
        const char *match = NULL;
        char path_a[4096], path_b[4096], path_diff[4096];
        int r;

        for (size_t j = 0; j < b.count; j++) {
            if (strcmp(a.names[i], b.names[j]) == 0) {
                match = b.names[j];
                break;
            }
            if (match == NULL && stem(a.names[i]) == stem(b.names[j]) &&
                strncmp(a.names[i], b.names[j], stem(a.names[i])) == 0) {
                match = b.names[j];
            }
        }
        if (match == NULL) {
            printf("%s: only in the first folder\n", a.names[i]);
            alone++;
            continue;
        }
        snprintf(path_a, sizeof(path_a), "%s/%s", folder_a, a.names[i]);
        snprintf(path_b, sizeof(path_b), "%s/%s", folder_b, match);
        snprintf(path_diff, sizeof(path_diff), "%s/%s", diff != NULL ? diff : "", a.names[i]);
        r = compare(a.names[i], path_a, path_b, diff != NULL ? path_diff : NULL);
        compared++;
        failed += r != 0;
        result = r > result ? r : result;
    }
    printf("%zu compared, %zu do not pass, %zu only in the first folder\n", compared, failed, alone);
    let_go(&a);
    let_go(&b);
    return compared == 0 ? 2 : result;
}

static int is_folder(const char *path) {
    struct stat s;

    return stat(path, &s) == 0 && S_ISDIR(s.st_mode);
}

int main(int argc, char **argv) {
    const char *diff = NULL;

    if (argc < 3 || argc % 2 == 0) {
        return usage();
    }
    for (int i = 3; i + 1 < argc; i += 2) {
        if (strcmp(argv[i], "--over") == 0) {
            over = atoi(argv[i + 1]);
        } else if (strcmp(argv[i], "--most") == 0) {
            most = atof(argv[i + 1]);
        } else if (strcmp(argv[i], "--boxes") == 0) {
            box_count = atoi(argv[i + 1]);
        } else if (strcmp(argv[i], "--gain") == 0) {
            gain = atoi(argv[i + 1]);
        } else if (strcmp(argv[i], "--diff") == 0) {
            diff = argv[i + 1];
        } else {
            return usage();
        }
    }
    if (is_folder(argv[1]) != is_folder(argv[2])) {
        return usage();
    }
    return is_folder(argv[1]) ? compare_folders(argv[1], argv[2], diff) : compare(argv[1], argv[1], argv[2], diff);
}
