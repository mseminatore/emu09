#include <stdio.h>
#include <string.h>
#include "test.h"
#include "devices/cassette.h"

static const char *TEST_CAS = "test_tape.cas";

static void save(cassette_t *cas, const char *name, uint8_t value) {
    cassette_write_block(cas, 0x00, (uint8_t)strlen(name), (const uint8_t *)name);
    cassette_write_block(cas, 0x01, 1, &value);
    cassette_write_block(cas, 0xFF, 0, NULL);
}

/* True if the next block has this type and first data byte */
static bool next_is(cassette_t *cas, uint8_t type, uint8_t first) {
    uint8_t t, len, data[256] = {0};
    return cassette_read_block(cas, &t, &len, data) && t == type && data[0] == first;
}

/* ---- A program with its own tape routines ---- */

static uint64_t now;

static void put_bits(cassette_t *cas, int value, int count) {
    for (int i = 0; i < count; i++) {
        int half = ((value >> i) & 1) ? 200 : 390; /* about what the BASIC ROM does */
        cassette_write_signal(cas, 60, now);
        now += (uint64_t)half;
        cassette_write_signal(cas, 3, now);
        now += (uint64_t)half;
    }
    now += 100; /* fetch the next byte */
}

/* Next bit, from the length of a whole cycle */
static int get_bit(cassette_t *cas) {
    uint64_t start = now;
    while (cassette_read_signal(cas, now) && now - start < 5000) now += 14;
    while (!cassette_read_signal(cas, now) && now - start < 5000) now += 14;
    return now - start < 560;
}

static int get_byte(cassette_t *cas) {
    int value = 0;
    for (int i = 0; i < 8; i++)
        value |= get_bit(cas) << i;
    return value;
}

/* Read bits until the sync byte */
static bool find_sync(cassette_t *cas) {
    int value = 0;
    for (int i = 0; i < 2000; i++) {
        value = (value >> 1) | (get_bit(cas) << 7);
        if (value == 0x3C) return true;
    }
    return false;
}

static long tape_size(void) {
    FILE *f = fopen(TEST_CAS, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fclose(f);
    return size;
}

static void test_signal(void) {
    cassette_t cas;
    uint8_t t, len, data[256];
    cassette_init(&cas);
    cassette_mount(&cas, TEST_CAS);
    now = 1000;

    SUITE("Tape signal");
    cassette_set_motor(&cas, true);
    put_bits(&cas, 0x0A, 4);              /* the leader starts off a byte boundary */
    for (int i = 0; i < 20; i++) put_bits(&cas, 0x55, 8);
    put_bits(&cas, 0x3C, 8);
    static const uint8_t block[] = { 0x01, 0x02, 0xA5, 0x0F, 0xB7 };
    for (size_t i = 0; i < sizeof(block); i++) put_bits(&cas, block[i], 8);
    cassette_set_motor(&cas, false);
    TESTEX("A recorded signal can be read as a block",
           cassette_read_block(&cas, &t, &len, data) && t == 1 && len == 2 &&
           data[0] == 0xA5 && data[1] == 0x0F);

    cassette_rewind(&cas);
    TESTEX("No signal while the motor is off", !find_sync(&cas));
    cassette_set_motor(&cas, true);
    bool match = find_sync(&cas);
    for (size_t i = 0; i < sizeof(block); i++) {
        if (get_byte(&cas) != block[i]) match = false;
        now += 20000;                     /* busy for a while: the tape waits */
    }
    TESTEX("It can be read as a signal", match);
    TESTEX("Silence after the end", cassette_read_signal(&cas, now += 100) &&
                                    cassette_read_signal(&cas, now += 8000));

    long size = tape_size();
    for (int i = 0; i < 500; i++) put_bits(&cas, 0xFF, 8);
    cassette_set_motor(&cas, false);
    TESTEX("Sound with the motor on is not recorded", tape_size() == size);

    cassette_set_motor(&cas, true);
    cas.rom_leader = true;
    put_bits(&cas, 0x3C, 8);
    for (size_t i = 0; i < sizeof(block); i++) put_bits(&cas, block[i], 8);
    cassette_unmount(&cas);
    TESTEX("A leader written by the ROM is added; removing the tape saves it",
           tape_size() == size + 128 + 6);
    remove(TEST_CAS);
}

void test_cassette_main(void) {
    MODULE("Cassette");

    cassette_t cas;
    uint8_t t, len, data[256];
    remove(TEST_CAS);
    cassette_init(&cas);

    SUITE("Save then load in one session");
    TESTEX("Creates a new tape", cassette_mount(&cas, TEST_CAS));
    TESTEX("Blank tape has no blocks", !cassette_read_block(&cas, &t, &len, data));
    save(&cas, "A", 0x11);
    TESTEX("Header can be read without rewinding", next_is(&cas, 0x00, 'A'));
    TESTEX("Data follows the header", next_is(&cas, 0x01, 0x11));

    SUITE("Recording appends");
    cassette_mount(&cas, TEST_CAS);
    save(&cas, "B", 0x22);
    TESTEX("Read position is the file just saved", next_is(&cas, 0x00, 'B'));
    TESTEX("Second file data is intact", next_is(&cas, 0x01, 0x22));
    TESTEX("End-of-file block", next_is(&cas, 0xFF, 0));
    TESTEX("End of tape is reported", !cassette_read_block(&cas, &t, &len, data));
    TESTEX("Tape rewinds at the end; first file survives", next_is(&cas, 0x00, 'A'));
    cassette_rewind(&cas);
    TESTEX("Rewind goes to the first file", next_is(&cas, 0x00, 'A'));

    cassette_unmount(&cas);
    remove(TEST_CAS);

    test_signal();
}
