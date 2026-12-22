#version 450
#extension GL_GOOGLE_include_directive : require
// From Holyland (github.com/verdite-project/holyland).
// Sharpening of the picture as large as it is shown (screen.cpp).
//
// Contrast-adaptive, after the idea AMD published as CAS: each pixel is pushed away from its four
// neighbours (an unsharp mask with a negative weight w on them), by an amount that follows how much
// room the neighbourhood leaves: where its darkest and brightest are far from black and white it is
// sharpened fully, where it already spans nearly all of it (a hard edge) hardly at all, so edges do not
// ring and flat areas' noise is not raised much. Strength 0 to 1 sets the most w (1/8 to 1/5 of a
// neighbour). Written here from that description, per channel, on the sRGB values.
#include "screen.glsl"

// Strength 0 to 1 is in `brightness`, the other shaders' own.
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy - screen.rect.xy);
    vec3 e = picture_texel(p);
    vec3 b = picture_texel(p + ivec2(0, -1)), d = picture_texel(p + ivec2(-1, 0));
    vec3 f = picture_texel(p + ivec2(1, 0)), h = picture_texel(p + ivec2(0, 1));
    vec3 mn = min(e, min(min(b, d), min(f, h)));
    vec3 mx = max(e, max(max(b, d), max(f, h)));
    // the room left: how far the neighbourhood is from both ends, against its brightest
    vec3 room = clamp(min(mn, 1.0 - mx) / max(mx, vec3(1.0 / 1024.0)), 0.0, 1.0);
    vec3 amount = sqrt(room);
    float most = -mix(1.0 / 8.0, 1.0 / 5.0, clamp(screen.brightness, 0.0, 1.0));
    vec3 w = amount * most * clamp(screen.brightness * 4.0, 0.0, 1.0);
    vec3 c = (e + (b + d + f + h) * w) / (1.0 + 4.0 * w);
    out_color = vec4(clamp(c, 0.0, 1.0), 1.0);
}
