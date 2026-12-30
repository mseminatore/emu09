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
#define COCO_SCALE     3   /* window size to start with */

typedef struct sdl_display sdl_display_t;

/* Lifecycle */
sdl_display_t *sdl_display_init(void);
void sdl_display_shutdown(sdl_display_t *disp);

/* Draw one of the 192 scan lines from the 16 or 32 bytes of video memory it shows */
void sdl_display_draw_line(sdl_display_t *disp, int line, const uint8_t *data,
                           uint8_t vdg_mode_bits);

/* Show lowercase letters as such, not as reversed capitals. F6 changes it too. */
void sdl_display_set_lowercase(sdl_display_t *disp, bool on);

/* Show the lines drawn so far in the window */
void sdl_display_present(sdl_display_t *disp);

/* The picture as COCO_SCREEN_W x COCO_SCREEN_H ARGB pixels */
const uint32_t *sdl_display_get_pixels(const sdl_display_t *disp);

/* Poll SDL events. Returns key code for CoCo, or 0 if none.
   Sets *key_down to true on press, false on release.
   Sets *quit to true if window closed. */
int  sdl_display_poll(sdl_display_t *disp, bool *key_down, bool *quit);

/* Joystick positions (0-63; right X, right Y, left X, left Y) and fire buttons
 * (right, left). One joystick is the mouse, the other the first game controller
 * and the joystick keys. The mouse is the right one until a controller is
 * connected, which then takes its place. F2 swaps them. */
void sdl_display_get_joysticks(sdl_display_t *disp, uint8_t axis[4], bool fire[2]);

/* Queue a file dropped on the window. Takes ownership of an SDL-allocated name. */
void sdl_display_add_drop(sdl_display_t *disp, char *filename);

/* Take the next file dropped on the window, or NULL. Free it with SDL_free. */
char *sdl_display_take_drop(sdl_display_t *disp);

/* Take the text to paste (Ctrl+V or Cmd+V), or NULL. Free it with SDL_free. */
char *sdl_display_take_paste(sdl_display_t *disp);

/* Take what was last asked for with a function key */
typedef enum {
    SDL_DISPLAY_NO_COMMAND,
    SDL_DISPLAY_RESET,        /* F10 */
    SDL_DISPLAY_POWER_CYCLE,  /* Shift+F10 */
    SDL_DISPLAY_SAVE_STATE,   /* F5 */
    SDL_DISPLAY_LOAD_STATE    /* F8 */
} sdl_display_command_t;
sdl_display_command_t sdl_display_take_command(sdl_display_t *disp);

/* Show a short message in the title bar for a few seconds. The text must stay valid. */
void sdl_display_show_message(sdl_display_t *disp, const char *message);

#endif /* EMU09_SDL */
#endif /* SDL_DISPLAY_H */
