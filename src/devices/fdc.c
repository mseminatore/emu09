#include "fdc.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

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

/* Compute file offset for current track/sector */
static long fdc_disk_offset(fdc_t *fdc) {
    return (long)fdc->track * FDC_SECTORS_PER_TRACK * FDC_BYTES_PER_SECTOR
         + (long)(fdc->sector - 1) * FDC_BYTES_PER_SECTOR;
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

/* Position the image at the current track/sector */
static bool fdc_seek_to_sector(fdc_t *fdc, fdc_drive_t *drv) {
    if (fdc->sector < 1 || fdc->sector > FDC_SECTORS_PER_TRACK) return false;
    if (fdc->track >= drv->num_tracks) return false;
    return fseek(drv->file, fdc_disk_offset(fdc), SEEK_SET) == 0;
}

/* Read a sector from the .DSK file into the buffer */
static bool fdc_read_sector_from_disk(fdc_t *fdc) {
    fdc_drive_t *drv = fdc_active_drive(fdc);
    if (!drv || !fdc_seek_to_sector(fdc, drv)) return false;

    size_t n = fread(fdc->sector_buf, 1, FDC_BYTES_PER_SECTOR, drv->file);
    if (n < FDC_BYTES_PER_SECTOR)
        memset(fdc->sector_buf + n, 0, FDC_BYTES_PER_SECTOR - n);
    return true;
}

/* Write sector buffer to the .DSK file */
static bool fdc_write_sector_to_disk(fdc_t *fdc) {
    fdc_drive_t *drv = fdc_active_drive(fdc);
    if (!drv || drv->write_protect || !fdc_seek_to_sector(fdc, drv)) return false;

    if (fwrite(fdc->sector_buf, 1, FDC_BYTES_PER_SECTOR, drv->file)
            != FDC_BYTES_PER_SECTOR)
        return false;
    fflush(drv->file);
    return true;
}

/* Fail a write command if the drive is empty or write-protected */
static bool fdc_refuse_write(fdc_t *fdc) {
    fdc_drive_t *drv = fdc_active_drive(fdc);
    if (drv && !drv->write_protect)
        return false;
    fdc->status = drv ? FDC_STAT_WRITE_PROT : FDC_STAT_NOT_READY;
    fdc_set_intrq(fdc, true);
    return true;
}

/* ---- Command execution ---- */

static void fdc_cmd_restore(fdc_t *fdc) {
    fdc->track = 0;
    fdc->status = FDC_STAT_TRACK0;
    fdc_set_intrq(fdc, true);
}

static void fdc_cmd_seek(fdc_t *fdc) {
    fdc->track = fdc->data;
    fdc->status = (fdc->track == 0) ? FDC_STAT_TRACK0 : 0;
    fdc_set_intrq(fdc, true);
}

static void fdc_cmd_step(fdc_t *fdc, int direction, bool update) {
    if (direction != 0)
        fdc->step_dir = direction;
    int new_track = (int)fdc->track + fdc->step_dir;
    if (new_track < 0) new_track = 0;
    if (new_track >= FDC_MAX_TRACKS) new_track = FDC_MAX_TRACKS - 1;
    if (update)
        fdc->track = (uint8_t)new_track;
    fdc->status = (fdc->track == 0) ? FDC_STAT_TRACK0 : 0;
    fdc_set_intrq(fdc, true);
}

static void fdc_cmd_read_sector(fdc_t *fdc) {
    if (!fdc_read_sector_from_disk(fdc)) {
        fdc->status = FDC_STAT_RNF;
        fdc_set_intrq(fdc, true);
        return;
    }
    fdc->buf_pos = 0;
    fdc->buf_len = FDC_BYTES_PER_SECTOR;
    fdc->writing = false;
    fdc->status = FDC_STAT_BUSY;
    /* Present first byte */
    fdc->data = fdc->sector_buf[0];
    fdc_set_drq(fdc, true);
}

static void fdc_cmd_write_sector(fdc_t *fdc) {
    if (fdc_refuse_write(fdc))
        return;
    fdc->buf_pos = 0;
    fdc->buf_len = FDC_BYTES_PER_SECTOR;
    fdc->writing = true;
    fdc->status = FDC_STAT_BUSY;
    memset(fdc->sector_buf, 0, FDC_BYTES_PER_SECTOR);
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

static void fdc_execute_command(fdc_t *fdc, uint8_t cmd) {
    fdc->command = cmd;
    /* Clear state from any in-progress transfer */
    fdc_set_intrq(fdc, false);
    fdc->formatting = false;
    fdc->drq_pending = false;
    fdc->completion_delay = 0;
    fdc->cur_drive = fdc_selected_drive(fdc);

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
        case 0xC: /* Read Address — not commonly used, stub */
            fdc->status = 0;
            fdc_set_intrq(fdc, true);
            break;
        case 0xE: /* Read Track — stub */
            fdc->status = 0;
            fdc_set_intrq(fdc, true);
            break;
        case 0xF: /* Write Track (format) */
            if (fdc_refuse_write(fdc))
                break;
            fdc->status = FDC_STAT_BUSY;
            fdc->formatting = true;
            fdc->format_count = 6250; /* bytes per revolution */
            fdc->wt_state = WT_IDLE;
            fdc->wt_count = 0;
            fdc_set_drq(fdc, true);
            break;
        }
    }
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
            uint8_t val = fdc->data;
            fdc->buf_pos++;
            if (fdc->buf_pos < FDC_BYTES_PER_SECTOR) {
                fdc->data = fdc->sector_buf[fdc->buf_pos];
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
        fdc->dskreg = val;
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
                fdc->sector_buf[fdc->wt_count++] = val;
                if (fdc->wt_count >= FDC_BYTES_PER_SECTOR) {
                    uint8_t saved = fdc->sector;
                    fdc->sector = fdc->wt_sector_id;
                    fdc_write_sector_to_disk(fdc);
                    fdc->sector = saved;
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
            fdc->sector_buf[fdc->buf_pos] = val;
            fdc->buf_pos++;
            if (fdc->buf_pos >= FDC_BYTES_PER_SECTOR) {
                /* Write complete — flush to disk */
                if (!fdc_write_sector_to_disk(fdc))
                    fdc->status |= FDC_STAT_WRITE_FAULT;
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

    fdc_unmount_disk(fdc, drive);
    fdc_drive_t *drv = &fdc->drives[drive];
    drv->file = file;
    drv->write_protect = write_protect;
    snprintf(drv->name, sizeof(drv->name), "%s", filename);

    /* Determine number of tracks from file size */
    fseek(drv->file, 0, SEEK_END);
    long size = ftell(drv->file);
    fseek(drv->file, 0, SEEK_SET);

    int bytes_per_track = FDC_SECTORS_PER_TRACK * FDC_BYTES_PER_SECTOR;
    drv->num_tracks = (int)(size / bytes_per_track);
    if (drv->num_tracks < 1) drv->num_tracks = 35;
    if (drv->num_tracks > FDC_MAX_TRACKS) drv->num_tracks = FDC_MAX_TRACKS;

    printf("Disk mounted in drive %d: '%s' (%d tracks%s)\n", drive, filename,
           drv->num_tracks, drv->write_protect ? ", read-only" : "");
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
