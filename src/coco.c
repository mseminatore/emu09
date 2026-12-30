#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "coco.h"
#include "state.h"
#ifdef EMU09_SDL
#include <SDL.h>
#endif

/* ---- Upper 32K: ROM, or RAM when the SAM is in all-RAM mode ---- */

static uint8_t upper_read(void *ctx, uint16_t addr) {
    coco_t *coco = (coco_t *)ctx;

    /* The interrupt vectors at $FFE0-$FFFF always come from $BFE0-$BFFF,
     * even in all-RAM mode or with a 16K cartridge. */
    if (addr < 0xFF00) {
        if (sam_get_all_ram(&coco->sam))
            return coco->bus->ram[addr];
        /* Cartridge ROM overrides the mirror at $C000-$FEFF */
        if (coco->cart_present && addr >= 0xC000) {
            size_t offset = (size_t)coco->cart_bank * COCO_CART_BANK_SIZE + (addr - 0xC000);
            if (offset < coco->cart_rom_size)
                return coco->cart_rom[offset];
        }
    }
    /* $8000-$BFFF, mirrored at $C000-$FFFF */
    return coco->sys_rom[addr & 0x3FFF];
}

static void upper_write(void *ctx, uint16_t addr, uint8_t val) {
    coco_t *coco = (coco_t *)ctx;
    if (addr < 0xFF00 && sam_get_all_ram(&coco->sam))
        coco->bus->ram[addr] = val;
    /* Otherwise writes are ignored (ROM) */
}

/* ---- $FF40: belongs to whatever is in the cartridge slot ---- */

static uint8_t slot_read(void *ctx, uint16_t addr) {
    (void)addr;
    return ((coco_t *)ctx)->fdc.dskreg;
}

/* Cartridges over 16K choose the part to show at $C000 here. Otherwise it is the
 * disk controller's latch. */
static void slot_write(void *ctx, uint16_t addr, uint8_t val) {
    coco_t *coco = (coco_t *)ctx;
    (void)addr;
    if (coco->cart_present && coco->cart_rom_size > COCO_CART_BANK_SIZE) {
        size_t banks = (coco->cart_rom_size + COCO_CART_BANK_SIZE - 1) / COCO_CART_BANK_SIZE;
        coco->cart_bank = (uint8_t)(val % banks);
    } else {
        fdc_write_dskreg(&coco->fdc, val);
    }
}

/* ---- PIA0 port callbacks (keyboard) ---- */

static uint8_t pia0_read_port_a(void *ctx) {
    coco_t *coco = (coco_t *)ctx;
    uint8_t col_select = coco->pia0.orb;
    uint8_t kb = keyboard_read(&coco->keyboard, col_select);

    /* Bit 7: joystick comparator result.
     * DAC value (PIA1 PA bits 7-2) is compared against selected joystick axis.
     * Returns 1 while the joystick position is at or above the DAC level. */
    uint8_t dac = (coco->pia1.ora >> 2) & 0x3F;
    uint8_t joy_val = coco->joy_axis[coco->joy_mux];
    uint8_t comparator = (joy_val >= dac) ? 0x80 : 0x00;

    /* PA0/PA1: right/left fire button, shared with keyboard rows 0 and 1 */
    if (coco->joy_fire[0])
        kb &= (uint8_t)~0x01;
    if (coco->joy_fire[1])
        kb &= (uint8_t)~0x02;

    return (kb & 0x7F) | comparator;
}

static uint8_t pia0_read_port_b(void *ctx) {
    (void)ctx;
    /* PB7-3: active joystick comparator, keyboard column
     * PB2: RAM size (1=16K, 0=32K/64K)
     * PB1: single-bit sound input
     * PB0: RS-232 / printer busy */
    return 0xFF & ~0x04;  /* PB2=0: 32K RAM */
}

static void pia0_write_port_a(void *ctx, uint8_t data, uint8_t ddr) {
    (void)ctx; (void)data; (void)ddr;
}

static void pia0_write_port_b(void *ctx, uint8_t data, uint8_t ddr) {
    (void)ctx; (void)data; (void)ddr;
    /* row select is read via pia_get_port_b_output() */
}

/* ---- PIA1 port callbacks (VDG mode, sound) ---- */

static uint8_t pia1_read_port_a(void *ctx) {
    coco_t *coco = (coco_t *)ctx;
    /* PA0: cassette input */
    return cassette_read_signal(&coco->cassette, coco->cpu->cycles) ? 0xFF : 0xFE;
}

static uint8_t pia1_read_port_b(void *ctx) {
    (void)ctx;
    /* PB0: printer busy. Never, so that programs don't hang without a printer. */
    return 0x00;
}

/* Work out the level on the sound line after a change to anything that feeds it */
static void update_sound(coco_t *coco) {
    /* The 6-bit DAC (PA7-2) is heard when sound is enabled (CB2) and the selector,
     * shared with the joysticks, is on the DAC. Holding the level otherwise keeps
     * joystick reading and tape recording silent. */
    if (pia_get_cb2(&coco->pia1) && coco->joy_mux == 0)
        coco->sound_dac = (coco->pia1.ora & coco->pia1.ddra) >> 2;

    /* Single-bit sound (PB1) is added to it */
    uint8_t level = coco->sound_dac;
    if (pia_get_port_b_output(&coco->pia1) & 0x02)
        level += 32;
    sound_set_level(coco->sound, level, coco->half_cycles / 2);
}

static void pia1_write_port_a(void *ctx, uint8_t data, uint8_t ddr) {
    coco_t *coco = (coco_t *)ctx;
    /* PA1: serial output, for the printer */
    printer_set_line(&coco->printer, (data & 0x02) || !(ddr & 0x02), coco->cpu->cycles);
    /* PA7-2: DAC, for sound and cassette output */
    cassette_write_signal(&coco->cassette, data >> 2, coco->cpu->cycles);
    update_sound(coco);
}

static void pia1_write_port_b(void *ctx, uint8_t data, uint8_t ddr) {
    coco_t *coco = (coco_t *)ctx;
    (void)ddr;
    /* PB7-3 drive the VDG mode lines. The data is already DDR-masked. */
    coco->vdg_latched_mode = data & 0xF8;
    update_sound(coco);
}

/* ---- PIA1 CA2/CB2 callbacks (cassette motor, sound enable) ---- */

static void pia1_ca2_handler(void *ctx, bool state) {
    coco_t *coco = (coco_t *)ctx;
    cassette_set_motor(&coco->cassette, state);
}

static void pia1_cb2_handler(void *ctx, bool state) {
    (void)state;
    update_sound((coco_t *)ctx);
}

/* ---- IRQ callbacks ---- */

static void pia0_irq_handler(void *ctx, bool active) {
    coco_t *coco = (coco_t *)ctx;
    cpu_set_irq(coco->cpu, active);
}

static void pia1_irq_handler(void *ctx, bool active) {
    coco_t *coco = (coco_t *)ctx;
    cpu_set_firq(coco->cpu, active);
}

/* ---- CA2/CB2 callbacks (joystick mux) ---- */

static void pia0_ca2_handler(void *ctx, bool state) {
    coco_t *coco = (coco_t *)ctx;
    /* CA2 = bit 0 of joystick axis mux select */
    coco->joy_mux = (coco->joy_mux & 0x02) | (state ? 1 : 0);
    update_sound(coco);
}

static void pia0_cb2_handler(void *ctx, bool state) {
    coco_t *coco = (coco_t *)ctx;
    /* CB2 = bit 1 of joystick axis mux select */
    coco->joy_mux = (coco->joy_mux & 0x01) | (state ? 2 : 0);
    update_sound(coco);
}

/* ---- FDC callbacks (INTRQ→NMI, DRQ→HALT) ---- */

static void fdc_intrq_handler(void *ctx, bool active) {
    coco_t *coco = (coco_t *)ctx;
    /* INTRQ triggers NMI only when NMI enable (DSKREG bit 5) is set.
     * INTRQ also releases HALT — on CoCo hardware the INTRQ signal
     * resets the HALT flip-flop so the CPU can process the NMI. It stays
     * reset until the program sets it again, or the next command would halt
     * the CPU for good. */
    if (active && (coco->fdc.dskreg & DSKREG_NMI_ENABLE)) {
        coco->fdc.dskreg &= (uint8_t)~DSKREG_HALT_ENABLE;
        cpu_set_halt(coco->cpu, false);
        cpu_trigger_nmi(coco->cpu);
    }
}

static void fdc_drq_handler(void *ctx, bool active) {
    coco_t *coco = (coco_t *)ctx;
    /* On the CoCo, HALT = !DRQ && HALT_ENABLE.
     * DRQ high = data ready = CPU runs.
     * DRQ low = waiting for data = CPU halted. */
    bool halt = !active && (coco->fdc.dskreg & DSKREG_HALT_ENABLE);
    cpu_set_halt(coco->cpu, halt);
}

/* ---- CoCo machine ---- */

void coco_init(coco_t *coco, cpu_t *cpu, bus_t *bus) {
    coco->cpu = cpu;
    coco->bus = bus;
    coco->half_cycles = 0;
    coco->last_line = 0;
    coco->line = 0;
    coco->line_drawn = false;
    coco->frame_done = false;
    coco->throttle.next_us = 0;
    coco->last_present_us = 0;
    coco->state_file = STATE_DEFAULT_FILE;
    coco->unlimited_speed = false;
    coco->vdg_enabled = true;
    coco->vdg_latched_mode = 0;

    /* Joystick: default to center position */
    coco->joy_axis[0] = 31; /* Right X */
    coco->joy_axis[1] = 31; /* Right Y */
    coco->joy_axis[2] = 31; /* Left X */
    coco->joy_axis[3] = 31; /* Left Y */
    coco->joy_mux = 0;
    coco->sound_dac = 0;
    coco->joy_fire[0] = coco->joy_fire[1] = false;

    /* Cartridge: none loaded */
    coco->cart_rom = NULL;
    coco->cart_rom_size = 0;
    coco->cart_present = false;
    coco->cart_autostart = false;
    coco->cart_bank = 0;

    /* CoCo 1/2: 32K RAM with address folding below $8000 */
    bus->ram_size = 0x8000;  /* 32K */

    /* Initialize devices and register on bus */
    pia_init(&coco->pia0, bus, 0xFF00);
    pia_init(&coco->pia1, bus, 0xFF20);
    sam_init(&coco->sam, bus, SAM_BASE_ADDR);
    vdg_init(&coco->vdg);
    coco->vdg.lowercase = false;
    keyboard_init(&coco->keyboard);

    /* Wire PIA0 to keyboard + joystick */
    pia_set_port_handlers(&coco->pia0, coco,
                          pia0_read_port_a, pia0_write_port_a,
                          pia0_read_port_b, pia0_write_port_b);

    /* Wire PIA0 CA2/CB2 to joystick axis mux */
    pia_set_cx2_callbacks(&coco->pia0, coco,
                          pia0_ca2_handler, pia0_cb2_handler);

    /* Wire PIA1 to VDG mode / sound */
    pia_set_port_handlers(&coco->pia1, coco,
                          pia1_read_port_a, pia1_write_port_a,
                          pia1_read_port_b, pia1_write_port_b);

    /* Wire PIA1 CA2/CB2 to the cassette motor and sound enable */
    pia_set_cx2_callbacks(&coco->pia1, coco,
                          pia1_ca2_handler, pia1_cb2_handler);

    /* Wire IRQ outputs */
    pia_set_irq_callback(&coco->pia0, coco, pia0_irq_handler);
    pia_set_irq_callback(&coco->pia1, coco, pia1_irq_handler);

    /* Floppy disk controller (WD1793 + DSKREG at $FF40-$FF4F)
       Must be registered BEFORE the ROM mirror so FDC gets priority */
    bus_register_device(bus, 0xFF40, 0xFF40, coco, slot_read, slot_write);
    fdc_init(&coco->fdc, bus);
    fdc_set_callbacks(&coco->fdc, coco, fdc_intrq_handler, fdc_drq_handler);

    /* Cassette (.CAS file) */
    cassette_init(&coco->cassette);

    printer_init(&coco->printer);

    /* ROM/RAM in the upper 32K and the vectors. Registered after the I/O
       devices so they match first */
    memset(coco->sys_rom, 0, sizeof(coco->sys_rom));
    bus_register_device(bus, 0x8000, 0xFEFF, coco, upper_read, upper_write);
    bus_register_device(bus, 0xFFE0, 0xFFFF, coco, upper_read, upper_write);

#ifdef EMU09_SDL
    coco->sdl_display = sdl_display_init();
    coco->sdl_quit = false;
    if (coco->sdl_display)
        coco->vdg_enabled = false; /* SDL replaces ANSI VDG */
#endif
    coco->sound = sound_init();
}

void coco_reset(coco_t *coco) {
    pia_reset(&coco->pia0);
    pia_reset(&coco->pia1);
    sam_reset(&coco->sam);
    vdg_init(&coco->vdg);
    keyboard_init(&coco->keyboard);
    fdc_reset(&coco->fdc);
    cassette_set_motor(&coco->cassette, false);
    coco->cart_bank = 0;
    coco->vdg_latched_mode = 0;
    coco->joy_mux = 0;
    coco->last_line = coco->half_cycles;
    coco->line = 0;
    coco->line_drawn = false;
}

void coco_power_cycle(coco_t *coco) {
    for (int addr = 0; addr < BUS_MEM_SIZE; addr++)
        if (!bus_is_rom(coco->bus, (uint16_t)addr))
            coco->bus->ram[addr] = 0;
    coco_reset(coco);
    cpu_reset(coco->cpu);
}

void coco_set_lowercase(coco_t *coco, bool on) {
    coco->vdg.lowercase = on;
    coco->vdg.dirty = true;
#ifdef EMU09_SDL
    sdl_display_set_lowercase(coco->sdl_display, on);
#endif
}

void coco_state_changed(coco_t *coco) {
    /* Keys that were held are not any more; the time may have jumped */
    keyboard_init(&coco->keyboard);
    vdg_init(&coco->vdg);
    sound_skip(coco->sound, coco->half_cycles / 2);
    update_sound(coco);
    printer_resync(&coco->printer, (coco->pia1.ora & 0x02) || !(coco->pia1.ddra & 0x02),
                   coco->cpu->cycles);
}

/* Fetch and draw the current scan line, using the video mode set at this moment */
static void draw_scan_line(coco_t *coco) {
    int row = coco->line - COCO_FIRST_VISIBLE_LINE;
    if (row < 0)
        return;
    if (row == 0)
        sam_video_start(&coco->sam);

    int bytes = vdg_bytes_per_row(vdg_decode_mode(coco->vdg_latched_mode));
#ifdef EMU09_SDL
    if (coco->sdl_display) {
        /* The video hardware always sees RAM, never ROM or I/O */
        uint8_t data[32];
        for (int i = 0; i < bytes; i++)
            data[i] = coco->bus->ram[(uint16_t)(coco->sam.video_addr + i)];
        sdl_display_draw_line(coco->sdl_display, row, data, coco->vdg_latched_mode);
    }
#endif
    sam_video_next_line(&coco->sam, bytes);
}

/* Bring the video hardware up to the current machine time */
static void update_video(coco_t *coco) {
    for (;;) {
        uint64_t elapsed = coco->half_cycles - coco->last_line;
        if (!coco->line_drawn && elapsed >= COCO_CYCLES_TO_PICTURE * 2) {
            coco->line_drawn = true;
            draw_scan_line(coco);
        }
        if (elapsed < COCO_CYCLES_PER_LINE * 2)
            return;
        coco->last_line += COCO_CYCLES_PER_LINE * 2;
        coco->line_drawn = false;

        /* Horizontal sync → PIA0 CA1 → IRQ, if the program enables it */
        pia_set_ca1(&coco->pia0, true);
        pia_set_ca1(&coco->pia0, false);

        if (++coco->line < COCO_LINES_PER_FRAME)
            continue;
        coco->line = 0;
        coco->frame_done = true;

        /* Vertical sync → PIA0 CB1 → IRQ (BASIC's 60Hz timer) */
        pia_set_cb1(&coco->pia0, true);
        pia_set_cb1(&coco->pia0, false);

        /* Program Paks tie the CART line to a running clock. The edges reach
         * PIA1 CB1 → FIRQ, and BASIC's FIRQ handler then jumps to $C000. */
        if (coco->cart_autostart) {
            pia_set_cb1(&coco->pia1, true);
            pia_set_cb1(&coco->pia1, false);
        }
    }
}

int coco_step(coco_t *coco) {
    /* Check for cassette ROM traps before executing the instruction */
    if (coco_cassette_trap(coco))
        return 0;

    uint8_t rate = sam_get_cpu_rate(&coco->sam);
    if (rate == 1 && sam_get_all_ram(&coco->sam))
        rate = 0; /* the address-dependent rate needs ROM in the map */
    uint32_t ram_before = coco->bus->ram_accesses;
    int cycles = cpu_step(coco->cpu);

    if (rate == 0) {
        coco->half_cycles += (uint64_t)cycles * 2;
    } else {
        coco->half_cycles += (uint64_t)cycles;
        /* Address-dependent rate: RAM still runs at normal speed */
        if (rate == 1)
            coco->half_cycles += coco->bus->ram_accesses - ram_before;
    }

    update_video(coco);

    /* FDC needs per-step DRQ re-assertion for HALT-driven transfers */
    fdc_tick(&coco->fdc);
    return cycles;
}

#ifdef EMU09_SDL
static bool has_extension(const char *filename, const char *ext) {
    size_t flen = strlen(filename), elen = strlen(ext);
    return flen > elen && SDL_strcasecmp(filename + flen - elen, ext) == 0;
}

/* Mount image files dropped on the window. Several disks dropped together go
 * in drives 0, 1, 2 and 3. */
static void mount_dropped_files(coco_t *coco) {
    /* Don't change disks in the middle of a sector */
    if (coco->fdc.status & FDC_STAT_BUSY)
        return;

    int drive = 0;
    char *filename;
    while ((filename = sdl_display_take_drop(coco->sdl_display)) != NULL) {
        if (has_extension(filename, ".dsk")) {
            if (drive < FDC_NUM_DRIVES)
                coco_mount_disk(coco, drive++, filename);
            else
                fprintf(stderr, "Only %d drives, ignoring '%s'\n", FDC_NUM_DRIVES, filename);
        } else if (has_extension(filename, ".cas")) {
            coco_mount_cassette(coco, filename);
        } else {
            fprintf(stderr, "Cannot mount '%s': only .dsk and .cas files can be "
                    "dropped on the window\n", filename);
        }
        fflush(stdout);
        SDL_free(filename);
    }
}

static void handle_keys(coco_t *coco) {
    bool key_down, quit;
    int key;
    while ((key = sdl_display_poll(coco->sdl_display, &key_down, &quit)) != 0 || quit) {
        if (quit) {
            coco->sdl_quit = true;
            break;
        }
        /* While text is being pasted, only BREAK works, and ends it */
        if (key_down && keyboard_is_pasting(&coco->keyboard)) {
            if (key != KEY_BREAK)
                continue;
            keyboard_paste_cancel(&coco->keyboard);
        }
        keyboard_key_event(&coco->keyboard, key, key_down);
    }

    char *text = sdl_display_take_paste(coco->sdl_display);
    if (text) {
        int skipped = keyboard_paste(&coco->keyboard, text);
        if (skipped > 0) {
            fprintf(stderr, "Paste: left out %d characters that the CoCo can't type "
                    "or that didn't fit\n", skipped);
        }
        SDL_free(text);
    }

    switch (sdl_display_take_command(coco->sdl_display)) {
    case SDL_DISPLAY_RESET:
        coco_reset(coco);
        cpu_reset(coco->cpu);
        break;
    case SDL_DISPLAY_POWER_CYCLE:
        coco_power_cycle(coco);
        break;
    case SDL_DISPLAY_SAVE_STATE:
        sdl_display_show_message(coco->sdl_display, state_save(coco, coco->state_file)
                                 ? "state saved" : "state NOT saved");
        break;
    case SDL_DISPLAY_LOAD_STATE:
        sdl_display_show_message(coco->sdl_display, state_load(coco, coco->state_file)
                                 ? "state loaded" : "no state loaded");
        break;
    default:
        break;
    }
}
#endif

/* While text is pasted the machine runs as fast as it can, without sound. The
 * window is updated less often then, because that waits for the screen. */
#define FAST_PRESENT_US 50000

void coco_tick(coco_t *coco) {
    bool fast = keyboard_paste_active(&coco->keyboard);
    if (fast)
        sound_skip(coco->sound, coco->half_cycles / 2);

    /* Flush audio samples based on elapsed CPU cycles */
    sound_flush(coco->sound, coco->half_cycles / 2);

    update_video(coco);

    /* Once per frame, just after its last line was drawn */
    if (coco->frame_done) {
        coco->frame_done = false;
        printer_tick(&coco->printer, coco->cpu->cycles);

        if (!coco->unlimited_speed && !fast)
            throttle_wait(&coco->throttle, COCO_FRAME_US);

#ifdef EMU09_SDL
        if (coco->sdl_display) {
            uint64_t now = throttle_now_us();
            if (!fast || now - coco->last_present_us >= FAST_PRESENT_US) {
                coco->last_present_us = now;
                handle_keys(coco);
                mount_dropped_files(coco);
                sdl_display_get_joysticks(coco->sdl_display, coco->joy_axis, coco->joy_fire);
                sdl_display_present(coco->sdl_display);
            }
        } else
#endif
        {
            keyboard_update(&coco->keyboard);
            if (coco->vdg_enabled) {
                vdg_set_mode(&coco->vdg, coco->vdg_latched_mode);
                vdg_refresh(&coco->vdg, coco->bus, &coco->sam);
            }
        }

        keyboard_frame_tick(&coco->keyboard);
    }
}

bool coco_load_rom_file(coco_t *coco, const char *filename, uint16_t addr) {
    FILE *f = fopen(filename, "rb");
    if (!f) {
        fprintf(stderr, "Error: cannot open ROM file '%s'\n", filename);
        return false;
    }

    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (size <= 0 || size > 0x10000) {
        fprintf(stderr, "Error: ROM file '%s' invalid size (%ld bytes)\n", filename, size);
        fclose(f);
        return false;
    }

    uint8_t *data = (uint8_t *)malloc((size_t)size);
    if (!data) {
        fclose(f);
        return false;
    }

    if (fread(data, 1, (size_t)size, f) != (size_t)size) {
        fprintf(stderr, "Error: failed to read ROM file '%s'\n", filename);
        free(data);
        fclose(f);
        return false;
    }
    fclose(f);

    bool ok;
    if (addr >= 0x8000) {
        ok = (size_t)(addr - 0x8000) + (size_t)size <= sizeof(coco->sys_rom);
        if (ok)
            memcpy(&coco->sys_rom[addr - 0x8000], data, (size_t)size);
    } else {
        ok = (long)addr + size <= 0x8000 &&
             bus_load_rom(coco->bus, addr, data, (size_t)size);
    }
    if (ok)
        printf("ROM loaded: '%s' at $%04X (%ld bytes)\n", filename, addr, size);
    else
        fprintf(stderr, "Error: '%s' (%ld bytes) does not fit at $%04X; use -cartridge "
                "for ROMs at $C000\n", filename, size, addr);

    free(data);
    return ok;
}

bool coco_load_cartridge(coco_t *coco, const char *filename) {
    FILE *f = fopen(filename, "rb");
    if (!f) {
        fprintf(stderr, "Error: cannot open cartridge file '%s'\n", filename);
        return false;
    }

    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);

    /* The CPU sees $C000-$FEFF; the last 256 bytes of each 16K are hidden behind
     * the I/O page. */
    if (size <= 0 || size > COCO_CART_MAX_SIZE) {
        fprintf(stderr, "Error: cartridge '%s' invalid size (%ld bytes, max %d)\n",
                filename, size, COCO_CART_MAX_SIZE);
        fclose(f);
        return false;
    }

    free(coco->cart_rom); /* free any previous cartridge */
    coco->cart_rom = (uint8_t *)malloc((size_t)size);
    if (!coco->cart_rom) {
        fclose(f);
        return false;
    }

    if (fread(coco->cart_rom, 1, (size_t)size, f) != (size_t)size) {
        fprintf(stderr, "Error: failed to read cartridge file '%s'\n", filename);
        free(coco->cart_rom);
        coco->cart_rom = NULL;
        fclose(f);
        return false;
    }
    fclose(f);

    coco->cart_rom_size = (size_t)size;
    coco->cart_present = true;
    coco->cart_bank = 0;
    /* Extended BASIC itself starts ROMs marked "DK" (Disk BASIC). Everything
     * else is a Program Pak, which starts through the CART interrupt. */
    coco->cart_autostart = !(size >= 2 && coco->cart_rom[0] == 'D' &&
                             coco->cart_rom[1] == 'K');
    printf("Cartridge loaded: '%s' at $C000 (%ld bytes)\n", filename, size);
    return true;
}

bool coco_mount_disk(coco_t *coco, int drive, const char *filename) {
    return fdc_mount_disk(&coco->fdc, drive, filename);
}

bool coco_mount_cassette(coco_t *coco, const char *filename) {
    return cassette_mount(&coco->cassette, filename);
}

/* ---- Cassette ROM trapping ---- */

/* Color BASIC 1.1 ROM entry points for cassette I/O */
#define CAS_BLKIN_ADDR   0xA70B  /* Read one block from cassette */
#define CAS_BLKOUT_ADDR  0xA7F4  /* Write one block to cassette */
#define CAS_CSRDON_ADDR  0xA77C  /* Motor on + leader detection */
#define CAS_CSWON_ADDR   0xA7D8  /* Write leader bytes to cassette */

/* Simulate RTS: pop return address from S stack */
static void cas_simulate_rts(cpu_t *cpu, bus_t *bus) {
    uint16_t ret = bus_read16(bus, cpu->s);
    cpu->s += 2;
    cpu->pc = ret;
}

/* BLKIN trap: read a block from .CAS and fill BASIC's variables.
 * DP+$7C = block type, DP+$7D = length, [DP+$7E] = buffer,
 * DP+$80 = checksum, DP+$81 = error (0=OK, 1=CRC, 2=data).
 * Returns with A = error code, X = buffer + length. */
static bool trap_blkin(coco_t *coco) {
    cpu_t *cpu = coco->cpu;
    bus_t *bus = coco->bus;
    uint16_t dp = (uint16_t)cpu->dp << 8;

    uint8_t type, length;
    uint8_t data[256];

    if (!cassette_read_block(&coco->cassette, &type, &length, data)) {
        /* EOF or read error */
        bus_write8(bus, dp | 0x7C, 0xFF);
        bus_write8(bus, dp | 0x7D, 0);
        bus_write8(bus, dp | 0x81, 1);
        cpu->a = 1;
        CC_CLR(cpu, CC_Z);
        CC_CLR(cpu, CC_N);
        CC_CLR(cpu, CC_V);
        cpu->cc |= (CC_I | CC_F);
        cas_simulate_rts(cpu, bus);
        return true;
    }

    uint16_t buf = bus_read16(bus, dp | 0x7E);

    bus_write8(bus, dp | 0x7C, type);
    bus_write8(bus, dp | 0x7D, length);

    for (int i = 0; i < length; i++)
        bus_write8(bus, (uint16_t)(buf + i), data[i]);

    uint8_t checksum = type + length;
    for (int i = 0; i < length; i++)
        checksum += data[i];
    bus_write8(bus, dp | 0x80, checksum);
    bus_write8(bus, dp | 0x81, 0);

    cpu->a = 0;
    cpu->x = buf + length;
    /* Match CC flags from STA <$81 (last instruction in real BLKIN) */
    CC_SET(cpu, CC_Z);    /* Z=1: stored value is zero */
    CC_CLR(cpu, CC_N);    /* N=0: value is positive */
    CC_CLR(cpu, CC_V);    /* V=0: STA clears overflow */
    cpu->cc |= (CC_I | CC_F);

    cas_simulate_rts(cpu, bus);
    return true;
}

/* BLKOUT trap: read BASIC's variables and write a block to .CAS.
 * DP+$7C = block type, DP+$7D = length, [DP+$7E] = data buffer. */
static bool trap_blkout(coco_t *coco) {
    cpu_t *cpu = coco->cpu;
    bus_t *bus = coco->bus;
    uint16_t dp = (uint16_t)cpu->dp << 8;

    uint8_t type = bus_read8(bus, dp | 0x7C);
    uint8_t length = bus_read8(bus, dp | 0x7D);
    uint16_t buf = bus_read16(bus, dp | 0x7E);

    uint8_t data[256];
    for (int i = 0; i < length; i++)
        data[i] = bus_read8(bus, (uint16_t)(buf + i));

    cassette_write_block(&coco->cassette, type, length, data);

    /* Advance X past data written (CSAVE loop stores X back to <$7E>) */
    cpu->x = buf + length;
    cpu->cc |= (CC_I | CC_F);
    cas_simulate_rts(cpu, bus);
    return true;
}

/* The program may go on to read or write the tape by itself, so leave the motor
 * running as the ROM does */
static void cas_motor_on(coco_t *coco) {
    bus_write8(coco->bus, 0xFF21, bus_read8(coco->bus, 0xFF21) | 0x08);
}

/* CSRDON trap: motor on + leader detection */
static bool trap_csrdon(coco_t *coco) {
    cas_motor_on(coco);
    /* Signal polarity found in the leader: a bit starts as the signal goes high */
    bus_write8(coco->bus, (uint16_t)(coco->cpu->dp << 8) | 0x84, 0);
    coco->cpu->cc |= (CC_I | CC_F);
    cas_simulate_rts(coco->cpu, coco->bus);
    return true;
}

/* CSWON trap: motor on + leader. The leader is added when something follows it. */
static bool trap_cswon(coco_t *coco) {
    cas_motor_on(coco);
    coco->cassette.rom_leader = true;
    coco->cpu->cc |= (CC_I | CC_F);
    cas_simulate_rts(coco->cpu, coco->bus);
    return true;
}

bool coco_cassette_trap(coco_t *coco) {
    if (sam_get_all_ram(&coco->sam)) return false; /* not running from ROM */

    if (!coco->cassette.fp) {
        /* Warn once if cassette ROM routine is reached without a tape mounted */
        static bool warned = false;
        if (!warned) {
            uint16_t pc = coco->cpu->pc;
            if (pc == CAS_BLKIN_ADDR || pc == CAS_BLKOUT_ADDR ||
                pc == CAS_CSRDON_ADDR || pc == CAS_CSWON_ADDR) {
                fprintf(stderr, "Warning: cassette routine called with no "
                        ".CAS file mounted (use -cas FILE)\n");
                warned = true;
            }
        }
        return false;
    }

    switch (coco->cpu->pc) {
    case CAS_BLKIN_ADDR:   return trap_blkin(coco);
    case CAS_BLKOUT_ADDR:  return trap_blkout(coco);
    case CAS_CSRDON_ADDR:  return trap_csrdon(coco);
    case CAS_CSWON_ADDR:   return trap_cswon(coco);
    default: return false;
    }
}
