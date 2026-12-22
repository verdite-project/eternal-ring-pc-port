/* A movie file as its pictures and its sound (movie_stream.h). */
#include "movie_stream.h"

#include <stdlib.h>
#include <string.h>

#include "pss.h"

#define READ_SECTORS 32u
/* a read, and the largest PES packet's part carried over from the one before (its length field is 16 bits) */
#define INPUT_BYTES (READ_SECTORS * MOVIE_SECTOR_BYTES + 0x10000u + 16u)
/* Pictures are not read ahead of the sound further than this (3 s of the game's movies): a file whose sound has ended */
#define VIDEO_AHEAD_MOST 0x200000u
/* Sound nobody takes (a movie played for its pictures) is dropped beyond this: 20 s */
#define SOUND_AHEAD_MOST 0x400000u

/* The sound's header: "SShd", its size, the kind (1: PCM16), the rate, the channels, the interleave, the loop's two
   ends, then "SSbd" and the data's size */
#define SOUND_HEADER_BYTES 0x28u

/* Bytes waiting, first in first out; grows as needed */
typedef struct {
    uint8_t *bytes;
    size_t capacity, at, count;
} Queue;

struct MovieStream {
    MovieSource source;
    uint32_t next_sector;
    size_t bytes_left;
    uint8_t input[INPUT_BYTES];
    size_t input_at, input_end;
    int input_done;

    Queue video, sound;
    uint8_t sound_header[SOUND_HEADER_BYTES];
    size_t sound_header_bytes;
    int sound_ok;

    Mpeg2Decoder decoder;
    int first_type; /* the picture whose header the opening read; 0: none waiting */
    int last_given; /* the last reference picture has been given: the movie is over */
    MovieDamage damage;
};

/* ---- Queues ------------------------------------------------------------------------------------ */
static int queue_put(Queue *q, const uint8_t *bytes, size_t size) {
    if (q->at + q->count + size > q->capacity) {
        if (q->at != 0 && q->count != 0) {
            memmove(q->bytes, q->bytes + q->at, q->count);
        }
        q->at = 0;
        if (q->count + size > q->capacity) {
            size_t capacity = q->capacity != 0 ? q->capacity : 0x40000u;
            uint8_t *grown;

            while (capacity < q->count + size) {
                capacity *= 2;
            }
            grown = realloc(q->bytes, capacity);
            if (grown == NULL) {
                return 0;
            }
            q->bytes = grown;
            q->capacity = capacity;
        }
    }
    memcpy(q->bytes + q->at + q->count, bytes, size);
    q->count += size;
    return 1;
}

static size_t queue_take(Queue *q, uint8_t *bytes, size_t size) {
    if (size > q->count) {
        size = q->count;
    }
    if (size != 0) {
        memcpy(bytes, q->bytes + q->at, size);
        q->at += size;
        q->count -= size;
    }
    return size;
}

/* ---- The file and its streams ---------------------------------------------------------------------- */
static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* 16-bit PCM, 48 kHz, stereo, interleaved as the SPU2's sound input takes it */
static int sound_is_known(const uint8_t *h) {
    return memcmp(h, "SShd", 4) == 0 && memcmp(h + 0x20, "SSbd", 4) == 0 && le32(h + 8) == 1 && le32(h + 12) == 48000 &&
           le32(h + 16) == 2 && le32(h + 20) == MOVIE_SOUND_BLOCK / 2;
}

static void take_sound(MovieStream *s, const uint8_t *bytes, size_t size) {
    if (s->sound_header_bytes < SOUND_HEADER_BYTES) {
        size_t n = SOUND_HEADER_BYTES - s->sound_header_bytes;

        n = n < size ? n : size;
        memcpy(s->sound_header + s->sound_header_bytes, bytes, n);
        s->sound_header_bytes += n;
        bytes += n;
        size -= n;
        if (s->sound_header_bytes < SOUND_HEADER_BYTES) {
            return;
        }
        s->sound_ok = sound_is_known(s->sound_header);
    }
    if (s->sound_ok && s->sound.count < SOUND_AHEAD_MOST && !queue_put(&s->sound, bytes, size)) {
        s->sound_ok = 0;
    }
}

static int read_more(MovieStream *s) {
    uint32_t sectors = (uint32_t)((s->bytes_left + MOVIE_SECTOR_BYTES - 1) / MOVIE_SECTOR_BYTES);
    size_t left = s->input_end - s->input_at;
    size_t got;

    if (sectors > READ_SECTORS) {
        sectors = READ_SECTORS;
    }
    if (sectors == 0) {
        return 0;
    }
    memmove(s->input, s->input + s->input_at, left);
    s->input_at = 0;
    s->input_end = left;
    if (!s->source.read(s->source.ctx, s->next_sector, sectors, s->input + left)) {
        s->damage.read_errors++;
        return 0;
    }
    got = (size_t)sectors * MOVIE_SECTOR_BYTES;
    got = got < s->bytes_left ? got : s->bytes_left;
    s->next_sector += sectors;
    s->bytes_left -= got;
    s->input_end += got;
    return 1;
}

/* Puts the file's next packet into its queue; 0 at the file's end. */
static int next_packet(MovieStream *s) {
    while (!s->input_done) {
        PssPacket packet;

        switch (pss_next_packet(s->input, s->input_end, &s->input_at, &packet)) {
        case PSS_PACKET:
            if (packet.stream_id == PSS_VIDEO_STREAM) {
                if (!queue_put(&s->video, packet.payload, packet.size)) {
                    s->input_done = 1;
                }
            } else if (packet.sub_id == PSS_AUDIO_SUB_ID) {
                take_sound(s, packet.payload, packet.size);
            }
            return 1;
        case PSS_NEED_MORE:
            if (!read_more(s)) {
                s->input_done = 1;
                s->damage.cut_short = 1;
            }
            break;
        case PSS_END:
            if (s->bytes_left == 0 && s->input_end - s->input_at <= MOVIE_SECTOR_BYTES) {
                s->input_done = 1;
                break;
            }
            /* an end code in the middle of the file is damage as well */
            /* fallthrough */
        case PSS_BAD:
            /* on with the next pack */
            s->damage.bad_places++;
            if (s->input_at < s->input_end) { /* (not after an end code that was the last thing read) */
                s->input_at++; /* (it may be a pack's own header that is bad) */
            }
            while (!pss_find_pack(s->input, s->input_end, &s->input_at)) {
                if (!read_more(s)) {
                    s->input_done = 1;
                    s->damage.cut_short = 1;
                    break;
                }
            }
            break;
        }
    }
    return 0;
}

/* The decoder's input (Mpeg2Read) */
static size_t read_video(void *ctx, uint8_t *bytes, size_t size) {
    MovieStream *s = ctx;

    while (s->video.count == 0 && next_packet(s)) {
    }
    return queue_take(&s->video, bytes, size);
}

size_t movie_stream_sound(MovieStream *s, uint8_t *blocks, size_t size) {
    size_t n;

    size -= size % MOVIE_SOUND_BLOCK;
    while (s->sound.count < size && s->video.count < VIDEO_AHEAD_MOST && next_packet(s)) {
    }
    if (!s->sound_ok) {
        return 0;
    }
    n = s->sound.count < size ? s->sound.count - s->sound.count % MOVIE_SOUND_BLOCK : size;
    return queue_take(&s->sound, blocks, n);
}

/* ---- Pictures ---------------------------------------------------------------------------------------- */
MovieStream *movie_stream_open(const MovieSource *source) {
    MovieStream *s = calloc(1, sizeof(*s));

    if (s == NULL) {
        return NULL;
    }
    s->source = *source;
    s->bytes_left = source->bytes;
    if (mpeg2_init(&s->decoder, read_video, s)) {
        s->first_type = mpeg2_next_picture(&s->decoder);
        if (s->first_type != 0) {
            /* (the sound's header, which comes with the first packets) */
            while (s->sound_header_bytes < SOUND_HEADER_BYTES && s->video.count < VIDEO_AHEAD_MOST && next_packet(s)) {
            }
            return s;
        }
    }
    movie_stream_close(s);
    return NULL;
}

void movie_stream_close(MovieStream *s) {
    if (s != NULL) {
        mpeg2_free(&s->decoder);
        free(s->video.bytes);
        free(s->sound.bytes);
        free(s);
    }
}

void movie_stream_info(const MovieStream *s, MovieInfo *info) {
    info->width = s->decoder.width;
    info->height = s->decoder.height;
    info->stride = s->decoder.mb_width * 16;
    info->rate_num = s->decoder.rate_num;
    info->rate_den = s->decoder.rate_den;
    info->has_sound = s->sound_ok;
}

void movie_stream_damage(const MovieStream *s, MovieDamage *damage) {
    *damage = s->damage;
    damage->pictures_left_out = s->decoder.pictures_left_out;
    damage->macroblocks_lost = s->decoder.macroblocks_lost;
}

/* A B picture is shown at once, an I or P picture when the next of them is read (13818-2 6.1.1.11): it may be what the B
   pictures between are made from. */
const Mpeg2Frame *movie_stream_next(MovieStream *s) {
    Mpeg2Decoder *d = &s->decoder;

    while (!s->last_given) {
        int type = s->first_type != 0 ? s->first_type : mpeg2_next_picture(d);
        int show = d->backward;

        s->first_type = 0;
        if (type == 0) {
            s->last_given = 1;
        } else {
            mpeg2_decode_picture(d);
            if (type == MPEG2_B) {
                show = d->current;
            }
        }
        if (show >= 0) {
            s->damage.pictures++;
            return d->frames[show];
        }
    }
    return NULL;
}
