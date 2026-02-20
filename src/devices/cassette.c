#include <stdio.h>
#include <string.h>
#include "cassette.h"

#define CAS_LEADER_LENGTH 128

void cassette_init(cassette_t *cas) {
    cas->fp = NULL;
}

bool cassette_mount(cassette_t *cas, const char *filename) {
    cassette_unmount(cas);
    /* Try read+write first (existing file), then create new */
    cas->fp = fopen(filename, "r+b");
    if (!cas->fp)
        cas->fp = fopen(filename, "w+b");
    if (!cas->fp) {
        fprintf(stderr, "cassette: cannot open '%s'\n", filename);
        return false;
    }
    printf("Cassette: mounted '%s'\n", filename);
    return true;
}

void cassette_unmount(cassette_t *cas) {
    if (cas->fp) {
        fclose(cas->fp);
        cas->fp = NULL;
    }
}

void cassette_rewind(cassette_t *cas) {
    if (cas->fp)
        fseek(cas->fp, 0, SEEK_SET);
}

bool cassette_read_block(cassette_t *cas, uint8_t *type, uint8_t *length,
                         uint8_t *data) {
    if (!cas->fp) return false;

    /* C standard requires fseek between read/write in update mode (r+b) */
    fseek(cas->fp, 0, SEEK_CUR);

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

bool cassette_write_block(cassette_t *cas, uint8_t type, uint8_t length,
                          const uint8_t *data) {
    if (!cas->fp) return false;

    /* C standard requires fseek between read/write in update mode (r+b) */
    fseek(cas->fp, 0, SEEK_CUR);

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

    fflush(cas->fp);
    return true;
}
