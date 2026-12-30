#ifdef EMU09_SDL

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#include "sdl_display.h"
#include "vdg.h"
#include "keyboard.h"

/* ---- CoCo internal character set (8x12 pixel glyphs) ---- */

/*
 * 64 characters: @, A-Z, [, \, ], ^, _, SPACE, !-?
 * Each character is 12 bytes (12 rows of 8 pixels, MSB=left).
 * Based on the MC6847 internal character generator ROM.
 */
static const uint8_t coco_font[64][12] = {
    /* 0x00: @ */
    {0x00,0x3C,0x42,0x5A,0x56,0x5C,0x40,0x3E,0x00,0x00,0x00,0x00},
    /* 0x01: A */
    {0x00,0x18,0x24,0x42,0x7E,0x42,0x42,0x42,0x00,0x00,0x00,0x00},
    /* 0x02: B */
    {0x00,0x7C,0x42,0x7C,0x42,0x42,0x42,0x7C,0x00,0x00,0x00,0x00},
    /* 0x03: C */
    {0x00,0x3C,0x42,0x40,0x40,0x40,0x42,0x3C,0x00,0x00,0x00,0x00},
    /* 0x04: D */
    {0x00,0x78,0x44,0x42,0x42,0x42,0x44,0x78,0x00,0x00,0x00,0x00},
    /* 0x05: E */
    {0x00,0x7E,0x40,0x7C,0x40,0x40,0x40,0x7E,0x00,0x00,0x00,0x00},
    /* 0x06: F */
    {0x00,0x7E,0x40,0x7C,0x40,0x40,0x40,0x40,0x00,0x00,0x00,0x00},
    /* 0x07: G */
    {0x00,0x3C,0x42,0x40,0x4E,0x42,0x42,0x3C,0x00,0x00,0x00,0x00},
    /* 0x08: H */
    {0x00,0x42,0x42,0x7E,0x42,0x42,0x42,0x42,0x00,0x00,0x00,0x00},
    /* 0x09: I */
    {0x00,0x3E,0x08,0x08,0x08,0x08,0x08,0x3E,0x00,0x00,0x00,0x00},
    /* 0x0A: J */
    {0x00,0x02,0x02,0x02,0x02,0x42,0x42,0x3C,0x00,0x00,0x00,0x00},
    /* 0x0B: K */
    {0x00,0x44,0x48,0x50,0x60,0x50,0x48,0x44,0x00,0x00,0x00,0x00},
    /* 0x0C: L */
    {0x00,0x40,0x40,0x40,0x40,0x40,0x40,0x7E,0x00,0x00,0x00,0x00},
    /* 0x0D: M */
    {0x00,0x42,0x66,0x5A,0x42,0x42,0x42,0x42,0x00,0x00,0x00,0x00},
    /* 0x0E: N */
    {0x00,0x42,0x62,0x52,0x4A,0x46,0x42,0x42,0x00,0x00,0x00,0x00},
    /* 0x0F: O */
    {0x00,0x3C,0x42,0x42,0x42,0x42,0x42,0x3C,0x00,0x00,0x00,0x00},
    /* 0x10: P */
    {0x00,0x7C,0x42,0x42,0x7C,0x40,0x40,0x40,0x00,0x00,0x00,0x00},
    /* 0x11: Q */
    {0x00,0x3C,0x42,0x42,0x42,0x4A,0x44,0x3A,0x00,0x00,0x00,0x00},
    /* 0x12: R */
    {0x00,0x7C,0x42,0x42,0x7C,0x50,0x48,0x44,0x00,0x00,0x00,0x00},
    /* 0x13: S */
    {0x00,0x3C,0x42,0x40,0x3C,0x02,0x42,0x3C,0x00,0x00,0x00,0x00},
    /* 0x14: T */
    {0x00,0x7F,0x08,0x08,0x08,0x08,0x08,0x08,0x00,0x00,0x00,0x00},
    /* 0x15: U */
    {0x00,0x42,0x42,0x42,0x42,0x42,0x42,0x3C,0x00,0x00,0x00,0x00},
    /* 0x16: V */
    {0x00,0x42,0x42,0x42,0x24,0x24,0x18,0x18,0x00,0x00,0x00,0x00},
    /* 0x17: W */
    {0x00,0x42,0x42,0x42,0x42,0x5A,0x66,0x42,0x00,0x00,0x00,0x00},
    /* 0x18: X */
    {0x00,0x42,0x24,0x18,0x18,0x24,0x42,0x42,0x00,0x00,0x00,0x00},
    /* 0x19: Y */
    {0x00,0x41,0x22,0x14,0x08,0x08,0x08,0x08,0x00,0x00,0x00,0x00},
    /* 0x1A: Z */
    {0x00,0x7E,0x04,0x08,0x10,0x20,0x40,0x7E,0x00,0x00,0x00,0x00},
    /* 0x1B: [ (up arrow on CoCo) */
    {0x00,0x08,0x1C,0x2A,0x08,0x08,0x08,0x08,0x00,0x00,0x00,0x00},
    /* 0x1C: \ (down arrow on CoCo) */
    {0x00,0x08,0x08,0x08,0x08,0x2A,0x1C,0x08,0x00,0x00,0x00,0x00},
    /* 0x1D: ] (left arrow on CoCo) */
    {0x00,0x00,0x10,0x20,0x7E,0x20,0x10,0x00,0x00,0x00,0x00,0x00},
    /* 0x1E: ^ (right arrow on CoCo) */
    {0x00,0x00,0x08,0x04,0x7E,0x04,0x08,0x00,0x00,0x00,0x00,0x00},
    /* 0x1F: _ (underscore) */
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x7E,0x00,0x00,0x00,0x00},
    /* 0x20: SPACE */
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
    /* 0x21: ! */
    {0x00,0x08,0x08,0x08,0x08,0x08,0x00,0x08,0x00,0x00,0x00,0x00},
    /* 0x22: " */
    {0x00,0x24,0x24,0x24,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
    /* 0x23: # */
    {0x00,0x24,0x24,0x7E,0x24,0x7E,0x24,0x24,0x00,0x00,0x00,0x00},
    /* 0x24: $ */
    {0x00,0x08,0x3E,0x48,0x3C,0x12,0x7C,0x10,0x00,0x00,0x00,0x00},
    /* 0x25: % */
    {0x00,0x62,0x64,0x08,0x10,0x26,0x46,0x00,0x00,0x00,0x00,0x00},
    /* 0x26: & */
    {0x00,0x30,0x48,0x30,0x4A,0x44,0x4A,0x34,0x00,0x00,0x00,0x00},
    /* 0x27: ' */
    {0x00,0x08,0x08,0x10,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
    /* 0x28: ( */
    {0x00,0x04,0x08,0x10,0x10,0x10,0x08,0x04,0x00,0x00,0x00,0x00},
    /* 0x29: ) */
    {0x00,0x20,0x10,0x08,0x08,0x08,0x10,0x20,0x00,0x00,0x00,0x00},
    /* 0x2A: * */
    {0x00,0x00,0x08,0x2A,0x1C,0x2A,0x08,0x00,0x00,0x00,0x00,0x00},
    /* 0x2B: + */
    {0x00,0x00,0x08,0x08,0x3E,0x08,0x08,0x00,0x00,0x00,0x00,0x00},
    /* 0x2C: , */
    {0x00,0x00,0x00,0x00,0x00,0x08,0x08,0x10,0x00,0x00,0x00,0x00},
    /* 0x2D: - */
    {0x00,0x00,0x00,0x00,0x3E,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
    /* 0x2E: . */
    {0x00,0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x00,0x00,0x00,0x00},
    /* 0x2F: / */
    {0x00,0x02,0x04,0x08,0x10,0x20,0x40,0x00,0x00,0x00,0x00,0x00},
    /* 0x30: 0 */
    {0x00,0x3C,0x42,0x46,0x5A,0x62,0x42,0x3C,0x00,0x00,0x00,0x00},
    /* 0x31: 1 */
    {0x00,0x08,0x18,0x08,0x08,0x08,0x08,0x3E,0x00,0x00,0x00,0x00},
    /* 0x32: 2 */
    {0x00,0x3C,0x42,0x02,0x0C,0x30,0x40,0x7E,0x00,0x00,0x00,0x00},
    /* 0x33: 3 */
    {0x00,0x3C,0x42,0x02,0x1C,0x02,0x42,0x3C,0x00,0x00,0x00,0x00},
    /* 0x34: 4 */
    {0x00,0x04,0x0C,0x14,0x24,0x7E,0x04,0x04,0x00,0x00,0x00,0x00},
    /* 0x35: 5 */
    {0x00,0x7E,0x40,0x7C,0x02,0x02,0x42,0x3C,0x00,0x00,0x00,0x00},
    /* 0x36: 6 */
    {0x00,0x1C,0x20,0x40,0x7C,0x42,0x42,0x3C,0x00,0x00,0x00,0x00},
    /* 0x37: 7 */
    {0x00,0x7E,0x02,0x04,0x08,0x10,0x10,0x10,0x00,0x00,0x00,0x00},
    /* 0x38: 8 */
    {0x00,0x3C,0x42,0x42,0x3C,0x42,0x42,0x3C,0x00,0x00,0x00,0x00},
    /* 0x39: 9 */
    {0x00,0x3C,0x42,0x42,0x3E,0x02,0x04,0x38,0x00,0x00,0x00,0x00},
    /* 0x3A: : */
    {0x00,0x00,0x18,0x18,0x00,0x18,0x18,0x00,0x00,0x00,0x00,0x00},
    /* 0x3B: ; */
    {0x00,0x00,0x18,0x18,0x00,0x18,0x08,0x10,0x00,0x00,0x00,0x00},
    /* 0x3C: < */
    {0x00,0x04,0x08,0x10,0x20,0x10,0x08,0x04,0x00,0x00,0x00,0x00},
    /* 0x3D: = */
    {0x00,0x00,0x00,0x3E,0x00,0x3E,0x00,0x00,0x00,0x00,0x00,0x00},
    /* 0x3E: > */
    {0x00,0x20,0x10,0x08,0x04,0x08,0x10,0x20,0x00,0x00,0x00,0x00},
    /* 0x3F: ? */
    {0x00,0x3C,0x42,0x04,0x08,0x08,0x00,0x08,0x00,0x00,0x00,0x00},
};

/* Lowercase, which the VDG shows as reversed capitals: codes $00-$1F, as `, a-z, {, |,
 * }, ~, _. Descenders use the rows below the line. */
static const uint8_t lowercase_font[32][12] = {
    /* 0x00: ` */
    {0x00,0x10,0x08,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
    /* 0x01: a */
    {0x00,0x00,0x00,0x3C,0x02,0x3E,0x42,0x3E,0x00,0x00,0x00,0x00},
    /* 0x02: b */
    {0x00,0x40,0x40,0x7C,0x42,0x42,0x42,0x7C,0x00,0x00,0x00,0x00},
    /* 0x03: c */
    {0x00,0x00,0x00,0x3C,0x42,0x40,0x42,0x3C,0x00,0x00,0x00,0x00},
    /* 0x04: d */
    {0x00,0x02,0x02,0x3E,0x42,0x42,0x42,0x3E,0x00,0x00,0x00,0x00},
    /* 0x05: e */
    {0x00,0x00,0x00,0x3C,0x42,0x7E,0x40,0x3C,0x00,0x00,0x00,0x00},
    /* 0x06: f */
    {0x00,0x0C,0x12,0x10,0x3C,0x10,0x10,0x10,0x00,0x00,0x00,0x00},
    /* 0x07: g */
    {0x00,0x00,0x00,0x3E,0x42,0x42,0x42,0x3E,0x02,0x3C,0x00,0x00},
    /* 0x08: h */
    {0x00,0x40,0x40,0x5C,0x62,0x42,0x42,0x42,0x00,0x00,0x00,0x00},
    /* 0x09: i */
    {0x00,0x10,0x00,0x30,0x10,0x10,0x10,0x38,0x00,0x00,0x00,0x00},
    /* 0x0A: j */
    {0x00,0x04,0x00,0x0C,0x04,0x04,0x04,0x04,0x24,0x18,0x00,0x00},
    /* 0x0B: k */
    {0x00,0x40,0x40,0x44,0x48,0x70,0x48,0x44,0x00,0x00,0x00,0x00},
    /* 0x0C: l */
    {0x00,0x30,0x10,0x10,0x10,0x10,0x10,0x38,0x00,0x00,0x00,0x00},
    /* 0x0D: m */
    {0x00,0x00,0x00,0x6C,0x52,0x52,0x52,0x52,0x00,0x00,0x00,0x00},
    /* 0x0E: n */
    {0x00,0x00,0x00,0x5C,0x62,0x42,0x42,0x42,0x00,0x00,0x00,0x00},
    /* 0x0F: o */
    {0x00,0x00,0x00,0x3C,0x42,0x42,0x42,0x3C,0x00,0x00,0x00,0x00},
    /* 0x10: p */
    {0x00,0x00,0x00,0x7C,0x42,0x42,0x42,0x7C,0x40,0x40,0x00,0x00},
    /* 0x11: q */
    {0x00,0x00,0x00,0x3E,0x42,0x42,0x42,0x3E,0x02,0x02,0x00,0x00},
    /* 0x12: r */
    {0x00,0x00,0x00,0x5C,0x62,0x40,0x40,0x40,0x00,0x00,0x00,0x00},
    /* 0x13: s */
    {0x00,0x00,0x00,0x3E,0x40,0x3C,0x02,0x7C,0x00,0x00,0x00,0x00},
    /* 0x14: t */
    {0x00,0x10,0x10,0x3C,0x10,0x10,0x12,0x0C,0x00,0x00,0x00,0x00},
    /* 0x15: u */
    {0x00,0x00,0x00,0x42,0x42,0x42,0x46,0x3A,0x00,0x00,0x00,0x00},
    /* 0x16: v */
    {0x00,0x00,0x00,0x42,0x42,0x24,0x24,0x18,0x00,0x00,0x00,0x00},
    /* 0x17: w */
    {0x00,0x00,0x00,0x52,0x52,0x52,0x52,0x2C,0x00,0x00,0x00,0x00},
    /* 0x18: x */
    {0x00,0x00,0x00,0x42,0x24,0x18,0x24,0x42,0x00,0x00,0x00,0x00},
    /* 0x19: y */
    {0x00,0x00,0x00,0x42,0x42,0x42,0x42,0x3E,0x02,0x3C,0x00,0x00},
    /* 0x1A: z */
    {0x00,0x00,0x00,0x7E,0x08,0x10,0x20,0x7E,0x00,0x00,0x00,0x00},
    /* 0x1B: { */
    {0x00,0x0C,0x10,0x10,0x20,0x10,0x10,0x0C,0x00,0x00,0x00,0x00},
    /* 0x1C: | */
    {0x00,0x10,0x10,0x10,0x10,0x10,0x10,0x10,0x00,0x00,0x00,0x00},
    /* 0x1D: } */
    {0x00,0x30,0x08,0x08,0x04,0x08,0x08,0x30,0x00,0x00,0x00,0x00},
    /* 0x1E: ~ */
    {0x00,0x32,0x4C,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
    /* 0x1F: _ */
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x7E,0x00,0x00,0x00},
};

/* ---- SG4 color palette (not affected by CSS) ---- */

static const uint32_t sg4_colors[8] = {
    0xFF00AA00, /* 0: green */
    0xFFAAAA00, /* 1: yellow */
    0xFF0000AA, /* 2: blue */
    0xFFAA0000, /* 3: red */
    0xFFFFFFFF, /* 4: buff */
    0xFF00AAAA, /* 5: cyan */
    0xFFAA00AA, /* 6: magenta */
    0xFFFF5500, /* 7: orange */
};

/* CoCo text mode colors — CSS selects color set */
#define COLOR_FG_CSS0  0xFF00FF00  /* CSS=0: bright green */
#define COLOR_BG_CSS0  0xFF003300  /* CSS=0: dark green background */
#define COLOR_FG_CSS1  0xFFFF8800  /* CSS=1: orange */
#define COLOR_BG_CSS1  0xFF331100  /* CSS=1: dark orange background */

/* ---- Graphics mode palettes ---- */

/* 4-color modes (CG1/CG2/CG3/CG6): 2 bits per pixel → 4 colors */
static const uint32_t gfx_4color_css0[4] = {
    0xFF00AA00, /* 0: green */
    0xFFAAAA00, /* 1: yellow */
    0xFF0000AA, /* 2: blue */
    0xFFAA0000, /* 3: red */
};

static const uint32_t gfx_4color_css1[4] = {
    0xFFFFFFFF, /* 0: buff */
    0xFF00AAAA, /* 1: cyan */
    0xFFAA00AA, /* 2: magenta */
    0xFFFF5500, /* 3: orange */
};

/* 2-color modes (RG1/RG2/RG3/RG6): 1 bit per pixel */
#define GFX_2COLOR_BG       0xFF000000  /* black background */
#define GFX_2COLOR_FG_CSS0  0xFF00FF00  /* CSS=0: green */
#define GFX_2COLOR_FG_CSS1  0xFFFFFFFF  /* CSS=1: buff/white */

/* Colors that an NTSC TV shows for alternating black and white columns in RG6.
 * Which one goes with the odd columns varied each time a CoCo was turned on. */
#define ARTIFACT_BLUE 0xFF0080FF
#define ARTIFACT_RED  0xFFFF6000

typedef enum { ARTIFACTS_BLUE_RED, ARTIFACTS_RED_BLUE, ARTIFACTS_OFF, ARTIFACTS_COUNT } artifacts_t;

#define MAX_DROPS 8

/* What a key does to the joystick */
#define JOY_LEFT  0x01
#define JOY_RIGHT 0x02
#define JOY_UP    0x04
#define JOY_DOWN  0x08
#define JOY_FIRE  0x10

#define JOY_CENTER    31
#define PAD_DEAD_ZONE 4000  /* of 32767; hides stick wobble around the center */

#define WINDOW_TITLE "EMU09 — CoCo Display"
#define MESSAGE_MS   3000

struct sdl_display {
    SDL_Window   *window;
    SDL_Renderer *renderer;
    SDL_Texture  *texture;
    uint32_t      pixels[COCO_SCREEN_W * COCO_SCREEN_H];
    uint8_t       mouse_x, mouse_y;  /* last mouse position over the picture (0-63) */
    bool          mouse_button;      /* left button held */
    SDL_GameController *pad;         /* game controller, or NULL */
    uint8_t       joy_keys[SDL_NUM_SCANCODES]; /* JOY_* bits of each key that is down */
    bool          arrows_are_joystick;
    bool          pad_is_right;      /* controller and keys are right, mouse is left */
    artifacts_t   artifacts;         /* F3 */
    bool          lowercase;         /* F6: show real lowercase letters */
    char         *drops[MAX_DROPS];  /* files dropped on the window, oldest first */
    int           drop_count;
    char         *paste;             /* clipboard text to paste, or NULL */
    sdl_display_command_t command;
    const char   *message;           /* in the title bar, or NULL */
    uint32_t      message_time;      /* SDL_GetTicks when it appeared */
    uint8_t       key_codes[SDL_NUM_SCANCODES]; /* code sent for each key that is down */
};

sdl_display_t *sdl_display_init(void) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) < 0) {
        fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return NULL;
    }

    sdl_display_t *disp = (sdl_display_t *)calloc(1, sizeof(sdl_display_t));
    if (!disp) return NULL;

    disp->window = SDL_CreateWindow(
        WINDOW_TITLE,
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        COCO_SCREEN_W * COCO_SCALE, COCO_SCREEN_H * COCO_SCALE,
        SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE
    );
    if (!disp->window) {
        fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        free(disp);
        SDL_Quit();
        return NULL;
    }

    SDL_SetWindowMinimumSize(disp->window, COCO_SCREEN_W, COCO_SCREEN_H);

    disp->renderer = SDL_CreateRenderer(disp->window, -1,
        SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!disp->renderer) {
        disp->renderer = SDL_CreateRenderer(disp->window, -1, SDL_RENDERER_SOFTWARE);
    }
    if (!disp->renderer) {
        fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(disp->window);
        free(disp);
        SDL_Quit();
        return NULL;
    }

    disp->texture = SDL_CreateTexture(disp->renderer,
        SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
        COCO_SCREEN_W, COCO_SCREEN_H);

    memset(disp->pixels, 0, sizeof(disp->pixels));

    /* Joystick centered until the mouse moves */
    disp->mouse_x = disp->mouse_y = JOY_CENTER;

#ifdef __APPLE__
    /* SDL's own controller drivers list all HID devices again whenever one is
     * unplugged. macOS can block forever in that call, which hangs the emulator.
     * Controllers that macOS supports itself work without them. */
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "0");
#endif

    /* Optional. Controllers already connected are announced as events. */
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) < 0)
        fprintf(stderr, "Game controllers unavailable: %s\n", SDL_GetError());

    return disp;
}

void sdl_display_shutdown(sdl_display_t *disp) {
    if (!disp) return;
    for (int i = 0; i < disp->drop_count; i++)
        SDL_free(disp->drops[i]);
    SDL_free(disp->paste);
    if (disp->pad)      SDL_GameControllerClose(disp->pad);
    if (disp->texture)  SDL_DestroyTexture(disp->texture);
    if (disp->renderer) SDL_DestroyRenderer(disp->renderer);
    if (disp->window)   SDL_DestroyWindow(disp->window);
    free(disp);
    SDL_Quit();
}

/* One scan line of text and semigraphics blocks. The CoCo ties the VDG's INT/EXT
 * line to GM0, which turns the blocks from SG4 into SG6. Characters should then
 * come from an external ROM, but the CoCo has none; keep showing the usual ones. */
static void draw_text_line(uint32_t *out, const uint8_t *data, int glyph_row, vdg_mode_t mode,
                           bool lowercase) {
    bool css = mode.css;
    bool sg6 = (mode.gm & 1) != 0;
    uint32_t fg = css ? COLOR_FG_CSS1 : COLOR_FG_CSS0;
    uint32_t bg = css ? COLOR_BG_CSS1 : COLOR_BG_CSS0;

    for (int col = 0; col < COCO_SCREEN_W / COCO_CHAR_W; col++) {
        uint8_t byte = data[col];
        uint32_t on = fg, off = bg;
        uint8_t bits;
        if ((byte & 0x80) && sg6) {
            /* Bits 5-0: left and right of the top, middle and bottom third */
            uint8_t pair = byte >> (4 - glyph_row / (COCO_CHAR_H / 3) * 2);
            bits = (uint8_t)(((pair & 2) ? 0xF0 : 0) | ((pair & 1) ? 0x0F : 0));
            /* Bit 7 is both the block marker and the high color bit, so only two
             * of the four colors in each set can be had */
            on = sg4_colors[(css ? 4 : 0) + (byte >> 6)];
            off = 0xFF000000;
        } else if (byte & 0x80) {
            /* Bits 3-0: top left, top right, bottom left, bottom right */
            uint8_t halves = (glyph_row < COCO_CHAR_H / 2) ? byte >> 2 : byte;
            bits = (uint8_t)(((halves & 2) ? 0xF0 : 0) | ((halves & 1) ? 0x0F : 0));
            on = sg4_colors[(byte >> 4) & 0x07];
            off = 0xFF000000;
        } else if (lowercase && byte < 0x20) {
            bits = (uint8_t)~lowercase_font[byte][glyph_row]; /* colored like capitals */
        } else {
            bits = coco_font[byte & 0x3F][glyph_row];
            if (byte & 0x40) /* inverse video */
                bits = (uint8_t)~bits;
        }
        for (int i = 0; i < COCO_CHAR_W; i++)
            *out++ = (bits & (0x80 >> i)) ? on : off;
    }
}

/* One scan line of graphics:
 *   GM  Mode  Width  Colors  Bytes/row
 *   0   CG1   64     4       16
 *   1   RG1   128    2       16
 *   2   CG2   128    4       32
 *   3   RG2   128    2       16
 *   4   CG3   128    4       32
 *   5   RG3   128    2       16
 *   6   CG6   128    4       32
 *   7   RG6   256    2       32
 */
static void draw_graphics_line(uint32_t *out, const uint8_t *data, vdg_mode_t mode) {
    bool two_color = (mode.gm & 1) != 0;
    int bytes = vdg_bytes_per_row(mode);
    int bpp = two_color ? 1 : 2;
    int scale = COCO_SCREEN_W / (bytes * 8 / bpp);
    const uint32_t *pal4 = mode.css ? gfx_4color_css1 : gfx_4color_css0;
    uint32_t fg2 = mode.css ? GFX_2COLOR_FG_CSS1 : GFX_2COLOR_FG_CSS0;

    for (int col = 0; col < bytes; col++) {
        for (int shift = 8 - bpp; shift >= 0; shift -= bpp) {
            uint8_t value = data[col] >> shift;
            uint32_t color = two_color ? ((value & 1) ? fg2 : GFX_2COLOR_BG)
                                       : pal4[value & 3];
            for (int i = 0; i < scale; i++)
                *out++ = color;
        }
    }
}

/* One scan line of black and white RG6 as a color TV shows it. A lit pixel next to
 * another is white. One on its own has the color of its column, odd or even, and
 * so does the gap between two such pixels, which makes stripes a solid color. */
static void draw_artifact_line(uint32_t *out, const uint8_t *data, artifacts_t artifacts) {
    uint32_t odd  = (artifacts == ARTIFACTS_BLUE_RED) ? ARTIFACT_BLUE : ARTIFACT_RED;
    uint32_t even = (artifacts == ARTIFACTS_BLUE_RED) ? ARTIFACT_RED : ARTIFACT_BLUE;
    bool left = false, on = (data[0] & 0x80) != 0;

    for (int x = 0; x < COCO_SCREEN_W; x++) {
        int next = x + 1;
        bool right = next < COCO_SCREEN_W && (data[next / 8] & (0x80 >> (next % 8)));
        if (on)
            out[x] = (left || right) ? GFX_2COLOR_FG_CSS1 : (x & 1) ? odd : even;
        else
            out[x] = (left && right) ? ((x & 1) ? even : odd) : GFX_2COLOR_BG;
        left = on;
        on = right;
    }
}

void sdl_display_draw_line(sdl_display_t *disp, int line, const uint8_t *data,
                           uint8_t vdg_mode_bits) {
    if (!disp || line < 0 || line >= COCO_SCREEN_H) return;

    vdg_mode_t mode = vdg_decode_mode(vdg_mode_bits);
    uint32_t *out = &disp->pixels[line * COCO_SCREEN_W];
    if (mode.graphics && mode.gm == 7 && mode.css && disp->artifacts != ARTIFACTS_OFF)
        draw_artifact_line(out, data, disp->artifacts);
    else if (mode.graphics)
        draw_graphics_line(out, data, mode);
    else
        draw_text_line(out, data, line % COCO_CHAR_H, mode, disp->lowercase);
}

const uint32_t *sdl_display_get_pixels(const sdl_display_t *disp) {
    return disp->pixels;
}

/* The largest 4:3 area in the middle of a window of this size */
static SDL_Rect picture_area(int w, int h) {
    SDL_Rect r = { 0, 0, w, h };
    if (w * COCO_SCREEN_H > h * COCO_SCREEN_W)
        r.w = h * COCO_SCREEN_W / COCO_SCREEN_H;
    else
        r.h = w * COCO_SCREEN_H / COCO_SCREEN_W;
    r.x = (w - r.w) / 2;
    r.y = (h - r.h) / 2;
    return r;
}

void sdl_display_present(sdl_display_t *disp) {
    if (!disp) return;

    SDL_UpdateTexture(disp->texture, NULL, disp->pixels,
                      COCO_SCREEN_W * sizeof(uint32_t));

    SDL_SetRenderDrawColor(disp->renderer, 0, 0, 0, 255);
    SDL_RenderClear(disp->renderer);
    int w = 0, h = 0;
    SDL_GetRendererOutputSize(disp->renderer, &w, &h);
    SDL_Rect area = picture_area(w, h);
    SDL_RenderCopy(disp->renderer, disp->texture, NULL, &area);
    SDL_RenderPresent(disp->renderer);
}

/* Translate a host key to an ASCII or KEY_* code, or 0 if it has no use */
static int translate_key(SDL_Keycode sym, bool shifted) {
    switch (sym) {
    /* Letters */
    case SDLK_a: return shifted ? 'A' : 'a'; case SDLK_b: return shifted ? 'B' : 'b';
    case SDLK_c: return shifted ? 'C' : 'c'; case SDLK_d: return shifted ? 'D' : 'd';
    case SDLK_e: return shifted ? 'E' : 'e'; case SDLK_f: return shifted ? 'F' : 'f';
    case SDLK_g: return shifted ? 'G' : 'g'; case SDLK_h: return shifted ? 'H' : 'h';
    case SDLK_i: return shifted ? 'I' : 'i'; case SDLK_j: return shifted ? 'J' : 'j';
    case SDLK_k: return shifted ? 'K' : 'k'; case SDLK_l: return shifted ? 'L' : 'l';
    case SDLK_m: return shifted ? 'M' : 'm'; case SDLK_n: return shifted ? 'N' : 'n';
    case SDLK_o: return shifted ? 'O' : 'o'; case SDLK_p: return shifted ? 'P' : 'p';
    case SDLK_q: return shifted ? 'Q' : 'q'; case SDLK_r: return shifted ? 'R' : 'r';
    case SDLK_s: return shifted ? 'S' : 's'; case SDLK_t: return shifted ? 'T' : 't';
    case SDLK_u: return shifted ? 'U' : 'u'; case SDLK_v: return shifted ? 'V' : 'v';
    case SDLK_w: return shifted ? 'W' : 'w'; case SDLK_x: return shifted ? 'X' : 'x';
    case SDLK_y: return shifted ? 'Y' : 'y'; case SDLK_z: return shifted ? 'Z' : 'z';
    /* Numbers — shifted produces PC equivalents */
    case SDLK_0: return shifted ? ')' : '0';
    case SDLK_1: return shifted ? '!' : '1';
    case SDLK_2: return shifted ? '@' : '2';
    case SDLK_3: return shifted ? '#' : '3';
    case SDLK_4: return shifted ? '$' : '4';
    case SDLK_5: return shifted ? '%' : '5';
    case SDLK_6: return shifted ? '^' : '6';   /* up arrow on the CoCo */
    case SDLK_7: return shifted ? '&' : '7';
    case SDLK_8: return shifted ? '*' : '8';
    case SDLK_9: return shifted ? '(' : '9';
    /* Punctuation */
    case SDLK_SPACE:      return ' ';
    case SDLK_RETURN:     return '\r';
    case SDLK_BACKSPACE:  return 0x08;
    case SDLK_SEMICOLON:  return shifted ? ':' : ';';
    case SDLK_QUOTE:      return shifted ? '"' : '\'';
    case SDLK_COMMA:      return shifted ? '<' : ',';
    case SDLK_PERIOD:     return shifted ? '>' : '.';
    case SDLK_SLASH:      return shifted ? '?' : '/';
    case SDLK_MINUS:      return shifted ? '=' : '-';  /* CoCo: Shift+- = = */
    case SDLK_EQUALS:     return shifted ? '+' : '=';
    case SDLK_LEFTBRACKET:  return '[';
    case SDLK_RIGHTBRACKET: return ']';
    case SDLK_BACKSLASH:    return '\\';
    /* Arrow keys */
    case SDLK_UP:    return KEY_UP;
    case SDLK_DOWN:  return KEY_DOWN;
    case SDLK_LEFT:  return KEY_LEFT;
    case SDLK_RIGHT: return KEY_RIGHT;
    /* Special */
    case SDLK_ESCAPE:     return KEY_BREAK;
    case SDLK_LSHIFT:
    case SDLK_RSHIFT:    return KEY_SHIFT;
    case SDLK_HOME:
    case SDLK_TAB:       return KEY_CLEAR;
    case SDLK_CAPSLOCK:  return KEY_CASE_LOCK;
    default:             return 0;
    }
}

/* Joystick direction for a key, or 0 if it is an ordinary key */
static uint8_t joystick_key(const sdl_display_t *disp, SDL_Scancode key) {
    switch (key) {
    case SDL_SCANCODE_KP_1: return JOY_DOWN | JOY_LEFT;
    case SDL_SCANCODE_KP_2: return JOY_DOWN;
    case SDL_SCANCODE_KP_3: return JOY_DOWN | JOY_RIGHT;
    case SDL_SCANCODE_KP_4: return JOY_LEFT;
    case SDL_SCANCODE_KP_6: return JOY_RIGHT;
    case SDL_SCANCODE_KP_7: return JOY_UP | JOY_LEFT;
    case SDL_SCANCODE_KP_8: return JOY_UP;
    case SDL_SCANCODE_KP_9: return JOY_UP | JOY_RIGHT;
    case SDL_SCANCODE_KP_0:
    case SDL_SCANCODE_KP_5: return JOY_FIRE;
    default: break;
    }
    if (disp->arrows_are_joystick) {
        switch (key) {
        case SDL_SCANCODE_LEFT:  return JOY_LEFT;
        case SDL_SCANCODE_RIGHT: return JOY_RIGHT;
        case SDL_SCANCODE_UP:    return JOY_UP;
        case SDL_SCANCODE_DOWN:  return JOY_DOWN;
        case SDL_SCANCODE_LALT:
        case SDL_SCANCODE_RALT:  return JOY_FIRE;
        default: break;
        }
    }
    return 0;
}

static uint8_t scale_pad_axis(Sint16 value) {
    if (value > -PAD_DEAD_ZONE && value < PAD_DEAD_ZONE)
        return JOY_CENTER;
    return (uint8_t)(((int)value + 32768) * 63 / 65535);
}

static uint8_t key_axis(uint8_t keys, uint8_t low, uint8_t high, uint8_t otherwise) {
    bool l = (keys & low) != 0, h = (keys & high) != 0;
    if (l == h)
        return l ? JOY_CENTER : otherwise;
    return l ? 0 : 63;
}

static void read_pad_joystick(const sdl_display_t *disp, uint8_t *x, uint8_t *y, bool *fire) {
    *x = *y = JOY_CENTER;

    uint8_t keys = 0;
    for (int i = 0; i < SDL_NUM_SCANCODES; i++)
        keys |= disp->joy_keys[i];

    if (disp->pad) {
        SDL_GameController *pad = disp->pad;
        *x = scale_pad_axis(SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX));
        *y = scale_pad_axis(SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY));
        if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_LEFT))  keys |= JOY_LEFT;
        if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) keys |= JOY_RIGHT;
        if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_UP))    keys |= JOY_UP;
        if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_DOWN))  keys |= JOY_DOWN;
        if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_A) ||
            SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_B) ||
            SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_X) ||
            SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_Y))
            keys |= JOY_FIRE;
    }

    *x = key_axis(keys, JOY_LEFT, JOY_RIGHT, *x);
    *y = key_axis(keys, JOY_UP, JOY_DOWN, *y);
    *fire = (keys & JOY_FIRE) != 0;
}

static void update_title(sdl_display_t *disp) {
    bool swapped = disp->pad_is_right != (disp->pad != NULL);
    static const char *artifacts[ARTIFACTS_COUNT] = {
        "", " | TV colors swapped (F3)", " | TV colors off (F3)"
    };
    char title[240];
    snprintf(title, sizeof(title), "%s%s%s%s%s%s%s", WINDOW_TITLE,
             disp->message ? " | " : "", disp->message ? disp->message : "",
             disp->arrows_are_joystick ? " | arrows + Alt = joystick (F1)" : "",
             swapped ? " | joysticks swapped (F2)" : "",
             artifacts[disp->artifacts],
             disp->lowercase ? " | lowercase (F6)" : "");
    SDL_SetWindowTitle(disp->window, title);
}

void sdl_display_show_message(sdl_display_t *disp, const char *message) {
    disp->message = message;
    disp->message_time = SDL_GetTicks();
    update_title(disp);
}

void sdl_display_set_lowercase(sdl_display_t *disp, bool on) {
    if (!disp) return;
    disp->lowercase = on;
    update_title(disp);
}

/* Use the first available controller if there isn't one in use. Most games for
 * one player read the right joystick, so that is what a controller starts as. */
static void open_pad(sdl_display_t *disp) {
    if (disp->pad)
        return;
    for (int i = 0; !disp->pad && i < SDL_NumJoysticks(); i++) {
        if (!SDL_IsGameController(i))
            continue;
        disp->pad = SDL_GameControllerOpen(i);
        if (disp->pad) {
            const char *name = SDL_GameControllerName(disp->pad);
            printf("Joystick: using %s\n", name ? name : "game controller");
            fflush(stdout);
        }
    }
    disp->pad_is_right = (disp->pad != NULL);
    update_title(disp);
}

void sdl_display_add_drop(sdl_display_t *disp, char *filename) {
    if (filename && disp->drop_count < MAX_DROPS)
        disp->drops[disp->drop_count++] = filename;
    else
        SDL_free(filename);
}

static uint8_t mouse_axis(int pos, int start, int size) {
    pos -= start;
    if (pos < 0 || size < 2) return 0;
    if (pos >= size) return 63;
    return (uint8_t)(pos * 63 / (size - 1));
}

static void move_mouse(sdl_display_t *disp, int x, int y) {
    int w = 0, h = 0;
    SDL_GetWindowSize(disp->window, &w, &h);
    SDL_Rect area = picture_area(w, h);
    disp->mouse_x = mouse_axis(x, area.x, area.w);
    disp->mouse_y = mouse_axis(y, area.y, area.h);
}

static void toggle_full_screen(sdl_display_t *disp) {
    bool full = (SDL_GetWindowFlags(disp->window) & SDL_WINDOW_FULLSCREEN_DESKTOP) != 0;
    if (SDL_SetWindowFullscreen(disp->window, full ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP) < 0)
        fprintf(stderr, "Can't change to or from full screen: %s\n", SDL_GetError());
}

int sdl_display_poll(sdl_display_t *disp, bool *key_down, bool *quit) {
    if (!disp) return 0;
    if (disp->message && SDL_GetTicks() - disp->message_time >= MESSAGE_MS) {
        disp->message = NULL;
        update_title(disp);
    }
    *key_down = false;
    *quit = false;

    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        switch (ev.type) {
        case SDL_QUIT:
            *quit = true;
            return 0;
        case SDL_MOUSEMOTION:
            move_mouse(disp, ev.motion.x, ev.motion.y);
            break;
        case SDL_CONTROLLERDEVICEADDED:
            open_pad(disp);
            break;
        case SDL_CONTROLLERDEVICEREMOVED:
            if (disp->pad && !SDL_GameControllerGetAttached(disp->pad)) {
                SDL_GameControllerClose(disp->pad);
                disp->pad = NULL;
                printf("Joystick: controller disconnected\n");
                fflush(stdout);
                open_pad(disp); /* there may be another */
            }
            break;
        case SDL_DROPFILE:
            sdl_display_add_drop(disp, ev.drop.file);
            break;
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP:
            if (ev.button.button == SDL_BUTTON_LEFT)
                disp->mouse_button = (ev.type == SDL_MOUSEBUTTONDOWN);
            break;
        case SDL_KEYDOWN: {
            if (ev.key.repeat)
                break;
            if (ev.key.keysym.sym == SDLK_F1) {
                disp->arrows_are_joystick = !disp->arrows_are_joystick;
                update_title(disp);
                break;
            }
            if (ev.key.keysym.sym == SDLK_F2) {
                disp->pad_is_right = !disp->pad_is_right;
                update_title(disp);
                break;
            }
            if (ev.key.keysym.sym == SDLK_F3) {
                disp->artifacts = (artifacts_t)((disp->artifacts + 1) % ARTIFACTS_COUNT);
                update_title(disp);
                break;
            }
            if (ev.key.keysym.sym == SDLK_F4) {
                toggle_full_screen(disp);
                break;
            }
            if (ev.key.keysym.sym == SDLK_F5) {
                disp->command = SDL_DISPLAY_SAVE_STATE;
                break;
            }
            if (ev.key.keysym.sym == SDLK_F6) {
                sdl_display_set_lowercase(disp, !disp->lowercase);
                break;
            }
            if (ev.key.keysym.sym == SDLK_F8) {
                disp->command = SDL_DISPLAY_LOAD_STATE;
                break;
            }
            if (ev.key.keysym.sym == SDLK_F10) {
                disp->command = (ev.key.keysym.mod & KMOD_SHIFT) ? SDL_DISPLAY_POWER_CYCLE
                                                                : SDL_DISPLAY_RESET;
                break;
            }
            if (ev.key.keysym.sym == SDLK_v && (ev.key.keysym.mod & (KMOD_CTRL | KMOD_GUI))) {
                SDL_free(disp->paste);
                disp->paste = SDL_GetClipboardText();
                break;
            }
            uint8_t joy = joystick_key(disp, ev.key.keysym.scancode);
            if (joy) {
                disp->joy_keys[ev.key.keysym.scancode] = joy;
                break;
            }
            int code = translate_key(ev.key.keysym.sym,
                                     (ev.key.keysym.mod & KMOD_SHIFT) != 0);
            if (code == 0)
                break;
            disp->key_codes[ev.key.keysym.scancode] = (uint8_t)code;
            *key_down = true;
            return code;
        }
        case SDL_KEYUP: {
            disp->joy_keys[ev.key.keysym.scancode] = 0;
            /* Release what was pressed, even if Shift has changed since */
            int code = disp->key_codes[ev.key.keysym.scancode];
            if (code == 0)
                break;
            disp->key_codes[ev.key.keysym.scancode] = 0;
            return code;
        }
        }
    }
    return 0;
}

char *sdl_display_take_drop(sdl_display_t *disp) {
    if (!disp || disp->drop_count == 0)
        return NULL;
    char *file = disp->drops[0];
    disp->drop_count--;
    memmove(&disp->drops[0], &disp->drops[1],
            (size_t)disp->drop_count * sizeof(disp->drops[0]));
    return file;
}

char *sdl_display_take_paste(sdl_display_t *disp) {
    char *text = disp->paste;
    disp->paste = NULL;
    return text;
}

sdl_display_command_t sdl_display_take_command(sdl_display_t *disp) {
    sdl_display_command_t command = disp->command;
    disp->command = SDL_DISPLAY_NO_COMMAND;
    return command;
}

static void read_mouse_joystick(const sdl_display_t *disp, uint8_t *x, uint8_t *y, bool *fire) {
    *x = disp->mouse_x;
    *y = disp->mouse_y;
    *fire = disp->mouse_button;
}

void sdl_display_get_joysticks(sdl_display_t *disp, uint8_t axis[4], bool fire[2]) {
    if (!disp) return;
    int pad = disp->pad_is_right ? 0 : 1;
    int mouse = 1 - pad;
    read_mouse_joystick(disp, &axis[mouse * 2], &axis[mouse * 2 + 1], &fire[mouse]);
    read_pad_joystick(disp, &axis[pad * 2], &axis[pad * 2 + 1], &fire[pad]);
}

#endif /* EMU09_SDL */
