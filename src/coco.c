#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "coco.h"

/* ---- ROM mirror: $C000-$FEFF mirrors $8000-$BEFF ---- */

static uint8_t rom_mirror_read(void *ctx, uint16_t addr) {
    bus_t *bus = (bus_t *)ctx;
    /* Mirror $C000-$FEFF → $8000-$BEFF */
    uint16_t mirrored = (uint16_t)(addr - 0x4000);
    return bus->ram[mirrored];
}

static void rom_mirror_write(void *ctx, uint16_t addr, uint8_t val) {
    (void)ctx; (void)addr; (void)val;
    /* ROM area — writes ignored */
}

/* ---- PIA0 port callbacks (keyboard) ---- */

static uint8_t pia0_read_port_a(void *ctx) {
    coco_t *coco = (coco_t *)ctx;
    uint8_t row_select = pia_get_port_b_output(&coco->pia0);
    return keyboard_read(&coco->keyboard, row_select);
}

static uint8_t pia0_read_port_b(void *ctx) {
    (void)ctx;
    return 0xFF; /* no peripheral input on port B */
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
    (void)ctx;
    return 0xFF; /* cassette/RS-232 data — not emulated */
}

static uint8_t pia1_read_port_b(void *ctx) {
    (void)ctx;
    return 0xFF;
}

static void pia1_write_port_a(void *ctx, uint8_t data, uint8_t ddr) {
    (void)ctx; (void)data; (void)ddr;
    /* cassette output — not emulated */
}

static void pia1_write_port_b(void *ctx, uint8_t data, uint8_t ddr) {
    (void)ctx; (void)data; (void)ddr;
    /* VDG mode bits are read directly from PIA1 Port B at display refresh time.
     * We don't update vdg.mode_bits here because BASIC transiently writes 0x00
     * to Port B during the FIRQ handler, which would cause flickering if captured. */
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

/* ---- CoCo machine ---- */

void coco_init(coco_t *coco, cpu_t *cpu, bus_t *bus) {
    coco->cpu = cpu;
    coco->bus = bus;
    coco->last_frame_cycles = 0;
    coco->vdg_enabled = true;
    coco->refresh_pending = false;
    coco->vdg_stable_mode = 0;
    coco->vdg_candidate = 0;
    coco->vdg_confirm_count = 0;

    /* Initialize devices and register on bus */
    pia_init(&coco->pia0, bus, 0xFF00);
    pia_init(&coco->pia1, bus, 0xFF20);
    sam_init(&coco->sam, bus, SAM_BASE_ADDR);
    vdg_init(&coco->vdg);
    keyboard_init(&coco->keyboard);

    /* Wire PIA0 to keyboard */
    pia_set_port_handlers(&coco->pia0, coco,
                          pia0_read_port_a, pia0_write_port_a,
                          pia0_read_port_b, pia0_write_port_b);

    /* Wire PIA1 to VDG mode / sound */
    pia_set_port_handlers(&coco->pia1, coco,
                          pia1_read_port_a, pia1_write_port_a,
                          pia1_read_port_b, pia1_write_port_b);

    /* Wire IRQ outputs */
    pia_set_irq_callback(&coco->pia0, coco, pia0_irq_handler);
    pia_set_irq_callback(&coco->pia1, coco, pia1_irq_handler);

    /* ROM mirror: $C000-$FEFF mirrors $8000-$BEFF
       (registered last so PIA/SAM devices match first) */
    bus_register_device(bus, 0xC000, 0xFEFF,
                        bus, rom_mirror_read, rom_mirror_write);

    /* Vector area: $FFE0-$FFFF mirrors $BFE0-$BFFF */
    bus_register_device(bus, 0xFFE0, 0xFFFF,
                        bus, rom_mirror_read, rom_mirror_write);

#ifdef EMU09_SDL
    coco->sdl_display = sdl_display_init();
    coco->sdl_quit = false;
    if (coco->sdl_display)
        coco->vdg_enabled = false; /* SDL replaces ANSI VDG */
#endif
}

void coco_reset(coco_t *coco) {
    pia_reset(&coco->pia0);
    pia_reset(&coco->pia1);
    sam_reset(&coco->sam);
    vdg_init(&coco->vdg);
    keyboard_init(&coco->keyboard);
    coco->last_frame_cycles = 0;
}

/*
 * Get stable VDG mode bits, filtering transient PIA1 Port B writes.
 *
 * BASIC's main loop writes 0xFF to PIA1 PB (setting all VDG mode bits high),
 * then the FIRQ handler restores the correct value (e.g. 0x07 for text mode).
 * On a real CoCo this is invisible because the VDG samples continuously and
 * the transient happens during vblank. In our emulator we must filter it out.
 *
 * Strategy: only accept a new mode if it matches for 2 consecutive samples.
 */
static uint8_t coco_get_vdg_mode(coco_t *coco) {
    uint8_t current = pia_get_port_b_output(&coco->pia1) & 0xF8;

    if (current == coco->vdg_stable_mode) {
        /* Current reading matches stable mode — reset candidate */
        coco->vdg_candidate = current;
        coco->vdg_confirm_count = 0;
    } else if (current == coco->vdg_candidate) {
        /* Same candidate as last time — increment confirmation */
        coco->vdg_confirm_count++;
        if (coco->vdg_confirm_count >= 2) {
            coco->vdg_stable_mode = current;
        }
    } else {
        /* New candidate — start over */
        coco->vdg_candidate = current;
        coco->vdg_confirm_count = 1;
    }

    return coco->vdg_stable_mode;
}

void coco_tick(coco_t *coco) {
    /*
     * Two-phase frame rendering:
     * Phase 1 (frame boundary): fire vsync FIRQ, set refresh_pending
     * Phase 2 (next coco_tick): refresh display after FIRQ handler has run
     */

    /* Phase 2: deferred display refresh (FIRQ handler has completed) */
    if (coco->refresh_pending) {
        coco->refresh_pending = false;

#ifdef EMU09_SDL
        if (coco->sdl_display) {
            bool key_down, quit;
            int key;
            while ((key = sdl_display_poll(coco->sdl_display, &key_down, &quit)) != 0 || quit) {
                if (quit) { coco->sdl_quit = true; break; }
                if (key) keyboard_key_event(&coco->keyboard, key, key_down);
            }
            uint8_t vdg_mode = coco_get_vdg_mode(coco);
            sdl_display_refresh(coco->sdl_display, coco->bus, &coco->sam,
                                vdg_mode);
        } else
#endif
        {
            keyboard_update(&coco->keyboard);
            if (coco->vdg_enabled) {
                uint8_t vdg_mode = coco_get_vdg_mode(coco);
                vdg_set_mode(&coco->vdg, vdg_mode);
                vdg_refresh(&coco->vdg, coco->bus, &coco->sam);
            }
        }

        keyboard_frame_tick(&coco->keyboard);
    }

    /* Phase 1: frame boundary — fire vsync FIRQ */
    uint64_t elapsed = coco->cpu->cycles - coco->last_frame_cycles;
    if (elapsed >= COCO_CYCLES_PER_FRAME) {
        coco->last_frame_cycles = coco->cpu->cycles;

        /* Generate vsync — triggers PIA1 CB1 → FIRQ */
        pia_set_cb1(&coco->pia1, true);
        pia_set_cb1(&coco->pia1, false);

        /* Defer display refresh to next tick (after FIRQ handler runs) */
        coco->refresh_pending = true;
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

    bool ok = bus_load_rom(coco->bus, addr, data, (uint16_t)size);
    if (ok)
        printf("ROM loaded: '%s' at $%04X (%ld bytes)\n", filename, addr, size);
    else
        fprintf(stderr, "Error: failed to load ROM at $%04X\n", addr);

    free(data);
    return ok;
}
