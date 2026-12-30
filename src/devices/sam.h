#ifndef SAM_H
#define SAM_H

#include <stdint.h>
#include <stdbool.h>
#include "bus.h"

/*
 * MC6883 SAM (Synchronous Address Multiplexer)
 * Mapped at $FFC0-$FFDF as set/clear bit pairs
 *
 * Bit layout (16 bits total):
 *   V0-V2 (3 bits): video display mode
 *   F0-F6 (7 bits): video display offset
 *   P1    (1 bit):  which 32K of RAM is at $0000-$7FFF (not in all-RAM mode)
 *   R0-R1 (2 bits): MPU rate
 *   M0-M1 (2 bits): memory size
 *   TY    (1 bit):  all-RAM mode (map type)
 */

#define SAM_BASE_ADDR  0xFFC0
#define SAM_END_ADDR   0xFFDF
#define SAM_NUM_BITS   16

typedef struct {
    uint16_t base_addr;
    uint16_t reg;       /* 16-bit combined register state */
    struct bus_t *bus;  /* for selecting the RAM page */
    uint16_t video_addr;   /* video address counter: start of the current row */
    uint8_t  video_repeat; /* scan lines already shown from this row */
} sam_t;

void     sam_init(sam_t *sam, bus_t *bus, uint16_t base_addr);
void     sam_reset(sam_t *sam);

/* Video address counter. The display offset only takes effect at the start of a
 * frame; the display mode is used live and sets how many scan lines show the
 * same row of bytes. */
void     sam_video_start(sam_t *sam);
void     sam_video_next_line(sam_t *sam, int bytes_per_row);

/* Decoded register fields */
uint8_t  sam_get_video_mode(sam_t *sam);       /* V0-V2 (3 bits) */
uint16_t sam_get_video_base(sam_t *sam);        /* F0-F6 → address */
uint8_t  sam_get_memory_size(sam_t *sam);       /* M0-M1 */
uint8_t  sam_get_cpu_rate(sam_t *sam);          /* R0-R1: 0=normal, 1=fast except RAM, 2-3=fast */
bool     sam_get_all_ram(sam_t *sam);           /* TY */

#endif /* SAM_H */
