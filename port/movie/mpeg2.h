/* An MPEG-2 video decoder for the movies (port/movie/movie_stream.c). From Citadel (port/movie/mpeg2.h), which has it
   from Holyland (port/sdk/mpeg2.h), both MIT; here it reads bytes in any amount, survives damaged streams and is faster.

   It decodes what the PS2's IPU and libmpeg decode together, for the streams the game's PSS files carry: MPEG-2 Main
   Profile, 4:2:0, progressive sequences, frame pictures with frame prediction and frame DCT, I, P and B pictures.

   A stream may be damaged or end anywhere. A picture that says it is of another kind is left out; macroblocks that
   cannot be read are taken from the picture before; after the last byte the decoder reads sequence end codes. Every loop
   uses up stream, so each call ends.

   Integer arithmetic only: a picture is the same on every compiler and host. */
#ifndef PORT_MOVIE_MPEG2_H
#define PORT_MOVIE_MPEG2_H

#include <stddef.h>
#include <stdint.h>

#define MPEG2_MAX_WIDTH 720
#define MPEG2_MAX_HEIGHT 576
#define MPEG2_MAX_MACROBLOCKS (MPEG2_MAX_WIDTH / 16 * MPEG2_MAX_HEIGHT / 16)

typedef enum { MPEG2_I = 1, MPEG2_P = 2, MPEG2_B = 3 } Mpeg2PictureType;

/* One decoded picture: 4:2:0 planes, each row mb_width * 16 (luma) or mb_width * 8 (chroma) bytes. */
typedef struct {
    uint8_t y[MPEG2_MAX_WIDTH * MPEG2_MAX_HEIGHT];
    uint8_t cb[MPEG2_MAX_WIDTH * MPEG2_MAX_HEIGHT / 4];
    uint8_t cr[MPEG2_MAX_WIDTH * MPEG2_MAX_HEIGHT / 4];
} Mpeg2Frame;

/* Gives up to `size` of the stream's next bytes; 0 at its end. */
typedef size_t (*Mpeg2Read)(void *ctx, uint8_t *bytes, size_t size);

typedef struct {
    Mpeg2Read read;
    void *read_ctx;
    /* the bit reader: `bits` valid bits at the top of `cache`, then what is left of `input` */
    uint64_t cache;
    int bits;
    int ended; /* the stream's last byte has been read: what follows is end codes */
    size_t input_at, input_end;
    uint8_t input[4096];

    /* the sequence */
    int have_sequence;
    int width, height, mb_width, mb_height;
    int rate_num, rate_den;                          /* pictures a second */
    uint8_t intra_matrix[64], non_intra_matrix[64]; /* in raster order */

    /* the picture */
    int type;
    int f_code[2][2];
    int intra_dc_precision, concealment_vectors;
    int q_scale_type, intra_vlc_format, alternate_scan;
    int picture_ok; /* of a kind this decoder reads */

    /* the slice and macroblock */
    int quantiser_scale;
    int dc_pred[3];
    int pmv[2][2]; /* [forward/backward][x/y]: frame prediction has one vector a direction */
    int last_mb_flags;
    int16_t block[64];

    /* the three picture buffers: the forward and backward references and the picture decoded now */
    Mpeg2Frame *frames[3];
    int forward, backward, current;
    uint8_t done[MPEG2_MAX_MACROBLOCKS]; /* the macroblocks of this picture read so far */

    /* what was wrong with the stream, for the log */
    unsigned pictures_left_out;
    unsigned macroblocks_lost;
} Mpeg2Decoder;

/* Allocates the buffers; 0 when there is no memory for them (mpeg2_free then frees what there is). */
int mpeg2_init(Mpeg2Decoder *d, Mpeg2Read read, void *ctx);
void mpeg2_free(Mpeg2Decoder *d);
/* Reads the headers up to the next picture's slices. Returns the picture's type, or 0 at the stream's end. */
int mpeg2_next_picture(Mpeg2Decoder *d);
/* Decodes the picture whose header mpeg2_next_picture read, into d->frames[d->current]. For an I or P picture, the
   backward reference before the call is the picture to show next. */
void mpeg2_decode_picture(Mpeg2Decoder *d);

#endif
