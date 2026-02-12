#ifndef KEYBOARD_H
#define KEYBOARD_H

#include <stdint.h>
#include <stdbool.h>

/*
 * CoCo keyboard matrix: 8 rows × 7 columns
 * PIA0 port B output selects row (active low)
 * PIA0 port A input returns column data (active low)
 */

#define KB_ROWS 8
#define KB_COLS 8
#define KB_MIN_HOLD_FRAMES 4  /* minimum frames to hold a key press */

typedef struct {
    uint8_t matrix[KB_ROWS]; /* each byte = column bits for that row (active low) */
    uint8_t hold[KB_ROWS][KB_COLS]; /* hold countdown per key position */
    bool    break_key;       /* BREAK key state */
} keyboard_t;

void    keyboard_init(keyboard_t *kb);
void    keyboard_update(keyboard_t *kb);  /* poll terminal for key input */
uint8_t keyboard_read(keyboard_t *kb, uint8_t row_select); /* read columns for selected rows */

/* SDL key event: press or release a key by ASCII/special code */
void    keyboard_key_event(keyboard_t *kb, int key_code, bool pressed);

/* Decrement hold counters — call once per frame */
void    keyboard_frame_tick(keyboard_t *kb);

#endif /* KEYBOARD_H */
