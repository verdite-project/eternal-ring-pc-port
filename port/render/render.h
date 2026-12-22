/* What the game's draw functions call to draw (docs/render/DESIGN.md).
 *
 * A frame is a list, built between render_frame_begin and render_frame_end in the order of the calls, and that order
 * is the drawing order. Nothing is drawn while it is built. All pointers are read during the call only.
 *
 * Units are the PS2's: matrices are the game's sceVu0FMATRIX (four columns of x y z w); screen places are pixels of
 * its 640x224 picture from the top left; colours are 0 to 255 with 128 as 1.0 where they multiply a texture; Z is the
 * GS's, 0 to 2^24, larger is nearer.
 *
 * Nothing here is a type of the game's, so that the game's code and the renderer can change apart from each other.
 *
 * One thread builds frames and calls everything here, but for render_show, which any one other thread may call beside it
 * (docs/render/DESIGN.md, "Pictures between game frames"). */
#ifndef PORT_RENDER_H
#define PORT_RENDER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../include/port/screen_look.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RENDER_SCREEN_W 640
#define RENDER_SCREEN_H 224
#define RENDER_MAX_BONES 1024

typedef uint32_t RenderTexture; /* 0: no texture (white) */
typedef uint32_t RenderMesh;    /* 0: none */
typedef uint32_t RenderCameraId;

/* ---- Start, stop, settings ---- */

typedef struct {
    void *sdl_window;  /* an SDL_Window made with SDL_WINDOW_VULKAN, or NULL to draw headless */
    bool window_nowhere; /* tests: with no sdl_window, one that no screen shows, 640x480, where the driver can */
    bool validation;   /* turn on Vulkan's validation layer if it is there */
    const char *gpu;   /* part of a GPU's name to choose it by, or NULL */
    void (*log)(const char *line); /* NULL: stderr; from any thread */
    double (*now)(void);           /* the host's clock in seconds, for render_show; NULL if it is not called */
} RenderConfig;

typedef struct {
    int width, height;   /* the picture drawn; 0: 640x448, or the window's size */
    float aspect;        /* the picture's shape; 0: 4:3 */
    float side_area;     /* the widest that what is anchored to the sides stands apart, as a shape; 0: at the edges */
    float fov_scale;     /* the tangent of half the view over the game's own; 0: 1 */
    int anisotropy;      /* 1 (off), 2, 4, 8, 16: the 3D's textures, with mipmaps */
    int samples;         /* 1 (off), 2, 4, 8: multisampled edges; the most the GPU has up to that */
    bool vsync;
    bool adaptive_sync;  /* the screen waits for the pictures (FreeSync, G-Sync), which must come a little slower than it
                            can refresh: vsync's place in either case */
    float sharpening;    /* of the picture as the window shows it: 0 (off) to 1. Not with a screen shader */
    PortScreenLook screen; /* the picture as an old screen shows it, in the window (render_read_window too) */
    bool bent_textures;  /* people's and effects' textures bend as on the PS2 (RenderInstance.flat_texture) */
    bool strict;         /* the PS2's own sampling, for comparing: see DESIGN.md. Sets 640x224 */
    bool tags;           /* developers: each draw in its tag's colour, to see which of the game's draws a pixel is */
} RenderSettings;

bool render_init(const RenderConfig *config);
void render_shutdown(void);
void render_set_settings(const RenderSettings *settings);
/* How much further out than the PS2's the picture's left and right edges are: what the game's culling widens by. */
float render_view_widening(void);
/* The same for its top and bottom edges: 1 but for a changed field of view. */
float render_view_heightening(void);

/* The window's size in pixels, from the thread that owns it, when it may have changed; 0 when it is minimised. */
void render_window_size(int width, int height);

/* ---- Textures ---- */

/* Texels in memory, RGBA with alpha as the GS has it (128 is 1.0, 255 a hole). The same content gives the same texture,
 * kept until render_texture_forget or render_shutdown. */
RenderTexture render_texture_rgba(const uint32_t *texels, int width, int height);
/* Kept no longer: its memory is free some seconds after a frame last drew it. */
void render_texture_forget(RenderTexture texture);

/* The same for a movie's picture, of which there is a new one every time: good for the frame it is drawn in, not looked
 * for among the others, without mipmaps. All alpha is 128 or less. The images are used again and again. */
RenderTexture render_texture_picture(const uint32_t *texels, int width, int height);

/* The PS2's texture memory, kept on the CPU only to decode textures from (texmem.h). Blocks and buffer widths are the
 * GS's (256 bytes; 64 pixels). */
void render_texmem_upload(int block, int buffer_width, int format, int x, int y, int width, int height,
                          const void *data);
void render_texmem_copy(int src_block, int src_width, int src_x, int src_y, int dst_block, int dst_width, int dst_x,
                        int dst_y, int format, int width, int height);
void render_texmem_download(int block, int buffer_width, int format, int x, int y, int width, int height, void *data);
/* All of it 0 and never loaded, as at the start. */
void render_texmem_clear(void);
/* False if some of a TEX0's texture or palette is where nothing was ever loaded (developers). */
bool render_texmem_loaded(uint64_t tex0);
/* The texture a TEX0 value names as memory is now. Good for this frame, and as long as a mesh has it; ask again for the
 * next frame (cheap when nothing changed). 0 if the format is not known. */
RenderTexture render_texture_tex0(uint64_t tex0);

/* The frame as drawn so far, as a texture 640x224 in size. Good until the next frame begins. */
RenderTexture render_capture(void);
/* The capture made last, in this frame or an earlier one: what the ring menu draws its background from. */
RenderTexture render_last_capture(void);

/* The game moved the picture at `block` in texture memory by that share of its size, right and down, round its edges (the
 * way it makes water run): pictures between two frames show it part of the way. Textures asked for in this frame. */
void render_texmem_scrolled(int block, float right, float down);

/* ---- Save states (docs/SAVE_STATES.md) ---- */

/* The texture memory given to `bytes` piece by piece, which copies it out, or in when a state is loaded. */
void render_texmem_state(void (*bytes)(void *user, void *data, size_t size), void *user);
/* What render_last_capture shows, of the size of render_picture_size, alpha 128: also when the capture was asked for in
 * the frame now being built. False if there is none. */
bool render_read_last_capture(uint32_t *pixels, int width, int height);

/* ---- Meshes ---- */

typedef struct {
    float position[3];
    float normal[3];
    float uv[3];     /* s, t, q */
    float colour[4]; /* 0 to 255, 128 as 1.0 for alpha */
    uint16_t bone;        /* what moves the position */
    uint16_t normal_bone; /* what turns the normal: at a joint they can be two */
} RenderVertex;

typedef struct {
    uint32_t first_index, index_count;
    RenderTexture texture;
    bool nearest;
    bool decal; /* the texture's colour as it is, whatever the light */
} RenderMeshPart;

/* Triangles: three indices each. */
RenderMesh render_mesh_create(const RenderVertex *vertices, uint32_t vertex_count, const uint32_t *indices,
                              uint32_t index_count, const RenderMeshPart *parts, uint32_t part_count);
/* New vertices for a mesh that keeps its shape (a packet edited in place). Frames already ended keep the old ones. */
void render_mesh_update(RenderMesh mesh, const RenderVertex *vertices, uint32_t vertex_count);
void render_mesh_set_texture(RenderMesh mesh, uint32_t part, RenderTexture texture);
void render_mesh_destroy(RenderMesh mesh);

/* ---- A frame ---- */

typedef struct {
    uint8_t clear[3];
    uint8_t fog_colour[3];
    float step_seconds; /* the game time from the frame before to this one; 0: 1/60 */
    bool game_fov;      /* see render_use_game_fov */
    bool half_line;     /* strict only: a field that sceGsSetHalfOffset moves up by half a line */
    double at;          /* when its step was due, on RenderConfig.now's clock */
} RenderFrameInfo;

void render_frame_begin(const RenderFrameInfo *info);
void render_frame_end(void);
/* How far the mouse had turned the view right and up when the game made this frame, in radians since the start: what it
 * has taken of RenderShow.hand. follows: the view is the player's, and a hand that has moved on since turns it. */
void render_frame_hand(const double hand[2], bool follows);
/* The frame being built does not go on from the one before it: another place, another time. */
void render_frame_cut(void);
/* The fog's colour from here on (the game changes it inside a frame). */
void render_set_fog_colour(uint8_t red, uint8_t green, uint8_t blue);
/* The frame being built is seen with the game's field of view, whatever the settings'. */
void render_use_game_fov(void);
/* Black over the sides of a picture wider than `aspect`: `in` is how much of that, 0 to 1. Its place is found when the
 * picture is drawn, whose shape may be another than when the frame was built. */
void render_side_bars(float aspect, float in);

/* x = centre[0] + focal[0] X / W, y likewise, Z = z_scale / W + z_offset, with (X, Y, W) = view * point. */
typedef struct {
    float view[4][4]; /* turn and move only */
    float focal[2];   /* 512, 256 */
    float centre[2];  /* 320, 112 */
    float z_scale;    /* 16777471 */
    float z_offset;   /* -256 */
    bool fixed_shape; /* not widened by the field of view (the first-person weapon) */
    bool cut;         /* not a movement from the frame before */
} RenderCamera;

RenderCameraId render_add_camera(const RenderCamera *camera, uint64_t id);

typedef enum {
    RENDER_OPAQUE,
    RENDER_OVER,     /* Cs As + Cd (1 - As) */
    RENDER_ADD,      /* Cd + Cs As */
    RENDER_ADD_FIX,  /* Cd + Cs fix */
    RENDER_SUBTRACT, /* Cd - Cs As */
    RENDER_MIX_FIX   /* Cs (1 - fix) + Cd fix */
} RenderBlend;

typedef enum {
    RENDER_HOLES_CUT,       /* alpha 255 draws nothing: the game's TEST 0x70FF5 */
    RENDER_HOLES_DRAWN,     /* no test */
    RENDER_HOLES_KEEP_DEPTH /* alpha 255 draws its colour and leaves Z alone */
} RenderHoles;

typedef enum { RENDER_DEPTH_GREATER, RENDER_DEPTH_GEQUAL, RENDER_DEPTH_ALWAYS } RenderDepth;

typedef struct {
    RenderBlend blend;
    float fix; /* 1.0 is the GS's 0x80 */
    RenderHoles holes;
    RenderDepth depth;
    bool depth_write;
    bool fog;
} RenderState;

typedef enum {
    RENDER_SHADE_LIT,         /* (ambient + lights) * vertex colour, and the point light */
    RENDER_SHADE_VERTEX,      /* the vertex colour */
    RENDER_SHADE_FLAT,        /* the instance's tint */
    RENDER_SHADE_ENVIRONMENT, /* as _LIT, alpha half the fog's F, uv from the eye's reflection (environment_eye) in
                                 the vertex's own normal, which its uv holds: `normal` is for the light */
    RENDER_SHADE_PROJECTED    /* tint; uv = projection * world place: the shadow blob */
} RenderShade;

typedef struct {
    float direction[4][4]; /* the game's light matrix: a normal in the world to three brightnesses */
    float colour[4][4];    /* three colours, then the ambient */
} RenderLights;

/* What a thing on the screen is, so that it can be found in the frame before. */
typedef struct {
    uint64_t owner;      /* the game's object: its address or slot, with a count that changes when it is used again */
    uint32_t part, pass; /* which of its draws */
} RenderId;

/* What a thing goes along with, in pictures between two frames and when the hand turns the view. */
typedef enum {
    RENDER_IN_WORLD,     /* nothing: it stands or moves in the world */
    RENDER_WITH_VIEW,    /* the world's camera (id RENDER_WORLD_CAMERA): the weapon in the player's hand */
    RENDER_ROUND_THE_EYE /* its bones are in the eye's space, but it only comes with the eye and does not turn with it: the
                            sky */
} RenderFollows;
#define RENDER_WORLD_CAMERA 1

typedef struct {
    RenderId id;
    RenderFollows follows;
    RenderMesh mesh;
    RenderCameraId camera;
    const float (*bones)[4][4]; /* bone to world */
    uint32_t bone_count;
    const uint8_t *hidden_bones; /* NULL, or one byte a bone: not 0 leaves its triangles out */
    RenderState state;
    RenderShade shade;
    const RenderLights *lights; /* RENDER_SHADE_LIT */
    float tint[4];              /* _LIT, _VERTEX, _ENVIRONMENT: multiplies, 1.0 as it is. _FLAT, _PROJECTED: the
                                   colour itself, 0 to 255 */
    float point_light[4];       /* world place, radius; radius 0: none */
    float point_colour[3];
    float fog[2];               /* F = fog[0] + fog[1] / W; 255 none */
    bool fog_from_vertex;       /* F is the vertex's normal[0] instead (not with the lit shades) */
    float z_bias;               /* added to z_scale */
    float z_offset_bias;        /* added to z_offset */
    float projection[4][4];     /* RENDER_SHADE_PROJECTED: world to s and t */
    float environment_eye[3];   /* RENDER_SHADE_ENVIRONMENT: the way to the eye in the mesh's space, length 1 */
    RenderTexture texture;      /* not 0: in place of every part's */
    bool clamp_texture;
    bool flat_texture;          /* the PS2 laid its textures without regard to depth (Q 1), which bends them; here only
                                   with RenderSettings.bent_textures, and in strict pictures */
    bool whole_triangles;       /* a triangle with a corner behind the eye, or far off the picture, is not drawn, as on the
                                   PS2; without this it is cut at the eye. Strict drops them always */
    bool early_near;            /* that rule holds from Z 2^20 on, about 16 units from the eye, not from 1 unit */
    bool cut;
    const char *tag;            /* who draws it: a string that stays */
} RenderInstance;

void render_draw(const RenderInstance *instance);

typedef enum {
    RENDER_ANCHOR_MIDDLE,  /* in the 4:3 middle */
    RENDER_ANCHOR_LEFT,    /* moved with the picture's left edge */
    RENDER_ANCHOR_RIGHT,
    RENDER_ANCHOR_WORLD,   /* at a place of the world as the game's field of view shows it: moved as the settings' does */
    RENDER_ANCHOR_SIDES,   /* render_side_bars' own */
    RENDER_ANCHOR_STRETCH  /* over the picture's whole width; quads that reach from 0 to 640 do so themselves */
} RenderAnchor;

typedef struct {
    float x, y;
    float s, t, q; /* over the texture's size: 0 to 1; q 1 for a flat quad */
    uint8_t colour[4];
} RenderPoint2d;

typedef struct {
    RenderTexture texture;
    bool nearest;
    bool clamp_texture;
    bool smooth;           /* sharper and smoother than bilinear where the texture is drawn larger (Catmull-Rom), and
                              nothing of the texture around the part shown; `nearest` then counts in strict pictures only */
    RenderBlend blend;
    float fix;
    bool cut_holes;
    RenderAnchor anchor;
    const char *tag;
} RenderStyle2d;

/* Two corners: top left and bottom right; the second's colour is used, as the GS's sprites do. */
void render_sprite(const RenderStyle2d *style, const RenderPoint2d corners[2]);
/* Triangles, or a strip of them. */
void render_triangles(const RenderStyle2d *style, const RenderPoint2d *points, uint32_t count, bool strip);

/* ---- Pictures ---- */

/* Draws the frame ended last at time t: 1 is the frame itself, less is between the frame before and it. To the window if
 * there is one. False if there was nothing to draw or the window is not to be drawn to now. */
bool render_present(float t);
/* The same into memory: RGBA, rows from the top, alpha 255. Waits for the GPU. */
bool render_read_picture(float t, uint32_t *pixels, int width, int height);
/* A picture for a moment of the host's clock, to the window (or, without one, only drawn): the game as it was a little more
 * than a step before `when`, between the two frames on either side of that. Before the first frame's time or after the
 * newest's it stands still. */
typedef struct {
    double when;    /* when it will be seen; 0: the newest frame as it is */
    bool has_hand;
    double hand[2]; /* render_frame_hand's as it is by then */
} RenderShow;
typedef enum {
    RENDER_SHOWN,
    RENDER_NOTHING_SHOWN, /* no frame yet, or no window to draw to now */
    RENDER_LOST           /* the graphics device is gone: render_restart */
} RenderShown;
/* May wait for the screen and the GPU, a tenth of a second at the most. */
RenderShown render_show(const RenderShow *show);
/* Whether the window shows every picture it is given, one a refresh, rather than the newest. */
bool render_window_queues(void);
/* Starts again on the same window after RENDER_LOST, with nothing else in render_* running; on `gpu` (a name, which has to
 * stay), or NULL for the same as before. Texture memory is as it was; meshes, textures and frames are gone. False: it does
 * not start; another may, by calling this again. */
bool render_restart(const char *gpu);
/* What the graphics card did when it was lost, for "The graphics card ...": to be asked before render_restart. */
const char *render_lost_to(void);
bool render_lost_for_memory(void);
bool render_lost_to_itself(void); /* neither memory nor the window: the card or its driver */
/* Whether this machine draws at all, and does not only say that it can: a picture as play draws them (the settings' size
 * and samples, the 2D and the 3D), looked at and forgotten; and every pipeline is made. Before the first frame of the
 * game's, or after render_restart. False: render_restart or render_shutdown. */
bool render_draws(void);
/* The GPU in use and its driver's version. */
void render_gpu(char *out, size_t size);
/* Developers: what the last render_show drew. */
typedef struct {
    uint64_t frame; /* counted from 1 */
    float t;
    double at;      /* the game's time it shows */
    double behind;  /* `when` less that */
    float eye[3], ahead[3]; /* the world's camera: its place and the way it looked */
    float turn[2];          /* of that, the hand's turn added to the frames' own */
    double cpu_seconds;    /* to draw it, without the waits */
    double gpu_seconds;    /* the GPU's own, for the last picture that it has finished, a screen shader with it; 0: not known */
} RenderShowing;
void render_showing(RenderShowing *showing);

/* The picture's size as the settings have it. */
void render_picture_size(int *width, int *height);

typedef struct {
    uint32_t instances, quads, draw_calls, passes, triangles, textures, meshes;
    uint32_t paired, cut, unpaired;  /* instances of the last picture between */
    uint32_t validation_messages;
    uint64_t gpu_memory;
    double gpu_seconds;     /* RenderShowing's */
    double gpu_shader_seconds; /* of them, the screen shader's or the sharpening's */
    uint32_t gpu_pictures;  /* how many have been timed so far */
} RenderStats;

void render_stats(RenderStats *stats);
/* The GPU in use, and (also when none started) the names of all that could be: returns how many there are, fills in at most `room`. */
const char *render_gpu_name(void);
bool render_gpu_is_the_processors(void); /* not a card of its own */
uint32_t render_gpus(const char **names, uint32_t room);

typedef struct {
    const char *tag;
    uint8_t colour[3];
    uint32_t draws;
} RenderTag;

/* The tags in the frame ended last, with the colours that settings.tags shows them in. Returns how many there are;
 * fills in at most `room`. */
uint32_t render_tags(RenderTag *tags, uint32_t room);

#ifdef __cplusplus
}
#endif
#endif
