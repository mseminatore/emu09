#ifndef CASSETTE_H
#define CASSETTE_H

#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>

typedef struct {
    FILE *fp;
} cassette_t;

void cassette_init(cassette_t *cas);
bool cassette_mount(cassette_t *cas, const char *filename);
void cassette_unmount(cassette_t *cas);
void cassette_rewind(cassette_t *cas);

/* Read next block from .CAS (skips leader/sync, verifies checksum).
 * Returns false on EOF or read error. */
bool cassette_read_block(cassette_t *cas, uint8_t *type, uint8_t *length,
                         uint8_t *data);

/* Write block to .CAS (leader/sync/type/length/data/checksum). */
bool cassette_write_block(cassette_t *cas, uint8_t type, uint8_t length,
                          const uint8_t *data);

#endif /* CASSETTE_H */
