#ifdef EMU09_SDL

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#include "sdl_display.h"
#include "bus.h"
#include "sam.h"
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

struct sdl_display {
    SDL_Window   *window;
    SDL_Renderer *renderer;
    SDL_Texture  *texture;
    uint32_t      pixels[COCO_SCREEN_W * COCO_SCREEN_H];
    int           mouse_x, mouse_y;  /* last mouse position in window coords */
    bool          mouse_button;      /* left button held */
    SDL_GameController *pad;         /* game controller, or NULL */
    uint8_t       joy_keys[SDL_NUM_SCANCODES]; /* JOY_* bits of each key that is down */
    bool          arrows_are_joystick;
    bool          joysticks_swapped; /* mouse is left, controller and keys are right */
    char         *drops[MAX_DROPS];  /* files dropped on the window, oldest first */
    int           drop_count;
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
        SDL_WINDOW_SHOWN
    );
    if (!disp->window) {
        fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        free(disp);
        SDL_Quit();
        return NULL;
    }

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
    disp->mouse_x = COCO_SCREEN_W * COCO_SCALE / 2;
    disp->mouse_y = COCO_SCREEN_H * COCO_SCALE / 2;

    /* Optional. Controllers already connected are announced as events. */
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) < 0)
        fprintf(stderr, "Game controllers unavailable: %s\n", SDL_GetError());

    return disp;
}

void sdl_display_shutdown(sdl_display_t *disp) {
    if (!disp) return;
    for (int i = 0; i < disp->drop_count; i++)
        SDL_free(disp->drops[i]);
    if (disp->pad)      SDL_GameControllerClose(disp->pad);
    if (disp->texture)  SDL_DestroyTexture(disp->texture);
    if (disp->renderer) SDL_DestroyRenderer(disp->renderer);
    if (disp->window)   SDL_DestroyWindow(disp->window);
    free(disp);
    SDL_Quit();
}

/* Draw a single character glyph at character position (cx, cy) */
static void draw_char(uint32_t *pixels, int cx, int cy, uint8_t ch_code,
                      uint32_t fg, uint32_t bg) {
    uint8_t glyph_idx = ch_code & 0x3F;
    const uint8_t *glyph = coco_font[glyph_idx];

    int px = cx * COCO_CHAR_W;
    int py = cy * COCO_CHAR_H;

    for (int row = 0; row < COCO_CHAR_H; row++) {
        uint8_t bits = glyph[row];
        for (int col = 0; col < COCO_CHAR_W; col++) {
            int x = px + col;
            int y = py + row;
            if (x < COCO_SCREEN_W && y < COCO_SCREEN_H) {
                pixels[y * COCO_SCREEN_W + x] = (bits & (0x80 >> col)) ? fg : bg;
            }
        }
    }
}

/* Draw a semigraphics-4 block at character position (cx, cy) */
static void draw_sg4(uint32_t *pixels, int cx, int cy, uint8_t byte) {
    int color_idx = (byte >> 4) & 0x07;
    uint32_t color = sg4_colors[color_idx];

    bool tl = (byte & 0x08) != 0;
    bool tr = (byte & 0x04) != 0;
    bool bl = (byte & 0x02) != 0;
    bool br = (byte & 0x01) != 0;

    int px = cx * COCO_CHAR_W;
    int py = cy * COCO_CHAR_H;
    int half_w = COCO_CHAR_W / 2;
    int half_h = COCO_CHAR_H / 2;

    for (int row = 0; row < COCO_CHAR_H; row++) {
        for (int col = 0; col < COCO_CHAR_W; col++) {
            bool top = row < half_h;
            bool left = col < half_w;
            bool lit = (top && left && tl) || (top && !left && tr) ||
                       (!top && left && bl) || (!top && !left && br);
            int x = px + col;
            int y = py + row;
            if (x < COCO_SCREEN_W && y < COCO_SCREEN_H) {
                pixels[y * COCO_SCREEN_W + x] = lit ? color : 0xFF000000;
            }
        }
    }
}

void sdl_display_refresh(sdl_display_t *disp, bus_t *bus, sam_t *sam,
                         uint8_t vdg_mode_bits) {
    if (!disp) return;

    uint16_t vram_base = sam_get_video_base(sam);
    vdg_mode_t mode = vdg_decode_mode(vdg_mode_bits);
    bool css = mode.css;

    /* Read current video RAM */
    uint8_t screen[512];
    for (int i = 0; i < 512; i++)
        screen[i] = bus_read8(bus, (uint16_t)(vram_base + i));

    /* Render pixel buffer from VRAM every frame */
    if (mode.graphics) {
        uint8_t gm = mode.gm;

        /*
         * VDG graphics modes (AG=1):
         *   GM  Mode  Native res  Colors  Bits/px  Bytes/row
         *   0   CG1   64×64       4       2        16
         *   1   RG1   128×64      2       1        16
         *   2   CG2   128×64      4       2        32
         *   3   RG2   128×96      2       1        16
         *   4   CG3   128×96      4       2        32
         *   5   RG3   128×192     2       1        16
         *   6   CG6   128×192     4       2        32
         *   7   RG6   256×192     2       1        32
         */
        static const struct {
            int width;        /* native pixel width */
            int bytes_per_row;
            int bpp;          /* bits per pixel: 1 or 2 */
        } gfx_modes[8] = {
            { 64, 16, 2}, /* CG1 */
            {128, 16, 1}, /* RG1 */
            {128, 32, 2}, /* CG2 */
            {128, 16, 1}, /* RG2 */
            {128, 32, 2}, /* CG3 */
            {128, 16, 1}, /* RG3 */
            {128, 32, 2}, /* CG6 */
            {256, 32, 1}, /* RG6 */
        };

        int native_w = gfx_modes[gm].width;
        int bpr = gfx_modes[gm].bytes_per_row;
        int bpp = gfx_modes[gm].bpp;

        int scale_x = COCO_SCREEN_W / native_w;

        /* The SAM steps through memory, so its mode (V0-V2) sets how many scan
         * lines each row of bytes is repeated for. It normally matches the VDG
         * mode, but programs can mix them (Mega-Bug: RG6 with doubled rows). */
        static const uint8_t sam_lines_per_row[8] = { 12, 3, 3, 2, 2, 1, 1, 1 };
        int lines_per_row = sam_lines_per_row[sam_get_video_mode(sam)];

        const uint32_t *pal4 = css ? gfx_4color_css1 : gfx_4color_css0;
        uint32_t fg2 = css ? GFX_2COLOR_FG_CSS1 : GFX_2COLOR_FG_CSS0;

        for (int line = 0; line < COCO_SCREEN_H; line++) {
            uint16_t row_addr = (uint16_t)(vram_base + (line / lines_per_row) * bpr);
            int px = 0; /* output pixel x */

            for (int col = 0; col < bpr; col++) {
                uint8_t byte = bus_read8(bus, (uint16_t)(row_addr + col));

                if (bpp == 2) {
                    /* 4-color: 4 pixels per byte (2 bits each, MSB first) */
                    for (int bit = 6; bit >= 0; bit -= 2) {
                        uint32_t color = pal4[(byte >> bit) & 0x03];
                        for (int sx = 0; sx < scale_x; sx++) {
                            int out_x = px * scale_x + sx;
                            if (out_x < COCO_SCREEN_W) {
                                disp->pixels[line * COCO_SCREEN_W + out_x] = color;
                            }
                        }
                        px++;
                    }
                } else {
                    /* 2-color: 8 pixels per byte (1 bit each, MSB first) */
                    for (int bit = 7; bit >= 0; bit--) {
                        uint32_t color = (byte & (1 << bit)) ? fg2 : GFX_2COLOR_BG;
                        for (int sx = 0; sx < scale_x; sx++) {
                            int out_x = px * scale_x + sx;
                            if (out_x < COCO_SCREEN_W) {
                                disp->pixels[line * COCO_SCREEN_W + out_x] = color;
                            }
                        }
                        px++;
                    }
                }
            }
        }
    } else {
        /* Text / SG4 mode — 32 columns × 16 rows */
        uint32_t fg = css ? COLOR_FG_CSS1 : COLOR_FG_CSS0;
        uint32_t bg = css ? COLOR_BG_CSS1 : COLOR_BG_CSS0;
        for (int row = 0; row < 16; row++) {
            for (int col = 0; col < 32; col++) {
                uint8_t byte = screen[row * 32 + col];
                if (byte & 0x80) {
                    draw_sg4(disp->pixels, col, row, byte);
                } else if (byte & 0x40) {
                    /* Inverse video */
                    draw_char(disp->pixels, col, row, byte, bg, fg);
                } else {
                    draw_char(disp->pixels, col, row, byte, fg, bg);
                }
            }
        }
    }

    SDL_UpdateTexture(disp->texture, NULL, disp->pixels,
                      COCO_SCREEN_W * sizeof(uint32_t));

    SDL_SetRenderDrawColor(disp->renderer, 0, 0, 0, 255);
    SDL_RenderClear(disp->renderer);
    SDL_RenderCopy(disp->renderer, disp->texture, NULL, NULL);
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
    case SDLK_6: return shifted ? '^' : '6';   /* ^ not on CoCo — unmapped */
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
    case SDLK_LEFTBRACKET:  return 0;  /* no CoCo equivalent */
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

/* Use the first available controller if there isn't one in use */
static void open_pad(sdl_display_t *disp) {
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
}

static void update_title(sdl_display_t *disp) {
    char title[128];
    snprintf(title, sizeof(title), "%s%s%s", WINDOW_TITLE,
             disp->arrows_are_joystick ? " | arrows + Alt = joystick (F1)" : "",
             disp->joysticks_swapped ? " | joysticks swapped (F2)" : "");
    SDL_SetWindowTitle(disp->window, title);
}

void sdl_display_add_drop(sdl_display_t *disp, char *filename) {
    if (filename && disp->drop_count < MAX_DROPS)
        disp->drops[disp->drop_count++] = filename;
    else
        SDL_free(filename);
}

int sdl_display_poll(sdl_display_t *disp, bool *key_down, bool *quit) {
    if (!disp) return 0;
    *key_down = false;
    *quit = false;

    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        switch (ev.type) {
        case SDL_QUIT:
            *quit = true;
            return 0;
        case SDL_MOUSEMOTION:
            disp->mouse_x = ev.motion.x;
            disp->mouse_y = ev.motion.y;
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
                disp->joysticks_swapped = !disp->joysticks_swapped;
                update_title(disp);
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

static void read_mouse_joystick(const sdl_display_t *disp, uint8_t *x, uint8_t *y, bool *fire) {
    int win_w = COCO_SCREEN_W * COCO_SCALE;
    int win_h = COCO_SCREEN_H * COCO_SCALE;
    int mx = disp->mouse_x;
    int my = disp->mouse_y;
    if (mx < 0) mx = 0;
    if (mx >= win_w) mx = win_w - 1;
    if (my < 0) my = 0;
    if (my >= win_h) my = win_h - 1;
    *x = (uint8_t)(mx * 63 / (win_w - 1));
    *y = (uint8_t)(my * 63 / (win_h - 1));
    *fire = disp->mouse_button;
}

void sdl_display_get_joysticks(sdl_display_t *disp, uint8_t axis[4], bool fire[2]) {
    if (!disp) return;
    int mouse = disp->joysticks_swapped ? 1 : 0;
    int pad = 1 - mouse;
    read_mouse_joystick(disp, &axis[mouse * 2], &axis[mouse * 2 + 1], &fire[mouse]);
    read_pad_joystick(disp, &axis[pad * 2], &axis[pad * 2 + 1], &fire[pad]);
}

#endif /* EMU09_SDL */
