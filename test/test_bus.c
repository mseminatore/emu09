#include <string.h>
#include "test.h"
#include "bus.h"

static uint8_t test_dev_read(void *ctx, uint16_t addr) {
    (void)ctx; (void)addr;
    return 0xAA;
}

static void test_dev_write(void *ctx, uint16_t addr, uint8_t val) {
    (void)ctx; (void)addr; (void)val;
}

void test_bus_main(void) {
    MODULE("Bus");

    bus_t bus;

    SUITE("Basic read/write");
    bus_init(&bus);

    bus_write8(&bus, 0x1000, 0x42);
    TESTEX("Write/read byte", bus_read8(&bus, 0x1000) == 0x42);

    bus_write16(&bus, 0x2000, 0x1234);
    TESTEX("Write/read 16-bit (big-endian)", bus_read16(&bus, 0x2000) == 0x1234);
    TESTEX("High byte correct", bus_read8(&bus, 0x2000) == 0x12);
    TESTEX("Low byte correct", bus_read8(&bus, 0x2001) == 0x34);

    SUITE("Device registration");

    bus_init(&bus);
    bool ok = bus_register_device(&bus, 0xFF00, 0xFF01, NULL, test_dev_read, test_dev_write);
    TESTEX("Device registration succeeds", ok);
    TESTEX("Device read returns device value", bus_read8(&bus, 0xFF00) == 0xAA);
    TESTEX("Non-device read returns RAM", bus_read8(&bus, 0x1000) == 0x00);

    SUITE("ROM protection");

    bus_init(&bus);
    uint8_t rom_data[] = { 0x01, 0x02, 0x03, 0x04 };
    ok = bus_load_rom(&bus, 0xA000, rom_data, 4);
    TESTEX("ROM load succeeds", ok);
    TESTEX("ROM data readable", bus_read8(&bus, 0xA000) == 0x01);
    TESTEX("ROM data readable (byte 3)", bus_read8(&bus, 0xA003) == 0x04);

    bus_write8(&bus, 0xA000, 0xFF);
    TESTEX("ROM write silently ignored", bus_read8(&bus, 0xA000) == 0x01);

    bus_write8(&bus, 0x5000, 0xFF);
    TESTEX("RAM write still works", bus_read8(&bus, 0x5000) == 0xFF);

    TESTEX("ROM region detected", bus_is_rom(&bus, 0xA001) == true);
    TESTEX("Non-ROM region detected", bus_is_rom(&bus, 0x5000) == false);

    static uint8_t big[0x2000];
    TESTEX("ROM may end at $FFFF", bus_load_rom(&bus, 0xE000, big, sizeof(big)));
    TESTEX("ROM past $FFFF is rejected", !bus_load_rom(&bus, 0xF000, big, sizeof(big)));
}
