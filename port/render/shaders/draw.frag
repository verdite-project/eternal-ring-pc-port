// The GS's pixel, less its rounding: texture times colour, the holes, the fog, and the blend's source part. The alpha
// written is how much of the frame the GPU's blend takes away (docs/render/DESIGN.md, Materials).
#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_samplerless_texture_functions : require
#include "scene.glsl"

layout(set = 0, binding = 0) uniform sampler samplers[6];
layout(set = 0, binding = 1) uniform texture2DArray textures[];

layout(location = 0) in vec3 v_uv;
layout(location = 1) ON_SCREEN in vec4 v_colour;
layout(location = 2) ON_SCREEN in float v_fog;
layout(location = 3) in float v_dropped;

layout(location = 0) out vec4 o_colour;

const uint BLEND_OPAQUE = 0u, BLEND_OVER = 1u, BLEND_ADD = 2u, BLEND_ADD_FIX = 3u, BLEND_SUBTRACT = 4u,
           BLEND_MIX_FIX = 5u;
const uint HOLES_CUT = 0u, HOLES_DRAWN = 1u, HOLES_KEEP_DEPTH = 2u;

ivec2 wrap(ivec2 at, ivec2 size) {
    return (flags & FLAG_CLAMP) != 0u ? clamp(at, ivec2(0), size - 1) : ((at % size) + size) % size;
}

vec4 texel(ivec2 at, ivec2 size, int layer) {
    return round(texelFetch(textures[texture_index], ivec3(wrap(at, size), layer), 0) * 255.0);
}

// The GS's bilinear: weights of 4 bits.
vec4 strict_texture(vec2 uv, int layer) {
    ivec2 size = textureSize(textures[texture_index], 0).xy;
    // (the 1/64: a sample exactly on a step must not fall below it by the interpolation's rounding)
    vec2 at = floor(uv * vec2(size) * 16.0 + 1.0 / 64.0) / 16.0;
    if ((flags & FLAG_NEAREST) != 0u) {
        return texel(ivec2(floor(at)), size, layer);
    }
    at -= 0.5;
    ivec2 base = ivec2(floor(at));
    vec2 part = at - vec2(base);
    vec4 top = mix(texel(base, size, layer), texel(base + ivec2(1, 0), size, layer), part.x);
    vec4 low = mix(texel(base + ivec2(0, 1), size, layer), texel(base + ivec2(1, 1), size, layer), part.x);
    return floor(mix(top, low, part.y) + 1.0 / 512.0);
}

// Catmull-Rom over 4x4 texels, in nine bilinear samples: it goes through every texel, so the picture at its own size is
// the texels themselves, and is sharper than bilinear when larger.
vec4 smooth_texture(vec2 uv, float layer) {
    vec2 size = vec2(textureSize(textures[texture_index], 0).xy);
    vec2 middle = floor(uv * size - 0.5) + 0.5;
    vec2 f = uv * size - middle;
    vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f)), w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f)), w3 = f * f * (-0.5 + 0.5 * f);
    vec2 w12 = w1 + w2;
    vec2 at[3] = vec2[3]((middle - 1.0) / size, (middle + w2 / w12) / size, (middle + 2.0) / size);
    vec2 w[3] = vec2[3](w0, w12, w3);
    vec4 sum = vec4(0.0);
    for (int y = 0; y < 3; y++) {
        for (int x = 0; x < 3; x++) {
            sum += w[x].x * w[y].y *
                   textureLod(sampler2DArray(textures[texture_index], samplers[sampler_index]),
                              vec3(at[x].x, at[y].y, layer), 0.0);
        }
    }
    return clamp(sum, 0.0, 1.0);
}

void main() {
    Instance inst = scene.instances.at[instance];
    vec4 c = STRICT != 0 ? floor(v_colour + 1.0 / 512.0) : v_colour;
    if (texture_index != 0xFFFFFFFFu) {
        vec2 uv = v_uv.xy / v_uv.z;
        int layer = (flags & FLAG_BLED_LAYER) != 0u ? 1 : 0;
        vec4 t = STRICT != 0
                     ? strict_texture(uv, layer)
                 : (flags & FLAG_SMOOTH) != 0u
                     ? smooth_texture(uv, float(layer)) * 255.0
                     : texture(sampler2DArray(textures[texture_index], samplers[sampler_index]),
                               vec3(uv, float(layer))) * 255.0;
        vec3 plain = t.rgb;
        c = min(t * c / 128.0, vec4(255.0));
        if ((flags & FLAG_DECAL) != 0u) {
            c.rgb = plain;
        }
#if STRICT
        c = floor(c + 1.0 / 512.0);
#endif
    }
    if (v_dropped > 0.0) {
        discard;
    }
#if STRICT
    gl_FragDepth = floor(gl_FragCoord.z * 16777216.0) / 16777216.0;
#endif
    if (inst.holes != HOLES_DRAWN) {
        bool hole = c.a >= 254.5;
        if (hole != ((flags & FLAG_ONLY_HOLES) != 0u)) {
            discard;
        }
    }
    if (inst.fogged != FOG_NONE) {
        float f = STRICT != 0                  ? floor(v_fog)
                  : inst.fogged == FOG_VERTEX ? v_fog
                                              : clamp(inst.fog.x + inst.fog.y * gl_FragCoord.w, 0.0, 255.0);
#if STRICT
        c.rgb = inst.fog_colour.rgb + floor((c.rgb - inst.fog_colour.rgb) * f / 256.0); // (the GS's: never all of c)
#else
        c.rgb = mix(inst.fog_colour.rgb, c.rgb, f / 255.0);
#endif
    }
    c.rgb /= 255.0;
    float a = c.a / 128.0;
    if (inst.eye.w > 0.0) {
        // The tag's colour, darker where the draw is; what blends is half seen through.
        uint tag = uint(inst.eye.w);
        float light = dot(c.rgb, vec3(0.3, 0.6, 0.1));
        float seen = inst.blend == BLEND_OPAQUE ? 1.0 : inst.blend == BLEND_OVER ? 0.7 * min(a, 1.0) : 0.7 * light;
        o_colour = vec4(vec3(tag & 255u, (tag >> 8) & 255u, tag >> 16) / 255.0 * (0.4 + 0.6 * light) * seen, seen);
        return;
    }
    switch (inst.blend) {
    case BLEND_OVER:
        o_colour = vec4(c.rgb * a, min(a, 1.0));
        break;
    case BLEND_ADD:
    case BLEND_SUBTRACT:
        o_colour = vec4(c.rgb * a, 0.0);
        break;
    case BLEND_ADD_FIX:
        o_colour = vec4(c.rgb * inst.fix, 0.0);
        break;
    case BLEND_MIX_FIX:
        o_colour = vec4(c.rgb * (1.0 - inst.fix), 1.0 - inst.fix);
        break;
    default:
        o_colour = vec4(c.rgb, 1.0);
        break;
    }
#if STRICT
    // The GS cuts what a blend adds down to a whole number; the picture's format would round it.
    vec3 whole = o_colour.rgb * 255.0;
    if (inst.blend == BLEND_ADD || inst.blend == BLEND_ADD_FIX) {
        o_colour.rgb = floor(whole + 1.0 / 512.0) / 255.0;
    } else if (inst.blend == BLEND_SUBTRACT) {
        o_colour.rgb = ceil(whole - 1.0 / 512.0) / 255.0;
    } else if (inst.blend != BLEND_OPAQUE) {
        o_colour.rgb = max(whole - 0.49, 0.0) / 255.0;
    }
#endif
}
