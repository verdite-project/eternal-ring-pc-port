#version 460
#extension GL_EXT_buffer_reference : require

layout(buffer_reference, std430) readonly buffer Words { uint i[]; };
layout(push_constant, std430) uniform Push {
    Words vertices;
    Words indices;
    vec2 move;
    vec2 size;
    uint textured;
} push;
layout(set = 0, binding = 0) uniform sampler2D image;

layout(location = 0) in vec4 colour;
layout(location = 1) in vec2 uv;
layout(location = 0) out vec4 pixel;

void main() {
    pixel = push.textured != 0 ? colour * texture(image, uv) : colour;
}
