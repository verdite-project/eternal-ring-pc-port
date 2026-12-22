/* An MPEG-2 video decoder for the movies (mpeg2.h). From Holyland (port/sdk/mpeg2.c), by way of Citadel. Section and
   table numbers are ISO/IEC 13818-2's. */
#include "mpeg2.h"

#include <stdlib.h>
#include <string.h>

/* ---- Variable-length codes (annex B) ----------------------------------------------------------
   Each table is written as its codes, and looked up by the next `bits` bits of the stream: an entry
   is the code's length << 24 | its value, 0 where no code starts. */
typedef struct {
    const char *code;
    int value;
} Vlc;

typedef struct {
    int bits;
    uint32_t *lookup;
} VlcTable;

/* B.1 macroblock_address_increment */
#define MBA_ESCAPE 34
static const Vlc mba_codes[] = {
    {"1", 1}, {"011", 2}, {"010", 3}, {"0011", 4}, {"0010", 5}, {"00011", 6}, {"00010", 7},
    {"0000111", 8}, {"0000110", 9}, {"00001011", 10}, {"00001010", 11}, {"00001001", 12},
    {"00001000", 13}, {"00000111", 14}, {"00000110", 15}, {"0000010111", 16}, {"0000010110", 17},
    {"0000010101", 18}, {"0000010100", 19}, {"0000010011", 20}, {"0000010010", 21},
    {"00000100011", 22}, {"00000100010", 23}, {"00000100001", 24}, {"00000100000", 25},
    {"00000011111", 26}, {"00000011110", 27}, {"00000011101", 28}, {"00000011100", 29},
    {"00000011011", 30}, {"00000011010", 31}, {"00000011001", 32}, {"00000011000", 33},
    {"00000001000", MBA_ESCAPE}, {NULL, 0}};

/* B.2 to B.4 macroblock_type, as these flags */
#define MB_QUANT 1
#define MB_FORWARD 2
#define MB_BACKWARD 4
#define MB_PATTERN 8
#define MB_INTRA 16
static const Vlc mb_type_i[] = {{"1", MB_INTRA}, {"01", MB_INTRA | MB_QUANT}, {NULL, 0}};
static const Vlc mb_type_p[] = {
    {"1", MB_FORWARD | MB_PATTERN}, {"01", MB_PATTERN}, {"001", MB_FORWARD}, {"00011", MB_INTRA},
    {"00010", MB_QUANT | MB_FORWARD | MB_PATTERN}, {"00001", MB_QUANT | MB_PATTERN},
    {"000001", MB_QUANT | MB_INTRA}, {NULL, 0}};
static const Vlc mb_type_b[] = {
    {"10", MB_FORWARD | MB_BACKWARD}, {"11", MB_FORWARD | MB_BACKWARD | MB_PATTERN},
    {"010", MB_BACKWARD}, {"011", MB_BACKWARD | MB_PATTERN}, {"0010", MB_FORWARD},
    {"0011", MB_FORWARD | MB_PATTERN}, {"00011", MB_INTRA},
    {"00010", MB_QUANT | MB_FORWARD | MB_BACKWARD | MB_PATTERN},
    {"000011", MB_QUANT | MB_FORWARD | MB_PATTERN}, {"000010", MB_QUANT | MB_BACKWARD | MB_PATTERN},
    {"000001", MB_QUANT | MB_INTRA}, {NULL, 0}};

/* B.9 coded_block_pattern */
static const Vlc cbp_codes[] = {
    {"111", 60}, {"1101", 4}, {"1100", 8}, {"1011", 16}, {"1010", 32}, {"10011", 12},
    {"10010", 48}, {"10001", 20}, {"10000", 40}, {"01111", 28}, {"01110", 44}, {"01101", 52},
    {"01100", 56}, {"01011", 1}, {"01010", 61}, {"01001", 2}, {"01000", 62}, {"001111", 24},
    {"001110", 36}, {"001101", 3}, {"001100", 63}, {"0010111", 5}, {"0010110", 9},
    {"0010101", 17}, {"0010100", 33}, {"0010011", 6}, {"0010010", 10}, {"0010001", 18},
    {"0010000", 34}, {"00011111", 7}, {"00011110", 11}, {"00011101", 19}, {"00011100", 35},
    {"00011011", 13}, {"00011010", 49}, {"00011001", 21}, {"00011000", 41}, {"00010111", 14},
    {"00010110", 50}, {"00010101", 22}, {"00010100", 42}, {"00010011", 15}, {"00010010", 51},
    {"00010001", 23}, {"00010000", 43}, {"00001111", 25}, {"00001110", 37}, {"00001101", 26},
    {"00001100", 38}, {"00001011", 29}, {"00001010", 45}, {"00001001", 53}, {"00001000", 57},
    {"00000111", 30}, {"00000110", 46}, {"00000101", 54}, {"00000100", 58}, {"000000111", 31},
    {"000000110", 47}, {"000000101", 55}, {"000000100", 59}, {"000000011", 27},
    {"000000010", 39}, {"000000001", 0}, {NULL, 0}};

/* B.10 motion_code, its magnitude: a sign bit follows all but 0 */
static const Vlc motion_codes[] = {
    {"1", 0}, {"01", 1}, {"001", 2}, {"0001", 3}, {"000011", 4}, {"0000101", 5}, {"0000100", 6},
    {"0000011", 7}, {"000001011", 8}, {"000001010", 9}, {"000001001", 10}, {"0000010001", 11},
    {"0000010000", 12}, {"0000001111", 13}, {"0000001110", 14}, {"0000001101", 15},
    {"0000001100", 16}, {NULL, 0}};

/* B.12 and B.13 dct_dc_size_luminance and _chrominance */
static const Vlc dc_luma_codes[] = {
    {"100", 0}, {"00", 1}, {"01", 2}, {"101", 3}, {"110", 4}, {"1110", 5}, {"11110", 6},
    {"111110", 7}, {"1111110", 8}, {"11111110", 9}, {"111111110", 10}, {"111111111", 11},
    {NULL, 0}};
static const Vlc dc_chroma_codes[] = {
    {"00", 0}, {"01", 1}, {"10", 2}, {"110", 3}, {"1110", 4}, {"11110", 5}, {"111110", 6},
    {"1111110", 7}, {"11111110", 8}, {"111111110", 9}, {"1111111110", 10}, {"1111111111", 11},
    {NULL, 0}};

/* B.14 and B.15, the DCT coefficients: run | level << 8 (a sign bit follows), EOB and escape */
#define RL(run, level) ((run) | ((level) << 8))
#define DCT_EOB 0xFFFF
#define DCT_ESCAPE 0xFFFE
/* the codes of 12 bits and more, the same in both tables but for the six B.14 alone has */
#define DCT_LONG_CODES                                                                                 \
    {"000000010001", RL(8, 2)}, {"000000010010", RL(4, 3)}, {"000000010101", RL(7, 2)},              \
    {"000000010110", RL(21, 1)}, {"000000010111", RL(20, 1)}, {"000000011001", RL(19, 1)},           \
    {"000000011010", RL(18, 1)}, {"000000011100", RL(3, 3)}, {"000000011110", RL(6, 2)},             \
    {"000000011111", RL(17, 1)}, {"0000000010000", RL(10, 2)}, {"0000000010001", RL(9, 2)},          \
    {"0000000010010", RL(5, 3)}, {"0000000010011", RL(3, 4)}, {"0000000010100", RL(2, 5)},           \
    {"0000000010101", RL(1, 7)}, {"0000000010110", RL(1, 6)}, {"0000000011011", RL(26, 1)},          \
    {"0000000011100", RL(25, 1)}, {"0000000011101", RL(24, 1)}, {"0000000011110", RL(23, 1)},        \
    {"0000000011111", RL(22, 1)}, {"00000000010000", RL(0, 31)}, {"00000000010001", RL(0, 30)},      \
    {"00000000010010", RL(0, 29)}, {"00000000010011", RL(0, 28)}, {"00000000010100", RL(0, 27)},     \
    {"00000000010101", RL(0, 26)}, {"00000000010110", RL(0, 25)}, {"00000000010111", RL(0, 24)},     \
    {"00000000011000", RL(0, 23)}, {"00000000011001", RL(0, 22)}, {"00000000011010", RL(0, 21)},     \
    {"00000000011011", RL(0, 20)}, {"00000000011100", RL(0, 19)}, {"00000000011101", RL(0, 18)},     \
    {"00000000011110", RL(0, 17)}, {"00000000011111", RL(0, 16)}, {"000000000010000", RL(0, 40)},    \
    {"000000000010001", RL(0, 39)}, {"000000000010010", RL(0, 38)}, {"000000000010011", RL(0, 37)},  \
    {"000000000010100", RL(0, 36)}, {"000000000010101", RL(0, 35)}, {"000000000010110", RL(0, 34)},  \
    {"000000000010111", RL(0, 33)}, {"000000000011000", RL(0, 32)}, {"000000000011001", RL(1, 14)},  \
    {"000000000011010", RL(1, 13)}, {"000000000011011", RL(1, 12)}, {"000000000011100", RL(1, 11)},  \
    {"000000000011101", RL(1, 10)}, {"000000000011110", RL(1, 9)}, {"000000000011111", RL(1, 8)},    \
    {"0000000000010000", RL(1, 18)}, {"0000000000010001", RL(1, 17)},                                \
    {"0000000000010010", RL(1, 16)}, {"0000000000010011", RL(1, 15)},                                \
    {"0000000000010100", RL(6, 3)}, {"0000000000010101", RL(16, 2)},                                 \
    {"0000000000010110", RL(15, 2)}, {"0000000000010111", RL(14, 2)},                                \
    {"0000000000011000", RL(13, 2)}, {"0000000000011001", RL(12, 2)},                                \
    {"0000000000011010", RL(11, 2)}, {"0000000000011011", RL(31, 1)},                                \
    {"0000000000011100", RL(30, 1)}, {"0000000000011101", RL(29, 1)},                                \
    {"0000000000011110", RL(28, 1)}, {"0000000000011111", RL(27, 1)}

/* B.14, without the first coefficient's "1" (decode_block reads that one itself) */
static const Vlc dct_zero_codes[] = {
    {"10", DCT_EOB}, {"11", RL(0, 1)}, {"011", RL(1, 1)}, {"0100", RL(0, 2)}, {"0101", RL(2, 1)},
    {"00101", RL(0, 3)}, {"00111", RL(3, 1)}, {"00110", RL(4, 1)}, {"000110", RL(1, 2)},
    {"000111", RL(5, 1)}, {"000101", RL(6, 1)}, {"000100", RL(7, 1)}, {"0000110", RL(0, 4)},
    {"0000100", RL(2, 2)}, {"0000111", RL(8, 1)}, {"0000101", RL(9, 1)}, {"000001", DCT_ESCAPE},
    {"00100110", RL(0, 5)}, {"00100001", RL(0, 6)}, {"00100101", RL(1, 3)}, {"00100100", RL(3, 2)},
    {"00100111", RL(10, 1)}, {"00100011", RL(11, 1)}, {"00100010", RL(12, 1)},
    {"00100000", RL(13, 1)}, {"0000001010", RL(0, 7)}, {"0000001100", RL(1, 4)},
    {"0000001011", RL(2, 3)}, {"0000001111", RL(4, 2)}, {"0000001001", RL(5, 2)},
    {"0000001110", RL(14, 1)}, {"0000001101", RL(15, 1)}, {"0000001000", RL(16, 1)},
    {"000000011101", RL(0, 8)}, {"000000011000", RL(0, 9)}, {"000000010011", RL(0, 10)},
    {"000000010000", RL(0, 11)}, {"000000011011", RL(1, 5)}, {"000000010100", RL(2, 4)},
    {"0000000011010", RL(0, 12)}, {"0000000011001", RL(0, 13)}, {"0000000011000", RL(0, 14)},
    {"0000000010111", RL(0, 15)}, DCT_LONG_CODES, {NULL, 0}};

/* B.15 (intra_vlc_format 1) */
static const Vlc dct_one_codes[] = {
    {"0110", DCT_EOB}, {"10", RL(0, 1)}, {"010", RL(1, 1)}, {"110", RL(0, 2)}, {"00101", RL(2, 1)},
    {"0111", RL(0, 3)}, {"00111", RL(3, 1)}, {"000110", RL(4, 1)}, {"00110", RL(1, 2)},
    {"000111", RL(5, 1)}, {"0000110", RL(6, 1)}, {"0000100", RL(7, 1)}, {"11100", RL(0, 4)},
    {"0000111", RL(2, 2)}, {"0000101", RL(8, 1)}, {"1111000", RL(9, 1)}, {"000001", DCT_ESCAPE},
    {"11101", RL(0, 5)}, {"000101", RL(0, 6)}, {"1111001", RL(1, 3)}, {"00100110", RL(3, 2)},
    {"1111010", RL(10, 1)}, {"00100001", RL(11, 1)}, {"00100101", RL(12, 1)},
    {"00100100", RL(13, 1)}, {"000100", RL(0, 7)}, {"00100111", RL(1, 4)},
    {"11111100", RL(2, 3)}, {"11111101", RL(4, 2)}, {"000000100", RL(5, 2)},
    {"000000101", RL(14, 1)}, {"000000111", RL(15, 1)}, {"0000001101", RL(16, 1)},
    {"1111011", RL(0, 8)}, {"1111100", RL(0, 9)}, {"00100011", RL(0, 10)}, {"00100010", RL(0, 11)},
    {"00100000", RL(1, 5)}, {"0000001100", RL(2, 4)}, {"11111010", RL(0, 12)},
    {"11111011", RL(0, 13)}, {"11111110", RL(0, 14)}, {"11111111", RL(0, 15)}, DCT_LONG_CODES,
    {NULL, 0}};

static VlcTable mba_table, mb_i_table, mb_p_table, mb_b_table, cbp_table, motion_table;
static VlcTable dc_luma_table, dc_chroma_table, dct_zero_table, dct_one_table;

/* 0 when there is no memory, or when a table is wrong (a code that begins another's) */
static int build_table(VlcTable *table, const Vlc *codes, int bits) {
    table->bits = bits;
    table->lookup = calloc((size_t)1 << bits, sizeof(uint32_t));
    if (table->lookup == NULL) {
        return 0;
    }
    for (int i = 0; codes[i].code != NULL; i++) {
        int length = (int)strlen(codes[i].code);
        uint32_t prefix = 0;

        for (int j = 0; j < length; j++) {
            prefix = prefix << 1 | (uint32_t)(codes[i].code[j] - '0');
        }
        for (uint32_t rest = 0; rest < (1u << (bits - length)); rest++) {
            uint32_t *entry = &table->lookup[prefix << (bits - length) | rest];

            if (*entry != 0) {
                return 0;
            }
            *entry = (uint32_t)length << 24 | (uint32_t)codes[i].value;
        }
    }
    return 1;
}

static int build_tables(void) {
    static int built;

    if (!built) {
        built = build_table(&mba_table, mba_codes, 11) && build_table(&mb_i_table, mb_type_i, 2) &&
                build_table(&mb_p_table, mb_type_p, 6) && build_table(&mb_b_table, mb_type_b, 6) &&
                build_table(&cbp_table, cbp_codes, 9) && build_table(&motion_table, motion_codes, 10) &&
                build_table(&dc_luma_table, dc_luma_codes, 9) && build_table(&dc_chroma_table, dc_chroma_codes, 10) &&
                build_table(&dct_zero_table, dct_zero_codes, 16) && build_table(&dct_one_table, dct_one_codes, 16);
    }
    return built;
}

/* ---- Tables of the standard ----------------------------------------------------------------- */
/* 7.3 the zigzag and alternate scans: scan position -> raster index */
static const uint8_t zigzag_scan[64] = {
    0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
    41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
    30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
static const uint8_t alternate_scan[64] = {
    0,  8,  16, 24, 1,  9,  2,  10, 17, 25, 32, 40, 48, 56, 57, 49, 41, 33, 26, 18, 3,  11,
    4,  12, 19, 27, 34, 42, 50, 58, 35, 43, 51, 59, 20, 28, 5,  13, 6,  14, 21, 29, 36, 44,
    52, 60, 37, 45, 53, 61, 22, 30, 7,  15, 23, 31, 38, 46, 54, 62, 39, 47, 55, 63};
/* 6.3.11 the default intra matrix, in raster order */
static const uint8_t default_intra_matrix[64] = {
    8,  16, 19, 22, 26, 27, 29, 34, 16, 16, 22, 24, 27, 29, 34, 37, 19, 22, 26, 27, 29, 34,
    34, 38, 22, 22, 26, 27, 29, 34, 37, 40, 22, 26, 27, 29, 32, 35, 40, 48, 26, 27, 29, 32,
    35, 40, 48, 58, 26, 27, 29, 34, 38, 46, 56, 69, 27, 29, 35, 38, 46, 56, 69, 83};
/* 7.4.2.2 quantiser_scale for q_scale_type 1 */
static const uint8_t non_linear_scale[32] = {
    0,  1,  2,  3,  4,  5,  6,  7,  8,  10, 12, 14, 16, 18, 20,  22,
    24, 28, 32, 36, 40, 44, 48, 52, 56, 64, 72, 80, 88, 96, 104, 112};

/* The inverse DCT's basis: c(u)/2 * cos((2x+1)u pi/16), c(0) = 1/sqrt(2), times 8192 and rounded
   (row u, column x). */
static const int32_t idct_basis[8][8] = {
    {2896, 2896, 2896, 2896, 2896, 2896, 2896, 2896},
    {4017, 3406, 2276, 799, -799, -2276, -3406, -4017},
    {3784, 1567, -1567, -3784, -3784, -1567, 1567, 3784},
    {3406, -799, -4017, -2276, 2276, 4017, 799, -3406},
    {2896, -2896, -2896, 2896, 2896, -2896, -2896, 2896},
    {2276, -4017, 799, 3406, -3406, -799, 4017, -2276},
    {1567, -3784, 3784, -1567, -1567, 3784, -3784, 1567},
    {799, -2276, 3406, -4017, 4017, -3406, 2276, -799},
};

/* ---- The bit reader --------------------------------------------------------------------------- */
static void load_byte(Mpeg2Decoder *d) {
    static const uint8_t sequence_end[4] = {0, 0, 1, 0xB7};

    if (d->input_at == d->input_end) {
        size_t got = d->ended ? 0 : d->read(d->read_ctx, d->input, sizeof(d->input));

        if (got == 0) {
            d->ended = 1;
            memcpy(d->input, sequence_end, sizeof(sequence_end));
            got = sizeof(sequence_end);
        }
        d->input_at = 0;
        d->input_end = got;
    }
    d->cache |= (uint64_t)d->input[d->input_at++] << (56 - d->bits);
    d->bits += 8;
}

static inline void fill(Mpeg2Decoder *d, int n) {
    if (d->bits >= n) {
        return;
    }
    if (d->input_end - d->input_at >= 8) {
        const uint8_t *p = d->input + d->input_at;
        uint64_t next = (uint64_t)p[0] << 56 | (uint64_t)p[1] << 48 | (uint64_t)p[2] << 40 | (uint64_t)p[3] << 32 |
                        (uint64_t)p[4] << 24 | (uint64_t)p[5] << 16 | (uint64_t)p[6] << 8 | (uint64_t)p[7];
        int bytes = (64 - d->bits) >> 3;

        /* whole bytes only, so that `bits` keeps saying where in a byte the reader is */
        if (bytes < 8) {
            next = next >> (64 - bytes * 8) << (64 - bytes * 8);
        }
        d->cache |= next >> d->bits;
        d->bits += bytes * 8;
        d->input_at += (size_t)bytes;
        return;
    }
    while (d->bits < n) {
        load_byte(d);
    }
}

/* the next n bits (1 to 32), not used */
static inline uint32_t peek(Mpeg2Decoder *d, int n) {
    fill(d, n);
    return (uint32_t)(d->cache >> (64 - n));
}

static inline void skip(Mpeg2Decoder *d, int n) {
    fill(d, n);
    d->cache <<= n;
    d->bits -= n;
}

static inline uint32_t get(Mpeg2Decoder *d, int n) {
    uint32_t value;

    if (n == 0) {
        return 0;
    }
    value = peek(d, n);
    d->cache <<= n;
    d->bits -= n;
    return value;
}

/* A code of the table; -1 where none starts. */
static inline int get_vlc(Mpeg2Decoder *d, const VlcTable *table) {
    uint32_t entry = table->lookup[peek(d, table->bits)];

    if (entry == 0) {
        return -1;
    }
    skip(d, (int)(entry >> 24));
    return (int)(entry & 0xFFFFFF);
}

/* 5.2.3 next_start_code: to a byte boundary, then over what is before the next 00 00 01. */
static void next_start_code(Mpeg2Decoder *d) {
    skip(d, d->bits & 7);
    while (peek(d, 24) != 1) {
        skip(d, 8);
    }
}

/* ---- Set-up -------------------------------------------------------------------------------- */
int mpeg2_init(Mpeg2Decoder *d, Mpeg2Read read, void *ctx) {
    memset(d, 0, sizeof(*d));
    d->read = read;
    d->read_ctx = ctx;
    d->forward = -1;
    d->backward = -1;
    if (!build_tables()) {
        return 0;
    }
    for (int i = 0; i < 3; i++) {
        d->frames[i] = malloc(sizeof(Mpeg2Frame));
        if (d->frames[i] == NULL) {
            return 0;
        }
        /* black, for what a damaged stream never fills */
        memset(d->frames[i]->y, 16, sizeof(d->frames[i]->y));
        memset(d->frames[i]->cb, 128, sizeof(d->frames[i]->cb));
        memset(d->frames[i]->cr, 128, sizeof(d->frames[i]->cr));
    }
    return 1;
}

void mpeg2_free(Mpeg2Decoder *d) {
    for (int i = 0; i < 3; i++) {
        free(d->frames[i]);
        d->frames[i] = NULL;
    }
}

/* ---- Headers (6.2) --------------------------------------------------------------------------- */
static void read_matrix(Mpeg2Decoder *d, uint8_t *matrix) {
    for (int i = 0; i < 64; i++) {
        matrix[zigzag_scan[i]] = (uint8_t)get(d, 8);
    }
}

static void sequence_header(Mpeg2Decoder *d) {
    /* 6.3.3 frame_rate_code */
    static const int rates[9][2] = {{0, 1},  {24000, 1001}, {24, 1}, {25, 1},      {30000, 1001},
                                    {30, 1}, {50, 1},       {60000, 1001}, {60, 1}};
    int width = (int)get(d, 12);
    int height = (int)get(d, 12);
    int rate;

    skip(d, 4); /* aspect_ratio_information */
    rate = (int)get(d, 4);
    if (d->have_sequence ? width != d->width || height != d->height
                         : width <= 0 || height <= 0 || width > MPEG2_MAX_WIDTH || height > MPEG2_MAX_HEIGHT) {
        return; /* damaged (a movie does not change its size), or not for this decoder: go on without it */
    }
    skip(d, 18 + 1 + 10 + 1); /* bit_rate_value, marker_bit, vbv_buffer_size_value, constrained_parameters_flag */
    if (get(d, 1)) {
        read_matrix(d, d->intra_matrix);
    } else {
        memcpy(d->intra_matrix, default_intra_matrix, 64);
    }
    if (get(d, 1)) {
        read_matrix(d, d->non_intra_matrix);
    } else {
        memset(d->non_intra_matrix, 16, 64);
    }
    if (!d->have_sequence) {
        d->width = width;
        d->height = height;
        d->mb_width = (width + 15) / 16;
        d->mb_height = (height + 15) / 16;
        if (rate >= 1 && rate <= 8) {
            d->rate_num = rates[rate][0];
            d->rate_den = rates[rate][1];
        } else {
            d->rate_num = 30000;
            d->rate_den = 1001;
        }
        d->have_sequence = 1;
    }
}

static int f_code_ok(int code) {
    return code >= 1 && code <= 9;
}

static void extension(Mpeg2Decoder *d) {
    int structure, frame_only;

    switch (get(d, 4)) {
    case 3: /* quant matrix extension */
        if (get(d, 1)) {
            read_matrix(d, d->intra_matrix);
        }
        if (get(d, 1)) {
            read_matrix(d, d->non_intra_matrix);
        }
        break;
    case 8: /* picture coding extension */
        d->f_code[0][0] = (int)get(d, 4);
        d->f_code[0][1] = (int)get(d, 4);
        d->f_code[1][0] = (int)get(d, 4);
        d->f_code[1][1] = (int)get(d, 4);
        d->intra_dc_precision = (int)get(d, 2);
        structure = (int)get(d, 2);
        skip(d, 1); /* top_field_first */
        frame_only = (int)get(d, 1);
        d->concealment_vectors = (int)get(d, 1);
        d->q_scale_type = (int)get(d, 1);
        d->intra_vlc_format = (int)get(d, 1);
        d->alternate_scan = (int)get(d, 1);
        d->picture_ok = structure == 3 && frame_only;
        if (d->type != MPEG2_I || d->concealment_vectors) {
            d->picture_ok &= f_code_ok(d->f_code[0][0]) && f_code_ok(d->f_code[0][1]);
        }
        if (d->type == MPEG2_B) {
            d->picture_ok &= f_code_ok(d->f_code[1][0]) && f_code_ok(d->f_code[1][1]);
        }
        break;
    default: /* the sequence extension says nothing the pictures do not say again; the rest is for the display */
        break;
    }
}

static void picture_header(Mpeg2Decoder *d) {
    skip(d, 10); /* temporal_reference */
    d->type = (int)get(d, 3);
    d->picture_ok = 0; /* (its coding extension says) */
}

/* Whether the picture whose headers were read can be decoded: of a known kind, and what it is made from is here */
static int picture_can_be_read(const Mpeg2Decoder *d) {
    return d->have_sequence && d->picture_ok &&
           (d->type == MPEG2_I || ((d->type == MPEG2_P || d->type == MPEG2_B) && d->backward >= 0));
}

int mpeg2_next_picture(Mpeg2Decoder *d) {
    int in_picture = 0;

    for (;;) {
        uint32_t code;

        next_start_code(d);
        code = peek(d, 32) & 0xFF;
        if (in_picture && code >= 0x01 && code <= 0xAF) {
            if (picture_can_be_read(d)) {
                return d->type; /* the first slice: left for mpeg2_decode_picture */
            }
            d->pictures_left_out++;
            in_picture = 0;
        }
        skip(d, 32);
        switch (code) {
        case 0x00:
            picture_header(d);
            in_picture = 1;
            break;
        case 0xB3:
            sequence_header(d);
            break;
        case 0xB5:
            extension(d);
            break;
        case 0xB7:
            if (d->ended) {
                return 0;
            }
            break;
        default: /* group of pictures, user data, a slice of a picture left out */
            break;
        }
    }
}

/* ---- Blocks (7.2 to 7.5) ------------------------------------------------------------------ */
/* The inverse DCT of a block of coefficients (-2048 to 2047), rounded to integers (7.5). The sums stay under 2^30: a
   column of the basis adds up to 21641. */
static void idct(const int16_t *block, int16_t *out) {
    int32_t rows[64];
    int nonzero_rows = 0;

    for (int v = 0; v < 8; v++) {
        const int16_t *in = block + v * 8;
        int32_t *row = rows + v * 8;
        int32_t sum[8] = {0};
        int any = 0;

        for (int u = 0; u < 8; u++) {
            int32_t c = in[u];

            if (c != 0) {
                any = 1;
                for (int x = 0; x < 8; x++) {
                    sum[x] += c * idct_basis[u][x];
                }
            }
        }
        if (any) {
            nonzero_rows |= 1 << v;
            for (int x = 0; x < 8; x++) {
                row[x] = (sum[x] + (1 << 9)) >> 10;
            }
        }
    }
    for (int y = 0; y < 8; y++) {
        int32_t sum[8] = {0};

        for (int v = 0; v < 8; v++) {
            if (nonzero_rows & (1 << v)) {
                int32_t c = idct_basis[v][y];

                for (int x = 0; x < 8; x++) {
                    sum[x] += c * rows[v * 8 + x];
                }
            }
        }
        for (int x = 0; x < 8; x++) {
            out[y * 8 + x] = (int16_t)((sum[x] + (1 << 15)) >> 16);
        }
    }
}

static inline int saturate(int value) {
    return value > 2047 ? 2047 : value < -2048 ? -2048 : value;
}

/* Reads and inverse-quantises one block's coefficients into d->block (7.2 to 7.4); 0 on a bad code. */
static int decode_block(Mpeg2Decoder *d, int intra, int component) {
    const VlcTable *table = (intra && d->intra_vlc_format) ? &dct_one_table : &dct_zero_table;
    const uint8_t *matrix = intra ? d->intra_matrix : d->non_intra_matrix;
    const uint8_t *scan = d->alternate_scan ? alternate_scan : zigzag_scan;
    int16_t *block = d->block;
    int scale = d->quantiser_scale;
    int sum = 0;
    int i = 0;

    memset(block, 0, sizeof(d->block));
    if (intra) {
        int size = get_vlc(d, component == 0 ? &dc_luma_table : &dc_chroma_table);
        int diff = 0;

        if (size < 0) {
            return 0;
        }
        if (size > 0) {
            diff = (int)get(d, size);
            if (diff < (1 << (size - 1))) {
                diff -= (1 << size) - 1;
            }
        }
        d->dc_pred[component] = saturate(d->dc_pred[component] + diff); /* (never cut in a good stream) */
        sum = saturate(d->dc_pred[component] * (1 << (3 - d->intra_dc_precision)));
        block[0] = (int16_t)sum;
        i = 1;
    } else if (peek(d, 1)) {
        /* the first coefficient's code "1s": run 0, level 1 */
        int level = (get(d, 2) & 1) ? -1 : 1;

        sum = saturate(3 * level * matrix[scan[0]] * scale / 32);
        block[scan[0]] = (int16_t)sum;
        i = 1;
    }
    for (;;) {
        int code = get_vlc(d, table);
        int run, level, value, position;

        if (code < 0) {
            return 0;
        }
        if (code == DCT_EOB) {
            break;
        }
        if (code == DCT_ESCAPE) {
            run = (int)get(d, 6);
            level = (int)get(d, 12);
            if (level & 0x800) {
                level -= 0x1000;
            }
            if (level == 0 || level == -2048) {
                return 0;
            }
        } else {
            run = code & 0xFF;
            level = code >> 8;
            if (get(d, 1)) {
                level = -level;
            }
        }
        i += run;
        if (i > 63) {
            return 0;
        }
        position = scan[i];
        value = 2 * level;
        if (!intra) {
            value += level > 0 ? 1 : -1;
        }
        value = saturate(value * matrix[position] * scale / 32);
        block[position] = (int16_t)value;
        sum += value;
        i++;
    }
    /* 7.4.4 mismatch control */
    if ((sum & 1) == 0) {
        block[63] ^= 1;
    }
    return 1;
}

static inline uint8_t clamp_pixel(int value) {
    return (uint8_t)(value < 0 ? 0 : value > 255 ? 255 : value);
}

/* ---- Motion compensation (7.6) ------------------------------------------------------------- */
/* One prediction of a size x size block from `from`, half a sample on in x or y as asked; into `to`, or averaged with
   what is there (the second of a bidirectional prediction). Written out for each case, for the compiler to vectorise. */
#define PREDICT_ROWS(value)                                                       \
    for (int j = 0; j < size; j++, a += stride, b += stride, to += stride) {      \
        if (average) {                                                            \
            for (int i = 0; i < size; i++) {                                      \
                to[i] = (uint8_t)((to[i] + (value) + 1) >> 1);                    \
            }                                                                     \
        } else {                                                                  \
            for (int i = 0; i < size; i++) {                                      \
                to[i] = (uint8_t)(value);                                         \
            }                                                                     \
        }                                                                         \
    }

static inline void predict_size(const uint8_t *restrict a, uint8_t *restrict to, int stride, int half_x, int half_y,
                                const int size, int average) {
    const uint8_t *b = a + stride;

    if (half_x && half_y) {
        PREDICT_ROWS((a[i] + a[i + 1] + b[i] + b[i + 1] + 2) >> 2)
    } else if (half_x) {
        PREDICT_ROWS((a[i] + a[i + 1] + 1) >> 1)
    } else if (half_y) {
        PREDICT_ROWS((a[i] + b[i] + 1) >> 1)
    } else {
        PREDICT_ROWS(a[i])
    }
}

static int within(int value, int most) {
    return value < 0 ? 0 : value > most ? most : value;
}

/* The block at (x, y) of a plane from another picture's, moved by a vector in half samples */
static void predict_block(const uint8_t *from, uint8_t *to, int width, int height, int x, int y, int vector_x,
                          int vector_y, int size, int average) {
    int half_x = vector_x & 1;
    int half_y = vector_y & 1;
    /* a vector that points out of the picture is an error in the stream: keep to the picture */
    int from_x = within(x + (vector_x >> 1), width - size - half_x);
    int from_y = within(y + (vector_y >> 1), height - size - half_y);

    from += from_y * width + from_x;
    to += y * width + x;
    if (size == 16) {
        predict_size(from, to, width, half_x, half_y, 16, average);
    } else {
        predict_size(from, to, width, half_x, half_y, 8, average);
    }
}

/* A macroblock's prediction from one reference picture, luma and both chroma blocks. */
static void predict_macroblock(Mpeg2Decoder *d, int reference, int mb_x, int mb_y, const int *vector, int average) {
    const Mpeg2Frame *from = d->frames[reference];
    Mpeg2Frame *to = d->frames[d->current];
    int width = d->mb_width * 16;
    int height = d->mb_height * 16;
    /* 7.6.3.7: the chroma vector is half the luma one, truncated toward zero */
    int chroma_x = vector[0] / 2;
    int chroma_y = vector[1] / 2;

    predict_block(from->y, to->y, width, height, mb_x * 16, mb_y * 16, vector[0], vector[1], 16, average);
    predict_block(from->cb, to->cb, width / 2, height / 2, mb_x * 8, mb_y * 8, chroma_x, chroma_y, 8, average);
    predict_block(from->cr, to->cr, width / 2, height / 2, mb_x * 8, mb_y * 8, chroma_x, chroma_y, 8, average);
}

/* 7.6.3.1: one motion vector component, from its prediction */
static int motion_component(Mpeg2Decoder *d, int f_code, int prediction) {
    int r_size = f_code - 1;
    int f = 1 << r_size;
    int code = get_vlc(d, &motion_table);
    int delta;
    int vector;

    if (code < 0) {
        return prediction;
    }
    delta = code;
    if (code != 0) {
        int negative = (int)get(d, 1);

        if (f != 1) {
            delta = (code - 1) * f + (int)get(d, r_size) + 1;
        }
        if (negative) {
            delta = -delta;
        }
    }
    vector = prediction + delta;
    if (vector < -16 * f) {
        vector += 32 * f;
    } else if (vector > 16 * f - 1) {
        vector -= 32 * f;
    }
    return vector;
}

/* A frame prediction's one vector (s: 0 forward, 1 backward) */
static void motion_vector(Mpeg2Decoder *d, int s) {
    d->pmv[s][0] = motion_component(d, d->f_code[s][0], d->pmv[s][0]);
    d->pmv[s][1] = motion_component(d, d->f_code[s][1], d->pmv[s][1]);
}

static void reset_dc(Mpeg2Decoder *d) {
    d->dc_pred[0] = d->dc_pred[1] = d->dc_pred[2] = 1 << (7 + d->intra_dc_precision);
}

/* Writes a macroblock: its prediction (none when intra) plus the blocks coded; 0 on a bad code. */
static int reconstruct(Mpeg2Decoder *d, int address, int flags, int pattern) {
    Mpeg2Frame *frame = d->frames[d->current];
    int mb_x = address % d->mb_width;
    int mb_y = address / d->mb_width;
    int width = d->mb_width * 16;
    int intra = flags & MB_INTRA;
    int16_t residual[64];

    if (!intra) {
        static const int zero[2] = {0, 0};
        int backward = flags & MB_BACKWARD;
        int forward = !backward || (flags & MB_FORWARD);

        if (forward) {
            /* a P picture's forward reference is the newest one; a B picture without one is damaged */
            int reference = d->type == MPEG2_B && d->forward >= 0 ? d->forward : d->backward;

            predict_macroblock(d, reference, mb_x, mb_y, (flags & MB_FORWARD) ? d->pmv[0] : zero, 0);
        }
        if (backward) {
            predict_macroblock(d, d->backward, mb_x, mb_y, d->pmv[1], forward);
        }
    }
    for (int b = 0; b < 6; b++) {
        uint8_t *to;
        int stride;

        if (!((pattern >> (5 - b)) & 1)) {
            continue;
        }
        if (b < 4) {
            stride = width;
            to = frame->y + (mb_y * 16 + (b >> 1) * 8) * stride + mb_x * 16 + (b & 1) * 8;
        } else {
            stride = width / 2;
            to = (b == 4 ? frame->cb : frame->cr) + mb_y * 8 * stride + mb_x * 8;
        }
        if (!decode_block(d, intra, b < 4 ? 0 : b - 3)) {
            return 0;
        }
        idct(d->block, residual);
        if (intra) {
            for (int j = 0; j < 8; j++) {
                for (int i = 0; i < 8; i++) {
                    to[j * stride + i] = clamp_pixel(residual[j * 8 + i]);
                }
            }
        } else {
            for (int j = 0; j < 8; j++) {
                for (int i = 0; i < 8; i++) {
                    int r = residual[j * 8 + i];

                    r = r < -256 ? -256 : r > 255 ? 255 : r;
                    to[j * stride + i] = clamp_pixel(to[j * stride + i] + r);
                }
            }
        }
    }
    d->done[address] = 1;
    return 1;
}

/* macroblock_address_increment; past the picture's last macroblock on a bad code */
static int address_increment(Mpeg2Decoder *d) {
    int increment = 0;

    while (increment < MPEG2_MAX_MACROBLOCKS) {
        int code = get_vlc(d, &mba_table);

        if (code < 0) {
            break;
        }
        if (code != MBA_ESCAPE) {
            return increment + code;
        }
        increment += 33;
    }
    return MPEG2_MAX_MACROBLOCKS + 1;
}

/* 6.2.4 slice: its macroblocks, to the next start code or a bad code. */
static void decode_slice(Mpeg2Decoder *d, int row) {
    const VlcTable *type_table = d->type == MPEG2_I ? &mb_i_table : d->type == MPEG2_P ? &mb_p_table : &mb_b_table;
    int mb_count = d->mb_width * d->mb_height;
    int address = row * d->mb_width - 1;
    int first = 1;
    int code = (int)get(d, 5);

    d->quantiser_scale = d->q_scale_type ? non_linear_scale[code] : code * 2;
    if (get(d, 1)) { /* intra_slice_flag, intra_slice, reserved_bits, then extra_bit_slice */
        skip(d, 8);
        while (get(d, 1)) {
            skip(d, 8);
        }
    }
    reset_dc(d);
    memset(d->pmv, 0, sizeof(d->pmv));
    d->last_mb_flags = 0;
    do {
        int increment = address_increment(d);
        int flags, pattern;

        if (address + increment >= mb_count) {
            return;
        }
        if (!first && increment > 1) {
            /* 7.6.6 skipped macroblocks */
            reset_dc(d);
            if (d->type == MPEG2_P) {
                memset(d->pmv, 0, sizeof(d->pmv));
            }
            for (int skipped = 1; skipped < increment; skipped++) {
                reconstruct(d, address + skipped,
                            d->type == MPEG2_B ? d->last_mb_flags & (MB_FORWARD | MB_BACKWARD) : MB_FORWARD, 0);
            }
        }
        address += increment;
        first = 0;
        flags = get_vlc(d, type_table);
        if (flags < 0) {
            return;
        }
        if (flags & MB_QUANT) {
            code = (int)get(d, 5);
            d->quantiser_scale = d->q_scale_type ? non_linear_scale[code] : code * 2;
        }
        if ((flags & MB_FORWARD) || ((flags & MB_INTRA) && d->concealment_vectors)) {
            motion_vector(d, 0);
        }
        if (flags & MB_BACKWARD) {
            motion_vector(d, 1);
        }
        if (flags & MB_INTRA) {
            pattern = 63;
            if (d->concealment_vectors) {
                skip(d, 1); /* marker_bit */
            } else {
                memset(d->pmv, 0, sizeof(d->pmv));
            }
        } else {
            reset_dc(d);
            pattern = 0;
            if (flags & MB_PATTERN) {
                pattern = get_vlc(d, &cbp_table);
                if (pattern < 0) {
                    return;
                }
            }
            if (d->type == MPEG2_P && !(flags & MB_FORWARD)) {
                memset(d->pmv, 0, sizeof(d->pmv));
            }
        }
        if (!reconstruct(d, address, flags, pattern)) {
            return;
        }
        d->last_mb_flags = flags;
    } while (peek(d, 23) != 0);
}

static void copy_block(const uint8_t *from, uint8_t *to, int stride, int x, int y, int size) {
    size_t at = (size_t)y * (size_t)stride + (size_t)x;

    for (int j = 0; j < size; j++, at += (size_t)stride) {
        memcpy(to + at, from + at, (size_t)size);
    }
}

/* The macroblocks a damaged stream left out, from the newest reference picture */
static void conceal(Mpeg2Decoder *d) {
    int width = d->mb_width * 16;
    Mpeg2Frame *to = d->frames[d->current];

    for (int i = 0; i < d->mb_width * d->mb_height; i++) {
        int x = i % d->mb_width;
        int y = i / d->mb_width;

        if (d->done[i]) {
            continue;
        }
        d->macroblocks_lost++;
        if (d->backward >= 0) {
            const Mpeg2Frame *from = d->frames[d->backward];

            copy_block(from->y, to->y, width, x * 16, y * 16, 16);
            copy_block(from->cb, to->cb, width / 2, x * 8, y * 8, 8);
            copy_block(from->cr, to->cr, width / 2, x * 8, y * 8, 8);
        }
    }
}

void mpeg2_decode_picture(Mpeg2Decoder *d) {
    /* the picture goes into the buffer neither reference is in */
    for (int i = 0; i < 3; i++) {
        if (i != d->forward && i != d->backward) {
            d->current = i;
            break;
        }
    }
    memset(d->done, 0, sizeof(d->done));
    for (;;) {
        uint32_t code;

        next_start_code(d);
        code = peek(d, 32) & 0xFF;
        if (code < 0x01 || code > 0xAF) {
            break;
        }
        skip(d, 32);
        if ((int)code <= d->mb_height) {
            decode_slice(d, (int)code - 1);
        }
    }
    conceal(d);
    if (d->type != MPEG2_B) {
        d->forward = d->backward;
        d->backward = d->current;
    }
}
