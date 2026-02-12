#include "test.h"
#include "bus.h"
#include "devices/pia.h"

static bool irq_fired = false;
static void test_irq_callback(void *ctx, bool active) {
    (void)ctx;
    irq_fired = active;
}

static uint8_t test_port_a_val = 0xFF;
static uint8_t test_read_port_a(void *ctx) {
    (void)ctx;
    return test_port_a_val;
}

void test_pia_main(void) {
    MODULE("PIA");

    bus_t bus;
    pia_t pia;

    SUITE("Register access");

    bus_init(&bus);
    pia_init(&pia, &bus, 0xFF00);

    COMMENT("DDR access when CR bit 2 is clear...");
    /* CRA bit 2 = 0 (default), so $FF00 accesses DDR A */
    bus_write8(&bus, 0xFF00, 0xFF); /* set DDRA to all outputs */
    TESTEX("DDRA set to $FF", pia.ddra == 0xFF);

    COMMENT("Data access when CR bit 2 is set...");
    bus_write8(&bus, 0xFF01, 0x04); /* set CRA bit 2 → data register */
    bus_write8(&bus, 0xFF00, 0x42); /* write output register A */
    TESTEX("ORA set to $42", pia.ora == 0x42);

    COMMENT("DDR B access...");
    bus_write8(&bus, 0xFF03, 0x00); /* CRB bit 2 = 0 */
    bus_write8(&bus, 0xFF02, 0x0F); /* DDRB lower nibble output */
    TESTEX("DDRB set to $0F", pia.ddrb == 0x0F);

    SUITE("Port read with peripheral callback");

    bus_init(&bus);
    pia_init(&pia, &bus, 0xFF00);
    pia_set_port_handlers(&pia, NULL, test_read_port_a, NULL, NULL, NULL);

    /* Set DDRA = 0x00 (all inputs), select data register */
    pia.ddra = 0x00;
    pia.cra = 0x04; /* bit 2 set → data register selected */

    test_port_a_val = 0x55;
    uint8_t val = bus_read8(&bus, 0xFF00);
    TESTEX("Port A reads peripheral value $55", val == 0x55);

    test_port_a_val = 0xAA;
    val = bus_read8(&bus, 0xFF00);
    TESTEX("Port A reads updated peripheral $AA", val == 0xAA);

    SUITE("Mixed DDR — input/output pins");

    bus_init(&bus);
    pia_init(&pia, &bus, 0xFF00);
    pia_set_port_handlers(&pia, NULL, test_read_port_a, NULL, NULL, NULL);

    /* DDRA = 0xF0 (upper nibble output, lower nibble input) */
    pia.ddra = 0xF0;
    pia.ora = 0xA0;  /* output A0 on upper nibble */
    pia.cra = 0x04;

    test_port_a_val = 0x05; /* peripheral drives lower nibble */
    val = bus_read8(&bus, 0xFF00);
    TESTEX("Mixed DDR: output bits from ORA, input from peripheral",
           val == 0xA5); /* upper=A0, lower=05 */

    SUITE("IRQ generation");

    bus_init(&bus);
    pia_init(&pia, &bus, 0xFF00);
    pia_set_irq_callback(&pia, NULL, test_irq_callback);
    irq_fired = false;

    COMMENT("CA1 edge triggers IRQ flag...");
    /* Enable CA1 IRQ: CRA bit 0=1 (rising edge), bit 1=1 (IRQ enable) */
    bus_write8(&bus, 0xFF01, 0x07); /* bits 0,1,2 set */
    pia_set_ca1(&pia, true); /* rising edge */
    TESTEX("CA1 IRQ flag set", (pia.cra & 0x80) != 0);
    TESTEX("IRQ callback fired", irq_fired == true);

    COMMENT("Reading data clears IRQ flag...");
    pia.cra |= 0x04; /* ensure data register selected */
    bus_read8(&bus, 0xFF00); /* read data → clears IRQ flags */
    TESTEX("IRQ flags cleared after data read", (pia.cra & 0xC0) == 0);
}
