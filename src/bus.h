#ifndef BUS_H
#define BUS_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define BUS_MEM_SIZE  0x10000  /* 64KB */
#define BUS_MAX_DEVICES 16

/* Device read/write callbacks */
typedef uint8_t (*device_read_fn)(void *ctx, uint16_t addr);
typedef void    (*device_write_fn)(void *ctx, uint16_t addr, uint8_t val);

#define BUS_MAX_ROM_REGIONS 8

typedef struct {
    uint16_t start;
    uint16_t end;       /* inclusive */
    void *ctx;
    device_read_fn read;
    device_write_fn write;
} bus_device_t;

typedef struct {
    uint16_t start;
    uint16_t end;       /* inclusive */
} bus_rom_region_t;

typedef struct bus_t {
    uint8_t ram[BUS_MEM_SIZE];
    bus_device_t devices[BUS_MAX_DEVICES];
    int device_count;
    bus_rom_region_t rom_regions[BUS_MAX_ROM_REGIONS];
    int rom_count;
    uint32_t ram_accesses; /* count of RAM reads and writes, for access timing */
    uint16_t ram_page;  /* added to addresses below $8000: $8000 shows the upper 32K there */
    uint16_t ram_size;  /* physical RAM size for address folding (0=no folding) */
} bus_t;

void     bus_init(bus_t *bus);
bool     bus_register_device(bus_t *bus, uint16_t start, uint16_t end,
                             void *ctx, device_read_fn read, device_write_fn write);
uint8_t  bus_read8(bus_t *bus, uint16_t addr);
void     bus_write8(bus_t *bus, uint16_t addr, uint8_t val);
uint16_t bus_read16(bus_t *bus, uint16_t addr);
void     bus_write16(bus_t *bus, uint16_t addr, uint16_t val);

/* ROM region support */
bool     bus_load_rom(bus_t *bus, uint16_t start, const uint8_t *data, size_t size);
bool     bus_is_rom(bus_t *bus, uint16_t addr);

#endif /* BUS_H */
