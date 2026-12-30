#include <string.h>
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

/* What a program sees when it reads the keyboard until pasting ends */
typedef struct { char keys[32]; int count; } typed_t;

static typed_t type_out(keyboard_t *kb) {
    static const struct { int col, row; bool shift; char c; } keys[] = {
        { 0, 6, false, '\n' }, { 2, 4, true, '"' }, { 3, 3, false, '^' },
        { 7, 3, false, ' ' }, { 1, 0, true, 'A' },
    };
    typed_t t;
    memset(&t, 0, sizeof(t));
    int last = -1;
    for (int frame = 0; frame < 500 && keyboard_is_pasting(kb); frame++) {
        int now = -1;
        for (int i = 0; i < 5; i++)
            if (is_down(kb, keys[i].col, keys[i].row) && shift_down(kb) == keys[i].shift)
                now = i;
        if (now >= 0 && now != last && t.count < 31)
            t.keys[t.count++] = keys[now].c;
        last = now;
        frames(kb, 1);
    }
    return t;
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

    SUITE("Pasting");
    keyboard_init(&kb);
    TESTEX("Not pasting at first", !keyboard_is_pasting(&kb));
    TESTEX("Characters without a key are counted", keyboard_paste(&kb, "a{\xC3\xA9") == 2);
    frames(&kb, 1);
    TESTEX("The key goes down", is_down(&kb, 1, 0) && !shift_down(&kb));
    frames(&kb, 100);
    TESTEX("It waits until the program has seen it",
           is_down(&kb, 1, 0) && keyboard_is_pasting(&kb));
    for (int i = 0; i < 3; i++) { keyboard_read(&kb, 0); frames(&kb, 1); }
    TESTEX("Then it is let go and pasting ends",
           !is_down(&kb, 1, 0) && !keyboard_is_pasting(&kb));

    keyboard_init(&kb);
    TESTEX("CR LF is one ENTER, curly quotes are quotes",
           keyboard_paste(&kb, "\r\n\n\xE2\x80\x9C^\tA") == 0 && kb.paste_len == 6);
    typed_t t = type_out(&kb);
    TESTEX("Everything is typed in order", strcmp(t.keys, "\n\n\"^ A") == 0);

    keyboard_init(&kb);
    keyboard_paste(&kb, "AA");
    t = type_out(&kb);
    TESTEX("Repeated letters are typed twice", strcmp(t.keys, "AA") == 0);

    keyboard_paste(&kb, "AA");
    frames(&kb, 1);
    TESTEX("Pasting is active", keyboard_paste_active(&kb));
    frames(&kb, 200);
    TESTEX("but not when nothing reads the keys",
           !keyboard_paste_active(&kb) && keyboard_is_pasting(&kb));
    keyboard_paste_cancel(&kb);
    TESTEX("Cancelling lets go of the key", !is_down(&kb, 1, 0) && !keyboard_is_pasting(&kb));

    static char big[KB_PASTE_MAX + 11];
    memset(big, 'x', sizeof(big) - 1);
    TESTEX("Too much text is cut off", keyboard_paste(&kb, big) == 10);

    SUITE("Special keys");
    keyboard_init(&kb);
    keyboard_key_event(&kb, KEY_CLEAR, true);
    TESTEX("CLEAR", is_down(&kb, 1, 6));
    keyboard_init(&kb);
    keyboard_key_event(&kb, KEY_CASE_LOCK, true);
    TESTEX("Case lock is SHIFT+0", is_down(&kb, 0, 4) && shift_down(&kb));
}
