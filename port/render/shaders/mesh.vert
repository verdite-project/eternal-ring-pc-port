// A model's vertex: VU1 programs 0 and 1 and the lit strips the EE makes, as docs/render/CENSUS.md, part 3, has them.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "scene.glsl"

layout(location = 0) out vec3 v_uv;
layout(location = 1) ON_SCREEN out vec4 v_colour;
layout(location = 2) ON_SCREEN out float v_fog;
layout(location = 3) out float v_dropped;

invariant gl_Position;

const float Z_ONE = 16777216.0;

void main() {
    Instance inst = scene.instances.at[instance];
    Camera camera = scene.cameras.at[inst.camera];
    int v = gl_VertexIndex * 14;
    vec3 position = vec3(vertices.at[v], vertices.at[v + 1], vertices.at[v + 2]);
    vec3 normal = vec3(vertices.at[v + 3], vertices.at[v + 4], vertices.at[v + 5]);
    vec3 uv = vec3(vertices.at[v + 6], vertices.at[v + 7], vertices.at[v + 8]);
    vec4 colour = vec4(vertices.at[v + 9], vertices.at[v + 10], vertices.at[v + 11], vertices.at[v + 12]);
    uint which = floatBitsToUint(vertices.at[v + 13]);
    if ((flags & FLAG_MORPH) != 0u) {
        position = mix(vec3(before.at[v], before.at[v + 1], before.at[v + 2]), position, part);
        normal = mix(vec3(before.at[v + 3], before.at[v + 4], before.at[v + 5]), normal, part);
        vec3 way = uv - vec3(before.at[v + 6], before.at[v + 7], before.at[v + 8]);
        way.xy -= round(way.xy / max(uv.z, 1e-6)) * uv.z; // (a texture that ran on and was put back by its whole size)
        uv -= way * (1.0 - part);
        colour = mix(vec4(before.at[v + 9], before.at[v + 10], before.at[v + 11], before.at[v + 12]), colour, part);
    }
    mat4 bone = scene.bones.at[inst.first_bone + (which & 0xFFFFu)];

    v_uv = uv + vec3(scroll_s, scroll_t, 0.0) * uv.z;
    v_dropped = 0.0;
    if (bone[3][3] == 0.0) { // a hidden bone: every triangle of it outside the picture
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        v_colour = vec4(0.0);
        v_fog = 0.0;
        return;
    }

    vec3 world = (bone * vec4(position, 1.0)).xyz;
    vec3 eye = (camera.view * vec4(world, 1.0)).xyz;
    float w = eye.z;
    float z = camera.depth.x + inst.fog.z + (camera.depth.y + inst.fog.w) * w;
    vec4 clip = vec4(camera.focal.x * eye.x + camera.focal.z * w, camera.focal.y * eye.y + camera.focal.w * w,
                     z / Z_ONE, w);
    float fog = inst.fogged == FOG_VERTEX ? normal.x : clamp(inst.fog.x + inst.fog.y / w, 0.0, 255.0);

    if (inst.shade == SHADE_LIT || inst.shade == SHADE_ENVIRONMENT) {
        Lights lights = scene.lights.at[inst.lights];
        mat3 turn = mat3(scene.bones.at[inst.first_bone + (which >> 16)]);
        vec3 bright = max(mat3(lights.direction) * (turn * normal), vec3(0.0));
        vec3 lit = (mat3(lights.colour) * bright + lights.colour[3].xyz) * colour.rgb;
        if (inst.point.w > 0.0) {
            float d = distance(world, inst.point.xyz);
            lit += max(inst.point_colour.rgb * (1.0 - d / inst.point.w), vec3(0.0));
        }
        v_colour = vec4(min(lit, vec3(255.0)) * inst.tint.rgb, 128.0 * inst.tint.a);
        if (inst.shade == SHADE_ENVIRONMENT) {
            v_colour.a = fog * 0.5 * inst.tint.a;
            vec3 r = 2.0 * dot(inst.eye.xyz, uv) * uv - inst.eye.xyz + vec3(0.0, 0.0, 1.0); // (uv: its own normal)
            v_uv = vec3(r.xy * (0.5 / max(length(r), 1e-6)) + 0.5, 1.0);
        }
    } else if (inst.shade == SHADE_VERTEX) {
        v_colour = colour * inst.tint;
    } else {
        v_colour = inst.tint;
        if (inst.shade == SHADE_PROJECTED) {
            v_uv = vec3((inst.projection * vec4(world, 1.0)).xy, 1.0);
        }
    }
    if ((uint(inst.point_colour.w) & 1u) != 0u) {
        v_uv *= w; // takes back the division the rasterizer does
    }
    v_colour = clamp(v_colour, 0.0, 255.0);
    v_fog = fog;

    float most_z = (uint(inst.point_colour.w) & 4u) != 0u ? Z_ONE / 16.0 : Z_ONE;
#if !STRICT
    if ((uint(inst.point_colour.w) & 2u) != 0u &&
        (z > most_z * w || any(greaterThan(abs(clip.xy) * scene.pixels.xy, vec2(2047.0 * w)))))
        v_dropped = 1.0;
#else
    {
        // Places in 1/16 pixel and whole Z, cut off as FTOI4 does; a triangle with a corner outside the GS's range is
        // not drawn; and the GS samples at the pixel's corner.
        v_colour = floor(v_colour);
        vec2 at = (clip.xy / w * scene.pixels.xy) + 2048.0;
        if (!(w > 0.0) || any(lessThan(at, vec2(1.0))) || any(greaterThan(at, vec2(4095.0))) || z < 0.0 ||
            z > most_z * w) {
            v_dropped = 1.0;
        } else {
            at = floor(at * 16.0) / 16.0;
            clip.xy = ((at - 2048.0) / scene.pixels.xy + scene.sample_shift.xy) * w;
            clip.z = floor(z / w) / Z_ONE * w;
        }
    }
#endif
    gl_Position = clip;
}
