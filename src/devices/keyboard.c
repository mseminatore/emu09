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
#define KB_TYPE_GAP_FRAMES 2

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

/* Find the matrix position and SHIFT requirement for a key code */
static bool kb_lookup(int code, kb_key_t *key) {
    key->code = code;
    key->shift = KB_SHIFT_HOST;

    switch (code) {
    case KEY_UP:        key->col = 3; key->row = 3; return true;
    case KEY_DOWN:      key->col = 4; key->row = 3; return true;
    case KEY_LEFT:
    case 0x08:          /* Backspace → LEFT */
    case 0x7F:          key->col = 5; key->row = 3; return true;
    case KEY_RIGHT:     key->col = 6; key->row = 3; return true;
    case KEY_CLEAR:     key->col = 1; key->row = 6; return true;
    case KEY_BREAK:     key->col = 2; key->row = 6; return true;
    case KEY_SHIFT:     key->col = 7; key->row = 6; return true;
    case KEY_CASE_LOCK: key->col = 0; key->row = 4; key->shift = KB_SHIFT_ON; return true;
    }

    for (size_t i = 0; i < KEY_MAP_SIZE; i++) {
        if (key_map[i].key == code) {
            key->col = key_map[i].col;
            key->row = key_map[i].row;
            if (key_map[i].shift)
                key->shift = KB_SHIFT_ON;
            else if (code == ':' || code == '@')
                key->shift = KB_SHIFT_OFF;
            return true;
        }
    }
    return false;
}

/* Rebuild the matrix from the keys that are down */
static void kb_update_matrix(keyboard_t *kb) {
    memset(kb->matrix, 0xFF, sizeof(kb->matrix)); /* all keys up (active low) */

    kb_shift_t shift = KB_SHIFT_HOST;
    for (int i = 0; i < kb->key_count; i++) {
        kb->matrix[kb->keys[i].col] &= (uint8_t)~(1 << kb->keys[i].row);
        if (kb->keys[i].shift != KB_SHIFT_HOST)
            shift = kb->keys[i].shift; /* the newest such key decides */
    }

    /* SHIFT = PB7, PA6 */
    if (shift == KB_SHIFT_ON)
        kb->matrix[7] &= (uint8_t)~(1 << 6);
    else if (shift == KB_SHIFT_OFF)
        kb->matrix[7] |= (1 << 6);
}

static void kb_remove(keyboard_t *kb, int index) {
    kb->key_count--;
    memmove(&kb->keys[index], &kb->keys[index + 1],
            (size_t)(kb->key_count - index) * sizeof(kb->keys[0]));
}

void keyboard_init(keyboard_t *kb) {
    kb->key_count = 0;
    kb->type_gap = 0;
    kb_update_matrix(kb);
}

/* Read one key code from the terminal, or -1 if there is none */
static int read_terminal_key(void) {
    if (!char_available())
        return -1;
    int ch = read_char();

    if (ch == 27) { /* ESC: arrow key sequence */
        if (!char_available())
            return -1;
        ch = read_char();
#ifdef _WIN32
        switch (ch) {
        case 72: return KEY_UP;
        case 80: return KEY_DOWN;
        case 75: return KEY_LEFT;
        case 77: return KEY_RIGHT;
        }
#else
        if (ch != '[' || !char_available())
            return -1;
        switch (read_char()) {
        case 'A': return KEY_UP;
        case 'B': return KEY_DOWN;
        case 'D': return KEY_LEFT;
        case 'C': return KEY_RIGHT;
        }
#endif
        return -1;
    }
    if (ch == 0x02) return KEY_BREAK; /* Ctrl+B */
    if (ch == 0x0C) return KEY_CLEAR; /* Ctrl+L */
    return ch < 0x80 ? ch : -1;
}

void keyboard_update(keyboard_t *kb) {
    /* A terminal reports typed characters, not key presses. Play them back one
     * at a time with a gap, so that repeated letters are seen separately. */
    if (kb->key_count > 0)
        return;
    if (kb->type_gap > 0) {
        kb->type_gap--;
        return;
    }

    int code = read_terminal_key();
    if (code < 0)
        return;
    keyboard_key_event(kb, code, true);
    keyboard_key_event(kb, code, false);
    kb->type_gap = KB_TYPE_GAP_FRAMES;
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

void keyboard_key_event(keyboard_t *kb, int key_code, bool pressed) {
    int i = 0;
    while (i < kb->key_count && kb->keys[i].code != key_code)
        i++;

    if (!pressed) {
        if (i < kb->key_count) {
            kb->keys[i].down = false;
            if (kb->keys[i].min_frames == 0) {
                kb_remove(kb, i);
                kb_update_matrix(kb);
            }
        }
        return;
    }

    kb_key_t key;
    if (!kb_lookup(key_code, &key))
        return;
    key.down = true;
    key.min_frames = KB_MIN_HOLD_FRAMES;

    if (i < kb->key_count)
        kb_remove(kb, i);
    else if (kb->key_count >= KB_MAX_KEYS)
        return;
    kb->keys[kb->key_count++] = key;
    kb_update_matrix(kb);
}

void keyboard_frame_tick(keyboard_t *kb) {
    for (int i = kb->key_count - 1; i >= 0; i--) {
        if (kb->keys[i].min_frames > 0)
            kb->keys[i].min_frames--;
        if (kb->keys[i].min_frames == 0 && !kb->keys[i].down)
            kb_remove(kb, i);
    }
    kb_update_matrix(kb);
}
