// What the CPU hands the shaders for a picture (scene_gpu.h has the same structures).
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require

// The GS's colour and fog go linearly over the screen, so on a slanted triangle they slide as the camera moves. Only
// strict keeps that.
#if STRICT
#define ON_SCREEN noperspective
#else
#define ON_SCREEN smooth
#endif

struct Camera {
    mat4 view;
    vec4 focal; // x, y across half the picture; the centre's offset, in half pictures
    vec4 depth; // z_scale, z_offset, 0, 0
};

struct Lights {
    mat4 direction;
    mat4 colour;
};

struct Instance {
    mat4 projection;
    vec4 tint;
    vec4 point; // place, radius; or in the 2D, the part of the texture shown
    vec4 point_colour; // w: 1 where the texture is laid without regard to depth, + 2 whole_triangles, + 4 early_near
    vec4 fog; // F = x + y / W; what is added to z_scale and z_offset
    vec4 fog_colour;
    vec4 eye; // w: the tag's colour as r + 256 g + 65536 b when the tags are shown, else 0
    uint camera, first_bone, lights, shade;
    uint blend, holes, fogged;
    float fix;
};

struct Point2d {
    vec2 place; // -1 to 1
    vec3 stq;   // (std430 puts it at 16)
    uint colour;
    vec4 unused;
};

layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer Cameras { Camera at[]; };
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer Bones { mat4 at[]; };
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer LightSets { Lights at[]; };
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer Instances { Instance at[]; };
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer Points { Point2d at[]; };
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer Vertices { float at[]; };

layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer Scene {
    Cameras cameras;
    Bones bones;
    LightSets lights;
    Instances instances;
    Points points;
    uint64_t unused;
    vec4 sample_shift; // strict: what the GS's pixel middles are off by, in halves of the picture
    vec4 pixels;       // GS pixels in half the picture, across and down
};

layout(push_constant) uniform Push {
    Scene scene;
    Vertices vertices;
    Vertices before; // FLAG_MORPH: the same vertices in the frame before
    uint instance;
    uint texture_index; // 0xFFFFFFFF: none
    uint sampler_index;
    uint flags;
    float scroll_s, scroll_t; // how far the texture has still to go to where the frame has it
    float part;               // FLAG_MORPH: how much of the way from the frame before
};

const uint FLAG_ONLY_HOLES = 1u;   // the second draw of RENDER_HOLES_KEEP_DEPTH
const uint FLAG_BLED_LAYER = 2u;   // layer 1: the holes' colour filled from around them
const uint FLAG_NEAREST = 4u;
const uint FLAG_CLAMP = 8u;
const uint FLAG_DECAL = 16u;       // the texture's colour in place of texture times colour
const uint FLAG_SMOOTH = 32u;      // Catmull-Rom, not bilinear: RenderStyle2d.smooth; point: the part of the texture shown
const uint FLAG_HOLES_SHOW = 64u;  // with it: alpha 255 is a colour like any other

// Bits 7 and 8: "over" whose alpha may pass 1.0, in three draws: the pixels up to 1.0; those above, taking A - 1 of the
// frame away; what of their colour was past 1. 0: any other draw
const uint FLAG_ALPHA_PASS = 128u;
const uint ALPHA_ALL = 0u, ALPHA_UP_TO_ONE = 1u, ALPHA_ABOVE_ONE = 2u, ALPHA_THE_REST = 3u;

// From bit 9: how many samples a pixel of a cut-out is worked out for, each on its own; 0: the whole pixel at once
const uint FLAG_SAMPLES = 512u;

const uint FLAG_MORPH = 8192u;     // the vertices themselves move from frame to frame (water)

const uint FOG_NONE = 0u, FOG_DISTANCE = 1u, FOG_VERTEX = 2u;

const uint SHADE_LIT = 0u, SHADE_VERTEX = 1u, SHADE_FLAT = 2u, SHADE_ENVIRONMENT = 3u, SHADE_PROJECTED = 4u;

// 1: the PS2's own sampling, for comparing pictures (docs/render/DESIGN.md)
// (the build makes each shader both ways)
#ifndef STRICT
#define STRICT 0
#endif
