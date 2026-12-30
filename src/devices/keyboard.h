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

/* Key codes other than ASCII */
#define KEY_UP        0x80
#define KEY_DOWN      0x81
#define KEY_LEFT      0x82
#define KEY_RIGHT     0x83
#define KEY_BREAK     0x84
#define KEY_SHIFT     0x85
#define KEY_CLEAR     0x86
#define KEY_CASE_LOCK 0x87  /* SHIFT+0: toggles upper/lower case in BASIC */

#define KB_PASTE_MAX 65536  /* pasted keys waiting to be typed */

#define KB_MAX_KEYS 16      /* keys that can be down at once */

/* What a held key needs from the CoCo SHIFT key */
typedef enum {
    KB_SHIFT_HOST,          /* same as the host's Shift key */
    KB_SHIFT_ON,
    KB_SHIFT_OFF            /* e.g. ':' is typed with Shift on a PC, without on a CoCo */
} kb_shift_t;

typedef struct {
    int        code;
    int        col, row;
    kb_shift_t shift;
    int        min_frames;  /* frames the key must still stay down to be seen */
    bool       down;        /* not yet released on the host */
} kb_key_t;

typedef struct {
    uint8_t  matrix[KB_ROWS]; /* matrix[col] = PA row bits for that PB column (active low) */
    kb_key_t keys[KB_MAX_KEYS]; /* keys currently down, oldest first */
    int      key_count;
    int      type_gap;      /* terminal input: idle frames before the next key */
    uint8_t  scanned;       /* columns read since the last frame (1 = read) */

    uint8_t  paste[KB_PASTE_MAX]; /* key codes */
    int      paste_len, paste_pos;
    kb_key_t paste_key;     /* pasted key being typed; .down = pressed, else let go */
    int      paste_seen;    /* frames in which the program has looked at it */
    int      paste_stalled; /* frames since it last did */
} keyboard_t;

void    keyboard_init(keyboard_t *kb);
void    keyboard_update(keyboard_t *kb);  /* poll terminal for key input */
uint8_t keyboard_read(keyboard_t *kb, uint8_t col_select); /* read rows for selected columns */

/* Press or release a key by ASCII/special code. A key stays down until it is
 * released, and always long enough for BASIC to notice it. */
void    keyboard_key_event(keyboard_t *kb, int key_code, bool pressed);

/* Let go of released keys once their minimum time is up — call once per frame */
void    keyboard_frame_tick(keyboard_t *kb);

/* Type UTF-8 text, after any that is still being typed. Every key is held until
 * the program has looked at it, so none are lost while BASIC is busy storing a
 * line. Returns how many characters were left out: not on the CoCo keyboard, or
 * no room. */
int     keyboard_paste(keyboard_t *kb, const char *text);
void    keyboard_paste_cancel(keyboard_t *kb);
bool    keyboard_is_pasting(const keyboard_t *kb);

/* True if pasting and the program is reading it, so it is worth hurrying */
bool    keyboard_paste_active(const keyboard_t *kb);

#endif /* KEYBOARD_H */
