#include "sam.h"

/*
 * SAM register bit assignments:
 * Bit 0  = V0  ($FFC0/$FFC1)
 * Bit 1  = V1  ($FFC2/$FFC3)
 * Bit 2  = V2  ($FFC4/$FFC5)
 * Bit 3  = F0  ($FFC6/$FFC7)
 * Bit 4  = F1  ($FFC8/$FFC9)
 * Bit 5  = F2  ($FFCA/$FFCB)
 * Bit 6  = F3  ($FFCC/$FFCD)
 * Bit 7  = F4  ($FFCE/$FFCF)
 * Bit 8  = F5  ($FFD0/$FFD1)
 * Bit 9  = F6  ($FFD2/$FFD3)
 * Bit 10 = P1  ($FFD4/$FFD5)
 * Bit 11 = R0  ($FFD6/$FFD7)
 * Bit 12 = R1  ($FFD8/$FFD9)
 * Bit 13 = M0  ($FFDA/$FFDB)
 * Bit 14 = M1  ($FFDC/$FFDD)
 * Bit 15 = TY  ($FFDE/$FFDF)
 */

static uint8_t sam_device_read(void *ctx, uint16_t addr) {
    (void)ctx; (void)addr;
    return 0xFF; /* the registers can only be written */
}

/* P1 puts the upper 32K of RAM at $0000-$7FFF. In all-RAM mode it is already in
 * the map, and P1 does nothing. Video is not affected. */
static void update_page(sam_t *sam) {
    sam->bus->ram_page = ((sam->reg & (1 << 10)) && !sam_get_all_ram(sam)) ? 0x8000 : 0;
}

static void sam_device_write(void *ctx, uint16_t addr, uint8_t val) {
    sam_t *sam = (sam_t *)ctx;

    /* The data doesn't matter, and doesn't go to RAM */
    (void)val;
    int offset = addr - sam->base_addr;
    int bit = offset / 2;
    if (bit >= SAM_NUM_BITS) return;

    if (offset & 1) {
        /* odd address = set bit */
        sam->reg |= (uint16_t)(1 << bit);
    } else {
        /* even address = clear bit */
        sam->reg &= (uint16_t)~(1 << bit);
    }
    update_page(sam);
}

void sam_init(sam_t *sam, bus_t *bus, uint16_t base_addr) {
    sam->base_addr = base_addr;
    sam->bus = bus;
    sam_reset(sam);
    bus_register_device(bus, base_addr, (uint16_t)(base_addr + (SAM_NUM_BITS * 2) - 1),
                        sam, sam_device_read, sam_device_write);
}

void sam_reset(sam_t *sam) {
    sam->reg = 0;
    update_page(sam);
    sam_video_start(sam);
}

void sam_video_start(sam_t *sam) {
    sam->video_addr = sam_get_video_base(sam);
    sam->video_repeat = 0;
}

void sam_video_next_line(sam_t *sam, int bytes_per_row) {
    /* Normally matches the VDG mode, but programs can mix them: Mega-Bug shows
     * RG6 with doubled rows, and SG8/SG12/SG24 are text with shorter rows. */
    static const uint8_t lines_per_row[8] = { 12, 3, 3, 2, 2, 1, 1, 1 };

    if (++sam->video_repeat < lines_per_row[sam_get_video_mode(sam)])
        return;
    sam->video_repeat = 0;
    sam->video_addr = (uint16_t)(sam->video_addr + bytes_per_row);
}

uint8_t sam_get_video_mode(sam_t *sam) {
    return (uint8_t)(sam->reg & 0x07);       /* bits 0-2: V0-V2 */
}

uint16_t sam_get_video_base(sam_t *sam) {
    /* bits 3-9: F0-F6, each bit represents 512-byte offset */
    uint8_t f = (uint8_t)((sam->reg >> 3) & 0x7F);
    return (uint16_t)(f * 512);
}

uint8_t sam_get_memory_size(sam_t *sam) {
    return (uint8_t)((sam->reg >> 13) & 0x03); /* bits 13-14: M0-M1 */
}

uint8_t sam_get_cpu_rate(sam_t *sam) {
    return (uint8_t)((sam->reg >> 11) & 0x03); /* bits 11-12: R0-R1 */
}

bool sam_get_all_ram(sam_t *sam) {
    return (sam->reg >> 15) & 1;               /* bit 15: TY */
}
