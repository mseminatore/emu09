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

/* Get mouse position mapped to joystick range (0-63).
   Returns false if mouse is not over the window. */
bool sdl_display_get_mouse_joy(sdl_display_t *disp, uint8_t *x, uint8_t *y);

/* Left joystick position (0-63) and fire button, from the first game controller
 * and the joystick keys. Centered when neither is in use. */
void sdl_display_get_left_joy(sdl_display_t *disp, uint8_t *x, uint8_t *y, bool *fire);

/* Queue a file dropped on the window. Takes ownership of an SDL-allocated name. */
void sdl_display_add_drop(sdl_display_t *disp, char *filename);

/* Take the next file dropped on the window, or NULL. Free it with SDL_free. */
char *sdl_display_take_drop(sdl_display_t *disp);

/* True while the left mouse button is held (joystick fire button) */
bool sdl_display_get_mouse_button(sdl_display_t *disp);

#endif /* EMU09_SDL */
#endif /* SDL_DISPLAY_H */
