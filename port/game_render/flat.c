/* 2D: the game's sprites, quads and points, whose places are the GS's 1/16 pixels. */
#include "bridge.h"
#include "port/platform.h"

/* What the game adds to a place on its 640x224 screen: the GS's 2048,2048 is the middle. */
enum { ORIGIN_X = 2048 - RENDER_SCREEN_W / 2, ORIGIN_Y = 2048 - RENDER_SCREEN_H / 2 };

/* The most corners a polygon of the game's has (it sends quads and triangles). */
enum { MOST_CORNERS = 256 };

static RenderAnchor anchor = RENDER_ANCHOR_MIDDLE;

void native_anchor(int side) {
    anchor = side < 0 ? RENDER_ANCHOR_LEFT : side > 0 ? RENDER_ANCHOR_RIGHT : RENDER_ANCHOR_MIDDLE;
}

void native_in_world(int on) {
    anchor = on ? RENDER_ANCHOR_WORLD : RENDER_ANCHOR_MIDDLE;
}

/* A scene is staged for the PS2's screen: 16:9 shows no more than its sets have, wider pictures see where the sea and the
   cliffs end and the backs of the painted scenery. */
void native_scene_bars(int top, int bottom) {
    const float shape = render_picture_shape() * RENDER_SCREEN_W, most = (16.0f / 9.0f) / (4.0f / 3.0f) * RENDER_SCREEN_W;
    const float in = (float)(top + bottom) / 32.0f; /* (whole once the bars are half of what the scenes give them) */
    const float wide = (shape - most) / 2 * (in < 1.0f ? in : 1.0f);
    RenderStyle2d style = {0};
    RenderPoint2d corners[2] = {{0, 0, 0, 0, 1, {0, 0, 0, 128}}, {wide, RENDER_SCREEN_H, 0, 0, 1, {0, 0, 0, 128}}};

    if (top + bottom <= 0 || !PORT_NATIVE_ONLY || !bridge_drawing("scene bars")) {
        return;
    }
    render_use_game_fov();
    if (wide <= 0) {
        return;
    }
    style.blend = RENDER_OPAQUE;
    style.tag = "scene bars";
    style.anchor = RENDER_ANCHOR_LEFT;
    render_sprite(&style, corners);
    corners[0].x = RENDER_SCREEN_W - wide;
    corners[1].x = RENDER_SCREEN_W;
    style.anchor = RENDER_ANCHOR_RIGHT;
    render_sprite(&style, corners);
}

/* The style of a draw, and what its s and t are multiplied by; 0: nothing to see. */
static int style_of(const char *tag, uint64_t tex0, uint32_t prim, int nearest, RenderStyle2d *style, float scale[2]) {
    BridgeState s = bridge_state(prim & PRIM_CONTEXT_2 ? 2 : 1, prim);
    bool of_frame = false;

    if (s.nothing) {
        return 0;
    }
    *style = (RenderStyle2d){0};
    scale[0] = scale[1] = 1.0f;
    if (prim & PRIM_TEXTURED) {
        style->texture = bridge_texture(tag, tex0, &of_frame);
        if (of_frame) {
            /* (the game names the frame as 1024x256 or so and stops at 0.625, 0.875) */
            scale[0] = (float)(1 << ((tex0 >> 26) & 15)) / RENDER_SCREEN_W;
            scale[1] = (float)(1 << ((tex0 >> 30) & 15)) / RENDER_SCREEN_H;
        }
    }
    style->nearest = nearest != 0;
    style->smooth = style->texture != 0 && !of_frame;
    style->blend = s.blend;
    style->fix = s.fix;
    style->cut_holes = s.holes == RENDER_HOLES_CUT;
    style->anchor = anchor;
    style->tag = tag;
    bridge_stats.draws++;
    return 1;
}

static uint8_t byte_of(int32_t v) {
    return (uint8_t)v; /* (the GS takes a register's low 8 bits) */
}

static RenderPoint2d point_of(const int32_t vert[4], const int32_t colour[4], float s, float t) {
    RenderPoint2d p = {(float)(vert[0] & 0xFFFF) / 16.0f - ORIGIN_X, (float)(vert[1] & 0xFFFF) / 16.0f - ORIGIN_Y, s, t,
                       1.0f, {byte_of(colour[0]), byte_of(colour[1]), byte_of(colour[2]), byte_of(colour[3])}};

    return p;
}

void native_sprite(const char *tag, const int32_t colour[4], const int32_t verts[2][4], uint64_t tex0,
                   const float uv[4], uint32_t prim_word, int nearest) {
    static const float none[4];
    uint32_t prim = prim_word >> 15 & 0x7FF;
    RenderStyle2d style;
    RenderPoint2d corners[2];
    float scale[2];

    if (!bridge_drawing(tag) || !style_of(tag, tex0, prim, nearest, &style, scale)) {
        return;
    }
    if (uv == NULL) {
        uv = none;
    }
    for (int i = 0; i < 2; i++) {
        corners[i] = point_of(verts[i], colour, uv[i * 2] * scale[0], uv[i * 2 + 1] * scale[1]);
    }
    render_sprite(&style, corners);
}

void native_polygon(const char *tag, const int32_t (*colours)[4], const int32_t (*verts)[4], uint32_t count,
                    uint64_t tex0, const float (*uv)[2], uint32_t prim_word, int nearest) {
    uint32_t prim = prim_word >> 15 & 0x7FF, type = prim & PRIM_TYPE, n = 0;
    RenderStyle2d style;
    RenderPoint2d corner[MOST_CORNERS], out[MOST_CORNERS * 3];
    float scale[2];

    if (!bridge_drawing(tag) || count < 3) {
        return;
    }
    if (count > MOST_CORNERS || (type != PRIM_STRIP && type != PRIM_FAN && type != PRIM_TRIANGLE)) {
        bridge_stats.dropped++;
        port_log("native: %s: %u corners with PRIM %X", tag, (unsigned)count, (unsigned)prim);
        return;
    }
    if (!style_of(tag, tex0, prim, nearest, &style, scale)) {
        return;
    }
    for (uint32_t i = 0; i < count; i++) {
        corner[i] = point_of(verts[i], colours[i], uv ? uv[i][0] * scale[0] : 0, uv ? uv[i][1] * scale[1] : 0);
    }
    for (uint32_t i = 2; i < count; i += type == PRIM_TRIANGLE ? 3 : 1) {
        out[n++] = corner[type == PRIM_FAN ? 0 : i - 2];
        out[n++] = corner[i - 1];
        out[n++] = corner[i];
        if (!(prim & PRIM_SMOOTH)) {
            for (int k = 0; k < 4; k++) {
                out[n - 3].colour[k] = out[n - 2].colour[k] = out[n - 1].colour[k];
            }
        }
    }
    render_triangles(&style, out, n, false);
}

void native_point(const char *tag, const int32_t colour[4], const int32_t vert[4], uint32_t prim_word) {
    int32_t verts[2][4] = {{vert[0], vert[1], vert[2], 0}, {vert[0] + 16, vert[1] + 16, vert[2], 0}};

    /* (one of the PS2's pixels, whatever the picture's size) */
    native_sprite(tag, colour, (const int32_t(*)[4])verts, 0, NULL, prim_word, 1);
}
