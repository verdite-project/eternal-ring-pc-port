// The PS2's texture memory, kept only to decode textures from: 4 MB in the GS's own layout, since the game sends its
// 8-bit textures inside 32-bit uploads. Nothing is ever drawn into it. The layout's arithmetic is from Citadel's
// port/gs/native/gs_swizzle.c (MIT), which has it from the GS User's Manual.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace render {

struct Hash128 {
    uint64_t a = 0, b = 0;
    bool operator==(const Hash128 &o) const { return a == o.a && b == o.b; }
};
struct HashOfHash {
    size_t operator()(const Hash128 &h) const { return size_t(h.a); }
};
Hash128 hash_bytes(const void *data, size_t size, Hash128 seed = {});

class TextureMemory {
public:
    enum Format { CT32 = 0x00, CT24 = 0x01, CT16 = 0x02, CT16S = 0x0A, T8 = 0x13, T4 = 0x14 };
    static constexpr uint32_t BLOCKS = 0x4000, BLOCK_BYTES = 256;

    // A TEX0 register's fields.
    struct Tex0 {
        uint32_t block, width_64, format, width, height, clut_block, clut_format, clut_entry;
        bool own_alpha; // TCC; else the texture leaves the vertex's alpha as it is
        explicit Tex0(uint64_t bits);
        bool indexed() const { return format == T8 || format == T4; }
    };

    TextureMemory();
    static bool known(int format);
    void upload(uint32_t block, uint32_t width_64, int format, int x, int y, int w, int h, const void *data);
    void copy(uint32_t src_block, uint32_t src_width_64, int sx, int sy, uint32_t dst_block, uint32_t dst_width_64,
              int dx, int dy, int format, int w, int h);
    void download(uint32_t block, uint32_t width_64, int format, int x, int y, int w, int h, void *data) const;
    void clear();
    // A save state's (docs/SAVE_STATES.md): the memory and what of it was ever loaded, through `bytes`, which reads them
    // or, when loading, writes them.
    void state(void (*bytes)(void *user, void *data, size_t size), void *user);
    // Whether something was ever uploaded or copied to all of a texture's and its palette's place.
    bool loaded(const Tex0 &t) const;
    // What a texture's bytes are now: the same for the same content in the same shape.
    Hash128 identity(const Tex0 &t);
    // RGBA, alpha as the GS has it.
    std::vector<uint32_t> decode(const Tex0 &t) const;

private:
    uint32_t read(int format, uint32_t block, uint32_t width_64, uint32_t x, uint32_t y) const;
    void write(int format, uint32_t block, uint32_t width_64, uint32_t x, uint32_t y, uint32_t value);
    const Hash128 &block_hash(uint32_t block);
    void hash_area(Hash128 &h, int format, uint32_t block, uint32_t width_64, uint32_t w, uint32_t hgt);

    std::vector<uint8_t> mem_;
    std::vector<Hash128> hashes_;
    std::vector<uint8_t> stale_, loaded_;
};

} // namespace render
