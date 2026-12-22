// The player menu's triangles (ui.cpp): vertices and indices are read from the frame's memory
#version 460
#extension GL_EXT_buffer_reference : require

struct Vertex {
    float x, y;
    uint colour; // RGBA8, premultiplied
    float s, t;
};
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer Vertices { Vertex v[]; };
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer Indices { uint i[]; };

layout(push_constant, std430) uniform Push {
    Vertices vertices;
    Indices indices;
    vec2 move;
    vec2 size; // the picture laid out, in pixels
    uint textured;
} push;

layout(location = 0) out vec4 colour;
layout(location = 1) out vec2 uv;

void main() {
    Vertex v = push.vertices.v[push.indices.i[gl_VertexIndex]];
    gl_Position = vec4((vec2(v.x, v.y) + push.move) / push.size * 2 - 1, 0, 1);
    colour = unpackUnorm4x8(v.colour);
    uv = vec2(v.s, v.t);
}
