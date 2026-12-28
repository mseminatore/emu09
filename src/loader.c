#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include "loader.h"

/* ---- Intel HEX loader ---- */

static int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static int hex_byte(const char *s) {
    int hi = hex_val(s[0]);
    int lo = hex_val(s[1]);
    if (hi < 0 || lo < 0) return -1;
    return (hi << 4) | lo;
}

bool loader_load_ihex(bus_t *bus, const char *filename, load_result_t *result) {
    FILE *f = fopen(filename, "r");
    if (!f) return false;

    result->has_entry = false;
    result->entry_addr = 0;

    uint16_t base_addr = 0; /* extended address from type 02/04 */
    char line[600]; /* a full record is 521 characters */

    while (fgets(line, sizeof(line), f)) {
        /* skip blank lines */
        char *p = line;
        while (*p && isspace((unsigned char)*p)) p++;
        if (*p != ':') continue;
        p++; /* skip ':' */

        int byte_count = hex_byte(p); p += 2;
        if (byte_count < 0) goto fail;

        int addr_hi = hex_byte(p); p += 2;
        int addr_lo = hex_byte(p); p += 2;
        if (addr_hi < 0 || addr_lo < 0) goto fail;
        uint16_t addr = (uint16_t)((addr_hi << 8) | addr_lo);

        int rec_type = hex_byte(p); p += 2;
        if (rec_type < 0) goto fail;

        uint8_t checksum = (uint8_t)(byte_count + addr_hi + addr_lo + rec_type);

        switch (rec_type) {
        case 0x00: /* data record */
            for (int i = 0; i < byte_count; i++) {
                int b = hex_byte(p); p += 2;
                if (b < 0) goto fail;
                bus_write8(bus, (uint16_t)(base_addr + addr + i), (uint8_t)b);
                checksum += (uint8_t)b;
            }
            break;
        case 0x01: /* end of file */
            { int cs = hex_byte(p);
              if (cs < 0) goto fail;
              checksum += (uint8_t)cs;
              /* checksum should sum to 0 */
            }
            fclose(f);
            return true;
        case 0x02: /* extended segment address */
            if (byte_count == 2) {
                int hi = hex_byte(p); p += 2;
                int lo = hex_byte(p); p += 2;
                if (hi < 0 || lo < 0) goto fail;
                base_addr = (uint16_t)(((hi << 8) | lo) << 4);
                checksum += (uint8_t)hi + (uint8_t)lo;
            }
            break;
        case 0x03: /* start segment address: CS:IP */
        case 0x05: /* start linear address: the low 16 bits are the entry */
            if (byte_count == 4) {
                int cs_hi = hex_byte(p); p += 2;
                int cs_lo = hex_byte(p); p += 2;
                int ip_hi = hex_byte(p); p += 2;
                int ip_lo = hex_byte(p); p += 2;
                if (cs_hi < 0 || cs_lo < 0 || ip_hi < 0 || ip_lo < 0) goto fail;
                result->has_entry = true;
                result->entry_addr = (uint16_t)((ip_hi << 8) | ip_lo);
                checksum += (uint8_t)(cs_hi + cs_lo + ip_hi + ip_lo);
            }
            break;
        case 0x04: /* extended linear address */
            if (byte_count == 2) {
                int hi = hex_byte(p); p += 2;
                int lo = hex_byte(p); p += 2;
                if (hi < 0 || lo < 0) goto fail;
                base_addr = 0; /* sets address bits 16-31, which a 6809 lacks */
                checksum += (uint8_t)hi + (uint8_t)lo;
            }
            break;
        default:
            /* skip unknown record types */
            for (int i = 0; i < byte_count; i++) {
                int b = hex_byte(p); p += 2;
                if (b < 0) goto fail;
                checksum += (uint8_t)b;
            }
            break;
        }

        /* verify checksum byte */
        { int cs = hex_byte(p);
          if (cs >= 0) {
              checksum += (uint8_t)cs;
              if ((checksum & 0xFF) != 0) goto fail;
          }
        }
    }

    fclose(f);
    return true;

fail:
    fclose(f);
    return false;
}

/* ---- DECB .bin loader ---- */

bool loader_load_decb(bus_t *bus, const char *filename, load_result_t *result) {
    FILE *f = fopen(filename, "rb");
    if (!f) return false;

    result->has_entry = false;
    result->entry_addr = 0;

    while (1) {
        int type = fgetc(f);
        if (type == EOF) break;

        if (type == 0x00) {
            /* preamble: length(2) + load_addr(2) + data */
            int len_hi = fgetc(f);
            int len_lo = fgetc(f);
            int addr_hi = fgetc(f);
            int addr_lo = fgetc(f);
            if (len_hi == EOF || len_lo == EOF || addr_hi == EOF || addr_lo == EOF)
                goto fail_bin;

            uint16_t len = (uint16_t)((len_hi << 8) | len_lo);
            uint16_t addr = (uint16_t)((addr_hi << 8) | addr_lo);

            for (uint16_t i = 0; i < len; i++) {
                int b = fgetc(f);
                if (b == EOF) goto fail_bin;
                bus_write8(bus, (uint16_t)(addr + i), (uint8_t)b);
            }
        } else if (type == 0xFF) {
            /* postamble: 00 00 + exec_addr(2) */
            int z1 = fgetc(f);
            int z2 = fgetc(f);
            int exec_hi = fgetc(f);
            int exec_lo = fgetc(f);
            if (exec_hi == EOF || exec_lo == EOF) goto fail_bin;
            (void)z1; (void)z2;

            result->has_entry = true;
            result->entry_addr = (uint16_t)((exec_hi << 8) | exec_lo);
            break;
        } else {
            /* unknown block type, skip */
            goto fail_bin;
        }
    }

    fclose(f);
    return true;

fail_bin:
    fclose(f);
    return false;
}

/* ---- Auto-detect and load ---- */

static load_format_t detect_format(const char *filename) {
    /* check file extension */
    const char *ext = strrchr(filename, '.');
    if (ext) {
        if (strcmp(ext, ".hex") == 0 || strcmp(ext, ".ihx") == 0 ||
            strcmp(ext, ".HEX") == 0 || strcmp(ext, ".IHX") == 0)
            return LOAD_FMT_IHEX;
        if (strcmp(ext, ".bin") == 0 || strcmp(ext, ".BIN") == 0)
            return LOAD_FMT_DECB;
    }

    /* check first byte: ':' means Intel HEX */
    FILE *f = fopen(filename, "rb");
    if (f) {
        int ch = fgetc(f);
        fclose(f);
        if (ch == ':') return LOAD_FMT_IHEX;
    }

    return LOAD_FMT_DECB; /* default to DECB */
}

bool loader_load(bus_t *bus, const char *filename, load_format_t fmt,
                 load_result_t *result) {
    if (fmt == LOAD_FMT_AUTO)
        fmt = detect_format(filename);

    switch (fmt) {
    case LOAD_FMT_IHEX: return loader_load_ihex(bus, filename, result);
    case LOAD_FMT_DECB: return loader_load_decb(bus, filename, result);
    default:            return false;
    }
}
