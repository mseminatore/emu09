#ifndef MONITOR_H
#define MONITOR_H

#include "cpu.h"
#include "bus.h"

#define MONITOR_MAX_BREAKPOINTS 16

struct coco_t; /* forward declaration */

typedef struct {
    cpu_t *cpu;
    bus_t *bus;
    uint16_t breakpoints[MONITOR_MAX_BREAKPOINTS];
    bool     bp_active[MONITOR_MAX_BREAKPOINTS];
    int      bp_count;
    bool     running;
    void *coco;  /* pointer to coco_t, NULL in standalone mode */
    /* deferred load for CoCo mode */
    char     deferred_file[256];
    int      deferred_fmt;       /* load_format_t */
    uint16_t deferred_exec;
    bool     has_deferred_exec;  /* overrides the file's own start address */
    bool     has_deferred;
    bool     auto_start; /* start execution immediately */
} monitor_t;

void monitor_init(monitor_t *mon, cpu_t *cpu, bus_t *bus);
void monitor_run(monitor_t *mon);
void monitor_install_signal_handler(monitor_t *mon);

#endif /* MONITOR_H */
