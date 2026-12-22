/* For developers: a movie of your disc decoded from its first picture to its last, with no game, window or sound.

     movie_tool DISC.iso NAME.PSS [options]
       --colour ipu|smooth   the colours made as well (their time is told)
       --fields              every picture taken apart into its two fields as well
       --yuv FILE            the pictures' planes, one after the other (to compare with another decoder)
       --sound FILE          the sound's blocks as they are
       --png DIR --at N,N    these pictures as PNG files (with --fields: both fields of each)
       --cut BYTES           the file ends there
       --damage SEED         a few hundred of its bytes changed, chosen by the seed
       --sectors-bad N       reading fails from this sector of the file on

   It prints what it found: pictures, times, damage, the largest combing, and a sum over all pictures. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "movie_picture.h"
#include "movie_stream.h"
#include "port/disc_image.h"
#include "port/iso9660.h"
#include "port/png.h"

typedef struct {
    DiscImage *image;
    const char *name;
    uint32_t lsn, bytes;
    uint32_t bad_from;
    uint32_t seed;
} Disc;

static double now(void) {
    struct timespec t;

    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

static void found(void *context, const char *path, uint32_t lsn, uint32_t size) {
    Disc *disc = context;
    const char *name = strrchr(path, '\\');

    name = name != NULL ? name + 1 : path;
    if (strcmp(name, disc->name) == 0) {
        disc->lsn = lsn;
        disc->bytes = size;
    }
}

/* the same sector is damaged the same way each time it is read: about one in eight */
static int read_disc(void *context, uint32_t sector, uint32_t count, void *buffer) {
    Disc *disc = context;
    uint8_t *bytes = buffer;

    if (sector + count > disc->bad_from ||
        disc_image_read(disc->image, disc->lsn + sector, count, buffer) != count) {
        return 0;
    }
    for (uint32_t i = 0; disc->seed != 0 && i < count; i++) {
        uint32_t r = (sector + i) * 2654435761u ^ disc->seed * 40503u;

        r ^= r >> 15;
        r *= 2246822519u;
        r ^= r >> 13;
        if (r % 8 == 0) {
            bytes[i * MOVIE_SECTOR_BYTES + (r >> 4) % MOVIE_SECTOR_BYTES] ^= (uint8_t)(r >> 16 | 1);
        }
    }
    return 1;
}

static uint64_t add_to_sum(uint64_t sum, const uint8_t *bytes, size_t size) {
    for (size_t i = 0; i < size; i++) {
        sum = (sum ^ bytes[i]) * 1099511628211u;
    }
    return sum;
}

static int listed(const char *list, unsigned long number) {
    while (list != NULL && *list != 0) {
        char *end;

        if (strtoul(list, &end, 10) == number) {
            return 1;
        }
        if (end == list) {
            return 0;
        }
        list = *end == ',' ? end + 1 : end;
    }
    return 0;
}

static void write_png(const char *folder, unsigned long number, const char *part, const uint32_t *rgba,
                      const MovieInfo *info) {
    char path[1024];

    snprintf(path, sizeof(path), "%s/picture_%05lu%s.png", folder, number, part);
    if (!port_png_write(path, rgba, (uint32_t)info->width, (uint32_t)info->height)) {
        fprintf(stderr, "%s: not written\n", path);
    }
}

int main(int argc, char **argv) {
    Disc disc = {0};
    MovieSource source = {read_disc, &disc, 0};
    MovieStream *movie;
    MovieInfo info;
    MovieDamage damage;
    const char *yuv_path = NULL, *sound_path = NULL, *png_folder = NULL, *png_at = NULL, *colour = NULL;
    FILE *yuv = NULL, *sound = NULL, *file;
    uint32_t sectors, cut = 0;
    static Mpeg2Frame window[3], made; /* the picture before, this one, the next */
    static uint32_t rgba[MPEG2_MAX_WIDTH * MPEG2_MAX_HEIGHT];
    static uint8_t blocks[MOVIE_SOUND_BLOCK * 8];
    int fields = 0, have = 0, most_combing = 0;
    double decoding = 0, slowest = 0, colouring = 0, splitting = 0, sound_bytes = 0;
    unsigned long shown = 0, first_combed = 0;
    uint64_t sum = 14695981039346656037u;

    disc.bad_from = UINT32_MAX;
    if (argc < 3) {
        fprintf(stderr, "movie_tool DISC NAME.PSS [options]: see the top of port/movie/tools/movie_tool.c\n");
        return 2;
    }
    for (int i = 3; i < argc; i++) {
        const char *value = i + 1 < argc ? argv[i + 1] : "";

        if (strcmp(argv[i], "--fields") == 0) {
            fields = 1;
            continue;
        } else if (strcmp(argv[i], "--colour") == 0) {
            colour = value;
        } else if (strcmp(argv[i], "--yuv") == 0) {
            yuv_path = value;
        } else if (strcmp(argv[i], "--sound") == 0) {
            sound_path = value;
        } else if (strcmp(argv[i], "--png") == 0) {
            png_folder = value;
        } else if (strcmp(argv[i], "--at") == 0) {
            png_at = value;
        } else if (strcmp(argv[i], "--cut") == 0) {
            cut = (uint32_t)strtoul(value, NULL, 0);
        } else if (strcmp(argv[i], "--damage") == 0) {
            disc.seed = (uint32_t)strtoul(value, NULL, 0);
        } else if (strcmp(argv[i], "--sectors-bad") == 0) {
            disc.bad_from = (uint32_t)strtoul(value, NULL, 0);
        } else {
            fprintf(stderr, "unknown option %s\n", argv[i]);
            return 2;
        }
        i++;
    }
    disc.name = argv[2];
    file = fopen(argv[1], "rb");
    if (file == NULL || disc_image_open(file, &disc.image) != DISC_IMAGE_OK ||
        iso9660_list(disc.image, &sectors, found, &disc) != ISO9660_OK || disc.bytes == 0) {
        fprintf(stderr, "%s: no disc image with a file %s\n", argv[1], argv[2]);
        return 1;
    }
    source.bytes = cut != 0 && cut < disc.bytes ? cut : disc.bytes;
    movie = movie_stream_open(&source);
    if (movie == NULL) {
        printf("%s: no picture in it\n", argv[2]);
        disc_image_close(disc.image);
        return 3;
    }
    movie_stream_info(movie, &info);
    yuv = yuv_path != NULL ? fopen(yuv_path, "wb") : NULL;
    sound = sound_path != NULL ? fopen(sound_path, "wb") : NULL;
    for (;;) {
        double start = now(), took;
        const Mpeg2Frame *next = movie_stream_next(movie);
        size_t luma = (size_t)info.stride * (size_t)info.height, got;

        took = now() - start;
        decoding += took;
        slowest = took > slowest ? took : slowest;
        while ((got = movie_stream_sound(movie, blocks, sizeof(blocks))) != 0) {
            sound_bytes += (double)got;
            if (sound != NULL) {
                fwrite(blocks, 1, got, sound);
            }
            if (next != NULL && got < sizeof(blocks)) {
                break;
            }
            if (next != NULL && sound_bytes * info.rate_num / info.rate_den / 192000.0 > (double)shown + 2) {
                break;
            }
        }
        if (next != NULL) {
            window[2] = *next;
            sum = add_to_sum(sum, next->y, luma);
            sum = add_to_sum(sum, next->cb, luma / 4);
            sum = add_to_sum(sum, next->cr, luma / 4);
            if (yuv != NULL) {
                fwrite(next->y, 1, luma, yuv);
                fwrite(next->cb, 1, luma / 4, yuv);
                fwrite(next->cr, 1, luma / 4, yuv);
            }
        }
        if (have) {
            unsigned long number = shown++;
            MovieColour as = colour != NULL && strcmp(colour, "smooth") == 0 ? MOVIE_COLOUR_SMOOTH : MOVIE_COLOUR_IPU;

            if (number > 0) {
                int combing = movie_picture_combing(&window[1], &window[0], info.width, info.height, info.stride);

                if (combing > most_combing) {
                    most_combing = combing;
                }
                if (combing >= MOVIE_COMBED && first_combed == 0) {
                    first_combed = number;
                }
            }
            for (int field = fields ? 1 : -1; field >= (fields ? 0 : -1); field--) {
                const Mpeg2Frame *from = &window[1];

                if (fields) {
                    start = now();
                    movie_picture_field(number > 0 ? &window[0] : NULL, &window[1], next != NULL ? &window[2] : NULL,
                                        field, info.width, info.height, info.stride, &made);
                    splitting += now() - start;
                    from = &made;
                }
                if (colour != NULL || listed(png_at, number)) {
                    start = now();
                    movie_picture_rgba(from, info.width, info.height, info.stride, as, rgba);
                    colouring += now() - start;
                }
                if (png_folder != NULL && listed(png_at, number)) {
                    write_png(png_folder, number, field < 0 ? "" : field ? "_a" : "_b", rgba, &info);
                }
            }
        }
        if (next == NULL) {
            break;
        }
        window[0] = window[1];
        window[1] = window[2];
        have = 1;
    }
    movie_stream_damage(movie, &damage);
    printf("%s: %dx%d, %d/%d a second, %lu pictures, %.3f s; sound %.3f s%s\n", argv[2], info.width, info.height,
           info.rate_num, info.rate_den, shown, (double)shown * info.rate_den / info.rate_num, sound_bytes / 192000.0,
           info.has_sound ? "" : " (not known)");
    printf("  decoding %.2f ms a picture, the slowest %.2f ms; colours %.2f ms; fields %.2f ms\n",
           1e3 * decoding / (double)shown, 1e3 * slowest, 1e3 * colouring / (double)shown,
           1e3 * splitting / (double)shown);
    printf("  damage: %u pictures left out, %u macroblocks lost, %u bad places, %u read errors%s\n",
           damage.pictures_left_out, damage.macroblocks_lost, damage.bad_places, damage.read_errors,
           damage.cut_short ? ", cut short" : "");
    printf("  most combing %d, combed from picture %lu; sum %016llx\n", most_combing, first_combed,
           (unsigned long long)sum);
    movie_stream_close(movie);
    if (yuv != NULL) {
        fclose(yuv);
    }
    if (sound != NULL) {
        fclose(sound);
    }
    disc_image_close(disc.image);
    return 0;
}
