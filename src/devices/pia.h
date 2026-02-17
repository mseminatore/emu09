#ifndef PIA_H
#define PIA_H

#include <stdint.h>
#include <stdbool.h>
#include "bus.h"

/*
 * MC6821 PIA (Peripheral Interface Adapter) — generic implementation
 *
 * Register map (4 bytes):
 *   +0: Port A data register / DDR A (selected by CRA bit 2)
 *   +1: Control register A (CRA)
 *   +2: Port B data register / DDR B (selected by CRB bit 2)
 *   +3: Control register B (CRB)
 *
 * Control register bits:
 *   Bit 0:   CA1/CB1 IRQ enable (1=enabled)
 *   Bit 1:   CA1/CB1 edge select (0=falling, 1=rising)
 *   Bit 2:   DDR/Data select (0=DDR, 1=Data)
 *   Bits 3-5: CA2/CB2 control (bit5: 0=input, 1=output)
 *     Input:  bit4=edge, bit3=IRQ enable
 *     Output: bit4:3 = 00 handshake, 01 pulse, 10 low, 11 high
 *   Bit 6:   CA2/CB2 IRQ flag (read-only)
 *   Bit 7:   CA1/CB1 IRQ flag (read-only)
 */

/* Peripheral-side callbacks */
typedef uint8_t (*pia_port_read_fn)(void *ctx);
typedef void    (*pia_port_write_fn)(void *ctx, uint8_t data, uint8_t ddr);
typedef void    (*pia_irq_fn)(void *ctx, bool active);
typedef void    (*pia_cx2_fn)(void *ctx, bool state);

typedef struct {
    uint16_t base_addr;

    /* Port A */
    uint8_t  ddra;        /* data direction register A (1=output) */
    uint8_t  ora;         /* output register A */
    uint8_t  cra;         /* control register A */

    /* Port B */
    uint8_t  ddrb;        /* data direction register B (1=output) */
    uint8_t  orb;         /* output register B */
    uint8_t  crb;         /* control register B */

    /* CA2/CB2 output state (only meaningful when bit 5 of CRx = 1) */
    bool ca2;
    bool cb2;

    /* Peripheral-side callbacks */
    pia_port_read_fn  read_port_a;
    pia_port_read_fn  read_port_b;
    pia_port_write_fn write_port_a;
    pia_port_write_fn write_port_b;
    void *port_ctx;

    /* CA2/CB2 output change callbacks */
    pia_cx2_fn ca2_callback;
    pia_cx2_fn cb2_callback;
    void *cx2_ctx;

    /* IRQ output callback */
    pia_irq_fn irq_callback;
    void *irq_ctx;
} pia_t;

void pia_init(pia_t *pia, bus_t *bus, uint16_t base_addr);
void pia_reset(pia_t *pia);

/* Set peripheral-side port callbacks */
void pia_set_port_handlers(pia_t *pia, void *ctx,
                           pia_port_read_fn read_a, pia_port_write_fn write_a,
                           pia_port_read_fn read_b, pia_port_write_fn write_b);

/* Set IRQ output callback */
void pia_set_irq_callback(pia_t *pia, void *ctx, pia_irq_fn callback);

/* Set CA2/CB2 output change callbacks */
void pia_set_cx2_callbacks(pia_t *pia, void *ctx,
                           pia_cx2_fn ca2_cb, pia_cx2_fn cb2_cb);

/* Trigger CA1/CB1 edge (peripheral-side input transitions) */
void pia_set_ca1(pia_t *pia, bool state);
void pia_set_cb1(pia_t *pia, bool state);

/* Read CA2/CB2 output state */
bool pia_get_ca2(pia_t *pia);
bool pia_get_cb2(pia_t *pia);

/* Read port from peripheral side (for peripherals that need to read output) */
uint8_t pia_get_port_b_output(pia_t *pia);

#endif /* PIA_H */
