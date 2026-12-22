/* Small movies made up for the tests: 32x32 pictures of flat 8x8 blocks, coded as MPEG-2 by hand, and a PSS file round
   them. Nothing here comes from a game. */
#ifndef TESTS_MOVIE_MAKE_H
#define TESTS_MOVIE_MAKE_H

#include <stdint.h>
#include <string.h>

#define MAKE_SIZE 32
#define MAKE_MOST 0x200000

typedef struct {
    uint8_t bytes[MAKE_MOST];
    size_t size;
    int bit; /* bits used of the last byte; 0: none is open */
} Make;

static void make_bits(Make *m, uint32_t value, int count) {
    while (count-- > 0) {
        if (m->bit == 0) {
            m->bytes[m->size++] = 0;
        }
        m->bytes[m->size - 1] |= (uint8_t)((value >> count & 1) << (7 - m->bit));
        m->bit = (m->bit + 1) & 7;
    }
}

static void make_code(Make *m, const char *bits) {
    for (; *bits != 0; bits++) {
        make_bits(m, *bits == '1', 1);
    }
}

static void make_start(Make *m, uint8_t code) {
    m->bit = 0;
    make_bits(m, 0x100u | code, 32);
}

static void make_sequence(Make *m) {
    make_start(m, 0xB3);
    make_bits(m, MAKE_SIZE, 12);
    make_bits(m, MAKE_SIZE, 12);
    make_bits(m, 2, 4); /* 4:3 */
    make_bits(m, 5, 4); /* 30 a second */
    make_bits(m, 1000, 18);
    make_bits(m, 1, 1);
    make_bits(m, 10, 10);
    make_bits(m, 0, 3);
    make_start(m, 0xB5);
    make_bits(m, 1, 4);
    make_bits(m, 0x48, 8);
    make_bits(m, 1, 1); /* progressive */
    make_bits(m, 1, 2); /* 4:2:0 */
    make_bits(m, 0, 16);
    make_bits(m, 1, 1);
    make_bits(m, 0, 16);
}

static void make_picture(Make *m, int type) {
    make_start(m, 0);
    make_bits(m, 0, 10);
    make_bits(m, (uint32_t)type, 3);
    make_bits(m, 0xFFFF, 16);
    if (type >= 2) {
        make_bits(m, 7, 4);
    }
    if (type == 3) {
        make_bits(m, 7, 4);
    }
    make_bits(m, 0, 1);
    make_start(m, 0xB5);
    make_bits(m, 8, 4);
    make_bits(m, type >= 2 ? 0x11 : 0xFF, 8); /* f_codes */
    make_bits(m, type == 3 ? 0x11 : 0xFF, 8);
    make_bits(m, 0, 2);
    make_bits(m, 3, 2);     /* a frame */
    make_bits(m, 0x49, 8);  /* no top field first, frame prediction and DCT, no concealment vectors, linear scale, the
                               second table of intra codes, zigzag, no repeat, 4:2:0's bit */
    make_bits(m, 1 << 1, 2); /* progressive frame */
}

static void make_slice(Make *m, int row) {
    make_start(m, (uint8_t)(row + 1));
    make_bits(m, 2, 5);
    make_bits(m, 0, 1);
}

/* A flat block: only its DC, against the one before of its kind */
static void make_block(Make *m, int value, int *before, int chroma) {
    static const char *const sizes[2][8] = {{"100", "00", "01", "101", "110", "1110", "11110", "111110"},
                                            {"00", "01", "10", "110", "1110", "11110", "111110", "1111110"}};
    int difference = value - *before, size = 0;

    for (int left = difference < 0 ? -difference : difference; left != 0; left >>= 1) {
        size++;
    }
    make_code(m, sizes[chroma][size]);
    make_bits(m, (uint32_t)(difference < 0 ? difference + (1 << size) - 1 : difference), size);
    make_code(m, "0110"); /* the block's end */
    *before = value;
}

/* The made intra picture's planes, `shade` brighter: what the decoder must give */
static int make_luma(int x, int y, int shade) {
    return 40 + shade + x / 8 * 20 + y / 8 * 8;
}

static int make_chroma(int x, int y, int red) {
    return (red ? 150 : 90) + x / 8 * 6 - y / 8 * 10;
}

static void make_intra(Make *m, int shade) {
    make_picture(m, 1);
    for (int row = 0; row < 2; row++) {
        int before[3] = {128, 128, 128};

        make_slice(m, row);
        for (int column = 0; column < 2; column++) {
            make_code(m, "1"); /* the next macroblock */
            make_code(m, "1"); /* intra */
            for (int i = 0; i < 4; i++) {
                make_block(m, make_luma(column * 16 + i % 2 * 8, row * 16 + i / 2 * 8, shade), &before[0], 0);
            }
            make_block(m, make_chroma(column * 8, row * 8, 0), &before[1], 1);
            make_block(m, make_chroma(column * 8, row * 8, 1), &before[2], 1);
        }
    }
}

/* A picture that is the one before two pixels on in the left half, and the same in the right */
static void make_moved(Make *m) {
    make_picture(m, 2);
    for (int row = 0; row < 2; row++) {
        make_slice(m, row);
        make_code(m, "1" "001");     /* a vector, no blocks */
        make_code(m, "0000110" "1"); /* 4 halves across, 0 down */
        make_code(m, "1" "001");
        make_code(m, "0000111" "1"); /* back to none */
    }
}

/* Between two pictures: the mean of both */
static void make_mean(Make *m) {
    make_picture(m, 3);
    for (int row = 0; row < 2; row++) {
        make_slice(m, row);
        for (int column = 0; column < 2; column++) {
            make_code(m, "1" "10" "11" "11"); /* both ways, no vectors */
        }
    }
}

/* Between two pictures: the first of them half a pixel on in the left half */
static void make_half(Make *m) {
    make_picture(m, 3);
    for (int row = 0; row < 2; row++) {
        make_slice(m, row);
        make_code(m, "1" "0010" "010" "1");
        make_code(m, "1" "0010" "011" "1");
    }
}

/* ---- The file ------------------------------------------------------------------------------------------ */
static void make_bytes(Make *m, const void *bytes, size_t size) {
    memcpy(m->bytes + m->size, bytes, size);
    m->size += size;
    m->bit = 0;
}

static void make_pack(Make *m) {
    static const uint8_t pack[14] = {0, 0, 1, 0xBA, 0x44, 0, 4, 0, 4, 1, 1, 0x89, 0xC3, 0xF8};

    make_bytes(m, pack, sizeof(pack));
}

static void make_video_packet(Make *m, const uint8_t *bytes, size_t size) {
    const uint8_t head[9] = {0, 0, 1, 0xE0, (uint8_t)((size + 3) >> 8), (uint8_t)(size + 3), 0x81, 0, 0};

    make_bytes(m, head, sizeof(head));
    make_bytes(m, bytes, size);
}

static void make_sound_packet(Make *m, const uint8_t *bytes, size_t size) {
    const uint8_t head[13] = {0, 0, 1, 0xBD, (uint8_t)((size + 7) >> 8), (uint8_t)(size + 7), 0x81, 0, 0, 0xFF, 0xA0, 0, 0};

    make_bytes(m, head, sizeof(head));
    make_bytes(m, bytes, size);
}

static void make_sound_header(uint8_t header[0x28], uint32_t size) {
    const uint32_t words[10] = {0x64685353, 0x18, 1, 48000, 2, 0x200, 0xFFFFFFFF, 0xFFFFFFFF, 0x64625353, size};

    for (int i = 0; i < 40; i++) {
        header[i] = (uint8_t)(words[i / 4] >> i % 4 * 8);
    }
}

/* A movie of `groups` times four pictures (as shown: made, mean, half, moved) with `sound_blocks` KB of sound, every
   sample `level`: in packs of a packet each, the sound before the pictures it belongs to */
static void make_movie(Make *m, Make *video, int groups, int sound_blocks, int16_t level) {
    static const uint8_t end[4] = {0, 0, 1, 0xB9};
    uint8_t header[0x28];
    static uint8_t block[1024];
    size_t sent = 0;

    memset(video, 0, sizeof(*video));
    memset(m, 0, sizeof(*m));
    make_sequence(video);
    for (int i = 0; i < groups; i++) {
        make_intra(video, i % 8 * 4);
        make_moved(video);
        make_mean(video);
        make_half(video);
    }
    make_start(video, 0xB7);
    for (int i = 0; i < 1024; i++) {
        block[i] = (uint8_t)((uint16_t)level >> i % 2 * 8);
    }
    make_sound_header(header, (uint32_t)sound_blocks * 1024);
    make_pack(m);
    make_sound_packet(m, header, sizeof(header));
    for (int i = 0; i < sound_blocks || sent < video->size;) {
        make_pack(m);
        if (i < sound_blocks) {
            make_sound_packet(m, block, sizeof(block));
            i++;
        }
        if (sent < video->size) {
            size_t size = video->size / (size_t)(sound_blocks + 1) + 1;

            size = size < video->size - sent ? size : video->size - sent;
            make_video_packet(m, video->bytes + sent, size);
            sent += size;
        }
    }
    make_bytes(m, end, 4);
}

#endif
