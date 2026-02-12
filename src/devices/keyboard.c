#include <string.h>
#include "keyboard.h"

#ifdef _WIN32
#include <conio.h>
#else
#include <unistd.h>
#include <fcntl.h>
#include <sys/select.h>
#endif

/*
 * CoCo keyboard matrix layout (from Color BASIC 1.1 ROM):
 *
 * BASIC scans by driving PB columns low (one at a time via ROL)
 * and reading PA rows. keycode = PA_row * 8 + PB_column.
 *
 *          PB0     PB1     PB2     PB3     PB4     PB5     PB6     PB7
 * PA0:      @       A       B       C       D       E       F       G
 * PA1:      H       I       J       K       L       M       N       O
 * PA2:      P       Q       R       S       T       U       V       W
 * PA3:      X       Y       Z       UP      DOWN    LEFT    RIGHT   SPACE
 * PA4:      0       1       2       3       4       5       6       7
 * PA5:      8       9       :       ;       ,       -       .       /
 * PA6:    ENTER    CLEAR   BREAK    -       -       -       -      SHIFT
 * PA7:      -       -       -       -       -       -       -       -
 *
 * matrix[col] = PA row bits for PB column 'col' (active low).
 * keyboard_read selects matrix entries by PB ORB and returns PA data.
 */

typedef struct {
    int key;      /* ASCII or special key code */
    int col;      /* PB column (matrix index, 0-7) */
    int row;      /* PA row (bit position, 0-7) */
    bool shift;   /* requires SHIFT modifier */
} key_mapping_t;

static const key_mapping_t key_map[] = {
    /* Letters: col=PB column, row=PA row */
    {'a', 1, 0, false}, {'b', 2, 0, false}, {'c', 3, 0, false}, {'d', 4, 0, false},
    {'e', 5, 0, false}, {'f', 6, 0, false}, {'g', 7, 0, false}, {'h', 0, 1, false},
    {'i', 1, 1, false}, {'j', 2, 1, false}, {'k', 3, 1, false}, {'l', 4, 1, false},
    {'m', 5, 1, false}, {'n', 6, 1, false}, {'o', 7, 1, false}, {'p', 0, 2, false},
    {'q', 1, 2, false}, {'r', 2, 2, false}, {'s', 3, 2, false}, {'t', 4, 2, false},
    {'u', 5, 2, false}, {'v', 6, 2, false}, {'w', 7, 2, false}, {'x', 0, 3, false},
    {'y', 1, 3, false}, {'z', 2, 3, false},

    /* Uppercase = shifted */
    {'A', 1, 0, true}, {'B', 2, 0, true}, {'C', 3, 0, true}, {'D', 4, 0, true},
    {'E', 5, 0, true}, {'F', 6, 0, true}, {'G', 7, 0, true}, {'H', 0, 1, true},
    {'I', 1, 1, true}, {'J', 2, 1, true}, {'K', 3, 1, true}, {'L', 4, 1, true},
    {'M', 5, 1, true}, {'N', 6, 1, true}, {'O', 7, 1, true}, {'P', 0, 2, true},
    {'Q', 1, 2, true}, {'R', 2, 2, true}, {'S', 3, 2, true}, {'T', 4, 2, true},
    {'U', 5, 2, true}, {'V', 6, 2, true}, {'W', 7, 2, true}, {'X', 0, 3, true},
    {'Y', 1, 3, true}, {'Z', 2, 3, true},

    /* Numbers */
    {'0', 0, 4, false}, {'1', 1, 4, false}, {'2', 2, 4, false}, {'3', 3, 4, false},
    {'4', 4, 4, false}, {'5', 5, 4, false}, {'6', 6, 4, false}, {'7', 7, 4, false},
    {'8', 0, 5, false}, {'9', 1, 5, false},

    /* Punctuation */
    {':', 2, 5, false}, {';', 3, 5, false}, {',', 4, 5, false},
    {'-', 5, 5, false}, {'.', 6, 5, false}, {'/', 7, 5, false},
    {'@', 0, 0, false},

    /* Special keys */
    {' ',  7, 3, false},  /* SPACE */
    {'\r', 0, 6, false},  /* ENTER */
    {'\n', 0, 6, false},  /* ENTER (newline) */

    /* Shifted punctuation that maps to CoCo keys */
    {'!', 1, 4, true},  {'\"', 2, 4, true}, {'#', 3, 4, true},
    {'$', 4, 4, true},  {'%', 5, 4, true},  {'&', 6, 4, true},
    {'\'', 7, 4, true}, {'(', 0, 5, true},  {')', 1, 5, true},
    {'*', 2, 5, true},  {'+', 3, 5, true},  {'<', 4, 5, true},
    {'=', 5, 5, true},  {'>', 6, 5, true},  {'?', 7, 5, true},
};

#define KEY_MAP_SIZE (sizeof(key_map) / sizeof(key_map[0]))

#define KB_MIN_HOLD_FRAMES 4
static uint8_t kb_hold[KB_ROWS][KB_COLS]; /* hold countdown per key position */

static bool char_available(void) {
#ifdef _WIN32
    return _kbhit() != 0;
#else
    struct timeval tv = {0, 0};
    fd_set fds;
    FD_ZERO(&fds);
    FD_SET(STDIN_FILENO, &fds);
    return select(1, &fds, NULL, NULL, &tv) > 0;
#endif
}

static int read_char(void) {
#ifdef _WIN32
    return _getch();
#else
    uint8_t c;
    if (read(STDIN_FILENO, &c, 1) == 1)
        return c;
    return -1;
#endif
}

void keyboard_init(keyboard_t *kb) {
    memset(kb->matrix, 0xFF, sizeof(kb->matrix)); /* all keys up (active low) */
    memset(kb_hold, 0, sizeof(kb_hold));
    kb->break_key = false;
}

void keyboard_update(keyboard_t *kb) {
    /* Reset all keys to unpressed */
    memset(kb->matrix, 0xFF, sizeof(kb->matrix));
    kb->break_key = false;

    if (!char_available())
        return;

    int ch = read_char();
    if (ch < 0)
        return;

    /* Handle escape sequences for arrow keys */
    if (ch == 27) { /* ESC */
#ifdef _WIN32
        if (char_available()) {
            int ch2 = read_char();
            switch (ch2) {
            case 72: ch = 0x80; break; /* UP */
            case 80: ch = 0x81; break; /* DOWN */
            case 75: ch = 0x82; break; /* LEFT */
            case 77: ch = 0x83; break; /* RIGHT */
            default: return;
            }
        } else {
            return; /* lone ESC */
        }
#else
        if (!char_available()) return;
        int ch2 = read_char();
        if (ch2 == '[') {
            if (!char_available()) return;
            int ch3 = read_char();
            switch (ch3) {
            case 'A': ch = 0x80; break; /* UP */
            case 'B': ch = 0x81; break; /* DOWN */
            case 'D': ch = 0x82; break; /* LEFT */
            case 'C': ch = 0x83; break; /* RIGHT */
            default: return;
            }
        } else {
            return;
        }
#endif
    }

    /* Arrow keys */
    switch (ch) {
    case 0x80: kb->matrix[3] &= ~(1 << 3); return; /* UP: PB3, PA3 */
    case 0x81: kb->matrix[4] &= ~(1 << 3); return; /* DOWN: PB4, PA3 */
    case 0x82: kb->matrix[5] &= ~(1 << 3); return; /* LEFT: PB5, PA3 */
    case 0x83: kb->matrix[6] &= ~(1 << 3); return; /* RIGHT: PB6, PA3 */
    }

    /* BREAK key (Ctrl+B or ESC) */
    if (ch == 0x02) { /* Ctrl+B */
        kb->matrix[2] &= ~(1 << 6); /* BREAK: PB2, PA6 */
        kb->break_key = true;
        return;
    }

    /* Backspace → LEFT arrow */
    if (ch == 8 || ch == 127) {
        kb->matrix[5] &= ~(1 << 3); /* LEFT: PB5, PA3 */
        return;
    }

    /* Look up in key map */
    for (size_t i = 0; i < KEY_MAP_SIZE; i++) {
        if (key_map[i].key == ch) {
            kb->matrix[key_map[i].col] &= ~(1 << key_map[i].row);
            if (key_map[i].shift)
                kb->matrix[7] &= ~(1 << 6); /* SHIFT = PB7, PA6 */
            return;
        }
    }
}

uint8_t keyboard_read(keyboard_t *kb, uint8_t col_select) {
    /* col_select: PB ORB value, each bit selects a column (active low) */
    uint8_t result = 0xFF;
    for (int col = 0; col < KB_ROWS; col++) {
        if (!(col_select & (1 << col))) {
            /* this column is selected (active low) */
            result &= kb->matrix[col];
        }
    }
    return result;
}

static void kb_press(keyboard_t *kb, int col, int row) {
    kb->matrix[col] &= ~(1 << row);
    kb_hold[col][row] = KB_MIN_HOLD_FRAMES;
}

static void kb_release(keyboard_t *kb, int col, int row) {
    /* Only release if hold timer has expired */
    if (kb_hold[col][row] == 0)
        kb->matrix[col] |= (1 << row);
}

void keyboard_key_event(keyboard_t *kb, int key_code, bool pressed) {
    /* Ignore key-up events — keys auto-release via frame tick hold timer */
    if (!pressed)
        return;

    /* Arrow keys (col=PB, row=PA) */
    switch (key_code) {
    case 0x80: /* UP */
        kb_press(kb, 3, 3);
        return;
    case 0x81: /* DOWN */
        kb_press(kb, 4, 3);
        return;
    case 0x82: /* LEFT */
        kb_press(kb, 5, 3);
        return;
    case 0x83: /* RIGHT */
        kb_press(kb, 6, 3);
        return;
    case 0x84: /* BREAK (ESC) */
        kb_press(kb, 2, 6);
        kb->break_key = true;
        return;
    case 0x85: /* SHIFT */
        kb_press(kb, 7, 6);
        return;
    case 0x08: /* Backspace → LEFT */
        kb_press(kb, 5, 3);
        return;
    }

    /* Look up in key map */
    for (size_t i = 0; i < KEY_MAP_SIZE; i++) {
        if (key_map[i].key == key_code) {
            kb_press(kb, key_map[i].col, key_map[i].row);
            if (key_map[i].shift)
                kb_press(kb, 7, 6); /* SHIFT = PB7, PA6 */
            return;
        }
    }
}

void keyboard_frame_tick(keyboard_t *kb) {
    for (int col = 0; col < KB_ROWS; col++) {
        for (int row = 0; row < KB_COLS; row++) {
            if (kb_hold[col][row] > 0) {
                kb_hold[col][row]--;
                if (kb_hold[col][row] == 0) {
                    /* Hold expired — release key */
                    kb->matrix[col] |= (1 << row);
                }
            }
        }
    }
}
