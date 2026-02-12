#ifndef LOADER_H
#define LOADER_H

#include <stdint.h>
#include <stdbool.h>
#include "bus.h"

typedef enum {
    LOAD_FMT_AUTO,
    LOAD_FMT_IHEX,
    LOAD_FMT_DECB
} load_format_t;

typedef struct {
    bool     has_entry;
    uint16_t entry_addr;
} load_result_t;

/* Load a file into bus memory. Returns true on success. */
bool loader_load(bus_t *bus, const char *filename, load_format_t fmt,
                 load_result_t *result);
bool loader_load_ihex(bus_t *bus, const char *filename, load_result_t *result);
bool loader_load_decb(bus_t *bus, const char *filename, load_result_t *result);

#endif /* LOADER_H */
