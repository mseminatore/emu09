#ifndef CASSETTE_H
#define CASSETTE_H

#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>

/*
 * Reading and recording use separate positions, so saving never overwrites
 * earlier programs: blocks are always added at the end of the tape. After a
 * save, the read position is the start of the file just saved.
 */
typedef struct {
    FILE *fp;
    long  read_pos;    /* offset of the next block to read */
    bool  read_only;
} cassette_t;

void cassette_init(cassette_t *cas);
bool cassette_mount(cassette_t *cas, const char *filename);
void cassette_unmount(cassette_t *cas);
/* Move the read position back to the start of the tape */
void cassette_rewind(cassette_t *cas);

/* Read next block from .CAS (skips leader/sync, verifies checksum).
 * Returns false on EOF or read error, and rewinds the tape. */
bool cassette_read_block(cassette_t *cas, uint8_t *type, uint8_t *length,
                         uint8_t *data);

/* Append block to .CAS (leader/sync/type/length/data/checksum). */
bool cassette_write_block(cassette_t *cas, uint8_t type, uint8_t length,
                          const uint8_t *data);

#endif /* CASSETTE_H */
