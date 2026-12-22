/* SHA-1 (FIPS 180-4) */
#include "sha1.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint32_t rotate(uint32_t x, int by) {
    return x << by | x >> (32 - by);
}

static void add_block(uint32_t h[5], const unsigned char *block) {
    uint32_t w[80];
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    int i;

    for (i = 0; i < 16; i++) {
        w[i] = (uint32_t)block[i * 4] << 24 | (uint32_t)block[i * 4 + 1] << 16 | (uint32_t)block[i * 4 + 2] << 8 |
               block[i * 4 + 3];
    }
    for (; i < 80; i++) {
        w[i] = rotate(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    }
    for (i = 0; i < 80; i++) {
        uint32_t f, k, next;

        if (i < 20) {
            f = (b & c) | (~b & d);
            k = 0x5A827999;
        } else if (i < 40) {
            f = b ^ c ^ d;
            k = 0x6ED9EBA1;
        } else if (i < 60) {
            f = (b & c) | (b & d) | (c & d);
            k = 0x8F1BBCDC;
        } else {
            f = b ^ c ^ d;
            k = 0xCA62C1D6;
        }
        next = rotate(a, 5) + f + e + k + w[i];
        e = d;
        d = c;
        c = rotate(b, 30);
        b = a;
        a = next;
    }
    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
    h[4] += e;
}

void port_sha1_text(const void *bytes, size_t size, char text[41]) {
    const unsigned char *at = bytes;
    uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    unsigned char last[128] = {0};
    size_t left = size % 64;
    size_t last_size = left < 56 ? 64 : 128;
    uint64_t bits = (uint64_t)size * 8;
    size_t i;

    for (i = 0; i + 64 <= size; i += 64) {
        add_block(h, at + i);
    }
    if (left > 0) {
        memcpy(last, at + i, left);
    }
    last[left] = 0x80;
    for (i = 0; i < 8; i++) {
        last[last_size - 1 - i] = (unsigned char)(bits >> (8 * i));
    }
    add_block(h, last);
    if (last_size == 128) {
        add_block(h, last + 64);
    }
    for (i = 0; i < 5; i++) {
        snprintf(text + i * 8, 9, "%08x", (unsigned)h[i]);
    }
}
