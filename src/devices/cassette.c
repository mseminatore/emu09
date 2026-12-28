#include <errno.h>
#include <stdio.h>
#include <string.h>
#include "cassette.h"

#define CAS_LEADER_LENGTH 128
#define CAS_BLOCK_HEADER  0x00  /* file name block, starts a new file */

void cassette_init(cassette_t *cas) {
    cas->fp = NULL;
    cas->read_pos = 0;
    cas->read_only = false;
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
    printf("Cassette: mounted '%s'%s\n", filename, note);
    return true;
}

void cassette_unmount(cassette_t *cas) {
    if (cas->fp)
        fclose(cas->fp);
    cassette_init(cas);
}

void cassette_rewind(cassette_t *cas) {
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

    if (cas->read_only) {
        fprintf(stderr, "cassette: tape is read-only, nothing was saved\n");
        return false;
    }

    if (fseek(cas->fp, 0, SEEK_END) != 0) return false;
    if (type == CAS_BLOCK_HEADER)
        cas->read_pos = ftell(cas->fp);

    /* Leader */
    for (int i = 0; i < CAS_LEADER_LENGTH; i++)
        fputc(0x55, cas->fp);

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
