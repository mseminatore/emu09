#include "test.h"
#include "devices/keyboard.h"

/* True if the key at this matrix position reads as pressed */
static bool is_down(keyboard_t *kb, int col, int row) {
    return !(keyboard_read(kb, (uint8_t)~(1 << col)) & (1 << row));
}

static bool shift_down(keyboard_t *kb) { return is_down(kb, 7, 6); }

static void frames(keyboard_t *kb, int n) {
    while (n-- > 0) keyboard_frame_tick(kb);
}

void test_keyboard_main(void) {
    MODULE("Keyboard");
    keyboard_t kb;

    SUITE("Holding and releasing");
    keyboard_init(&kb);
    keyboard_key_event(&kb, 'a', true);
    frames(&kb, 100);
    TESTEX("A held key stays down", is_down(&kb, 1, 0));
    keyboard_key_event(&kb, KEY_UP, true);
    TESTEX("Two keys can be held at once", is_down(&kb, 1, 0) && is_down(&kb, 3, 3));
    keyboard_key_event(&kb, 'a', false);
    TESTEX("Releasing one leaves the other", !is_down(&kb, 1, 0) && is_down(&kb, 3, 3));

    keyboard_init(&kb);
    keyboard_key_event(&kb, 'a', true);
    keyboard_key_event(&kb, 'a', false);
    frames(&kb, 1);
    TESTEX("A quick tap is still seen", is_down(&kb, 1, 0));
    frames(&kb, 10);
    TESTEX("A quick tap ends", !is_down(&kb, 1, 0));

    SUITE("SHIFT");
    keyboard_init(&kb);
    keyboard_key_event(&kb, KEY_SHIFT, true);
    TESTEX("SHIFT alone", shift_down(&kb));
    keyboard_key_event(&kb, ':', true);
    TESTEX("':' is typed without CoCo SHIFT", is_down(&kb, 2, 5) && !shift_down(&kb));
    keyboard_key_event(&kb, ':', false);
    frames(&kb, 10);
    TESTEX("SHIFT is down again afterwards", shift_down(&kb));

    keyboard_init(&kb);
    keyboard_key_event(&kb, '=', true);
    TESTEX("'=' is typed with CoCo SHIFT", is_down(&kb, 5, 5) && shift_down(&kb));

    SUITE("Special keys");
    keyboard_init(&kb);
    keyboard_key_event(&kb, KEY_CLEAR, true);
    TESTEX("CLEAR", is_down(&kb, 1, 6));
    keyboard_init(&kb);
    keyboard_key_event(&kb, KEY_CASE_LOCK, true);
    TESTEX("Case lock is SHIFT+0", is_down(&kb, 0, 4) && shift_down(&kb));
}
