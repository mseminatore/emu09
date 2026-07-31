#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bus.h"
#include "cpu.h"
#include "monitor.h"
#include "loader.h"
#include "devices/uart.h"
#include "coco.h"
#ifdef EMU09_SDL
#include "devices/sdl_display.h"
#endif

static void usage(const char *prog) {
    fprintf(stderr, "Usage: %s [options] [file]\n", prog);
    fprintf(stderr, "Options:\n");
    fprintf(stderr, "  -hex            Force Intel HEX format\n");
    fprintf(stderr, "  -bin            Force DECB .bin format\n");
    fprintf(stderr, "  -exec ADDR     Set execution address (hex)\n");
    fprintf(stderr, "  -coco           Enable CoCo hardware emulation\n");
    fprintf(stderr, "  -basic FILE    Load Color BASIC ROM at $A000\n");
    fprintf(stderr, "  -extbasic FILE Load Extended BASIC ROM at $8000\n");
    fprintf(stderr, "  -rom FILE ADDR Load ROM file at address (hex)\n");
    fprintf(stderr, "  -cartridge FILE Load cartridge ROM at $C000\n");
    fprintf(stderr, "  -disk FILE     Mount .DSK floppy disk image\n");
    fprintf(stderr, "  -cas FILE      Mount .CAS cassette image\n");
    fprintf(stderr, "  -monitor        Start in monitor (default: auto-run)\n");
    fprintf(stderr, "  -h              Show this help\n");
}

int main(int argc, char *argv[]) {
    bus_t bus;
    cpu_t cpu;
    uart_t uart;
    coco_t coco = {0};
    monitor_t mon;

    bool coco_mode = false;
    bool start_in_monitor = false;
    load_format_t fmt = LOAD_FMT_AUTO;
    const char *filename = NULL;
    uint16_t exec_addr = 0;
    bool has_exec = false;

    /* ROM loading info (deferred until after bus init) */
    const char *basic_rom = NULL;
    const char *extbasic_rom = NULL;
    const char *rom_file = NULL;
    uint16_t rom_addr = 0;
    const char *cartridge_rom = NULL;
    const char *disk_image = NULL;
    const char *cassette_image = NULL;

    /* First pass: parse args */
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-hex") == 0) {
            fmt = LOAD_FMT_IHEX;
        } else if (strcmp(argv[i], "-bin") == 0) {
            fmt = LOAD_FMT_DECB;
        } else if (strcmp(argv[i], "-exec") == 0 && i + 1 < argc) {
            i++;
            exec_addr = (uint16_t)strtoul(argv[i], NULL, 16);
            has_exec = true;
        } else if (strcmp(argv[i], "-coco") == 0) {
            coco_mode = true;
        } else if (strcmp(argv[i], "-basic") == 0 && i + 1 < argc) {
            basic_rom = argv[++i];
            coco_mode = true;
        } else if (strcmp(argv[i], "-extbasic") == 0 && i + 1 < argc) {
            extbasic_rom = argv[++i];
            coco_mode = true;
        } else if (strcmp(argv[i], "-rom") == 0 && i + 2 < argc) {
            rom_file = argv[++i];
            rom_addr = (uint16_t)strtoul(argv[++i], NULL, 16);
        } else if (strcmp(argv[i], "-cartridge") == 0 && i + 1 < argc) {
            cartridge_rom = argv[++i];
            coco_mode = true;
        } else if (strcmp(argv[i], "-disk") == 0 && i + 1 < argc) {
            disk_image = argv[++i];
            coco_mode = true;
        } else if (strcmp(argv[i], "-cas") == 0 && i + 1 < argc) {
            cassette_image = argv[++i];
            coco_mode = true;
        } else if (strcmp(argv[i], "-monitor") == 0) {
            start_in_monitor = true;
        } else if (strcmp(argv[i], "-h") == 0) {
            usage(argv[0]);
            return 0;
        } else {
            filename = argv[i];
        }
    }

    /* Initialize bus and devices */
    bus_init(&bus);

    if (coco_mode) {
        coco_init(&coco, &cpu, &bus);
        cpu_init(&cpu, &bus);

        /* Load ROMs */
        if (basic_rom)
            coco_load_rom_file(&coco, basic_rom, 0xA000);
        if (extbasic_rom)
            coco_load_rom_file(&coco, extbasic_rom, 0x8000);
        if (rom_file)
            coco_load_rom_file(&coco, rom_file, rom_addr);
        if (cartridge_rom)
            coco_load_cartridge(&coco, cartridge_rom);
        if (disk_image)
            coco_mount_disk(&coco, disk_image);
        if (cassette_image)
            coco_mount_cassette(&coco, cassette_image);

        /* Reset CPU after ROMs are loaded so vectors are valid */
        cpu_reset(&cpu);

        monitor_init(&mon, &cpu, &bus);
        mon.coco = &coco;
    } else {
        uart_init(&uart, &bus, UART_DEFAULT_BASE);
        cpu_init(&cpu, &bus);
        cpu_reset(&cpu);
        monitor_init(&mon, &cpu, &bus);
    }

    if (filename) {
        if (coco_mode) {
            /* Defer load until after BASIC initializes */
            strncpy(mon.deferred_file, filename, sizeof(mon.deferred_file) - 1);
            mon.deferred_file[sizeof(mon.deferred_file) - 1] = '\0';
            mon.deferred_exec = has_exec ? exec_addr : 0;
            mon.has_deferred = true;
            printf("File '%s' will load after BASIC boots.\n", filename);
            printf("Type 'g' to boot BASIC, then Ctrl+C and 'l %s'\n",
                   filename);
        } else {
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
    }

    monitor_install_signal_handler(&mon);
    if (!start_in_monitor)
        mon.auto_start = true;
    monitor_run(&mon);

#ifdef EMU09_SDL
    if (coco_mode && coco.sdl_display)
        sdl_display_shutdown(coco.sdl_display);
    if (coco_mode && coco.sound)
        sound_shutdown(coco.sound);
#endif
    free(coco.cart_rom);
    fdc_unmount_disk(&coco.fdc);
    cassette_unmount(&coco.cassette);

    return 0;
}
