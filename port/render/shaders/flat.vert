// The 2D: points placed by the CPU.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "scene.glsl"

layout(location = 0) out vec3 v_uv;
layout(location = 1) ON_SCREEN out vec4 v_colour;
layout(location = 2) ON_SCREEN out float v_fog;
layout(location = 3) out float v_dropped;

void main() {
    Point2d p = scene.points.at[gl_VertexIndex];
    v_uv = p.stq;
    v_colour = unpackUnorm4x8(p.colour) * 255.0;
    v_fog = 255.0;
    v_dropped = 0.0;
    gl_Position = vec4(p.place, 0.0, 1.0);
}
