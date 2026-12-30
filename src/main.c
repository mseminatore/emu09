#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bus.h"
#include "cpu.h"
#include "monitor.h"
#include "loader.h"
#include "romfind.h"
#include "devices/uart.h"
#include "coco.h"
#include "state.h"
#ifdef EMU09_SDL
#include "devices/sdl_display.h"
#endif

static void usage(const char *prog) {
    fprintf(stderr, "Usage: %s [options] [file]\n", prog);
    fprintf(stderr, "With no arguments, boots the CoCo if its ROMs are found.\n");
    fprintf(stderr, "Options:\n");
    fprintf(stderr, "  -hex            Force Intel HEX format\n");
    fprintf(stderr, "  -bin            Force DECB .bin format\n");
    fprintf(stderr, "  -exec ADDR     Set execution address (hex)\n");
    fprintf(stderr, "  -6309           Emulate a Hitachi 6309 instead of a 6809\n");
    fprintf(stderr, "  -coco           Enable CoCo hardware emulation\n");
    fprintf(stderr, "  -roms DIR      Look for the BASIC ROMs in DIR (implies -coco)\n");
    fprintf(stderr, "  -nodisk        Don't load Disk BASIC automatically (implies -coco)\n");
    fprintf(stderr, "  -basic FILE    Load Color BASIC ROM at $A000 (turns off ROM search)\n");
    fprintf(stderr, "  -extbasic FILE Load Extended BASIC ROM at $8000\n");
    fprintf(stderr, "  -rom FILE ADDR Load ROM file at address (hex)\n");
    fprintf(stderr, "  -cartridge FILE Load cartridge ROM at $C000\n");
    fprintf(stderr, "  -disk FILE     Mount .DSK floppy image; repeat for drives 1-3\n");
    fprintf(stderr, "  -cas FILE      Mount .CAS cassette image\n");
    fprintf(stderr, "  -lowercase      Show lowercase letters, not reversed capitals (implies -coco)\n");
    fprintf(stderr, "  -printer FILE  Add printed text to FILE (implies -coco)\n");
    fprintf(stderr, "  -state FILE    Continue from a saved state; F5 saves to FILE (implies -coco)\n");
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
    bool use_6309 = false;
    bool lowercase = false;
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
    const char *disk_images[FDC_NUM_DRIVES] = { NULL };
    int disk_count = 0;
    const char *cassette_image = NULL;
    const char *printer_file = NULL;
    const char *state_file = NULL;
    const char *roms_dir = NULL;
    bool no_disk_rom = false;
    char found_basic[ROMFIND_PATH_LEN];
    char found_extbasic[ROMFIND_PATH_LEN];
    char found_disk[ROMFIND_PATH_LEN];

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
        } else if (strcmp(argv[i], "-6309") == 0) {
            use_6309 = true;
        } else if (strcmp(argv[i], "-lowercase") == 0) {
            lowercase = true;
            coco_mode = true;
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
            i++;
            if (disk_count < FDC_NUM_DRIVES)
                disk_images[disk_count++] = argv[i];
            else
                fprintf(stderr, "Warning: only %d drives, ignoring '%s'\n",
                        FDC_NUM_DRIVES, argv[i]);
            coco_mode = true;
        } else if (strcmp(argv[i], "-cas") == 0 && i + 1 < argc) {
            cassette_image = argv[++i];
            coco_mode = true;
        } else if (strcmp(argv[i], "-printer") == 0 && i + 1 < argc) {
            printer_file = argv[++i];
            coco_mode = true;
        } else if (strcmp(argv[i], "-state") == 0 && i + 1 < argc) {
            state_file = argv[++i];
            coco_mode = true;
        } else if (strcmp(argv[i], "-roms") == 0 && i + 1 < argc) {
            roms_dir = argv[++i];
            coco_mode = true;
        } else if (strcmp(argv[i], "-nodisk") == 0) {
            no_disk_rom = true;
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

    /* Find the system ROMs, unless -basic says exactly which set to use.
     * With no arguments (but maybe -6309), boot the CoCo if Color BASIC is available. */
    if ((coco_mode || argc == 1 + use_6309) && !basic_rom) {
        rom_dirs_t dirs;
        romfind_default_dirs(&dirs, roms_dir, argv[0]);

        if (romfind_locate(ROM_COLOR_BASIC, &dirs, found_basic, sizeof(found_basic))) {
            basic_rom = found_basic;
            coco_mode = true;
            if (!extbasic_rom &&
                romfind_locate(ROM_EXTENDED_BASIC, &dirs, found_extbasic, sizeof(found_extbasic)))
                extbasic_rom = found_extbasic;
            /* Disk BASIC uses the cartridge slot and needs Extended BASIC */
            if (extbasic_rom && !cartridge_rom && !no_disk_rom &&
                romfind_locate(ROM_DISK_BASIC, &dirs, found_disk, sizeof(found_disk)))
                cartridge_rom = found_disk;
        } else if (coco_mode && !rom_file) {
            fprintf(stderr, "Warning: no Color BASIC ROM (bas13/bas12/bas11/bas10.rom) found in:\n");
            for (int i = 0; i < dirs.count; i++)
                fprintf(stderr, "  %s\n", dirs.dirs[i]);
            fprintf(stderr, "Use -roms DIR or -basic FILE to say where it is.\n");
        }
        if (disk_count > 0 && !cartridge_rom)
            fprintf(stderr, "Warning: disk image given, but no Disk BASIC ROM is loaded\n");
    }

    /* Initialize bus and devices */
    bus_init(&bus);

    if (coco_mode) {
        coco_init(&coco, &cpu, &bus);
        coco_set_lowercase(&coco, lowercase);
        cpu_init(&cpu, &bus);
        cpu.is_6309 = use_6309;

        /* Load ROMs */
        if (basic_rom)
            coco_load_rom_file(&coco, basic_rom, 0xA000);
        if (extbasic_rom)
            coco_load_rom_file(&coco, extbasic_rom, 0x8000);
        if (rom_file)
            coco_load_rom_file(&coco, rom_file, rom_addr);
        if (cartridge_rom)
            coco_load_cartridge(&coco, cartridge_rom);

        /* Reset CPU after ROMs are loaded so vectors are valid */
        cpu_reset(&cpu);

        /* A saved state replaces all of this, but disks and tapes given here go
         * in place of the ones it had */
        if (state_file) {
            coco.state_file = state_file;
            FILE *f = fopen(state_file, "rb");
            if (f) {
                fclose(f);
                if (!state_load(&coco, state_file))
                    return 1;
                if (filename)
                    fprintf(stderr, "Warning: continuing from the saved state, ignoring '%s'\n",
                            filename);
                filename = NULL;
            } else {
                printf("There is no saved state '%s' yet. Press F5 in the window, or type "
                       "'save' in the monitor, to make it.\n", state_file);
            }
        }

        for (int i = 0; i < disk_count; i++)
            coco_mount_disk(&coco, i, disk_images[i]);
        if (cassette_image)
            coco_mount_cassette(&coco, cassette_image);
        if (printer_file)
            printer_open(&coco.printer, printer_file);

        monitor_init(&mon, &cpu, &bus);
        mon.coco = &coco;
    } else {
        if (rom_file)
            fprintf(stderr, "Warning: -rom is only used in CoCo mode; add -coco\n");
        uart_init(&uart, &bus, UART_DEFAULT_BASE);
        cpu_init(&cpu, &bus);
        cpu.is_6309 = use_6309;
        cpu_reset(&cpu);
        monitor_init(&mon, &cpu, &bus);
    }

    if (filename) {
        if (coco_mode && basic_rom) {
            /* Load once BASIC has started, or it would clear the memory */
            strncpy(mon.deferred_file, filename, sizeof(mon.deferred_file) - 1);
            mon.deferred_file[sizeof(mon.deferred_file) - 1] = '\0';
            mon.deferred_fmt = fmt;
            mon.deferred_exec = exec_addr;
            mon.has_deferred_exec = has_exec;
            mon.has_deferred = true;
            printf("File '%s' will load after BASIC boots.\n", filename);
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
    for (int i = 0; i < FDC_NUM_DRIVES; i++)
        fdc_unmount_disk(&coco.fdc, i);
    cassette_unmount(&coco.cassette);
    printer_close(&coco.printer);

    return 0;
}
