// One frame as the game described it. Written while it is built, read-only after render_frame_end, and drawn from any
// number of times (docs/render/DESIGN.md).
#pragma once

#include "render.h"

#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace render {

struct Matrix {
    float m[4][4]; // four columns
};

struct Mesh;  // renderer.cpp: vertices and triangles on the GPU
struct Solid; // layers.h: the same on the CPU

struct SceneCamera {
    RenderCamera camera;
    uint64_t id;
};

struct SceneLights {
    Matrix direction, colour;
};

struct SceneInstance {
    RenderInstance in; // its pointers are not used: what they pointed to is below
    std::shared_ptr<const Mesh> mesh;
    std::vector<RenderTexture> textures; // each part's as it was when drawn
    std::vector<float> scrolls;          // each part's texture moved so far since the frame before (s, t); empty: none
    uint32_t first_bone, lights;
    uint8_t fog_colour[3];
    std::shared_ptr<const Solid> solid;
    uint8_t layer = 0; // over how many it lies in one plane (layers.h)
    bool above_one = false; // "over" with an alpha that may pass 1.0
};

struct SceneFlat {
    RenderStyle2d style;
    uint32_t first_point, count;
    bool stretch;
    bool above_one = false; // as an instance's
};

struct ScenePoint {
    float x, y, s, t, q;
    uint8_t colour[4];
};

struct SceneItem {
    enum Kind { INSTANCE, FLAT, CAPTURE } kind;
    uint32_t index;
};

// Which of the frame before's things one of this frame's is, and whether what happened to it is a movement.
struct Link {
    int32_t before = -1; // -1: it was not there
    bool cut = false;
    float moved = 0, bent = 0; // how far, and how far at most one of its bones moved against the first
    float spin = 0;            // a thing of one bone: how far that turned
    bool turn_jumps = false;   // it moves, but has the new frame's turn (a particle turned anew each step)
    int32_t blob = -1;         // a shadow on something it was not on before: a draw of the same shadow
};

struct Links {
    std::vector<Link> cameras, instances;
    uint32_t paired = 0, cut = 0, unpaired = 0;
};

struct Frame {
    uint64_t serial = 0;
    RenderFrameInfo info{};
    double hand[2] = {}; // render_frame_hand
    bool hand_follows = false;
    bool cut = false; // nothing in it goes on from the frame before
    std::vector<SceneCamera> cameras;
    std::vector<SceneInstance> instances;
    std::vector<Matrix> bones;
    std::vector<SceneLights> lights;
    std::vector<SceneFlat> flats;
    std::vector<ScenePoint> points;
    std::vector<SceneItem> items;
    uint32_t captures = 0;
    Links links; // to the frame with the serial before
};

// `before` may be null.
Links link_frames(const Frame *before, const Frame &now);

// The view turned further than the frames have it: radians right and up.
struct Turn {
    float right = 0, up = 0;
    bool any() const { return right != 0 || up != 0; }
};

// What a picture at time t needs that differs from the frame's own: cameras, bones and the instances' numbers.
struct Moved {
    std::vector<RenderCamera> cameras;
    std::vector<Matrix> bones;
    std::vector<RenderInstance> instances;
    uint32_t paired = 0, cut = 0, unpaired = 0;
};

// The frame `now`, part `t` of the way from `before` to it, which `links` is about. `before` may be null.
Moved move_between(const Frame *before, const Frame &now, const Links &links, float t, Turn turn = {});
inline Moved move_between(const Frame *before, const Frame &now, float t) {
    return move_between(before, now, link_frames(before, now), t);
}

} // namespace render
