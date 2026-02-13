#ifndef VDG_H
#define VDG_H

#include <stdint.h>
#include <stdbool.h>
#include "bus.h"
#include "sam.h"

/*
 * MC6847 VDG (Video Display Generator)
 * Text-mode terminal rendering using ANSI escape codes
 *
 * VDG mode bits (from PIA1 port B, masked to upper 5 bits):
 *   Bit 3: GM2  \
 *   Bit 4: GM1   > graphics mode select
 *   Bit 5: GM0  /
 *   Bit 6: A/G  (alpha/graphics: 0=alpha, 1=graphics)
 *   Bit 7: CSS  (color set select)
 *
 * In alphanumeric mode (A/G=0):
 *   - 32×16 display, internal character generator
 *   - Bit 7 of video byte: 0=alpha, 1=semigraphics
 *   - Bit 6 of video byte: inverse flag (alpha only)
 */

#define VDG_COLS 32
#define VDG_ROWS 16
#define VDG_TEXT_SIZE (VDG_COLS * VDG_ROWS)

typedef struct {
    uint8_t  mode_bits;     /* from PIA1 port B */
    bool     dirty;         /* screen needs refresh */
    uint8_t  last_screen[VDG_TEXT_SIZE]; /* for change detection */
    bool     first_refresh;
} vdg_t;

void vdg_init(vdg_t *vdg);
void vdg_set_mode(vdg_t *vdg, uint8_t pia1b_output);
void vdg_refresh(vdg_t *vdg, bus_t *bus, sam_t *sam);

#endif /* VDG_H */
