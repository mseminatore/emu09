#include <string.h>
#include "bus.h"

void bus_init(bus_t *bus) {
    memset(bus->ram, 0, BUS_MEM_SIZE);
    bus->device_count = 0;
}

bool bus_register_device(bus_t *bus, uint16_t start, uint16_t end,
                         void *ctx, device_read_fn read, device_write_fn write) {
    if (bus->device_count >= BUS_MAX_DEVICES)
        return false;
    bus_device_t *d = &bus->devices[bus->device_count++];
    d->start = start;
    d->end = end;
    d->ctx = ctx;
    d->read = read;
    d->write = write;
    return true;
}

uint8_t bus_read8(bus_t *bus, uint16_t addr) {
    for (int i = 0; i < bus->device_count; i++) {
        if (addr >= bus->devices[i].start && addr <= bus->devices[i].end)
            return bus->devices[i].read(bus->devices[i].ctx, addr);
    }
    return bus->ram[addr];
}

void bus_write8(bus_t *bus, uint16_t addr, uint8_t val) {
    for (int i = 0; i < bus->device_count; i++) {
        if (addr >= bus->devices[i].start && addr <= bus->devices[i].end) {
            bus->devices[i].write(bus->devices[i].ctx, addr, val);
            return;
        }
    }
    bus->ram[addr] = val;
}

uint16_t bus_read16(bus_t *bus, uint16_t addr) {
    uint8_t hi = bus_read8(bus, addr);
    uint8_t lo = bus_read8(bus, (uint16_t)(addr + 1));
    return (uint16_t)(hi << 8) | lo;
}

void bus_write16(bus_t *bus, uint16_t addr, uint16_t val) {
    bus_write8(bus, addr, (uint8_t)(val >> 8));
    bus_write8(bus, (uint16_t)(addr + 1), (uint8_t)(val & 0xFF));
}
