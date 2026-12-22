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

struct Frame {
    uint64_t serial = 0;
    RenderFrameInfo info{};
    std::vector<SceneCamera> cameras;
    std::vector<SceneInstance> instances;
    std::vector<Matrix> bones;
    std::vector<SceneLights> lights;
    std::vector<SceneFlat> flats;
    std::vector<ScenePoint> points;
    std::vector<SceneItem> items;
    uint32_t captures = 0;
};

// What a picture at time t needs that differs from the frame's own: cameras, bones and the instances' numbers.
struct Moved {
    std::vector<RenderCamera> cameras;
    std::vector<Matrix> bones;
    std::vector<RenderInstance> instances;
    uint32_t paired = 0, cut = 0, unpaired = 0;
};

// The frame `now`, part `t` of the way from `before` to it. `before` may be null.
Moved move_between(const Frame *before, const Frame &now, float t);

} // namespace render
