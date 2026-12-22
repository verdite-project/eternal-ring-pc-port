/* What the bridge's files share: the GS state as the game last set it, and the frame's cameras. */
#ifndef GAME_RENDER_BRIDGE_H
#define GAME_RENDER_BRIDGE_H

#include "port/native.h"
#include "port/native_draw.h"
#include "render.h"

/* A PRIM register's bits. */
enum {
    PRIM_TYPE = 7,
    PRIM_POINT = 0,
    PRIM_LINE = 1,
    PRIM_LINES = 2,
    PRIM_TRIANGLE = 3,
    PRIM_STRIP = 4,
    PRIM_FAN = 5,
    PRIM_SPRITE = 6,
    PRIM_SMOOTH = 0x08,   /* IIP: colours between the corners; else the last corner's */
    PRIM_TEXTURED = NATIVE_PRIM_TEXTURE, /* TME */
    PRIM_FOG = NATIVE_PRIM_FOG,
    PRIM_BLEND = NATIVE_PRIM_BLEND,
    PRIM_CONTEXT_2 = 0x200
};

typedef struct {
    RenderBlend blend;
    float fix;
    RenderHoles holes;
    RenderDepth depth;
    bool depth_write;
    bool nothing; /* the test lets no pixel through */
} BridgeState;

/* The state a primitive is drawn with in a context (1 or 2). */
BridgeState bridge_state(int context, uint32_t prim);
/* The same from the registers themselves. */
BridgeState bridge_state_of(uint64_t alpha, uint64_t test, uint32_t prim);

/* 1 between native_frame_begin and native_frame_end; else a draw is lost, and says so once a run. */
int bridge_drawing(const char *tag);
uint32_t bridge_frame_number(void);
/* This frame's camera of the world; false before the game has set one. */
bool bridge_world_camera(RenderCameraId *id);
/* The place of its eye, and its matrix. */
const float (*bridge_view(void))[4];
const RenderCamera *bridge_camera(void);
/* A camera made of a view-screen matrix, for a draw in the eye's own space. */
RenderCameraId bridge_eye_camera(NativeMatrix screen, float z_scale, float z_offset, float lines_up, uint64_t id);
void bridge_camera_numbers(NativeMatrix screen, RenderCamera *camera);

/* The texture a TEX0 names; a copy of the frame when it lies in the frame buffers (*of_frame: its own size is then
 * 640x224 whatever TEX0 says). */
RenderTexture bridge_texture(const char *tag, uint64_t tex0, bool *of_frame);

void bridge_models_end_frame(void);
/* The renderer has started again: every mesh it had is gone. */
void bridge_models_lost(void);
/* ... and so is the kept frame of a loaded state: given to it again. */
void bridge_state_lost(void);

extern NativeDrawStats bridge_stats;
extern int bridge_checks;
/* With the checks on: a draw's data at an address, and its hash now. */
void bridge_check_change(const char *tag, const void *data, uint64_t key);

#endif
