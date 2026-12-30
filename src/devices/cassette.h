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
    char  name[256];
    long  read_pos;    /* offset of the next block to read */
    bool  read_only;
    bool  motor;

    /* Playing the tape as a signal, from read_pos */
    uint64_t play_time;    /* CPU cycle of the last look at the signal */
    uint64_t play_elapsed; /* cycles since the current bit started */
    int      play_byte;    /* byte being played, or -1 */
    int      play_bit;     /* bit of it being played (0-7) */

    /* Recording the signal the program puts out */
    uint64_t rec_edge;     /* CPU cycle of the last zero crossing */
    bool     rec_high;
    uint8_t *rec_bits;     /* bits recorded since the signal started, one per byte */
    size_t   rec_count, rec_size;
    bool     rom_leader;   /* the program had the BASIC ROM write the leader */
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

/*
 * The tape hardware, for programs with their own tape routines. The tape only
 * holds bits; each is one cycle, 2400 Hz for 1 and 1200 Hz for 0. Times are in
 * CPU cycles, so that tapes still work when the CPU runs at double speed.
 */
void cassette_set_motor(cassette_t *cas, bool on);

/* The tape signal, as the zero-crossing detector sees it. The tape waits while
 * the program isn't looking. */
bool cassette_read_signal(cassette_t *cas, uint64_t cycles);

/* The program set the DAC, which is the signal to record */
void cassette_write_signal(cassette_t *cas, uint8_t dac6, uint64_t cycles);

#endif /* CASSETTE_H */
