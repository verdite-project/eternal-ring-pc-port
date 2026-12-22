/* The frame, the GS's state as the game last set it, its texture memory and its cameras, said to the renderer. */
#include <string.h>

#include "bridge.h"
#include "port/mouse_hand.h"
#include "port/pictures.h"
#include "port/platform.h"

/* Where the game keeps its frames in texture memory (docs/render/CENSUS.md, part 1). */
enum { FRAME_A = 0x0, FRAME_B = 0x8C0, FRAME_KEPT = 0x1180 };

static struct {
    uint64_t alpha[2], test[2];
    uint8_t fog[3];
    int building;
    int half_line, shown_half_line; /* this frame's, and the last finished one's */
    uint32_t number;
    int have_camera, camera_new, cut_next;
    float view[4][4];
    RenderCamera camera;
    RenderCameraId camera_id;
} now = {
    .alpha = {0x44, 0x44},
    .test = {0x70000, 0x70000},
};

NativeDrawStats bridge_stats;

static int second(int context) {
    return context == 1 ? 0 : 1;
}

/* ---- The frame ---- */

void native_frame_end(void) {
    double hand[2];
    int follows;

    if (!port_native_on || !now.building) {
        return;
    }
    now.building = 0;
    now.shown_half_line = now.half_line;
    port_hand_of_frame(hand, &follows);
    render_frame_hand(hand, follows != 0);
    render_frame_end();
    bridge_models_end_frame();
}

void native_frame_done(void) {
    /* (a run without its own pictures shows and compares frames as the PS2 did: from the vblank after the next on) */
    if (port_pictures_running() && !port_native_packets_too) {
        native_frame_end();
    }
}

void native_frame_begin(uint64_t clear_rgbaq, uint64_t test, int half_line) {
    RenderFrameInfo info = {0};

    if (!port_native_on) {
        return;
    }
    native_frame_end();
    for (int i = 0; i < 3; i++) {
        info.clear[i] = (uint8_t)(clear_rgbaq >> (8 * i));
        info.fog_colour[i] = now.fog[i];
    }
    info.at = port_step_due();
    now.test[0] = test;
    now.number++;
    now.building = 1;
    now.half_line = half_line != 0;
    now.camera_new = now.have_camera;
    render_frame_begin(&info);
}

void native_frame_backup(void) {
    if (port_native_on && now.building) {
        (void)render_capture();
    }
}

void native_frame_restore(void) {
    const RenderPoint2d corners[2] = {{0, 0, 0, 0, 1, {128, 128, 128, 128}},
                                      {RENDER_SCREEN_W, RENDER_SCREEN_H, 1, 1, 1, {128, 128, 128, 128}}};
    RenderStyle2d style = {0};

    if (!port_native_on || !now.building) {
        return;
    }
    style.texture = render_last_capture();
    style.nearest = true;
    style.anchor = RENDER_ANCHOR_STRETCH;
    style.tag = "kept frame";
    render_sprite(&style, corners);
}

int bridge_drawing(const char *tag) {
    static int said;

    if (!port_native_on) {
        return 0;
    }
    if (!now.building) {
        bridge_stats.dropped++;
        if (!said) {
            said = 1;
            port_log("native: %s draws outside a frame: lost", tag);
        }
        return 0;
    }
    return 1;
}

bool bridge_half_line(void) {
    return now.shown_half_line != 0;
}

uint32_t bridge_frame_number(void) {
    return now.number;
}

/* ---- GS state ---- */

void native_alpha(int context, uint64_t alpha) {
    now.alpha[second(context)] = alpha;
}

void native_test(int context, uint64_t test) {
    now.test[second(context)] = test;
}

void native_fog_colour(int red, int green, int blue) {
    now.fog[0] = (uint8_t)red;
    now.fog[1] = (uint8_t)green;
    now.fog[2] = (uint8_t)blue;
    if (port_native_on && now.building) {
        render_set_fog_colour(now.fog[0], now.fog[1], now.fog[2]);
    }
}

/* ALPHA is ((A - B) * C >> 7) + D: A, B, D of source, frame, 0; C of source alpha, frame alpha, FIX. */
static int blend_of(uint64_t alpha, RenderBlend *blend, float *fix) {
    enum { CS = 0, CD = 1, ZERO = 2, AS = 0, FIX = 2 };
    int a = alpha & 3, b = (alpha >> 2) & 3, c = (alpha >> 4) & 3, d = (alpha >> 6) & 3;
    float f = (float)((alpha >> 32) & 255) / 128.0f;

    *fix = f;
    if (a == b && d == CS) {
        *blend = RENDER_OPAQUE;
    } else if (a == CS && b == CD && c == AS && d == CD) {
        *blend = RENDER_OVER;
    } else if (a == CS && b == ZERO && c == AS && d == CD) {
        *blend = RENDER_ADD;
    } else if (a == CS && b == ZERO && c == FIX && d == CD) {
        *blend = RENDER_ADD_FIX;
    } else if (a == ZERO && b == CS && c == AS && d == CD) {
        *blend = RENDER_SUBTRACT;
    } else if (a == CD && b == CS && c == FIX && d == CS) {
        *blend = RENDER_MIX_FIX;
    } else if (a == CS && b == CD && c == FIX && d == CD) {
        *blend = RENDER_MIX_FIX;
        *fix = 1.0f - f;
    } else {
        return 0;
    }
    return 1;
}

BridgeState bridge_state_of(uint64_t alpha, uint64_t test, uint32_t prim) {
    enum { NEVER = 0, ALWAYS = 1, LESS = 2, KEEP = 0, COLOUR_ONLY = 1 };
    static uint64_t said;
    BridgeState s = {RENDER_OPAQUE, 0, RENDER_HOLES_DRAWN, RENDER_DEPTH_ALWAYS, true, false};
    int method = (test >> 1) & 7, ref = (test >> 4) & 255, fail = (test >> 12) & 3, known = 1;

    if ((prim & PRIM_BLEND) && !blend_of(alpha, &s.blend, &s.fix)) {
        known = 0;
        s.blend = RENDER_OVER;
    }
    if (test & 1) {
        if (method == LESS && ref == 255) {
            known &= fail == KEEP || fail == COLOUR_ONLY;
            s.holes = fail == KEEP ? RENDER_HOLES_CUT : RENDER_HOLES_KEEP_DEPTH;
        } else if (method == NEVER || (method == LESS && ref == 0)) {
            known &= fail == KEEP || fail == COLOUR_ONLY;
            s.nothing = fail == KEEP;
            s.depth_write = false;
        } else {
            known &= method == ALWAYS;
        }
    }
    known &= !((test >> 14) & 1); /* (destination alpha: never tested in this game) */
    if ((test >> 16) & 1) {
        static const RenderDepth depths[4] = {RENDER_DEPTH_ALWAYS, RENDER_DEPTH_ALWAYS, RENDER_DEPTH_GEQUAL,
                                              RENDER_DEPTH_GREATER};
        int depth = (test >> 17) & 3;

        s.depth = depths[depth];
        s.nothing |= depth == 0;
    }
    if (!known && said != (alpha ^ test << 20)) {
        said = alpha ^ test << 20;
        port_log("native: GS state not known: ALPHA %llX TEST %llX", (unsigned long long)alpha,
                 (unsigned long long)test);
    }
    return s;
}

BridgeState bridge_state(int context, uint32_t prim) {
    return bridge_state_of(now.alpha[second(context)], now.test[second(context)], prim);
}

/* ---- Texture memory ---- */

void native_upload(int block, int width_64, int format, int x, int y, int width, int height, const void *data) {
    if (port_native_on) {
        render_texmem_upload(block, width_64, format, x, y, width, height, data);
    }
}

void native_download(int block, int width_64, int format, int x, int y, int width, int height, void *data) {
    if (port_native_on) {
        render_texmem_download(block, width_64, format, x, y, width, height, data);
    }
}

void native_scrolled(int block, float right, float down) {
    if (port_native_on) {
        render_texmem_scrolled(block, right, down);
    }
}

void native_copy(int src_block, int src_width_64, int src_x, int src_y, int dst_block, int dst_width_64, int dst_x,
                 int dst_y, int format, int width, int height) {
    if (port_native_on) {
        render_texmem_copy(src_block, src_width_64, src_x, src_y, dst_block, dst_width_64, dst_x, dst_y, format, width,
                           height);
    }
}

RenderTexture bridge_texture(const char *tag, uint64_t tex0, bool *of_frame) {
    int block = (int)(tex0 & 0x3FFF);

    *of_frame = true;
    if (block == FRAME_KEPT) {
        return render_last_capture();
    }
    if (block == FRAME_A || block == FRAME_B) {
        return render_capture(); /* (one for each draw: each sees what the one before it drew) */
    }
    *of_frame = false;
    if (((tex0 >> 14) & 63) == 0 && block < FRAME_KEPT) {
        return 0; /* (a number the modelling tool left for "no texture": the PS2 takes one pixel of the frame for it) */
    }
    if (bridge_checks && !render_texmem_loaded(tex0)) {
        if (bridge_stats.unloaded++ < 32) {
            port_log("native: %s: a texture nobody loaded: TEX0 %llX", tag, (unsigned long long)tex0);
        }
    }
    return render_texture_tex0(tex0);
}

/* ---- Cameras ---- */

void bridge_camera_numbers(NativeMatrix screen, RenderCamera *camera) {
    /* sceVu0ViewScreenMatrix: x = [0][0] X + [2][0] W, y likewise, z = [2][2] W + [3][2], w = W; the GS's 2048,2048
     * is the middle of the screen */
    camera->focal[0] = screen[0][0];
    camera->focal[1] = screen[1][1];
    camera->centre[0] = screen[2][0] - 2048.0f + RENDER_SCREEN_W / 2;
    camera->centre[1] = screen[2][1] - 2048.0f + RENDER_SCREEN_H / 2;
    camera->z_scale = screen[3][2];
    camera->z_offset = screen[2][2];
}

void native_camera(NativeMatrix view, NativeMatrix screen) {
    if (!port_native_on) {
        return;
    }
    memcpy(now.view, view, sizeof now.view);
    memset(&now.camera, 0, sizeof now.camera);
    memcpy(now.camera.view, view, sizeof now.camera.view);
    bridge_camera_numbers(screen, &now.camera);
    now.have_camera = 1;
    now.camera_new = 1;
}

void native_camera_cut(void) {
    now.cut_next = 1;
}

bool bridge_world_camera(RenderCameraId *id) {
    if (!now.have_camera) {
        return false;
    }
    if (now.camera_new) {
        if (now.cut_next) {
            render_frame_cut();
            now.cut_next = 0;
        }
        now.camera_new = 0;
        now.camera_id = render_add_camera(&now.camera, 1);
    }
    *id = now.camera_id;
    return true;
}

const float (*bridge_view(void))[4] {
    return (const float (*)[4])now.view;
}

RenderCameraId bridge_eye_camera(NativeMatrix screen, float z_scale, float z_offset, float lines_up, uint64_t id) {
    RenderCamera c = {0};

    for (int i = 0; i < 4; i++) {
        c.view[i][i] = 1.0f;
    }
    bridge_camera_numbers(screen, &c);
    c.centre[1] -= lines_up;
    c.z_scale = z_scale;
    c.z_offset = z_offset;
    return render_add_camera(&c, id);
}

void native_draw_stats(NativeDrawStats *stats) {
    *stats = bridge_stats;
}
