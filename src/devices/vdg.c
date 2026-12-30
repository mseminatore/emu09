#include <stdio.h>
#include <string.h>
#include "vdg.h"

/*
 * MC6847 internal character set (uppercase only + symbols).
 * Characters 0x00-0x1F are inverse, 0x20-0x3F are normal,
 * 0x40-0x5F are normal, 0x60-0x7F are inverse.
 * Bit 7 set = semigraphics 4.
 *
 * For terminal rendering, we map CoCo character codes to ASCII.
 */

/* CoCo character code to ASCII mapping */
static char coco_to_ascii(uint8_t ch) {
    if (ch & 0x80) return ' '; /* semigraphics placeholder */

    /* Strip inverse bit for character lookup */
    uint8_t c = ch & 0x3F;

    if (c == 0x00) return '@';
    if (c >= 0x01 && c <= 0x1A) return (char)('A' + c - 1);
    if (c == 0x1B) return '[';
    if (c == 0x1C) return '\\';
    if (c == 0x1D) return ']';
    if (c == 0x1E) return '^';
    if (c == 0x1F) return '_';
    if (c == 0x20) return ' ';
    if (c >= 0x21 && c <= 0x3F) return (char)('!' + c - 0x21);

    return '?';
}

/* Check if character is inverse video */
static bool is_inverse(uint8_t ch) {
    if (ch & 0x80) return false;
    return (ch & 0x40) != 0;
}

/* ANSI color codes for CoCo semigraphics-4 colors (not affected by CSS) */
static const char *sg4_color(int color_index) {
    static const char *colors[] = {
        "\x1b[42m", /* green */
        "\x1b[43m", /* yellow */
        "\x1b[44m", /* blue */
        "\x1b[41m", /* red */
        "\x1b[47m", /* buff/white */
        "\x1b[46m", /* cyan */
        "\x1b[45m", /* magenta */
        "\x1b[43m", /* orange → yellow */
    };
    return colors[color_index & 7];
}

vdg_mode_t vdg_decode_mode(uint8_t pia1b_output) {
    vdg_mode_t mode;
    mode.graphics = (pia1b_output & 0x80) != 0;
    mode.css = (pia1b_output & 0x08) != 0;
    mode.gm = (pia1b_output >> 4) & 0x07;
    return mode;
}

int vdg_bytes_per_row(vdg_mode_t mode) {
    if (!mode.graphics)
        return 32;
    return (mode.gm == 0 || mode.gm == 1 || mode.gm == 3 || mode.gm == 5) ? 16 : 32;
}

void vdg_init(vdg_t *vdg) {
    vdg->mode_bits = 0;
    vdg->dirty = true;
    vdg->first_refresh = true;
    memset(vdg->last_screen, 0, sizeof(vdg->last_screen));
}

void vdg_set_mode(vdg_t *vdg, uint8_t pia1b_output) {
    if (vdg->mode_bits != pia1b_output) {
        vdg->mode_bits = pia1b_output;
        vdg->dirty = true;
    }
}

void vdg_refresh(vdg_t *vdg, bus_t *bus, sam_t *sam) {
    uint16_t vram_base = sam_get_video_base(sam);
    bool ag = vdg_decode_mode(vdg->mode_bits).graphics;

    /* Read current video RAM */
    uint8_t screen[VDG_TEXT_SIZE];
    for (int i = 0; i < VDG_TEXT_SIZE; i++)
        screen[i] = bus->ram[(uint16_t)(vram_base + i)];

    /* Check for changes */
    if (!vdg->first_refresh && !vdg->dirty &&
        memcmp(screen, vdg->last_screen, VDG_TEXT_SIZE) == 0)
        return;

    memcpy(vdg->last_screen, screen, VDG_TEXT_SIZE);
    vdg->dirty = false;
    vdg->first_refresh = false;

    /* Move cursor to top-left and draw border */
    printf("\x1b[H"); /* cursor home */
    printf("\x1b[32m"); /* green text for border */
    printf("+--------------------------------+\n");

    if (ag) {
        /* Graphics mode — show placeholder */
        for (int row = 0; row < VDG_ROWS; row++) {
            printf("|");
            for (int col = 0; col < VDG_COLS; col++) {
                uint8_t byte = screen[row * VDG_COLS + col];
                (void)byte;
                printf(" ");
            }
            printf("|\n");
        }
    } else {
        /* Alphanumeric / Semigraphics-4 mode */
        for (int row = 0; row < VDG_ROWS; row++) {
            printf("\x1b[0m\x1b[32m|"); /* green border */
            for (int col = 0; col < VDG_COLS; col++) {
                uint8_t byte = screen[row * VDG_COLS + col];

                if (byte & 0x80) {
                    /* Semigraphics 4: 4 quadrants + 3-bit color */
                    int color = (byte >> 4) & 0x07;
                    bool tl = (byte & 0x08) != 0;
                    bool tr = (byte & 0x04) != 0;
                    bool bl = (byte & 0x02) != 0;
                    bool br = (byte & 0x01) != 0;

                    /* Use Unicode block characters for quadrants */
                    if (tl && tr && bl && br) {
                        printf("%s ", sg4_color(color));
                    } else if (!tl && !tr && !bl && !br) {
                        printf("\x1b[0m ");
                    } else {
                        /* Approximate with half-blocks */
                        printf("%s ", sg4_color(color));
                    }
                    printf("\x1b[0m");
                } else if (vdg->lowercase && byte < 0x20) {
                    printf("\x1b[7m%c\x1b[0m", byte == 0x1F ? '_' : '`' + byte);
                } else if (is_inverse(byte)) {
                    printf("\x1b[7m%c\x1b[0m", coco_to_ascii(byte));
                } else {
                    char c = coco_to_ascii(byte);
                    printf("\x1b[32m%c", c); /* green text like CoCo */
                }
            }
            printf("\x1b[0m\x1b[32m|\n");
        }
    }

    printf("+--------------------------------+\x1b[0m\n");
    fflush(stdout);
}
