#include "fdc.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

/* The disk doesn't wait: a read ends even if the CPU never takes the data. The
 * chip allows about 28 CPU cycles per byte. This is far more patient, counted in
 * CPU steps. Disk BASIC's DSKINI relies on it: it starts a Read Address just to
 * see whether the drive responds. */
#define FDC_LOST_DATA_STEPS 500

/* ---- Internal helpers ---- */

static void fdc_set_intrq(fdc_t *fdc, bool active) {
    if (fdc->intrq_callback)
        fdc->intrq_callback(fdc->callback_ctx, active);
}

static void fdc_set_drq(fdc_t *fdc, bool active) {
    if (active)
        fdc->status |= FDC_STAT_DRQ;
    else
        fdc->status &= ~FDC_STAT_DRQ;
    if (fdc->drq_callback)
        fdc->drq_callback(fdc->callback_ctx, active);
}

/* Drive selected in DSKREG, or -1 if none */
static int fdc_selected_drive(const fdc_t *fdc) {
    if (fdc->dskreg & DSKREG_DRIVE0) return 0;
    if (fdc->dskreg & DSKREG_DRIVE1) return 1;
    if (fdc->dskreg & DSKREG_DRIVE2) return 2;
    if (fdc->dskreg & DSKREG_DRIVE3) return 3;
    return -1;
}

/* Drive the current command acts on, or NULL if it is empty or unselected */
static fdc_drive_t *fdc_active_drive(fdc_t *fdc) {
    if (fdc->cur_drive < 0 || !fdc->drives[fdc->cur_drive].file)
        return NULL;
    return &fdc->drives[fdc->cur_drive];
}

/* Whether there is a formatted track under the head */
static bool fdc_on_track(const fdc_t *fdc, const fdc_drive_t *drv) {
    return drv->head < drv->num_tracks && fdc->cur_side < drv->num_sides;
}

/* Position the image at a sector of the track under the head */
static bool fdc_seek_to_sector(fdc_t *fdc, fdc_drive_t *drv, int sector) {
    int index = sector - drv->first_sector;
    if (index < 0 || index >= drv->sectors || !fdc_on_track(fdc, drv)) return false;
    long track = (long)drv->head * drv->num_sides + fdc->cur_side;
    return fseek(drv->file, drv->data_offset +
                 (track * drv->sectors + index) * FDC_BYTES_PER_SECTOR, SEEK_SET) == 0;
}

/* The controller finds a sector by comparing its registers with the sector IDs,
 * so the track register has to match the track under the head */
static bool fdc_find_sector(fdc_t *fdc, fdc_drive_t *drv) {
    return fdc->track == drv->head && fdc_seek_to_sector(fdc, drv, fdc->sector);
}

/* Read a sector from the .DSK file, which must be positioned at it */
static void fdc_read_image(fdc_drive_t *drv, uint8_t *buf) {
    size_t n = fread(buf, 1, FDC_BYTES_PER_SECTOR, drv->file);
    if (n < FDC_BYTES_PER_SECTOR)
        memset(buf + n, 0, FDC_BYTES_PER_SECTOR - n);
}

/* Write a sector to the .DSK file, which must be positioned at it */
static bool fdc_write_image(fdc_drive_t *drv, const uint8_t *buf) {
    if (fwrite(buf, 1, FDC_BYTES_PER_SECTOR, drv->file) != FDC_BYTES_PER_SECTOR)
        return false;
    fflush(drv->file);
    return true;
}

/* Send the first `length` bytes of the buffer to the CPU */
static void fdc_start_read(fdc_t *fdc, int length) {
    fdc->buf_pos = 0;
    fdc->buf_len = length;
    fdc->unread_steps = 0;
    fdc->writing = false;
    fdc->status = FDC_STAT_BUSY;
    /* Present first byte */
    fdc->data = fdc->buf[0];
    fdc_set_drq(fdc, true);
}

static void fdc_fail(fdc_t *fdc, uint8_t status) {
    fdc->status = status;
    fdc_set_intrq(fdc, true);
}

/* CRC-CCITT as the WD1793 computes it, starting with the three $A1 sync bytes */
static uint16_t fdc_crc(const uint8_t *data, int length) {
    uint16_t crc = 0xFFFF;
    for (int i = 0; i < length; i++) {
        crc ^= (uint16_t)(data[i] << 8);
        for (int bit = 0; bit < 8; bit++)
            crc = (uint16_t)((crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1);
    }
    return crc;
}

/* Append `count` copies of a byte */
static uint8_t *put_bytes(uint8_t *p, int count, uint8_t value) {
    memset(p, value, (size_t)count);
    return p + count;
}

/* Append the CRC of everything since `start` */
static uint8_t *put_crc(uint8_t *p, const uint8_t *start) {
    uint16_t crc = fdc_crc(start, (int)(p - start));
    *p++ = (uint8_t)(crc >> 8);
    *p++ = (uint8_t)crc;
    return p;
}

/* Append a sector ID field: sync, mark, track, side, sector, size, CRC */
#define ID_FIELD_BYTES 10
static uint8_t *put_id_field(uint8_t *p, int track, int side, int sector) {
    uint8_t *start = p;
    p = put_bytes(p, 3, 0xA1);
    *p++ = 0xFE;
    *p++ = (uint8_t)track;
    *p++ = (uint8_t)side;
    *p++ = (uint8_t)sector;
    *p++ = 1;                /* 256 bytes */
    return put_crc(p, start);
}

/* Fail a write command if the drive is empty or write-protected */
static bool fdc_refuse_write(fdc_t *fdc) {
    fdc_drive_t *drv = fdc_active_drive(fdc);
    if (drv && !drv->write_protect)
        return false;
    fdc_fail(fdc, drv ? FDC_STAT_WRITE_PROT : FDC_STAT_NOT_READY);
    return true;
}

/* ---- Command execution ---- */

/* Finish a Type I command */
static void fdc_seek_done(fdc_t *fdc) {
    int head = fdc->cur_drive >= 0 ? fdc->drives[fdc->cur_drive].head : fdc->track;
    fdc->status = (head == 0) ? FDC_STAT_TRACK0 : 0;
    fdc_set_intrq(fdc, true);
}

/* Move the head, which stops at either end */
static void fdc_move_head(fdc_t *fdc, int tracks) {
    if (fdc->cur_drive < 0)
        return;
    int *head = &fdc->drives[fdc->cur_drive].head;
    *head += tracks;
    if (*head < 0) *head = 0;
    if (*head >= FDC_MAX_TRACKS) *head = FDC_MAX_TRACKS - 1;
}

static void fdc_cmd_restore(fdc_t *fdc) {
    fdc_move_head(fdc, -FDC_MAX_TRACKS);
    fdc->track = 0;
    fdc_seek_done(fdc);
}

static void fdc_cmd_seek(fdc_t *fdc) {
    /* Steps as many tracks as the registers differ by */
    fdc_move_head(fdc, (int)fdc->data - (int)fdc->track);
    fdc->track = fdc->data;
    fdc_seek_done(fdc);
}

static void fdc_cmd_step(fdc_t *fdc, int direction, bool update) {
    if (direction != 0)
        fdc->step_dir = direction;
    fdc_move_head(fdc, fdc->step_dir);
    if (update) {
        int new_track = (int)fdc->track + fdc->step_dir;
        if (new_track < 0) new_track = 0;
        if (new_track >= FDC_MAX_TRACKS) new_track = FDC_MAX_TRACKS - 1;
        fdc->track = (uint8_t)new_track;
    }
    fdc_seek_done(fdc);
}

static void fdc_cmd_read_sector(fdc_t *fdc) {
    fdc_drive_t *drv = fdc_active_drive(fdc);
    if (!drv || !fdc_find_sector(fdc, drv)) {
        fdc_fail(fdc, FDC_STAT_RNF);
        return;
    }
    fdc_read_image(drv, fdc->buf);
    fdc_start_read(fdc, FDC_BYTES_PER_SECTOR);
}

/* Read Address: the next sector ID to pass the head. Repeating the command
 * walks around the track. */
static void fdc_cmd_read_address(fdc_t *fdc) {
    fdc_drive_t *drv = fdc_active_drive(fdc);
    if (!drv || !fdc_on_track(fdc, drv)) {
        fdc_fail(fdc, FDC_STAT_RNF);
        return;
    }
    uint8_t field[ID_FIELD_BYTES];
    put_id_field(field, drv->head, fdc->cur_side, drv->first_sector + drv->next_id);
    drv->next_id = (drv->next_id + 1) % drv->sectors;

    memcpy(fdc->buf, field + 4, 6);      /* without sync and mark */
    fdc->sector = (uint8_t)drv->head;    /* the chip puts the track here */
    fdc_start_read(fdc, 6);
}

/* Read Track: everything from one index hole to the next. The image only holds
 * the data, so the rest is recreated as DSKINI lays it out. */
static void fdc_cmd_read_track(fdc_t *fdc) {
    fdc_drive_t *drv = fdc_active_drive(fdc);
    if (!drv) {
        fdc_fail(fdc, FDC_STAT_NOT_READY);
        return;
    }
    uint8_t *p = put_bytes(fdc->buf, 32, 0x4E);
    for (int i = 0; i < drv->sectors; i++) {
        int sector = drv->first_sector + i;
        if (!fdc_seek_to_sector(fdc, drv, sector))
            break; /* not in the image: unformatted */
        p = put_bytes(p, 8, 0x00);
        p = put_id_field(p, drv->head, fdc->cur_side, sector);
        p = put_bytes(p, 22, 0x4E);
        p = put_bytes(p, 12, 0x00);

        uint8_t *start = p;
        p = put_bytes(p, 3, 0xA1);
        *p++ = 0xFB;
        fdc_read_image(drv, p);
        p = put_crc(p + FDC_BYTES_PER_SECTOR, start);
        p = put_bytes(p, 24, 0x4E);
    }
    put_bytes(p, (int)(fdc->buf + FDC_TRACK_BYTES - p), 0x4E);
    drv->next_id = 0;
    fdc_start_read(fdc, FDC_TRACK_BYTES);
}

static void fdc_cmd_write_sector(fdc_t *fdc) {
    if (fdc_refuse_write(fdc))
        return;
    if (!fdc_find_sector(fdc, fdc_active_drive(fdc))) {
        fdc_fail(fdc, FDC_STAT_RNF);
        return;
    }
    fdc->buf_pos = 0;
    fdc->buf_len = FDC_BYTES_PER_SECTOR;
    fdc->writing = true;
    fdc->status = FDC_STAT_BUSY;
    memset(fdc->buf, 0, FDC_BYTES_PER_SECTOR);
    fdc_set_drq(fdc, true);
}

static void fdc_cmd_force_interrupt(fdc_t *fdc, uint8_t cmd) {
    fdc->status &= ~FDC_STAT_BUSY;
    fdc_set_drq(fdc, false);
    fdc->buf_len = 0;
    fdc->formatting = false;
    fdc->drq_pending = false;
    fdc->completion_delay = 0;
    if (cmd & 0x08) /* Immediate interrupt */
        fdc_set_intrq(fdc, true);
}

/* The drive 3 line doubles as side select for the other drives */
static int fdc_selected_side(const fdc_t *fdc) {
    return fdc_selected_drive(fdc) != 3 && (fdc->dskreg & DSKREG_DRIVE3) ? 1 : 0;
}

static void fdc_execute_command(fdc_t *fdc, uint8_t cmd) {
    fdc->command = cmd;
    /* Clear state from any in-progress transfer */
    fdc_set_intrq(fdc, false);
    fdc->buf_len = 0;
    fdc->formatting = false;
    fdc->drq_pending = false;
    fdc->completion_delay = 0;
    fdc->cur_drive = fdc_selected_drive(fdc);
    fdc->cur_side = fdc_selected_side(fdc);

    uint8_t type = cmd & 0xF0;

    if ((cmd & 0xF0) == 0xD0) {
        /* Type IV: Force Interrupt */
        fdc_cmd_force_interrupt(fdc, cmd);
    } else if ((cmd & 0x80) == 0) {
        /* Type I commands: 0x0x-0x7x */
        switch (type >> 4) {
        case 0: fdc_cmd_restore(fdc); break;
        case 1: fdc_cmd_seek(fdc); break;
        case 2: fdc_cmd_step(fdc, 0, (cmd & 0x10) != 0); break;  /* Step */
        case 3: fdc_cmd_step(fdc, 0, (cmd & 0x10) != 0); break;  /* Step */
        case 4: fdc_cmd_step(fdc, 1, (cmd & 0x10) != 0); break;  /* Step In */
        case 5: fdc_cmd_step(fdc, 1, (cmd & 0x10) != 0); break;  /* Step In */
        case 6: fdc_cmd_step(fdc, -1, (cmd & 0x10) != 0); break; /* Step Out */
        case 7: fdc_cmd_step(fdc, -1, (cmd & 0x10) != 0); break; /* Step Out */
        }
    } else {
        /* Type II/III: 0x8x-0xFx */
        switch (type >> 4) {
        case 0x8: case 0x9: fdc_cmd_read_sector(fdc); break;
        case 0xA: case 0xB: fdc_cmd_write_sector(fdc); break;
        case 0xC: fdc_cmd_read_address(fdc); break;
        case 0xE: fdc_cmd_read_track(fdc); break;
        case 0xF: /* Write Track (format) */
            if (fdc_refuse_write(fdc))
                break;
            fdc->status = FDC_STAT_BUSY;
            fdc->formatting = true;
            fdc->format_count = FDC_TRACK_BYTES;
            fdc->wt_state = WT_IDLE;
            fdc->wt_count = 0;
            fdc_set_drq(fdc, true);
            break;
        }
    }
}

/* A real disk takes a while to reach the data, so a program can still select the
 * side after giving the command, as NitrOS-9's boot loader does. Here the data
 * is ready at once: start again if none of it has been used. */
static void fdc_drive_changed(fdc_t *fdc) {
    bool waiting = fdc->formatting ? fdc->format_count == FDC_TRACK_BYTES
                                   : fdc->buf_len > 0 && fdc->buf_pos == 0;
    int drive = fdc_selected_drive(fdc);
    if (waiting && drive >= 0 &&
        (drive != fdc->cur_drive || fdc_selected_side(fdc) != fdc->cur_side))
        fdc_execute_command(fdc, fdc->command);
}

/* After a whole sector: true if a multiple-sector command goes on with the next
 * one. It only ends when the sector number isn't on the track (which sets the
 * Record Not Found status) or by a Force Interrupt command. */
static bool fdc_next_sector(fdc_t *fdc) {
    uint8_t type = fdc->command & 0xE0;
    if ((type != 0x80 && type != 0xA0) || !(fdc->command & 0x10))
        return false;

    fdc->sector++;
    fdc_drive_t *drv = fdc_active_drive(fdc);
    if (!drv || !fdc_find_sector(fdc, drv)) {
        fdc->status |= FDC_STAT_RNF;
        return false;
    }
    if (!fdc->writing)
        fdc_read_image(drv, fdc->buf);
    fdc->buf_pos = 0;
    return true;
}

/* ---- Bus device callbacks ---- */

static uint8_t fdc_device_read(void *ctx, uint16_t addr) {
    fdc_t *fdc = (fdc_t *)ctx;

    switch (addr & 0x0F) {
    case 0x00: /* $FF40 — DSKREG (active drives info, not typically read) */
        return fdc->dskreg;

    case 0x08: /* $FF48 — Status register */
        fdc_set_intrq(fdc, false); /* reading status clears INTRQ */
        return fdc->status;

    case 0x09: /* $FF49 — Track register */
        return fdc->track;

    case 0x0A: /* $FF4A — Sector register */
        return fdc->sector;

    case 0x0B: /* $FF4B — Data register */
        if (fdc->buf_len > 0 && !fdc->writing) {
            fdc->unread_steps = 0;
            uint8_t val = fdc->data;
            fdc->buf_pos++;
            if (fdc->buf_pos < fdc->buf_len || fdc_next_sector(fdc)) {
                fdc->data = fdc->buf[fdc->buf_pos];
                /* Clear DRQ (unhalt CPU), schedule re-assert on next tick */
                fdc_set_drq(fdc, false);
                fdc->drq_pending = true;
            } else {
                /* Transfer complete — defer INTRQ so the CPU can execute
                 * the STB ,X+ that stores this last byte before NMI fires.
                 * DRQ stays high to keep CPU running; completion_delay
                 * counts down in fdc_tick and fires INTRQ after 2 steps. */
                fdc->buf_len = 0;
                fdc->status &= ~FDC_STAT_BUSY;
                fdc->completion_delay = 2;
            }
            return val;
        }
        return fdc->data;

    default:
        return 0xFF;
    }
}

static void fdc_device_write(void *ctx, uint16_t addr, uint8_t val) {
    fdc_t *fdc = (fdc_t *)ctx;

    switch (addr & 0x0F) {
    case 0x00: /* $FF40 — DSKREG control latch */
        fdc_write_dskreg(fdc, val);
        break;

    case 0x08: /* $FF48 — Command register */
        fdc_execute_command(fdc, val);
        break;

    case 0x09: /* $FF49 — Track register */
        fdc->track = val;
        break;

    case 0x0A: /* $FF4A — Sector register */
        fdc->sector = val;
        break;

    case 0x0B: /* $FF4B — Data register */
        fdc->data = val;
        if (fdc->formatting) {
            /* Write Track: parse format stream to extract sector data.
             * Format stream: ...$FE trk side sec size $F7...gap...$FB data[256] $F7...
             * We watch for $FE (ID mark) to get sector number, then
             * $FB (data mark) to capture 256 bytes of sector data. */
            switch (fdc->wt_state) {
            case WT_IDLE:
                if (val == 0xFE) { fdc->wt_state = WT_ID; fdc->wt_count = 0; }
                break;
            case WT_ID:
                fdc->wt_count++;
                if (fdc->wt_count == 3) fdc->wt_sector_id = val;
                if (fdc->wt_count >= 4) fdc->wt_state = WT_GAP;
                break;
            case WT_GAP:
                if (val == 0xFB || val == 0xF8)
                    { fdc->wt_state = WT_DATA; fdc->wt_count = 0; }
                break;
            case WT_DATA:
                fdc->buf[fdc->wt_count++] = val;
                if (fdc->wt_count >= FDC_BYTES_PER_SECTOR) {
                    fdc_drive_t *drv = fdc_active_drive(fdc);
                    if (drv && fdc_seek_to_sector(fdc, drv, fdc->wt_sector_id))
                        fdc_write_image(drv, fdc->buf);
                    fdc->wt_state = WT_IDLE;
                }
                break;
            }
            fdc->format_count--;
            if (fdc->format_count <= 0) {
                fdc->formatting = false;
                fdc->status &= ~FDC_STAT_BUSY;
                fdc_set_drq(fdc, false);
                fdc_set_intrq(fdc, true);
            } else {
                fdc_set_drq(fdc, false);
                fdc->drq_pending = true;
            }
        } else if (fdc->buf_len > 0 && fdc->writing) {
            fdc->buf[fdc->buf_pos] = val;
            fdc->buf_pos++;
            if (fdc->buf_pos >= fdc->buf_len) {
                /* Write complete — flush to disk */
                fdc_drive_t *drv = fdc_active_drive(fdc);
                if (!drv || !fdc_find_sector(fdc, drv) || !fdc_write_image(drv, fdc->buf))
                    fdc->status |= FDC_STAT_WRITE_FAULT;
                else if (fdc_next_sector(fdc)) {
                    fdc_set_drq(fdc, false);
                    fdc->drq_pending = true;
                    break;
                }
                fdc->buf_len = 0;
                fdc->status &= ~FDC_STAT_BUSY;
                fdc_set_drq(fdc, false);
                fdc_set_intrq(fdc, true);
            } else {
                /* Clear DRQ (unhalt CPU), schedule re-assert on next tick */
                fdc_set_drq(fdc, false);
                fdc->drq_pending = true;
            }
        }
        break;
    }
}

/* ---- Public API ---- */

void fdc_write_dskreg(fdc_t *fdc, uint8_t val) {
    fdc->dskreg = val;
    fdc_drive_changed(fdc);
}

void fdc_init(fdc_t *fdc, bus_t *bus) {
    memset(fdc, 0, sizeof(*fdc));
    fdc->step_dir = 1;
    fdc->cur_drive = -1;
    bus_register_device(bus, 0xFF40, 0xFF4F, fdc, fdc_device_read, fdc_device_write);
}

void fdc_reset(fdc_t *fdc) {
    fdc->status = 0;
    fdc->track = 0;
    fdc->sector = 1;
    fdc->data = 0;
    fdc->command = 0;
    fdc->dskreg = 0;
    fdc->buf_pos = 0;
    fdc->buf_len = 0;
    fdc->writing = false;
    fdc->formatting = false;
    fdc->drq_pending = false;
    fdc->completion_delay = 0;
    fdc->step_dir = 1;
    for (int i = 0; i < FDC_NUM_DRIVES; i++)
        fdc->drives[i].head = 0;
}

/* OS-9 disks describe themselves in their first sector */
static bool is_double_sided_os9(const uint8_t *sector, long total_sectors) {
    long os9_total = ((long)sector[0] << 16) | (sector[1] << 8) | sector[2];
    return os9_total == total_sectors && sector[3] == FDC_SECTORS_PER_TRACK &&
           (sector[16] & 0x01);
}

/* Work out the layout of an image from its header and size. Prints an error and
 * returns false if it can't be used. */
static bool read_layout(fdc_drive_t *drv, const char *filename) {
    uint8_t start[FDC_BYTES_PER_SECTOR] = {0};
    fseek(drv->file, 0, SEEK_END);
    long size = ftell(drv->file);
    fseek(drv->file, 0, SEEK_SET);
    size_t got = fread(start, 1, sizeof(start), drv->file);

    drv->num_sides = 1;
    drv->sectors = FDC_SECTORS_PER_TRACK;
    drv->first_sector = 1;
    drv->data_offset = 0;

    /* Sectors are 256 bytes, so what is left over is the header. A larger rest
     * is an incomplete last sector instead. */
    int header = (int)(size % FDC_BYTES_PER_SECTOR);
    if (header >= 1 && header <= 5) {
        int size_code = header > 2 ? start[2] : 1;
        bool attributes = header > 4 && start[4] != 0;
        drv->data_offset = header;
        drv->sectors = start[0];
        if (header > 1) drv->num_sides = start[1];
        if (header > 3) drv->first_sector = start[3];
        if (drv->sectors < 1 || drv->sectors > FDC_SECTORS_PER_TRACK ||
            drv->num_sides < 1 || drv->num_sides > 2 || size_code != 1 || attributes) {
            fprintf(stderr, "FDC: '%s' has an unsupported layout (%d sectors per track, "
                    "%d sides, %d-byte sectors%s)\n", filename, drv->sectors, drv->num_sides,
                    128 << (size_code & 3), attributes ? " with attributes" : "");
            return false;
        }
    }

    long data = size - drv->data_offset;
    long track_bytes = (long)drv->sectors * FDC_BYTES_PER_SECTOR;
    long tracks = (data + track_bytes - 1) / track_bytes;
    /* Without a header, more tracks than any drive has must be two sides */
    if (drv->data_offset == 0 &&
        (tracks > FDC_MAX_TRACKS + 8 ||
         (got == sizeof(start) && is_double_sided_os9(start, data / FDC_BYTES_PER_SECTOR))))
        drv->num_sides = 2;
    tracks = (tracks + drv->num_sides - 1) / drv->num_sides;

    if (tracks < 1) tracks = 35; /* blank */
    if (tracks > FDC_MAX_TRACKS) tracks = FDC_MAX_TRACKS;
    drv->num_tracks = (int)tracks;
    return true;
}

bool fdc_mount_disk(fdc_t *fdc, int drive, const char *filename) {
    if (drive < 0 || drive >= FDC_NUM_DRIVES)
        return false;

    bool write_protect = false;
    FILE *file = fopen(filename, "r+b");
    if (!file) {
        /* Try read-only */
        file = fopen(filename, "rb");
        if (!file) {
            /* Leaves any disk already in the drive alone */
            fprintf(stderr, "FDC: cannot open disk image '%s'\n", filename);
            return false;
        }
        write_protect = true;
    }

    fdc_drive_t image = {0};
    image.file = file;
    if (!read_layout(&image, filename)) {
        fclose(file);
        return false;
    }

    fdc_unmount_disk(fdc, drive);
    fdc_drive_t *drv = &fdc->drives[drive];
    image.head = drv->head; /* changing the disk doesn't move the head */
    *drv = image;
    drv->write_protect = write_protect;
    snprintf(drv->name, sizeof(drv->name), "%s", filename);

    printf("Disk mounted in drive %d: '%s' (%d tracks%s%s)\n", drive, filename,
           drv->num_tracks, drv->num_sides == 2 ? ", double-sided" : "",
           drv->write_protect ? ", read-only" : "");
    return true;
}

void fdc_unmount_disk(fdc_t *fdc, int drive) {
    if (drive < 0 || drive >= FDC_NUM_DRIVES)
        return;
    fdc_drive_t *drv = &fdc->drives[drive];
    if (drv->file)
        fclose(drv->file);
    drv->file = NULL;
    drv->write_protect = false;
}

void fdc_set_callbacks(fdc_t *fdc, void *ctx,
                       fdc_intrq_fn intrq_cb, fdc_drq_fn drq_cb) {
    fdc->callback_ctx = ctx;
    fdc->intrq_callback = intrq_cb;
    fdc->drq_callback = drq_cb;
}

void fdc_tick(fdc_t *fdc) {
    /* Re-assert DRQ after one CPU step delay.
     * This gives the CPU a chance to unhalt and execute
     * one instruction before halting again for the next byte. */
    if (fdc->drq_pending) {
        fdc->drq_pending = false;
        fdc_set_drq(fdc, true);
    }

    if (fdc->buf_len > 0 && !fdc->writing &&
        ++fdc->unread_steps >= FDC_LOST_DATA_STEPS) {
        fdc->buf_len = 0;
        fdc_set_drq(fdc, false);
        fdc_fail(fdc, FDC_STAT_LOST_DATA);
    }

    /* Deferred Read Sector completion: wait for the CPU to execute
     * STB ,X+ (stores last byte) before firing INTRQ → NMI. */
    if (fdc->completion_delay > 0) {
        fdc->completion_delay--;
        if (fdc->completion_delay == 0) {
            fdc_set_drq(fdc, false);
            fdc_set_intrq(fdc, true);
        }
    }
}
