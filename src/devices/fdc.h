#ifndef FDC_H
#define FDC_H

#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include "bus.h"

/*
 * WD1793 Floppy Disk Controller + CoCo DSKREG control latch
 *
 * Address map (as seen by the CoCo CPU):
 *   $FF40     DSKREG — control latch (drive select, motor, side, halt enable)
 *   $FF48     WD1793 Command (write) / Status (read)
 *   $FF49     WD1793 Track register
 *   $FF4A     WD1793 Sector register
 *   $FF4B     WD1793 Data register
 *
 * Backing store: .DSK file in JVC format: 256-byte sectors, track by track, with
 * both sides of a track together. Usually 35 tracks × 18 sectors, 161,280 bytes.
 * An optional header of 1-5 bytes gives: sectors per track, sides, sector size
 * code, first sector number, and whether sectors have an attribute byte.
 */

#define FDC_SECTORS_PER_TRACK  18
#define FDC_BYTES_PER_SECTOR   256
#define FDC_MAX_TRACKS         80
#define FDC_NUM_DRIVES         4
#define FDC_TRACK_BYTES        6250  /* one revolution, double density */

/* WD1793 status register bits */
#define FDC_STAT_BUSY       0x01
#define FDC_STAT_DRQ        0x02  /* Data Request (Type II/III) */
#define FDC_STAT_INDEX      0x02  /* Index pulse (Type I) */
#define FDC_STAT_TRACK0     0x04  /* Track 0 (Type I) */
#define FDC_STAT_LOST_DATA  0x04  /* Lost data (Type II/III) */
#define FDC_STAT_CRC_ERR    0x08
#define FDC_STAT_SEEK_ERR   0x10  /* Seek error (Type I) */
#define FDC_STAT_RNF        0x10  /* Record Not Found (Type II/III) */
#define FDC_STAT_HEAD_LOADED 0x20 /* Type I */
#define FDC_STAT_WRITE_FAULT 0x20 /* Type II/III write */
#define FDC_STAT_WRITE_PROT  0x40
#define FDC_STAT_NOT_READY   0x80

/* DSKREG ($FF40) bits */
#define DSKREG_HALT_ENABLE  0x80
#define DSKREG_DRIVE3       0x40  /* with another drive selected: side 1 */
#define DSKREG_DENSITY      0x20  /* also NMI enable */
#define DSKREG_NMI_ENABLE   0x20
#define DSKREG_WRITE_PRECOMP 0x10
#define DSKREG_MOTOR_ON     0x08
#define DSKREG_DRIVE2       0x04
#define DSKREG_DRIVE1       0x02
#define DSKREG_DRIVE0       0x01

/* Callbacks for INTRQ and DRQ */
typedef void (*fdc_intrq_fn)(void *ctx, bool active);
typedef void (*fdc_drq_fn)(void *ctx, bool active);

typedef struct {
    FILE    *file;           /* NULL if the drive is empty */
    char     name[256];
    int      num_tracks;
    int      num_sides;
    int      sectors;        /* per track */
    int      first_sector;   /* number of the first sector on a track */
    int      data_offset;    /* length of the image's header */
    int      head;           /* track the head is on; the track register can differ */
    int      next_id;        /* index of the sector whose ID passes the head next */
    bool     write_protect;
} fdc_drive_t;

typedef struct {
    /* WD1793 registers */
    uint8_t  status;
    uint8_t  track;
    uint8_t  sector;
    uint8_t  data;
    uint8_t  command;

    /* DSKREG control latch */
    uint8_t  dskreg;

    /* Transfer state */
    uint8_t  buf[FDC_TRACK_BYTES];
    int      buf_pos;        /* current byte position in buffer */
    int      buf_len;        /* length of the transfer, or 0 if none is active */
    int      unread_steps;   /* CPU steps the current byte has waited to be read */
    bool     writing;        /* true if Write Sector in progress */
    bool     formatting;     /* true if Write Track in progress */
    int      format_count;   /* bytes remaining in Write Track */
    int      step_dir;       /* +1 = step in, -1 = step out */

    /* Write Track format stream parser.
     * Extracts sector data from the format byte stream so DSKINI
     * (which uses Write Track, not Write Sector) writes to the .DSK. */
    enum { WT_IDLE, WT_ID, WT_GAP, WT_DATA } wt_state;
    int      wt_count;       /* byte counter in current parser state */
    uint8_t  wt_sector_id;   /* sector number from ID field */

    /* Disk images. The drive is latched from DSKREG when a command starts;
     * -1 means no drive was selected. */
    fdc_drive_t drives[FDC_NUM_DRIVES];
    int      cur_drive;
    int      cur_side;       /* latched in the same way */

    /* Interrupt/DMA callbacks */
    fdc_intrq_fn intrq_callback;
    fdc_drq_fn   drq_callback;
    void        *callback_ctx;

    /* Deferred DRQ re-assertion (needs one CPU step between clear/set) */
    bool     drq_pending;

    /* Deferred INTRQ after Read Sector completion.
     * On real hardware, INTRQ releases HALT and NMI fires after the CPU
     * executes a few more instructions (including STB ,X+ to store the
     * last byte).  We delay INTRQ by 2 CPU steps so the store executes. */
    int      completion_delay;
} fdc_t;

/* Initialize FDC and register on bus at $FF40-$FF4F */
void fdc_init(fdc_t *fdc, bus_t *bus);
void fdc_reset(fdc_t *fdc);

/* The control latch at $FF40 */
void fdc_write_dskreg(fdc_t *fdc, uint8_t val);

/* Mount/unmount a .DSK image file in drive 0-3 */
bool fdc_mount_disk(fdc_t *fdc, int drive, const char *filename);
void fdc_unmount_disk(fdc_t *fdc, int drive);

/* Set INTRQ and DRQ callbacks */
void fdc_set_callbacks(fdc_t *fdc, void *ctx,
                       fdc_intrq_fn intrq_cb, fdc_drq_fn drq_cb);

/* Call periodically to advance sector transfer (from coco_tick) */
void fdc_tick(fdc_t *fdc);

#endif /* FDC_H */
