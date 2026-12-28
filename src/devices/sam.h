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
 *   P1    (1 bit):  RAM page (not emulated)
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
    struct bus_t *bus;  /* for write-through to RAM */
} sam_t;

void     sam_init(sam_t *sam, bus_t *bus, uint16_t base_addr);
void     sam_reset(sam_t *sam);

/* Decoded register fields */
uint8_t  sam_get_video_mode(sam_t *sam);       /* V0-V2 (3 bits) */
uint16_t sam_get_video_base(sam_t *sam);        /* F0-F6 → address */
uint8_t  sam_get_memory_size(sam_t *sam);       /* M0-M1 */
uint8_t  sam_get_cpu_rate(sam_t *sam);          /* R0-R1: 0=normal, 1=fast except RAM, 2-3=fast */
bool     sam_get_all_ram(sam_t *sam);           /* TY */

#endif /* SAM_H */
