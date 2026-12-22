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

// The same for four places along one side (a whole number's remainder takes a GPU dozens of steps, and AMD's most).
ivec4 wrap(ivec4 at, int size) {
    return (flags & FLAG_CLAMP) != 0u ? clamp(at, ivec4(0), ivec4(size - 1))
                                      : at - size * ivec4(floor((vec4(at) + 0.5) / float(size)));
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

// Catmull-Rom over 4x4 texels: it goes through every texel, so the picture at its own size is the texels themselves, and is
// sharper than bilinear when larger. No texel outside `part` (of the texture: left, top, right, bottom, the last two past
// the end) is looked at, so pieces of one sheet do not show at each other's edges. by_alpha: colours count as much
// as they are solid, so what the PS2 hid under alpha 0 leaves no rim. solid: how much of it is no hole.
vec4 smooth_texture(vec2 uv, vec4 part, bool by_alpha, out float solid) {
    ivec2 size = textureSize(textures[texture_index], 0).xy, least = ivec2(part.xy), most = ivec2(part.zw) - 1;
    vec2 at = uv * vec2(size) - 0.5, f = fract(at);
    ivec2 first = ivec2(floor(at)) - 1;
    vec2 w[4] = vec2[4](f * (-0.5 + f * (1.0 - 0.5 * f)), 1.0 + f * f * (-2.5 + 1.5 * f),
                        f * (0.5 + f * (2.0 - 1.5 * f)), f * f * (-0.5 + 0.5 * f));
    ivec4 xs = wrap(clamp(first.x + ivec4(0, 1, 2, 3), ivec4(least.x), ivec4(most.x)), size.x),
          ys = wrap(clamp(first.y + ivec4(0, 1, 2, 3), ivec4(least.y), ivec4(most.y)), size.y);
    vec4 sum = vec4(0.0);
    float seen = 0.0;
    solid = 0.0;
    for (int y = 0; y < 4; y++) {
        for (int x = 0; x < 4; x++) {
            vec4 t = texelFetch(textures[texture_index], ivec3(xs[x], ys[y], 0), 0);
            float weight = w[x].x * w[y].y;
            if (t.a < 0.998 || (flags & FLAG_HOLES_SHOW) != 0u) { // (else a hole)
                float counts = by_alpha ? weight * (t.a + 1.0 / 1024.0) : weight;
                sum += vec4(t.rgb * counts, t.a * weight);
                seen += counts;
                solid += weight;
            }
        }
    }
    return clamp(vec4(sum.rgb / max(seen, 1e-5), sum.a / max(solid, 1e-5)), 0.0, 1.0);
}

#if !STRICT
// Vulkan's standard places of a pixel's samples, in 1/16 pixels from its middle: those of 2, of 4, of 8.
const vec2 SAMPLE_PLACES[14] =
    vec2[14](vec2(4, 4), vec2(-4, -4),                                                      // 2
             vec2(-2, -6), vec2(6, -2), vec2(-6, 2), vec2(2, 6),                            // 4
             vec2(1, -3), vec2(-1, 3), vec2(5, 1), vec2(-3, -5), vec2(-5, 5), vec2(-7, -1), // 8
             vec2(3, 7), vec2(7, -7));

float mip_level(vec2 uv) {
    return textureQueryLod(sampler2DArray(textures[texture_index], samplers[sampler_index]), uv).x;
}

// The alpha from which on a texel is a hole. At its full size only the middle of a hole's texel is one (the GS tests
// what its filter gives for 255), so the solid part reaches half a texel into the hole. The texels of a smaller copy are
// larger: the solid part would grow by half of those, so there it is held to the same half of a full size's.
float hole_from(float level, float vertex_alpha) {
    return level > 0.0 && vertex_alpha >= 127.5 ? 191.0 + 63.5 * exp2(-level) : 254.5;
}

// Which of the pixel's samples lie in the solid part: the test done for each at its own place, so the edge stays where it
// was and is smooth.
int solid_samples(vec2 uv, float layer, float vertex_alpha, int samples) {
    vec2 dx = dFdx(uv), dy = dFdy(uv);
    float finer = 1.0 / sqrt(float(samples));
    float from = hole_from(mip_level(uv) + log2(finer), vertex_alpha);
    int solid = 0;
    for (int i = 0; i < samples; i++) {
        vec2 place = SAMPLE_PLACES[samples - 2 + i] / 16.0;
        float a = 255.0 * textureGrad(sampler2DArray(textures[texture_index], samplers[sampler_index]),
                                      vec3(uv + dx * place.x + dy * place.y, layer), dx * finer, dy * finer).a;
        solid |= min(a * vertex_alpha / 128.0, 255.0) < from ? 1 << i : 0;
    }
    return solid;
}
#endif

void main() {
    Instance inst = scene.instances.at[instance];
    // Spells add dozens of faint layers. The GS cuts each off to whole numbers; kept or rounded, what it cuts off would add
    // up to a picture that is brighter all over.
    bool cut = STRICT != 0 || inst.blend == BLEND_ADD || inst.blend == BLEND_SUBTRACT || inst.blend == BLEND_ADD_FIX;
    vec4 c = cut ? floor(v_colour + 1.0 / 512.0) : v_colour;
    vec2 uv = v_uv.xy / v_uv.z;
    int layer = (flags & FLAG_BLED_LAYER) != 0u ? 1 : 0;
    float level = 0.0, solid = 1.0;
    bool by_alpha = inst.blend == BLEND_OVER || inst.blend == BLEND_ADD || inst.blend == BLEND_SUBTRACT;
    if (texture_index != 0xFFFFFFFFu) {
        vec4 t = STRICT != 0
                     ? strict_texture(uv, layer)
                 : (flags & FLAG_SMOOTH) != 0u
                     ? smooth_texture(uv, inst.point, by_alpha, solid) * 255.0
                     : texture(sampler2DArray(textures[texture_index], samplers[sampler_index]),
                               vec3(uv, float(layer))) * 255.0;
#if !STRICT
        level = (flags & FLAG_SMOOTH) != 0u ? 0.0 : mip_level(uv);
#endif
        vec3 plain = t.rgb;
        c = min(t * c / 128.0, vec4(255.0));
        if ((flags & FLAG_DECAL) != 0u) {
            c.rgb = plain;
        }
        if (cut) {
            c = floor(c + 1.0 / 512.0);
        }
    }
    if (v_dropped + fwidth(v_dropped) > 0.0) { // (the slope: at an edge the middle may lie outside)
        discard;
    }
#if STRICT
    gl_FragDepth = floor(gl_FragCoord.z * 16777216.0) / 16777216.0;
#endif
    bool only_holes = (flags & FLAG_ONLY_HOLES) != 0u;
#if STRICT
    if (inst.holes != HOLES_DRAWN && (c.a >= 254.5) != only_holes) {
        discard;
    }
#else
    int samples = int((flags / FLAG_SAMPLES) & 15u);
    gl_SampleMask[0] = -1;
    if (inst.holes != HOLES_DRAWN && (flags & FLAG_SMOOTH) != 0u) {
        // Where half of what is around is a hole, the edge is, smooth across the pixel
        vec2 slope = vec2(dFdx(solid), dFdy(solid));
        int mask = 0;
        for (int i = 0; i < samples; i++) {
            mask |= solid + dot(slope, SAMPLE_PLACES[samples - 2 + i] / 16.0) >= 0.5 ? 1 << i : 0;
        }
        gl_SampleMask[0] = samples > 0 ? mask : -1;
        if (samples > 0 ? mask == 0 : solid < 0.5) {
            discard;
        }
    } else if (inst.holes != HOLES_DRAWN && samples > 0) {
        int all = (1 << samples) - 1, solid = solid_samples(uv, float(layer), v_colour.a, samples);
        gl_SampleMask[0] = only_holes ? all & ~solid : solid;
        if (gl_SampleMask[0] == 0) {
            discard;
        }
        c.a = only_holes ? c.a : min(c.a, max(128.0, v_colour.a)); // (an edge is as solid as what it bounds)
    } else if (inst.holes != HOLES_DRAWN && (c.a >= hole_from(level, v_colour.a)) != only_holes) {
        discard;
    }
#endif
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
    uint alpha_pass = flags / FLAG_ALPHA_PASS & 3u;
    switch (inst.blend) {
    case BLEND_OVER:
        o_colour = vec4(c.rgb * a, min(a, 1.0));
        if (alpha_pass != ALPHA_ALL && (a > 1.0) != (alpha_pass != ALPHA_UP_TO_ONE)) {
            discard;
        }
        if (alpha_pass == ALPHA_ABOVE_ONE) {
            o_colour.a = a - 1.0;
        } else if (alpha_pass == ALPHA_THE_REST) {
            o_colour = vec4(max(o_colour.rgb - 1.0, 0.0), 0.0);
        }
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
