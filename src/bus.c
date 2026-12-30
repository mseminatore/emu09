#include <string.h>
#include "bus.h"

void bus_init(bus_t *bus) {
    memset(bus->ram, 0, BUS_MEM_SIZE);
    bus->device_count = 0;
    bus->rom_count = 0;
    bus->ram_accesses = 0;
    bus->ram_page = 0;
    bus->ram_size = 0; /* no folding by default */
}

/* Physical RAM address: folded to simulate aliasing, then moved to the page in use */
static uint16_t bus_fold_addr(bus_t *bus, uint16_t addr) {
    if (addr >= 0x8000)
        return addr;
    if (bus->ram_size)
        addr %= bus->ram_size;
    return (uint16_t)(addr + bus->ram_page);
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
    bus->ram_accesses++;
    return bus->ram[bus_fold_addr(bus, addr)];
}

void bus_write8(bus_t *bus, uint16_t addr, uint8_t val) {
    for (int i = 0; i < bus->device_count; i++) {
        if (addr >= bus->devices[i].start && addr <= bus->devices[i].end) {
            bus->devices[i].write(bus->devices[i].ctx, addr, val);
            return;
        }
    }
    /* ROM protection: silently ignore writes to ROM regions */
    for (int i = 0; i < bus->rom_count; i++) {
        if (addr >= bus->rom_regions[i].start && addr <= bus->rom_regions[i].end)
            return;
    }
    bus->ram_accesses++;
    bus->ram[bus_fold_addr(bus, addr)] = val;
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

bool bus_load_rom(bus_t *bus, uint16_t start, const uint8_t *data, size_t size) {
    if (bus->rom_count >= BUS_MAX_ROM_REGIONS ||
        size == 0 || size > (size_t)BUS_MEM_SIZE - start)
        return false;
    memcpy(&bus->ram[start], data, size);
    bus_rom_region_t *r = &bus->rom_regions[bus->rom_count++];
    r->start = start;
    r->end = (uint16_t)(start + size - 1);
    return true;
}

bool bus_is_rom(bus_t *bus, uint16_t addr) {
    for (int i = 0; i < bus->rom_count; i++) {
        if (addr >= bus->rom_regions[i].start && addr <= bus->rom_regions[i].end)
            return true;
    }
    return false;
}
