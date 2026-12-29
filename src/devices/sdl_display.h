#ifndef SDL_DISPLAY_H
#define SDL_DISPLAY_H

#ifdef EMU09_SDL

#include <stdbool.h>
#include <stdint.h>

/* CoCo native resolution: 256x192 (32x16 chars at 8x12 each) */
#define COCO_SCREEN_W  256
#define COCO_SCREEN_H  192
#define COCO_CHAR_W    8
#define COCO_CHAR_H    12
#define COCO_SCALE     3

#include "bus.h"
#include "sam.h"

typedef struct sdl_display sdl_display_t;

/* Lifecycle */
sdl_display_t *sdl_display_init(void);
void sdl_display_shutdown(sdl_display_t *disp);

/* Render one frame from video RAM */
void sdl_display_refresh(sdl_display_t *disp, bus_t *bus, sam_t *sam,
                         uint8_t vdg_mode_bits);

/* Poll SDL events. Returns key code for CoCo, or 0 if none.
   Sets *key_down to true on press, false on release.
   Sets *quit to true if window closed. */
int  sdl_display_poll(sdl_display_t *disp, bool *key_down, bool *quit);

/* Joystick positions (0-63; right X, right Y, left X, left Y) and fire buttons
 * (right, left). The mouse is the right joystick; the first game controller and
 * the joystick keys are the left one. F2 swaps them. */
void sdl_display_get_joysticks(sdl_display_t *disp, uint8_t axis[4], bool fire[2]);

/* Queue a file dropped on the window. Takes ownership of an SDL-allocated name. */
void sdl_display_add_drop(sdl_display_t *disp, char *filename);

/* Take the next file dropped on the window, or NULL. Free it with SDL_free. */
char *sdl_display_take_drop(sdl_display_t *disp);

#endif /* EMU09_SDL */
#endif /* SDL_DISPLAY_H */
