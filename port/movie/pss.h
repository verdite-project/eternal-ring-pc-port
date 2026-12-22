/* Sony's PSS movie files: an MPEG-2 program stream whose packs are split into PES packets,
   video in stream 0xE0 and the sound in private stream 1 (0xBD) behind a 4-byte sub-stream id. Pure: no I/O. From
   Citadel (port/include/port/pss.h), MIT. */
#ifndef PORT_MOVIE_PSS_H
#define PORT_MOVIE_PSS_H

#include <stddef.h>
#include <stdint.h>

#define PSS_VIDEO_STREAM 0xE0
#define PSS_PRIVATE_STREAM 0xBD
#define PSS_AUDIO_SUB_ID 0xFFA00000u /* the private stream's sound: an ADS stream */

typedef struct {
    uint8_t stream_id;
    uint32_t sub_id; /* the private stream's first 4 payload bytes, big-endian; 0 for the others */
    const uint8_t *payload; /* after the sub-stream id, for a private stream */
    size_t size;
} PssPacket;

typedef enum {
    PSS_PACKET,    /* *out is the next packet */
    PSS_NEED_MORE, /* the bytes from *at hold no whole packet yet: add more and call again */
    PSS_END,       /* the program end code */
    PSS_BAD        /* not a program stream at *at */
} PssResult;

/* Reads the next PES packet from bytes[*at..size) and moves *at past it. Pack and system headers, padding and packets of
   other streams are skipped, whatever the result: at PSS_NEED_MORE and PSS_BAD *at is where the next packet should
   begin, so what has to be kept is never more than a packet (64 KB and 6 bytes). */
PssResult pss_next_packet(const uint8_t *bytes, size_t size, size_t *at, PssPacket *out);

/* After PSS_BAD: moves *at on to the first pack header from there; 0 when there is none in the bytes (*at is then where to look on
   once there are more). */
int pss_find_pack(const uint8_t *bytes, size_t size, size_t *at);

#endif
