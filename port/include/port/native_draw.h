/* What the game's patched draw functions say to the native renderer (docs/render/BRIDGE.md: which says what).
 *
 * The arguments are the game's own numbers: GS register values, places in 1/16 pixel, its matrices, its model files'
 * bytes as they lie in memory. None is a type of the game's, so this side does not change with the game's headers.
 * Everything here returns at once when the native renderer is off, and reads what it is given only during the call.
 * One thread draws. */
#ifndef PORT_NATIVE_DRAW_H
#define PORT_NATIVE_DRAW_H

#include <stddef.h>
#include <stdint.h>

#include "port/native.h"

typedef const float (*NativeMatrix)[4]; /* four columns of x y z w: a sceVu0FMATRIX */

/* ---- The frame ---- */

/* Display_SwapBuffers: what was drawn since the last begin is a frame; the next starts with this clear
 * colour (RGBAQ) and the TEST that the draw environment sets in context 1. half_line: the frame is drawn half a line up
 * (sceGsSetHalfOffset), which only compared pictures follow.
 * Anything drawn between the end and the begin is lost, as on the PS2. */
void native_frame_end(void);
/* All of the frame is drawn, and the game waits for the vblank that will show it: a picture may have it already. */
void native_frame_done(void);
void native_frame_begin(uint64_t clear_rgbaq, uint64_t test, int half_line);
/* Vram_BackupFrame: the frame so far is kept; a texture at block 0x1180 is it from now on. */
void native_frame_backup(void);
/* Vram_RestoreFrame: the kept frame drawn over all of this one. */
void native_frame_restore(void);

/* ---- GS state, for each of the two contexts (1; anything else is 2, as in GsState_SetAlpha) ---- */

void native_alpha(int context, uint64_t alpha);
void native_test(int context, uint64_t test);
void native_fog_colour(int red, int green, int blue);

/* Keeps ALPHA and TEST of both contexts, and gives them back (one deep). */
void native_state_push(void);
void native_state_pop(void);

/* ---- Texture memory ---- */

/* sceGsExecLoadImage, sceGsExecStoreImage, GsVram_CopyRect: places in 256-byte blocks, widths in 64 pixels. */
void native_upload(int block, int width_64, int format, int x, int y, int width, int height, const void *data);
void native_download(int block, int width_64, int format, int x, int y, int width, int height, void *data);
void native_copy(int src_block, int src_width_64, int src_x, int src_y, int dst_block, int dst_width_64, int dst_x,
                 int dst_y, int format, int width, int height);

/* GsVram_ShiftDown and the like: what the texture at a block shows has moved round by so much of its size, right and
 * down, since the last frame. After the uploads that moved it. */
void native_scrolled(int block, float right, float down);

/* ---- Cameras ---- */

/* The world's: world to eye (D_001FF180) and the view-screen matrix (D_001FF100), wherever the game multiplies them
 * into world_view_matrix. */
void native_camera(NativeMatrix view, NativeMatrix screen);
/* How many times wider and higher than the PS2's the view is, by the player's settings; 1 when pictures are compared. */
float native_view_widening(void);
float native_view_heightening(void);
/* How many times as far as the game's own the stage is drawn; 1 when pictures are compared. */
float native_draw_distance(void);
/* While on, nothing the game draws is seen (another draw stands for it). */
void native_quiet(int on);
/* The next frame of the world does not follow from the ones before: a stage begins. */
void native_camera_cut(void);

/* ---- Models ---- */

/* Which whole parts native_strips_colour leaves out, as its four drawers differ in that. */
enum {
    NATIVE_LEAVES_NONE,    /* Model_DrawTexturedStrips, Model_DrawOpaqueTexturedStrips */
    NATIVE_LEAVES_FOGGED,  /* Model_DrawFoggedStrips, Model_DrawOpaqueFoggedStrips: one wholly beyond the fog's end */
    NATIVE_LEAVES_OUTSIDE, /* Model_DrawProjectedStrips: one with no vertex on the picture or close to it */
};

typedef struct {
    const char *tag;      /* who draws: a string that stays */
    const void *owner;    /* the thing drawn, the same from frame to frame: the ModelInstance, the Particle */
    uint32_t life;        /* changes when `owner` is used again for another thing */
    uint32_t pass;        /* tells apart several draws of one owner in a frame */
    int context;
    uint32_t part_count;  /* the parts of the model's file */
    const float *const *bones; /* for each part its 16-number matrix; NULL: hidden */
    NativeMatrix world;   /* applied after the bones'; NULL: they are in the world already */
    NativeMatrix light, colours; /* the light matrix and the colour matrix; NULL for draws without light */
    float fog[2];         /* fog_near and fog_far: F = [0] + [1] / w */
    const float *point_light;  /* place and radius, or NULL */
    const float *point_colour;
    float z_bias;         /* what the draw adds to its matrix's [3][2] */
    int leaves;           /* NATIVE_LEAVES_*; native_strips_lit always leaves out those outside */
} NativeModel;

/* The draw packet of an OMD model (omd_packet_end) with its slots (omd_slots): ModelPacket_SendToVu1 and its kin. */
void native_packet(const NativeModel *model, const void *slots, const void *packet);

/* One part of a TP2 or OP2 model, as ModelPartDef has it. */
typedef struct NativePart {
    const void *strips; /* ModelStripHeader, each followed by its ModelStripVertex records */
    uint32_t strip_count;
    const float (*verts)[4];
    uint32_t vert_count;
    const float (*norms)[4];
    uint32_t norm_count;
    /* an OP2 model's: the first so many follow the bone `link` instead of the part's own (0: none) */
    uint32_t link_verts, link_norms;
    const float *link; /* its matrix */
} NativePart;

/* Where the game's side collects a model's parts before it says them. As many as the renderer takes bones; the largest
 * model of the game has 286. */
#define NATIVE_MOST_PARTS 512
extern const float *native_part_bones[NATIVE_MOST_PARTS];
extern NativePart native_parts[NATIVE_MOST_PARTS];
extern uint8_t native_shines[NATIVE_MOST_PARTS];
/* Memory for port/game/wide_view.c, cleared at first and always the same: not the game's, so in no save state. */
void *native_memory(size_t size);

/* What the strip functions do to a strip's own PRIM bits. */
#define NATIVE_PRIM_TEXTURE 0x10u
#define NATIVE_PRIM_FOG 0x20u
#define NATIVE_PRIM_BLEND 0x40u

/* Model_DrawLitTexturedStrips. */
void native_strips_lit(const NativeModel *model, const NativePart *parts, uint32_t prim_set);
/* Model_DrawEnvironmentMappedStrips: as the one above, and over each part whose `shines` is not 0 what it reflects of
   tex0, before the next part. The eye's direction is worked out here. */
void native_strips_environment(const NativeModel *model, const NativePart *parts, uint32_t prim_set, uint64_t tex0,
                               const uint8_t *shines);
/* Model_DrawTexturedStrips and its three kin, Model_DrawProjectedStrips: one colour, 0 to 255. */
void native_strips_colour(const NativeModel *model, const NativePart *parts, const float colour[4], uint32_t prim_clear,
                          uint32_t prim_set);
/* Model_DrawSkyStrips. The matrices are in the eye's space; the picture is moved up by y_offset lines. */
void native_strips_sky(const NativeModel *model, const NativePart *parts, NativeMatrix screen, const float colour[4],
                       uint32_t prim_set, int y_offset);
/* ModelShadow_ProjectOntoSurface: `parts` are the receiver's; `to_caster` takes the world to the caster's space. */
void native_strips_shadow(const NativeModel *model, const NativePart *parts, NativeMatrix to_caster, float scale,
                          uint64_t tex0);

/* ---- 2D ---- places as SpriteVertex has them: x, y in 1/16 pixel from the GS's 0, z, and a fourth not used */

/* `prim` is the GIF tag's second word; without its TME bit there is no texture (uv may be NULL). */
void native_sprite(const char *tag, const int32_t colour[4], const int32_t verts[2][4], uint64_t tex0,
                   const float uv[4], uint32_t prim, int nearest);
/* Triangles, a strip or a fan, as prim says. uv: s, t for each corner. */
void native_polygon(const char *tag, const int32_t (*colours)[4], const int32_t (*verts)[4], uint32_t count,
                    uint64_t tex0, const float (*uv)[2], uint32_t prim, int nearest);
/* One of the menus' points. */
void native_point(const char *tag, const int32_t colour[4], const int32_t vert[4], uint32_t prim);
/* Screen_DrawLetterbox: the black bars, so many lines high, of a scene whose camera is led. In a picture wider than 16:9
 * the sides get bars too, that come in as those do; and the frame is seen with the game's own field of view. */
void native_scene_bars(int top, int bottom);
/* The 2D from here on is at places of the world as the game's own view shows them: it follows the field of view. */
void native_in_world(int on);
/* Where the 2D from here on belongs when the picture is wider than 4:3: -1 its left edge, 0 the middle, 1 the right. */
void native_anchor(int side);
/* How much of the 2D from here on is seen, 0 to 1: of what is blended by its alpha, as all of the HUD is. */
void native_fade(float share);
/* The 2D from here on is drawn over the picture's whole width: a menu's dimming of all that is behind it. */
void native_whole_width(int on);

/* ---- For the developers ---- */

typedef struct {
    uint32_t models, triangles;      /* kept now */
    uint64_t made, hashed_bytes;     /* since the start */
    uint32_t draws, dropped;         /* since the start; dropped: could not be drawn (it is said why) */
    uint32_t mended;                 /* vertices whose place or normal was past their list */
    /* with the checks on */
    uint32_t unloaded; /* draws with a texture where nobody has loaded one */
    uint32_t changed;  /* draws of a model whose data is not what it was at its last draw */
} NativeDrawStats;
void native_draw_stats(NativeDrawStats *stats);
/* Turns the checks that cost time on: each texture's memory is known to have been loaded, and which models' data the
 * game changes in place, by tag. The first of each is logged; the list is native_say_changes. */
void native_checks(int on);
void native_say_changes(void);

#endif
