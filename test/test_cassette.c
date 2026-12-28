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
}
