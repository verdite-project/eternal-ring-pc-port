// Surfaces that lie in one plane. Which of them is seen is a matter of rounding, on the PS2 as on a GPU, so it changes
// from pixel to pixel as the camera moves. The first drawn is to be seen, as the game's own GREATER test has it for
// equal depth: each later one is a layer further down, and the renderer moves the layers apart by a hair
// (docs/render/DESIGN.md, "Depth"). Only what lies in one plane and overlaps is given a layer. No GPU here.
#pragma once

#include "render.h"
#include "texmem.h" // Hash128

#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace render {

struct Frame;

constexpr uint8_t MOST_LAYERS = 7;

// A mesh's places and triangles, kept for comparing.
struct Solid {
    uint64_t number = 0; // no two alike
    std::vector<float> places;
    std::vector<uint16_t> bones;
    std::vector<uint32_t> indices;
    uint8_t deepest = 0; // the most layers it has in itself
};

struct Triangle {
    float corner[3][3], normal[3], low[3], high[3];
    uint32_t number;
};

// Triangles in boxes in boxes, so that only those near each other are compared.
struct Tree {
    struct Node {
        float low[3], high[3];
        uint32_t first, count; // its triangles
        uint32_t next;         // its two halves: this and the one after; 0: not halved
    };
    std::vector<Triangle> triangles;
    std::vector<Node> nodes;

    explicit Tree(std::vector<Triangle> &&all);
};

std::shared_ptr<Solid> make_solid(const RenderVertex *v, uint32_t vertices, const uint32_t *i, uint32_t indices);

// Whether two triangles overlap in one plane, by more than their edges.
bool in_one_plane(const Triangle &a, const Triangle &b);

// The layer of each of a mesh's triangles over the ones before it. Those that hang on several bones are left out.
std::vector<uint8_t> layers_within(const Solid &s);

// Which of the models of a frame that stand still lie in one plane with an earlier one.
class Layers {
  public:
    void give(Frame &frame); // sets each instance's `layer`
    uint32_t compared = 0;   // pairs of models looked at so far

  private:
    struct Placed {
        Tree tree;
        uint64_t used;
    };
    struct Pair {
        bool touch;
        uint64_t used;
    };
    const Placed &place(const Hash128 &key, const Frame &frame, uint32_t instance);

    uint64_t frame_ = 0;
    int64_t work_ = 0; // what is left of this frame's share
    bool settled_ = false;
    std::vector<Hash128> last_;
    std::vector<uint8_t> given_;
    std::unordered_map<Hash128, uint64_t, HashOfHash> seen_;
    std::unordered_map<Hash128, Placed, HashOfHash> placed_;
    std::unordered_map<Hash128, Pair, HashOfHash> pairs_;
};

} // namespace render
