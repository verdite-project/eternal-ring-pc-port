#include "texmem.h"

#include <algorithm>
#include <cstring>

namespace render {

namespace {

uint64_t mix(uint64_t x) {
    x ^= x >> 32;
    x *= 0xD6E8FEB86659FD93ull;
    x ^= x >> 32;
    x *= 0xD6E8FEB86659FD93ull;
    return x ^ (x >> 32);
}

uint32_t bit(uint32_t v, int n) { return (v >> n) & 1u; }

// Each format's page and block sizes in pixels, and how many of its units (words, halfwords, bytes, nibbles) a block
// holds.
struct Layout {
    uint32_t page_w, page_h, block_w, block_h, units;
};

const Layout &layout_of(int format) {
    static const Layout l32{64, 32, 8, 8, 64}, l16{64, 64, 16, 8, 128}, l8{128, 64, 16, 16, 256},
        l4{128, 128, 32, 16, 512};
    switch (format) {
    case TextureMemory::CT16:
    case TextureMemory::CT16S:
        return l16;
    case TextureMemory::T8:
        return l8;
    case TextureMemory::T4:
        return l4;
    default:
        return l32;
    }
}

uint32_t block_in_page(int format, uint32_t bx, uint32_t by) {
    switch (format) {
    case TextureMemory::CT16:
    case TextureMemory::T4:
        return bit(by, 0) | bit(bx, 0) << 1 | bit(by, 1) << 2 | bit(bx, 1) << 3 | bit(by, 2) << 4;
    case TextureMemory::CT16S:
        return bit(by, 0) | bit(bx, 0) << 1 | bit(by, 2) << 2 | bit(by, 1) << 3 | bit(bx, 1) << 4;
    default:
        return bit(bx, 0) | bit(by, 0) << 1 | bit(bx, 1) << 2 | bit(by, 1) << 3 | bit(bx, 2) << 4;
    }
}

uint32_t unit_in_block(int format, uint32_t x, uint32_t y) {
    switch (format) {
    case TextureMemory::CT16:
    case TextureMemory::CT16S:
        return (y >> 1) * 32 + (bit(x, 3) | bit(x, 0) << 1 | bit(y, 0) << 2 | bit(x, 1) << 3 | bit(x, 2) << 4);
    case TextureMemory::T8: {
        uint32_t column = y >> 2;
        return column * 64 + (bit(y, 1) | bit(x, 3) << 1 | bit(x, 0) << 2 | bit(y, 0) << 3 | bit(x, 1) << 4 |
                              (bit(x, 2) ^ bit(y, 1) ^ (column & 1)) << 5);
    }
    case TextureMemory::T4: {
        uint32_t column = y >> 2;
        return column * 128 + (bit(y, 1) | bit(x, 3) << 1 | bit(x, 4) << 2 | bit(x, 0) << 3 | bit(y, 0) << 4 |
                               bit(x, 1) << 5 | (bit(x, 2) ^ bit(y, 1) ^ (column & 1)) << 6);
    }
    default:
        return (y >> 1) * 16 + (bit(x, 0) | bit(y, 0) << 1 | bit(x, 1) << 2 | bit(x, 2) << 3);
    }
}

// The units of a block, by y * block_w + x.
const uint16_t *unit_table(int format) {
    struct Tables {
        uint16_t t[5][512];
        Tables() {
            const int formats[5] = {TextureMemory::CT32, TextureMemory::CT16, TextureMemory::CT16S, TextureMemory::T8,
                                    TextureMemory::T4};
            for (int f = 0; f < 5; f++) {
                const Layout &l = layout_of(formats[f]);
                for (uint32_t y = 0; y < l.block_h; y++)
                    for (uint32_t x = 0; x < l.block_w; x++)
                        t[f][y * l.block_w + x] = uint16_t(unit_in_block(formats[f], x, y));
            }
        }
    };
    static const Tables tables;
    switch (format) {
    case TextureMemory::CT16:
        return tables.t[1];
    case TextureMemory::CT16S:
        return tables.t[2];
    case TextureMemory::T8:
        return tables.t[3];
    case TextureMemory::T4:
        return tables.t[4];
    default:
        return tables.t[0];
    }
}

// The block of memory that holds a format's block column and row, in a buffer at `block`.
uint32_t block_at(int format, uint32_t block, uint32_t width_64, uint32_t bx, uint32_t by) {
    const Layout &l = layout_of(format);
    uint32_t across = l.page_w / l.block_w, down = l.page_h / l.block_h;
    uint32_t pages_across = std::max(1u, l.page_w == 128 ? width_64 >> 1 : width_64);
    uint32_t page = (by / down) * pages_across + bx / across;
    return (block + page * 32 + block_in_page(format, bx % across, by % down)) & (TextureMemory::BLOCKS - 1);
}

uint32_t rgba_of_16(uint32_t c) {
    // (TEXA as the game leaves it: 0x80 where the top bit is set)
    return (c & 31) << 3 | ((c >> 5) & 31) << 11 | ((c >> 10) & 31) << 19 | ((c >> 15) ? 0x80000000u : 0u);
}

} // namespace

Hash128 hash_bytes(const void *data, size_t size, Hash128 seed) {
    const uint8_t *p = static_cast<const uint8_t *>(data);
    uint64_t a = seed.a ^ 0x9E3779B97F4A7C15ull ^ size, b = seed.b ^ 0xC2B2AE3D27D4EB4Full;
    while (size) {
        uint64_t w = 0;
        size_t n = std::min<size_t>(size, 8);
        memcpy(&w, p, n);
        a = (a ^ w) * 0x9FB21C651E98DF25ull;
        a ^= a >> 29;
        b = (b + w) * 0xA24BAED4963EE407ull;
        b ^= b >> 31;
        p += n;
        size -= n;
    }
    return {mix(a), mix(b)};
}

TextureMemory::TextureMemory() : mem_(BLOCKS * BLOCK_BYTES), hashes_(BLOCKS), stale_(BLOCKS, 1), loaded_(BLOCKS) {}

void TextureMemory::clear() { *this = TextureMemory(); }

void TextureMemory::state(void (*bytes)(void *, void *, size_t), void *user) {
    bytes(user, mem_.data(), mem_.size());
    bytes(user, loaded_.data(), loaded_.size());
    std::fill(stale_.begin(), stale_.end(), uint8_t(1));
}

bool TextureMemory::known(int f) { return f == CT32 || f == CT24 || f == CT16 || f == CT16S || f == T8 || f == T4; }

TextureMemory::Tex0::Tex0(uint64_t v)
    : block(v & 0x3FFF), width_64((v >> 14) & 63), format((v >> 20) & 63),
      width(1u << std::min<uint64_t>((v >> 26) & 15, 10)), height(1u << std::min<uint64_t>((v >> 30) & 15, 10)),
      clut_block((v >> 37) & 0x3FFF), clut_format((v >> 51) & 15), clut_entry((v >> 56) & 31),
      own_alpha((v >> 34) & 1) {}

uint32_t TextureMemory::read(int format, uint32_t block, uint32_t width_64, uint32_t x, uint32_t y) const {
    const Layout &l = layout_of(format);
    const uint8_t *p = &mem_[block_at(format, block, width_64, x / l.block_w, y / l.block_h) * BLOCK_BYTES];
    uint32_t unit = unit_table(format)[(y % l.block_h) * l.block_w + x % l.block_w];
    switch (l.units) {
    case 64: {
        uint32_t v;
        memcpy(&v, p + unit * 4, 4);
        return v;
    }
    case 128: {
        uint16_t v;
        memcpy(&v, p + unit * 2, 2);
        return v;
    }
    case 256:
        return p[unit];
    default:
        return (p[unit >> 1] >> ((unit & 1) * 4)) & 15;
    }
}

void TextureMemory::write(int format, uint32_t block, uint32_t width_64, uint32_t x, uint32_t y, uint32_t value) {
    const Layout &l = layout_of(format);
    uint32_t b = block_at(format, block, width_64, x / l.block_w, y / l.block_h);
    uint8_t *p = &mem_[b * BLOCK_BYTES];
    uint32_t unit = unit_table(format)[(y % l.block_h) * l.block_w + x % l.block_w];
    stale_[b] = loaded_[b] = 1;
    switch (l.units) {
    case 64:
        memcpy(p + unit * 4, &value, format == CT24 ? 3 : 4);
        break;
    case 128: {
        uint16_t v = uint16_t(value);
        memcpy(p + unit * 2, &v, 2);
        break;
    }
    case 256:
        p[unit] = uint8_t(value);
        break;
    default: {
        int shift = (unit & 1) * 4;
        p[unit >> 1] = uint8_t((p[unit >> 1] & ~(15 << shift)) | (value & 15) << shift);
    }
    }
}

void TextureMemory::upload(uint32_t block, uint32_t width_64, int format, int x0, int y0, int w, int h,
                           const void *data) {
    const uint8_t *src = static_cast<const uint8_t *>(data);
    size_t i = 0;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++, i++) {
            uint32_t v = 0;
            switch (format) {
            case CT32:
                memcpy(&v, src + i * 4, 4);
                break;
            case CT24:
                memcpy(&v, src + i * 3, 3);
                break;
            case CT16:
            case CT16S:
                memcpy(&v, src + i * 2, 2);
                break;
            case T8:
                v = src[i];
                break;
            case T4:
                v = (src[i >> 1] >> ((i & 1) * 4)) & 15;
                break;
            }
            write(format, block, width_64, uint32_t(x0 + x), uint32_t(y0 + y), v);
        }
    }
}

void TextureMemory::download(uint32_t block, uint32_t width_64, int format, int x0, int y0, int w, int h,
                             void *data) const {
    uint8_t *to = static_cast<uint8_t *>(data);
    size_t i = 0;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++, i++) {
            uint32_t v = read(format, block, width_64, uint32_t(x0 + x), uint32_t(y0 + y));
            switch (format) {
            case CT32:
                memcpy(to + i * 4, &v, 4);
                break;
            case CT24:
                memcpy(to + i * 3, &v, 3);
                break;
            case CT16:
            case CT16S:
                memcpy(to + i * 2, &v, 2);
                break;
            case T8:
                to[i] = uint8_t(v);
                break;
            case T4:
                to[i >> 1] = uint8_t(i & 1 ? (to[i >> 1] & 15) | v << 4 : v);
                break;
            }
        }
    }
}

void TextureMemory::copy(uint32_t src_block, uint32_t src_width_64, int sx, int sy, uint32_t dst_block,
                         uint32_t dst_width_64, int dx, int dy, int format, int w, int h) {
    // (read whole first: the game's scrolls copy within one texture)
    std::vector<uint32_t> held(size_t(w) * size_t(h));
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            held[size_t(y) * w + x] = read(format, src_block, src_width_64, uint32_t(sx + x), uint32_t(sy + y));
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            write(format, dst_block, dst_width_64, uint32_t(dx + x), uint32_t(dy + y), held[size_t(y) * w + x]);
}

const Hash128 &TextureMemory::block_hash(uint32_t block) {
    if (stale_[block]) {
        hashes_[block] = hash_bytes(&mem_[block * BLOCK_BYTES], BLOCK_BYTES);
        stale_[block] = 0;
    }
    return hashes_[block];
}

void TextureMemory::hash_area(Hash128 &h, int format, uint32_t block, uint32_t width_64, uint32_t w, uint32_t hgt) {
    const Layout &l = layout_of(format);
    for (uint32_t by = 0; by * l.block_h < hgt; by++)
        for (uint32_t bx = 0; bx * l.block_w < w; bx++) {
            const Hash128 &b = block_hash(block_at(format, block, width_64, bx, by));
            h.a = (h.a ^ b.a) * 0x9FB21C651E98DF25ull;
            h.a ^= h.a >> 29;
            h.b = (h.b + b.b) * 0xA24BAED4963EE407ull;
            h.b ^= h.b >> 31;
        }
}

bool TextureMemory::loaded(const Tex0 &t) const {
    auto area = [&](int format, uint32_t block, uint32_t width_64, uint32_t w, uint32_t h) {
        const Layout &l = layout_of(format);
        for (uint32_t y = 0; y * l.block_h < h; y++)
            for (uint32_t x = 0; x * l.block_w < w; x++)
                if (!loaded_[block_at(format, block, width_64, x, y)])
                    return false;
        return true;
    };
    return area(int(t.format), t.block, t.width_64, t.width, t.height) &&
           (!t.indexed() || (t.format == T8 ? area(int(t.clut_format), t.clut_block, 1, 16, 16)
                                             : area(int(t.clut_format), t.clut_block, 1, 8, 2)));
}

Hash128 TextureMemory::identity(const Tex0 &t) {
    // The place in memory is left out: the same picture at another address is the same texture.
    uint32_t shape[7] = {t.format,   t.width, t.height, t.indexed() ? t.clut_format : 0, t.indexed() ? t.clut_entry : 0,
                         t.indexed(), t.own_alpha};
    Hash128 h = hash_bytes(shape, sizeof shape);
    hash_area(h, int(t.format), t.block, t.width_64, t.width, t.height);
    if (t.indexed())
        hash_area(h, int(t.clut_format), t.clut_block, 1, 16, 16);
    return h;
}

std::vector<uint32_t> TextureMemory::decode(const Tex0 &t) const {
    std::vector<uint32_t> out(size_t(t.width) * t.height);
    uint32_t palette[256] = {};
    if (t.indexed()) {
        // CSM1: rows of 8 whose second and third are swapped in each four; a 4-bit palette is 8 x 2 of the same
        uint32_t count = t.format == T8 ? 256 : 16;
        for (uint32_t i = 0; i < count; i++) {
            uint32_t e = (i + t.clut_entry * 16) & 255;
            uint32_t at = (e & 0xE7) | (e & 0x08) << 1 | (e & 0x10) >> 1;
            uint32_t c = read(int(t.clut_format), t.clut_block, 1, at & 15, at >> 4);
            palette[i] = t.clut_format == CT16 || t.clut_format == CT16S ? rgba_of_16(c) : c;
        }
    }
    for (uint32_t y = 0; y < t.height; y++)
        for (uint32_t x = 0; x < t.width; x++) {
            uint32_t v = read(int(t.format), t.block, t.width_64, x, y);
            if (t.indexed())
                v = palette[v];
            else if (t.format == CT24)
                v = (v & 0xFFFFFF) | 0x80000000u;
            else if (t.format == CT16 || t.format == CT16S)
                v = rgba_of_16(v);
            out[size_t(y) * t.width + x] = t.own_alpha ? v : (v & 0xFFFFFF) | 0x80000000u;
        }
    return out;
}

} // namespace render
