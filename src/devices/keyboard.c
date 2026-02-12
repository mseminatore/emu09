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
 * CoCo keyboard matrix layout:
 *
 *        Col 0   Col 1   Col 2   Col 3   Col 4   Col 5   Col 6   Col 7
 * Row 0:  @       A       B       C       D       E       F       G
 * Row 1:  H       I       J       K       L       M       N       O
 * Row 2:  P       Q       R       S       T       U       V       W
 * Row 3:  X       Y       Z       UP      DOWN    LEFT    RIGHT   SPACE
 * Row 4:  0       1       2       3       4       5       6       7
 * Row 5:  8       9       :       ;       ,       -       .       /
 * Row 6:  ENTER   CLEAR   BREAK   -       -       -       -       SHIFT
 * Row 7:  (active low accent/shift modifier row — not directly mapped)
 */

typedef struct {
    int key;      /* ASCII or special key code */
    int row;
    int col;
    bool shift;   /* requires SHIFT modifier */
} key_mapping_t;

static const key_mapping_t key_map[] = {
    /* Letters (uppercase mapped to unshifted keys) */
    {'a', 0, 1, false}, {'b', 0, 2, false}, {'c', 0, 3, false}, {'d', 0, 4, false},
    {'e', 0, 5, false}, {'f', 0, 6, false}, {'g', 0, 7, false}, {'h', 1, 0, false},
    {'i', 1, 1, false}, {'j', 1, 2, false}, {'k', 1, 3, false}, {'l', 1, 4, false},
    {'m', 1, 5, false}, {'n', 1, 6, false}, {'o', 1, 7, false}, {'p', 2, 0, false},
    {'q', 2, 1, false}, {'r', 2, 2, false}, {'s', 2, 3, false}, {'t', 2, 4, false},
    {'u', 2, 5, false}, {'v', 2, 6, false}, {'w', 2, 7, false}, {'x', 3, 0, false},
    {'y', 3, 1, false}, {'z', 3, 2, false},

    /* Uppercase = shifted */
    {'A', 0, 1, true}, {'B', 0, 2, true}, {'C', 0, 3, true}, {'D', 0, 4, true},
    {'E', 0, 5, true}, {'F', 0, 6, true}, {'G', 0, 7, true}, {'H', 1, 0, true},
    {'I', 1, 1, true}, {'J', 1, 2, true}, {'K', 1, 3, true}, {'L', 1, 4, true},
    {'M', 1, 5, true}, {'N', 1, 6, true}, {'O', 1, 7, true}, {'P', 2, 0, true},
    {'Q', 2, 1, true}, {'R', 2, 2, true}, {'S', 2, 3, true}, {'T', 2, 4, true},
    {'U', 2, 5, true}, {'V', 2, 6, true}, {'W', 2, 7, true}, {'X', 3, 0, true},
    {'Y', 3, 1, true}, {'Z', 3, 2, true},

    /* Numbers */
    {'0', 4, 0, false}, {'1', 4, 1, false}, {'2', 4, 2, false}, {'3', 4, 3, false},
    {'4', 4, 4, false}, {'5', 4, 5, false}, {'6', 4, 6, false}, {'7', 4, 7, false},
    {'8', 5, 0, false}, {'9', 5, 1, false},

    /* Punctuation */
    {':', 5, 2, false}, {';', 5, 3, false}, {',', 5, 4, false},
    {'-', 5, 5, false}, {'.', 5, 6, false}, {'/', 5, 7, false},
    {'@', 0, 0, false},

    /* Special keys */
    {' ',  3, 7, false},  /* SPACE */
    {'\r', 6, 0, false},  /* ENTER */
    {'\n', 6, 0, false},  /* ENTER (newline) */

    /* Shifted punctuation that maps to CoCo keys */
    {'!', 4, 1, true},  {'\"', 4, 2, true}, {'#', 4, 3, true},
    {'$', 4, 4, true},  {'%', 4, 5, true},  {'&', 4, 6, true},
    {'\'', 4, 7, true}, {'(', 5, 0, true},  {')', 5, 1, true},
    {'*', 5, 2, true},  {'+', 5, 3, true},  {'<', 5, 4, true},
    {'=', 5, 5, true},  {'>', 5, 6, true},  {'?', 5, 7, true},
};

#define KEY_MAP_SIZE (sizeof(key_map) / sizeof(key_map[0]))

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
    memset(kb->hold, 0, sizeof(kb->hold));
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
    case 0x80: kb->matrix[3] &= ~(1 << 3); return; /* UP */
    case 0x81: kb->matrix[3] &= ~(1 << 4); return; /* DOWN */
    case 0x82: kb->matrix[3] &= ~(1 << 5); return; /* LEFT */
    case 0x83: kb->matrix[3] &= ~(1 << 6); return; /* RIGHT */
    }

    /* BREAK key (Ctrl+B or ESC) */
    if (ch == 0x02) { /* Ctrl+B */
        kb->matrix[6] &= ~(1 << 2); /* BREAK */
        kb->break_key = true;
        return;
    }

    /* Backspace → LEFT arrow */
    if (ch == 8 || ch == 127) {
        kb->matrix[3] &= ~(1 << 5);
        return;
    }

    /* Look up in key map */
    for (size_t i = 0; i < KEY_MAP_SIZE; i++) {
        if (key_map[i].key == ch) {
            kb->matrix[key_map[i].row] &= ~(1 << key_map[i].col);
            if (key_map[i].shift)
                kb->matrix[6] &= ~(1 << 7); /* SHIFT */
            return;
        }
    }
}

uint8_t keyboard_read(keyboard_t *kb, uint8_t row_select) {
    /* row_select: each bit selects a row (active low) */
    uint8_t result = 0xFF;
    for (int row = 0; row < KB_ROWS; row++) {
        if (!(row_select & (1 << row))) {
            /* this row is selected (active low) */
            result &= kb->matrix[row];
        }
    }
    return result;
}

static void kb_press(keyboard_t *kb, int row, int col) {
    kb->matrix[row] &= ~(1 << col);
    kb->hold[row][col] = KB_MIN_HOLD_FRAMES;
}

static void kb_release(keyboard_t *kb, int row, int col) {
    /* Only release if hold timer has expired */
    if (kb->hold[row][col] == 0)
        kb->matrix[row] |= (1 << col);
}

void keyboard_key_event(keyboard_t *kb, int key_code, bool pressed) {
    /* Arrow keys */
    switch (key_code) {
    case 0x80: /* UP */
        if (pressed) kb_press(kb, 3, 3); else kb_release(kb, 3, 3);
        return;
    case 0x81: /* DOWN */
        if (pressed) kb_press(kb, 3, 4); else kb_release(kb, 3, 4);
        return;
    case 0x82: /* LEFT */
        if (pressed) kb_press(kb, 3, 5); else kb_release(kb, 3, 5);
        return;
    case 0x83: /* RIGHT */
        if (pressed) kb_press(kb, 3, 6); else kb_release(kb, 3, 6);
        return;
    case 0x84: /* BREAK (ESC) */
        if (pressed) { kb_press(kb, 6, 2); kb->break_key = true; }
        else { kb_release(kb, 6, 2); kb->break_key = false; }
        return;
    case 0x85: /* SHIFT */
        if (pressed) kb_press(kb, 6, 7); else kb_release(kb, 6, 7);
        return;
    case 0x08: /* Backspace → LEFT */
        if (pressed) kb_press(kb, 3, 5); else kb_release(kb, 3, 5);
        return;
    }

    /* Look up in key map */
    for (size_t i = 0; i < KEY_MAP_SIZE; i++) {
        if (key_map[i].key == key_code) {
            if (pressed) {
                kb_press(kb, key_map[i].row, key_map[i].col);
                if (key_map[i].shift)
                    kb_press(kb, 6, 7);
            } else {
                kb_release(kb, key_map[i].row, key_map[i].col);
                if (key_map[i].shift)
                    kb_release(kb, 6, 7);
            }
            return;
        }
    }
}

void keyboard_frame_tick(keyboard_t *kb) {
    for (int row = 0; row < KB_ROWS; row++) {
        for (int col = 0; col < KB_COLS; col++) {
            if (kb->hold[row][col] > 0) {
                kb->hold[row][col]--;
                if (kb->hold[row][col] == 0) {
                    /* Hold expired — release key */
                    kb->matrix[row] |= (1 << col);
                }
            }
        }
    }
}
