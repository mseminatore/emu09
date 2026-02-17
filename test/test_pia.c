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
    /* Enable CA1 IRQ: CRA bit 0=1 (IRQ enable), bit 1=1 (rising edge) */
    bus_write8(&bus, 0xFF01, 0x07); /* bits 0,1,2 set */
    pia_set_ca1(&pia, true); /* rising edge */
    TESTEX("CA1 IRQ flag set", (pia.cra & 0x80) != 0);
    TESTEX("IRQ callback fired", irq_fired == true);

    COMMENT("Reading data clears IRQ flag...");
    pia.cra |= 0x04; /* ensure data register selected */
    bus_read8(&bus, 0xFF00); /* read data → clears IRQ flags */
    TESTEX("IRQ flags cleared after data read", (pia.cra & 0xC0) == 0);

    SUITE("CA2/CB2 output modes");

    bus_init(&bus);
    pia_init(&pia, &bus, 0xFF00);

    COMMENT("CA2 manual output high (CRA bits 5:4:3 = 1:1:1)...");
    bus_write8(&bus, 0xFF01, 0x3C); /* bits 5,4,3,2 set */
    TESTEX("CA2 output high", pia_get_ca2(&pia) == true);

    COMMENT("CA2 manual output low (CRA bits 5:4:3 = 1:1:0)...");
    bus_write8(&bus, 0xFF01, 0x34); /* bits 5,4,2 set */
    TESTEX("CA2 output low", pia_get_ca2(&pia) == false);

    COMMENT("CB2 manual output high (CRB bits 5:4:3 = 1:1:1)...");
    bus_write8(&bus, 0xFF03, 0x3C);
    TESTEX("CB2 output high", pia_get_cb2(&pia) == true);

    COMMENT("CB2 manual output low (CRB bits 5:4:3 = 1:1:0)...");
    bus_write8(&bus, 0xFF03, 0x34);
    TESTEX("CB2 output low", pia_get_cb2(&pia) == false);

    SUITE("CA2/CB2 callbacks");

    bus_init(&bus);
    pia_init(&pia, &bus, 0xFF00);

    bus_write8(&bus, 0xFF01, 0x3C); /* CA2 high */
    TESTEX("CA2 set high via CR write", pia.ca2 == true);
    bus_write8(&bus, 0xFF01, 0x34); /* CA2 low */
    TESTEX("CA2 set low via CR write", pia.ca2 == false);

    COMMENT("CB2 handshake: goes low on port B write...");
    bus_write8(&bus, 0xFF03, 0x24); /* CRB: output mode, handshake (bits 5:4:3 = 1:0:0), data select */
    pia.cb2 = true; /* start high */
    pia.ddrb = 0xFF; /* all outputs */
    bus_write8(&bus, 0xFF02, 0x42); /* write port B data */
    TESTEX("CB2 goes low on port B write (handshake)", pia.cb2 == false);

    COMMENT("CB2 handshake: CB1 active edge restores CB2 high...");
    bus_write8(&bus, 0xFF03, 0x26); /* CRB: handshake + rising edge CB1 */
    pia_set_cb1(&pia, true);
    TESTEX("CB2 restored high by CB1 edge", pia.cb2 == true);
}
