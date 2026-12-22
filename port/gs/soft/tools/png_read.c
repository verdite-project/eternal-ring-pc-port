/* PNG reading (png_read.h): the chunks, zlib's inflate (RFC 1950, 1951) and PNG's row filters. The checksums are not
   looked at: a damaged picture shows itself in the comparison. */
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "png_read.h"

/* ---- Inflate ---------------------------------------------------------------------------------- */
typedef struct {
    const uint8_t *in;
    size_t size, at;
    uint32_t held;
    int count;
    int failed;
} BitReader;

static uint32_t take(BitReader *r, int count) {
    uint32_t v;

    while (r->count < count) {
        if (r->at >= r->size) {
            r->failed = 1;
            return 0;
        }
        r->held |= (uint32_t)r->in[r->at++] << r->count;
        r->count += 8;
    }
    v = r->held & ((1u << count) - 1);
    r->held >>= count;
    r->count -= count;
    return v;
}

/* A Huffman code, by how many symbols have each length and the symbols in the codes' order */
typedef struct {
    uint16_t counts[16], symbols[288];
} Code;

static void make_code(Code *c, const uint8_t *lengths, int n) {
    uint16_t at[16];

    memset(c, 0, sizeof(*c));
    for (int i = 0; i < n; i++) {
        c->counts[lengths[i]]++;
    }
    c->counts[0] = 0;
    at[1] = 0;
    for (int i = 1; i < 15; i++) {
        at[i + 1] = (uint16_t)(at[i] + c->counts[i]);
    }
    for (int i = 0; i < n; i++) {
        if (lengths[i] != 0) {
            c->symbols[at[lengths[i]]++] = (uint16_t)i;
        }
    }
}

static int symbol(BitReader *r, const Code *c) {
    int code = 0, first = 0, index = 0;

    for (int length = 1; length < 16; length++) {
        code |= (int)take(r, 1);
        if (code - first < c->counts[length]) {
            return r->failed ? 256 : c->symbols[index + code - first];
        }
        index += c->counts[length];
        first = (first + c->counts[length]) << 1;
        code <<= 1;
    }
    r->failed = 1;
    return 256;
}

static size_t inflate_block(BitReader *r, const Code *literals, const Code *distances, uint8_t *out, size_t at,
                            size_t most) {
    static const uint16_t length_base[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59,
                                             67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const uint8_t length_extra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3,
                                             4, 4, 4, 4, 5, 5, 5, 5, 0};
    int s;

    while (!r->failed && (s = symbol(r, literals)) != 256) {
        if (s < 256) {
            if (at >= most) {
                r->failed = 1;
                break;
            }
            out[at++] = (uint8_t)s;
        } else {
            size_t length, back;
            int d;

            if (s > 285) {
                r->failed = 1;
                break;
            }
            length = length_base[s - 257] + take(r, length_extra[s - 257]);
            d = symbol(r, distances);
            if (d > 29) {
                r->failed = 1;
                break;
            }
            /* distances: 1 2 3 4, then two for each count of extra bits */
            back = d < 4 ? (size_t)d + 1 : ((size_t)(2 + (d & 1)) << (d / 2 - 1)) + 1 + take(r, d / 2 - 1);
            if (back > at || length > most - at) {
                r->failed = 1;
                break;
            }
            for (; length > 0; length--, at++) {
                out[at] = out[at - back];
            }
        }
    }
    return at;
}

/* The bytes written; 0 when the stream is not right */
static size_t inflate_all(const uint8_t *in, size_t size, uint8_t *out, size_t most) {
    static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    BitReader r = {in, size, 2, 0, 0, 0}; /* (after zlib's two bytes) */
    size_t at = 0;
    int last = 0;

    while (!last && !r.failed) {
        uint8_t lengths[320] = {0};
        Code literals, distances;
        uint32_t kind;

        last = (int)take(&r, 1);
        kind = take(&r, 2);
        if (kind == 0) {
            size_t n;

            r.held = 0;
            r.count = 0;
            if (r.at + 4 > size) {
                return 0;
            }
            n = in[r.at] | (size_t)in[r.at + 1] << 8;
            r.at += 4;
            if (n > size - r.at || n > most - at) {
                return 0;
            }
            memcpy(out + at, in + r.at, n);
            r.at += n;
            at += n;
            continue;
        }
        if (kind == 1) {
            for (int i = 0; i < 288; i++) {
                lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            }
            make_code(&literals, lengths, 288);
            memset(lengths, 5, 30);
            make_code(&distances, lengths, 30);
        } else if (kind == 2) {
            int n = (int)take(&r, 5) + 257, m = (int)take(&r, 5) + 1, k = (int)take(&r, 4) + 4;
            Code code;

            for (int i = 0; i < k; i++) {
                lengths[order[i]] = (uint8_t)take(&r, 3);
            }
            make_code(&code, lengths, 19);
            memset(lengths, 0, sizeof(lengths));
            for (int i = 0; i < n + m && !r.failed;) {
                int s = symbol(&r, &code), times;
                uint8_t v = 0;

                if (s < 16) {
                    lengths[i++] = (uint8_t)s;
                    continue;
                }
                if (s == 16) {
                    if (i == 0) {
                        return 0;
                    }
                    v = lengths[i - 1];
                    times = 3 + (int)take(&r, 2);
                } else {
                    times = s == 17 ? 3 + (int)take(&r, 3) : 11 + (int)take(&r, 7);
                }
                if (i + times > n + m) {
                    return 0;
                }
                while (times-- > 0) {
                    lengths[i++] = v;
                }
            }
            if (n > 288) {
                return 0;
            }
            make_code(&literals, lengths, n);
            make_code(&distances, lengths + n, m);
        } else {
            return 0;
        }
        at = inflate_block(&r, &literals, &distances, out, at, most);
    }
    return r.failed ? 0 : at;
}

/* ---- PNG -------------------------------------------------------------------------------------- */
static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static int paeth(int a, int b, int c) {
    int pa = abs(b - c), pb = abs(a - c), pc = abs(a + b - 2 * c);

    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

static uint8_t *read_file(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    uint8_t *data = NULL;
    long n;

    if (f == NULL) {
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) == 0 && (n = ftell(f)) > 0 && fseek(f, 0, SEEK_SET) == 0) {
        data = malloc((size_t)n);
        if (data != NULL && fread(data, 1, (size_t)n, f) != (size_t)n) {
            free(data);
            data = NULL;
        }
        *size = (size_t)n;
    }
    fclose(f);
    return data;
}

uint32_t *png_read(const char *path, uint32_t *width, uint32_t *height, const char **why) {
    size_t size = 0, packed = 0, at = 8, row, raw_size;
    uint8_t *file = read_file(path, &size), *stream = NULL, *raw = NULL;
    uint32_t palette[256] = {0}, w = 0, h = 0, *out = NULL;
    int kind = -1, channels = 0;

    *why = "it cannot be opened";
    if (file == NULL) {
        return NULL;
    }
    *why = "it is not a PNG picture this tool reads";
    if (size < 33 || memcmp(file, "\x89PNG\r\n\x1a\n", 8) != 0 || memcmp(file + 12, "IHDR", 4) != 0) {
        goto done;
    }
    stream = malloc(size);
    if (stream == NULL) {
        goto done;
    }
    while (size - at >= 12) {
        uint32_t n = get32(file + at);
        const uint8_t *type = file + at + 4, *data = file + at + 8;

        if (n > size - at - 12) {
            goto done;
        }
        if (memcmp(type, "IHDR", 4) == 0 && n >= 13) {
            w = get32(data);
            h = get32(data + 4);
            kind = data[9];
            if (data[8] != 8 || data[12] != 0) {
                goto done;
            }
        } else if (memcmp(type, "PLTE", 4) == 0) {
            for (uint32_t i = 0; i < n / 3 && i < 256; i++) {
                palette[i] = data[i * 3] | (uint32_t)data[i * 3 + 1] << 8 | (uint32_t)data[i * 3 + 2] << 16 | 0xFF000000u;
            }
        } else if (memcmp(type, "IDAT", 4) == 0) {
            memcpy(stream + packed, data, n);
            packed += n;
        }
        at += 12 + (size_t)n;
    }
    channels = kind == 0 || kind == 3 ? 1 : kind == 2 ? 3 : kind == 4 ? 2 : kind == 6 ? 4 : 0;
    if (channels == 0 || w == 0 || h == 0 || w > 16384 || h > 16384) {
        goto done;
    }
    row = (size_t)w * (size_t)channels;
    raw_size = (row + 1) * h;
    raw = malloc(raw_size);
    out = malloc((size_t)w * h * 4);
    if (raw == NULL || out == NULL || inflate_all(stream, packed, raw, raw_size) != raw_size) {
        free(out);
        out = NULL;
        goto done;
    }
    for (uint32_t y = 0; y < h; y++) {
        uint8_t *line = raw + (row + 1) * y + 1;

        for (size_t x = 0; x < row; x++) {
            int left = x >= (size_t)channels ? line[x - (size_t)channels] : 0;
            int up = y > 0 ? line[(ptrdiff_t)x - (ptrdiff_t)(row + 1)] : 0;
            int corner = y > 0 && x >= (size_t)channels ? line[(ptrdiff_t)x - (ptrdiff_t)(row + 1) - channels] : 0;

            switch (line[-1]) {
            case 1: line[x] = (uint8_t)(line[x] + left); break;
            case 2: line[x] = (uint8_t)(line[x] + up); break;
            case 3: line[x] = (uint8_t)(line[x] + (left + up) / 2); break;
            case 4: line[x] = (uint8_t)(line[x] + paeth(left, up, corner)); break;
            default: break;
            }
        }
        for (uint32_t x = 0; x < w; x++) {
            const uint8_t *p = line + (size_t)x * (size_t)channels;

            switch (kind) {
            case 0: case 4: out[(size_t)y * w + x] = p[0] * 0x010101u | 0xFF000000u; break;
            case 3: out[(size_t)y * w + x] = palette[p[0]]; break;
            default: out[(size_t)y * w + x] = p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | 0xFF000000u; break;
            }
        }
    }
    *width = w;
    *height = h;
done:
    free(file);
    free(stream);
    free(raw);
    return out;
}
