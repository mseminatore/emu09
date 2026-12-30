#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cassette.h"

#define CAS_LEADER_LENGTH 128
#define CAS_BLOCK_HEADER  0x00  /* file name block, starts a new file */

/* Lengths in CPU cycles */
#define ONE_CYCLES       373    /* one cycle at 2400 Hz */
#define ZERO_CYCLES      746    /* one cycle at 1200 Hz */
#define MAX_LISTEN_GAP   9000   /* the program has stopped looking at the signal */
#define MAX_RECORD_GAP   5000   /* the program has stopped putting out a signal */
#define MIN_LEADER_BITS  16
#define MAX_RECORD_BITS  (4u << 20)

void cassette_init(cassette_t *cas) {
    memset(cas, 0, sizeof(*cas));
    cas->play_byte = -1;
}

/* Continue playing at read_pos */
static void stop_playing(cassette_t *cas) {
    cas->play_byte = -1;
    cas->play_bit = 0;
    cas->play_elapsed = 0;
}

static bool can_record(const cassette_t *cas) {
    if (cas->read_only)
        fprintf(stderr, "cassette: tape is read-only, nothing was saved\n");
    return !cas->read_only;
}

static void write_leader(cassette_t *cas) {
    for (int i = 0; i < CAS_LEADER_LENGTH; i++)
        fputc(0x55, cas->fp);
}

/* Index of the bit after the first leader (alternating bits), or 0 if none */
static size_t find_leader(const uint8_t *bits, size_t count) {
    size_t run = 1;
    for (size_t i = 1; i < count; i++) {
        run = (bits[i] != bits[i - 1]) ? run + 1 : 1;
        if (run >= MIN_LEADER_BITS)
            return i + 1;
    }
    return 0;
}

static uint8_t byte_at(const uint8_t *bits) {
    uint8_t value = 0;
    for (int i = 0; i < 8; i++)
        value |= (uint8_t)(bits[i] << i);
    return value;
}

/* The signal ended: add what was recorded to the tape. The file holds whole
 * bytes, so find out where they start from the first sync byte. */
static void finish_recording(cassette_t *cas) {
    const uint8_t *bits = cas->rec_bits;
    size_t count = cas->rec_count;
    bool rom_leader = cas->rom_leader;
    cas->rec_count = 0;
    if (!cas->fp || count < 8)
        return;

    /* Anything without a leader is not a recording, but sound for example */
    size_t pos = find_leader(bits, count);
    if (pos == 0 && !rom_leader)
        return;
    cas->rom_leader = false;
    if (!can_record(cas))
        return;

    size_t start = 0;
    bool new_file = false;
    while (pos > 0 && pos < count && bits[pos] != bits[pos - 1])
        pos++; /* to the end of the leader */
    if (pos + 16 <= count && byte_at(&bits[pos]) == 0x3C) {
        start = pos % 8;
        new_file = byte_at(&bits[pos + 8]) == CAS_BLOCK_HEADER;
    }

    if (fseek(cas->fp, 0, SEEK_END) != 0) return;
    if (new_file) {
        cas->read_pos = ftell(cas->fp);
        stop_playing(cas);
    }
    if (rom_leader)
        write_leader(cas);
    for (size_t i = start; i + 8 <= count; i += 8)
        fputc(byte_at(&bits[i]), cas->fp);
    fflush(cas->fp);
}

static void record_bit(cassette_t *cas, uint8_t bit) {
    if (cas->rec_count == cas->rec_size) {
        size_t size = cas->rec_size ? cas->rec_size * 2 : 4096;
        uint8_t *bits = size <= MAX_RECORD_BITS ? realloc(cas->rec_bits, size) : NULL;
        if (!bits)
            return;
        cas->rec_bits = bits;
        cas->rec_size = size;
    }
    cas->rec_bits[cas->rec_count++] = bit;
}

void cassette_set_motor(cassette_t *cas, bool on) {
    if (!on) {
        finish_recording(cas);
        cas->rom_leader = false;
    }
    cas->motor = on;
}

bool cassette_read_signal(cassette_t *cas, uint64_t cycles) {
    if (!cas->fp || !cas->motor)
        return true;

    uint64_t elapsed = cycles - cas->play_time;
    cas->play_time = cycles;
    if (elapsed < MAX_LISTEN_GAP)
        cas->play_elapsed += elapsed;

    for (;;) {
        if (cas->play_byte < 0) {
            if (fseek(cas->fp, cas->read_pos, SEEK_SET) == 0)
                cas->play_byte = fgetc(cas->fp);
            if (cas->play_byte < 0) {
                stop_playing(cas); /* silence after the end of the tape */
                return true;
            }
        }
        uint64_t length = ((cas->play_byte >> cas->play_bit) & 1) ? ONE_CYCLES : ZERO_CYCLES;
        if (cas->play_elapsed < length)
            return cas->play_elapsed < length / 2;
        cas->play_elapsed -= length;
        if (++cas->play_bit == 8) {
            cas->play_bit = 0;
            cas->play_byte = -1;
            cas->read_pos++;
        }
    }
}

void cassette_write_signal(cassette_t *cas, uint8_t dac6, uint64_t cycles) {
    bool high = dac6 >= 32;
    if (!cas->fp || !cas->motor || high == cas->rec_high)
        return;

    uint64_t length = cycles - cas->rec_edge;
    cas->rec_edge = cycles;
    cas->rec_high = high;

    /* The high half of each cycle tells the bits apart. The low half can be
     * longer, while the program gets the next byte. */
    if (length > (high ? MAX_RECORD_GAP : ZERO_CYCLES))
        finish_recording(cas);
    else if (!high)
        record_bit(cas, length < (ONE_CYCLES + ZERO_CYCLES) / 4);
}

bool cassette_mount(cassette_t *cas, const char *filename) {
    cassette_unmount(cas);

    const char *note = "";
    cas->fp = fopen(filename, "r+b");
    if (!cas->fp && errno == ENOENT) {
        cas->fp = fopen(filename, "w+b");
        note = " (new blank tape)";
    } else if (!cas->fp) {
        cas->fp = fopen(filename, "rb");
        cas->read_only = cas->fp != NULL;
        note = " (read-only)";
    }
    if (!cas->fp) {
        fprintf(stderr, "cassette: cannot open '%s'\n", filename);
        return false;
    }
    snprintf(cas->name, sizeof(cas->name), "%s", filename);
    printf("Cassette: mounted '%s'%s\n", filename, note);
    return true;
}

void cassette_unmount(cassette_t *cas) {
    bool motor = cas->motor;
    finish_recording(cas);
    if (cas->fp)
        fclose(cas->fp);
    free(cas->rec_bits);
    cassette_init(cas);
    cas->motor = motor; /* a program may be waiting for the tape */
}

void cassette_rewind(cassette_t *cas) {
    finish_recording(cas);
    stop_playing(cas);
    cas->read_pos = 0;
}

static bool read_block_at_pos(cassette_t *cas, uint8_t *type, uint8_t *length,
                              uint8_t *data) {
    if (fseek(cas->fp, cas->read_pos, SEEK_SET) != 0) return false;

    /* Skip leader ($55 bytes), find sync ($3C) */
    int c;
    bool in_leader = false;
    while ((c = fgetc(cas->fp)) != EOF) {
        if (c == 0x55) {
            in_leader = true;
        } else if (c == 0x3C && in_leader) {
            break;
        } else {
            in_leader = false;
        }
    }
    if (c == EOF) return false;

    /* Block type */
    c = fgetc(cas->fp);
    if (c == EOF) return false;
    *type = (uint8_t)c;

    /* Block length */
    c = fgetc(cas->fp);
    if (c == EOF) return false;
    *length = (uint8_t)c;

    /* Data bytes */
    if (*length > 0) {
        if (fread(data, 1, *length, cas->fp) != *length)
            return false;
    }

    /* Checksum */
    c = fgetc(cas->fp);
    if (c == EOF) return false;

    uint8_t expected = *type + *length;
    for (int i = 0; i < *length; i++)
        expected += data[i];
    if ((uint8_t)c != expected)
        fprintf(stderr, "cassette: checksum error (got $%02X, expected $%02X)\n",
                (uint8_t)c, expected);

    return true;
}

bool cassette_read_block(cassette_t *cas, uint8_t *type, uint8_t *length,
                         uint8_t *data) {
    if (!cas->fp) return false;
    finish_recording(cas);
    stop_playing(cas);

    if (!read_block_at_pos(cas, type, length, data)) {
        /* End of tape: rewind so that the next attempt starts over */
        cassette_rewind(cas);
        return false;
    }
    cas->read_pos = ftell(cas->fp);
    return true;
}

bool cassette_write_block(cassette_t *cas, uint8_t type, uint8_t length,
                          const uint8_t *data) {
    if (!cas->fp) return false;
    finish_recording(cas);
    cas->rom_leader = false;
    if (!can_record(cas)) return false;

    if (fseek(cas->fp, 0, SEEK_END) != 0) return false;
    if (type == CAS_BLOCK_HEADER) {
        cas->read_pos = ftell(cas->fp);
        stop_playing(cas);
    }

    write_leader(cas);

    /* Sync */
    fputc(0x3C, cas->fp);

    /* Type + length */
    fputc(type, cas->fp);
    fputc(length, cas->fp);

    /* Data */
    if (length > 0 && data != NULL)
        fwrite(data, 1, length, cas->fp);

    /* Checksum */
    uint8_t checksum = type + length;
    for (int i = 0; i < length; i++)
        checksum += data[i];
    fputc(checksum, cas->fp);

    return fflush(cas->fp) == 0 && !ferror(cas->fp);
}
