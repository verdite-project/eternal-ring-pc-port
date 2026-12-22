/* From Holyland (github.com/verdite-project/holyland), which has it from Verdite1.
   The screen shaders: the picture drawn into the window as a CRT or an old screen shows it, by the native renderer
   (port/render/screen.h). In settings.json: graphics.screen_shader and what follows it (docs/SETTINGS.md). */
#ifndef PORT_SCREEN_LOOK_H
#define PORT_SCREEN_LOOK_H

enum {
    PORT_SCREEN_OFF,         /* the picture as it is */
    PORT_SCREEN_SCANLINES,   /* dark gaps between the lines, the picture otherwise as drawn */
    PORT_SCREEN_CRT,         /* Timothy Lottes' CRT (public domain): a flat tube, an aperture grille */
    PORT_SCREEN_CRT_CURVED,  /* the same on a curved tube, a shadow mask */
    PORT_SCREEN_CRT_HYLLIAN, /* Hyllian's CRT (MIT): beams that widen with brightness, a phosphor mask (PORT_CRT_MASK_) */
    PORT_SCREEN_RETRO,       /* pixels, colour depth, dithering, tint, a tape's faults: every part its own setting */
    PORT_SCREEN_COUNT
};

/* How Retro splits a value between two of the colour depth's levels, a cell of the pattern to a block of the picture */
enum {
    PORT_RETRO_DITHER_NONE,   /* each colour the nearest level */
    PORT_RETRO_DITHER_BAYER2, /* a 2 x 2 ordered pattern */
    PORT_RETRO_DITHER_BAYER4, /* 4 x 4, the usual one */
    PORT_RETRO_DITHER_BAYER8, /* 8 x 8: finer, for smooth skies */
    PORT_RETRO_DITHER_NOISE,  /* a grain, no grid */
    PORT_RETRO_DITHER_COUNT
};

/* Retro's tints, over the (usually grey) picture */
enum {
    PORT_RETRO_TINT_NONE,
    PORT_RETRO_TINT_SEPIA,
    PORT_RETRO_TINT_GREEN, /* a green phosphor screen */
    PORT_RETRO_TINT_AMBER, /* an amber monitor */
    PORT_RETRO_TINT_COLD,  /* a little blue */
    PORT_RETRO_TINT_PURPLE,
    PORT_RETRO_TINT_BLUE,
    PORT_RETRO_TINT_RED,
    PORT_RETRO_TINT_PINK,
    PORT_RETRO_TINT_COUNT
};

/* Hyllian's phosphors, in window pixels: the plain ones suit 1080 lines, the 4K ones are larger, so that they still show
   at 2160 */
enum {
    PORT_CRT_MASK_NONE,
    PORT_CRT_MASK_APERTURE, /* vertical stripes */
    PORT_CRT_MASK_APERTURE_4K,
    PORT_CRT_MASK_SLOT, /* stripes in staggered slots */
    PORT_CRT_MASK_SLOT_4K,
    PORT_CRT_MASK_DOT, /* a delta of dots */
    PORT_CRT_MASK_DOT_4K,
    PORT_CRT_MASK_TV, /* a television's shadow mask */
    PORT_CRT_MASK_COUNT
};

/* Retro's parts, in the units its shader works in */
typedef struct {
    float pixels;        /* game pixels a block is wide and tall, 1 to 8 */
    float bits;          /* bits a colour channel, 1 to 8 */
    float dither;        /* PORT_RETRO_DITHER_ */
    float dither_amount; /* 0 to 1 */
    float gray;          /* 0 or 1 */
    float tint;          /* PORT_RETRO_TINT_ */
    float gamma;         /* 0.5 to 2, 1 the picture's; as contrast */
    float contrast;
    float saturation; /* 0 to 2, 1 the picture's */
    float scanlines;  /* 0 to 1 */
    float curvature;  /* 0 or 1 */
    float vignette;   /* 0 to 1 */
    float brightness; /* 1 to 2 */
    /* a tape's faults */
    float vhs_chroma; /* game pixels the colour comes apart, 0 to 8 */
    float vhs_wobble; /* the rest 0 to 1: every line's sway */
    float vhs_noise;  /* grain and specks */
    float vhs_cut;    /* the tracking band */
    float vhs_slip;   /* the picture's jump */
    float vhs_bars;   /* the ragged strip along the bottom */
} PortRetroLook;

typedef struct {
    int shader; /* PORT_SCREEN_ */
    /* Hyllian's own */
    int mask; /* PORT_CRT_MASK_ */
    int curvature;
    float scanlines;  /* 0 to 1 */
    float brightness; /* 1 to 2 */
    PortRetroLook retro;
} PortScreenLook;

#endif
