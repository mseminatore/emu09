#ifndef KEYBOARD_H
#define KEYBOARD_H

#include <stdint.h>
#include <stdbool.h>

/*
 * CoCo keyboard matrix: 8 columns (PB) × 8 rows (PA)
 * PIA0 Port B (ORB) selects column (active low)
 * PIA0 Port A returns row data (active low)
 */

#define KB_ROWS 8
#define KB_COLS 8

typedef struct {
    uint8_t matrix[KB_ROWS]; /* matrix[col] = PA row bits for that PB column (active low) */
    bool    break_key;       /* BREAK key state */
} keyboard_t;

void    keyboard_init(keyboard_t *kb);
void    keyboard_update(keyboard_t *kb);  /* poll terminal for key input */
uint8_t keyboard_read(keyboard_t *kb, uint8_t col_select); /* read rows for selected columns */

/* SDL key event: press or release a key by ASCII/special code */
void    keyboard_key_event(keyboard_t *kb, int key_code, bool pressed);

/* Decrement hold counters — call once per frame */
void    keyboard_frame_tick(keyboard_t *kb);

#endif /* KEYBOARD_H */
