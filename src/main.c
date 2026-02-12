#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bus.h"
#include "cpu.h"
#include "monitor.h"
#include "loader.h"
#include "devices/uart.h"

static void usage(const char *prog) {
    fprintf(stderr, "Usage: %s [options] [file]\n", prog);
    fprintf(stderr, "Options:\n");
    fprintf(stderr, "  -hex          Force Intel HEX format\n");
    fprintf(stderr, "  -bin          Force DECB .bin format\n");
    fprintf(stderr, "  -exec ADDR   Set execution address (hex)\n");
    fprintf(stderr, "  -h            Show this help\n");
}

int main(int argc, char *argv[]) {
    bus_t bus;
    cpu_t cpu;
    uart_t uart;
    monitor_t mon;

    bus_init(&bus);
    uart_init(&uart, &bus, UART_DEFAULT_BASE);
    cpu_init(&cpu, &bus);
    cpu_reset(&cpu);
    monitor_init(&mon, &cpu, &bus);

    load_format_t fmt = LOAD_FMT_AUTO;
    const char *filename = NULL;
    uint16_t exec_addr = 0;
    bool has_exec = false;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-hex") == 0) {
            fmt = LOAD_FMT_IHEX;
        } else if (strcmp(argv[i], "-bin") == 0) {
            fmt = LOAD_FMT_DECB;
        } else if (strcmp(argv[i], "-exec") == 0 && i + 1 < argc) {
            i++;
            exec_addr = (uint16_t)strtoul(argv[i], NULL, 16);
            has_exec = true;
        } else if (strcmp(argv[i], "-h") == 0) {
            usage(argv[0]);
            return 0;
        } else {
            filename = argv[i];
        }
    }

    if (filename) {
        load_result_t result;
        if (!loader_load(&bus, filename, fmt, &result)) {
            fprintf(stderr, "Error: failed to load '%s'\n", filename);
            return 1;
        }
        if (has_exec) {
            cpu.pc = exec_addr;
        } else if (result.has_entry) {
            cpu.pc = result.entry_addr;
        }
        printf("Loaded '%s'", filename);
        if (result.has_entry || has_exec)
            printf(", PC=$%04X", cpu.pc);
        printf("\n");
    }

    monitor_install_signal_handler(&mon);
    monitor_run(&mon);

    return 0;
}
