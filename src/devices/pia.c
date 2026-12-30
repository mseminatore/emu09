#include "pia.h"
#include <stddef.h>

/* Update CA2/CB2 output state from control register bits 5-3 and fire callback */
static void pia_update_ca2(pia_t *pia) {
    if (!(pia->cra & 0x20)) return; /* bit 5=0: input mode, no output */
    bool new_state;
    uint8_t mode = (pia->cra >> 3) & 0x03; /* bits 4:3 */
    if (mode >= 2) {
        new_state = (mode == 3); /* 10=low, 11=high */
    } else {
        return; /* handshake/pulse: not updated from CR write */
    }
    if (new_state != pia->ca2) {
        pia->ca2 = new_state;
        if (pia->ca2_callback)
            pia->ca2_callback(pia->cx2_ctx, pia->ca2);
    }
}

static void pia_update_cb2(pia_t *pia) {
    if (!(pia->crb & 0x20)) return;
    bool new_state;
    uint8_t mode = (pia->crb >> 3) & 0x03;
    if (mode >= 2) {
        new_state = (mode == 3);
    } else {
        return;
    }
    if (new_state != pia->cb2) {
        pia->cb2 = new_state;
        if (pia->cb2_callback)
            pia->cb2_callback(pia->cx2_ctx, pia->cb2);
    }
}

static void pia_update_irq(pia_t *pia) {
    bool irq_a = (pia->cra & 0x80) && (pia->cra & 0x01); /* CA1 flag & enable */
    bool irq_b = (pia->crb & 0x80) && (pia->crb & 0x01); /* CB1 flag & enable */

    /* Also check CA2/CB2 IRQ if configured as input with IRQ enabled */
    if ((pia->cra & 0x40) && !(pia->cra & 0x20) && (pia->cra & 0x08))
        irq_a = true;
    if ((pia->crb & 0x40) && !(pia->crb & 0x20) && (pia->crb & 0x08))
        irq_b = true;

    if (pia->irq_callback)
        pia->irq_callback(pia->irq_ctx, irq_a || irq_b);
}

static uint8_t pia_device_read(void *ctx, uint16_t addr) {
    pia_t *pia = (pia_t *)ctx;
    int reg = (addr - pia->base_addr) & 0x03;

    switch (reg) {
    case 0: /* Port A data or DDR */
        if (pia->cra & 0x04) {
            /* Data register: read peripheral input on input pins, output reg on output pins */
            uint8_t peripheral = 0xFF;
            if (pia->read_port_a)
                peripheral = pia->read_port_a(pia->port_ctx);
            /* Clear CA1/CA2 IRQ flags on data read */
            pia->cra &= 0x3F;
            /* CA2 handshake/pulse: goes low on port A read, restored by CA1 edge */
            if ((pia->cra & 0x30) == 0x20) { /* bit5=1, bit4=0: handshake or pulse */
                bool old = pia->ca2;
                pia->ca2 = false;
                if (old && pia->ca2_callback)
                    pia->ca2_callback(pia->cx2_ctx, false);
                if (pia->cra & 0x08) { /* pulse mode: restore immediately */
                    pia->ca2 = true;
                    if (pia->ca2_callback)
                        pia->ca2_callback(pia->cx2_ctx, true);
                }
            }
            pia_update_irq(pia);
            return (peripheral & ~pia->ddra) | (pia->ora & pia->ddra);
        } else {
            return pia->ddra;
        }

    case 1: /* Control register A */
        return pia->cra;

    case 2: /* Port B data or DDR */
        if (pia->crb & 0x04) {
            /* Outputs read back as they were written, whatever is connected */
            uint8_t peripheral = pia->read_port_b ? pia->read_port_b(pia->port_ctx) : 0xFF;
            /* Clear CB1/CB2 IRQ flags on data read */
            pia->crb &= 0x3F;
            pia_update_irq(pia);
            return (peripheral & ~pia->ddrb) | (pia->orb & pia->ddrb);
        } else {
            return pia->ddrb;
        }

    case 3: /* Control register B */
        return pia->crb;

    default:
        return 0;
    }
}

static void pia_device_write(void *ctx, uint16_t addr, uint8_t val) {
    pia_t *pia = (pia_t *)ctx;
    int reg = (addr - pia->base_addr) & 0x03;

    switch (reg) {
    case 0: /* Port A data or DDR */
        if (pia->cra & 0x04) {
            pia->ora = val;
            if (pia->write_port_a)
                pia->write_port_a(pia->port_ctx, pia->ora & pia->ddra, pia->ddra);
        } else {
            pia->ddra = val;
        }
        break;

    case 1: /* Control register A (bits 6,7 are read-only IRQ flags) */
        pia->cra = (pia->cra & 0xC0) | (val & 0x3F);
        pia_update_ca2(pia);
        pia_update_irq(pia);
        break;

    case 2: /* Port B data or DDR */
        if (pia->crb & 0x04) {
            pia->orb = val;
            if (pia->write_port_b)
                pia->write_port_b(pia->port_ctx, pia->orb & pia->ddrb, pia->ddrb);
            /* CB2 handshake/pulse: goes low on port B write, restored by CB1 edge */
            if ((pia->crb & 0x30) == 0x20) { /* bit5=1, bit4=0 */
                bool old = pia->cb2;
                pia->cb2 = false;
                if (old && pia->cb2_callback)
                    pia->cb2_callback(pia->cx2_ctx, false);
                if (pia->crb & 0x08) { /* pulse mode */
                    pia->cb2 = true;
                    if (pia->cb2_callback)
                        pia->cb2_callback(pia->cx2_ctx, true);
                }
            }
        } else {
            pia->ddrb = val;
        }
        break;

    case 3: /* Control register B */
        pia->crb = (pia->crb & 0xC0) | (val & 0x3F);
        pia_update_cb2(pia);
        pia_update_irq(pia);
        break;
    }
}

void pia_init(pia_t *pia, bus_t *bus, uint16_t base_addr) {
    pia->base_addr = base_addr;
    pia_reset(pia);
    pia->read_port_a = NULL;
    pia->read_port_b = NULL;
    pia->write_port_a = NULL;
    pia->write_port_b = NULL;
    pia->port_ctx = NULL;
    pia->ca2_callback = NULL;
    pia->cb2_callback = NULL;
    pia->cx2_ctx = NULL;
    pia->irq_callback = NULL;
    pia->irq_ctx = NULL;
    bus_register_device(bus, base_addr, (uint16_t)(base_addr + 0x1F),
                        pia, pia_device_read, pia_device_write);
}

void pia_reset(pia_t *pia) {
    pia->ddra = 0;
    pia->ora = 0;
    pia->cra = 0;
    pia->ddrb = 0;
    pia->orb = 0;
    pia->crb = 0;
    pia->ca2 = false;
    pia->cb2 = false;
}

void pia_set_port_handlers(pia_t *pia, void *ctx,
                           pia_port_read_fn read_a, pia_port_write_fn write_a,
                           pia_port_read_fn read_b, pia_port_write_fn write_b) {
    pia->port_ctx = ctx;
    pia->read_port_a = read_a;
    pia->write_port_a = write_a;
    pia->read_port_b = read_b;
    pia->write_port_b = write_b;
}

void pia_set_irq_callback(pia_t *pia, void *ctx, pia_irq_fn callback) {
    pia->irq_ctx = ctx;
    pia->irq_callback = callback;
}

void pia_set_cx2_callbacks(pia_t *pia, void *ctx,
                           pia_cx2_fn ca2_cb, pia_cx2_fn cb2_cb) {
    pia->cx2_ctx = ctx;
    pia->ca2_callback = ca2_cb;
    pia->cb2_callback = cb2_cb;
}

void pia_set_ca1(pia_t *pia, bool state) {
    /* CA1 edge detection: bit 1 of CRA selects edge polarity */
    bool rising_edge = (pia->cra & 0x02) != 0;
    if ((rising_edge && state) || (!rising_edge && !state)) {
        pia->cra |= 0x80; /* set IRQA1 flag */
        /* Handshake mode: CA1 active edge restores CA2 high */
        if ((pia->cra & 0x30) == 0x20 && !pia->ca2) {
            pia->ca2 = true;
            if (pia->ca2_callback)
                pia->ca2_callback(pia->cx2_ctx, true);
        }
        pia_update_irq(pia);
    }
}

void pia_set_cb1(pia_t *pia, bool state) {
    /* CB1 edge detection: bit 1 of CRB selects edge polarity */
    bool rising_edge = (pia->crb & 0x02) != 0;
    if ((rising_edge && state) || (!rising_edge && !state)) {
        pia->crb |= 0x80; /* set IRQB1 flag */
        /* Handshake mode: CB1 active edge restores CB2 high */
        if ((pia->crb & 0x30) == 0x20 && !pia->cb2) {
            pia->cb2 = true;
            if (pia->cb2_callback)
                pia->cb2_callback(pia->cx2_ctx, true);
        }
        pia_update_irq(pia);
    }
}

bool pia_get_ca2(pia_t *pia) { return pia->ca2; }
bool pia_get_cb2(pia_t *pia) { return pia->cb2; }

uint8_t pia_get_port_b_output(pia_t *pia) {
    return pia->orb & pia->ddrb;
}
