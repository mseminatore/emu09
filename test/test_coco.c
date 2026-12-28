#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "test.h"
#include "coco.h"
#ifdef EMU09_SDL
#include <SDL.h>
#endif

static bus_t bus;
static cpu_t cpu;
static coco_t coco;

static void setup(void) {
    memset(&coco, 0, sizeof(coco));
    bus_init(&bus);
    coco_init(&coco, &cpu, &bus);
    cpu_init(&cpu, &bus);
    coco.vdg_enabled = false;
}

static void teardown(void) {
    free(coco.cart_rom);
#ifdef EMU09_SDL
    sound_shutdown(coco.sound);
    sdl_display_shutdown(coco.sdl_display);
#endif
}

static bool insert_cart(size_t size, int b0, int b1) {
    FILE *f = fopen("test_cart.ccc", "wb");
    if (!f) return false;
    for (size_t i = 0; i < size; i++)
        fputc(i == 0 ? b0 : i == 1 ? b1 : 0xEE, f);
    fclose(f);
    bool ok = coco_load_cartridge(&coco, "test_cart.ccc");
    remove("test_cart.ccc");
    return ok;
}

/* Enable the CART interrupt as BASIC does, then run one frame */
static bool cart_raises_firq(void) {
    bus_write8(&bus, 0xFF23, 0x37);
    cpu.cycles += COCO_CYCLES_PER_FRAME;
    coco_tick(&coco);
    return cpu.firq_line;
}

/* Joystick value found the way BASIC does: highest DAC level still at or below it */
static int read_axis(void) {
    int value = 0;
    for (int bit = 32; bit; bit >>= 1) {
        bus_write8(&bus, 0xFF20, (uint8_t)((value + bit) << 2));
        if (bus_read8(&bus, 0xFF00) & 0x80)
            value += bit;
    }
    return value;
}

void test_coco_main(void) {
    MODULE("CoCo");

#ifdef EMU09_SDL
    /* No real window or sound device during tests */
    SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
#endif

    SUITE("VDG mode lines");
    vdg_mode_t m = vdg_decode_mode(0xF0); /* PMODE 4: SCREEN 1,0 */
    TESTEX("$F0 is RG6, color set 0", m.graphics && m.gm == 7 && !m.css);
    m = vdg_decode_mode(0xE8);            /* PMODE 3: SCREEN 1,1 */
    TESTEX("$E8 is CG6, color set 1", m.graphics && m.gm == 6 && m.css);
    m = vdg_decode_mode(0x08);            /* SCREEN 0,1 */
    TESTEX("$08 is text, color set 1", !m.graphics && m.css);

    setup();
    bus_write8(&bus, 0xFF22, 0xF8);       /* DDR: PB7-3 outputs */
    bus_write8(&bus, 0xFF23, 0x04);
    bus_write8(&bus, 0xFF22, 0xFF);
    TESTEX("Writing $FF to $FF22 changes the mode", coco.vdg_latched_mode == 0xF8);
    teardown();

    SUITE("Joystick");
    setup();
    bus_write8(&bus, 0xFF20, 0xFE);       /* DAC outputs */
    bus_write8(&bus, 0xFF21, 0x04);
    bus_write8(&bus, 0xFF01, 0x04);
    bus_write8(&bus, 0xFF03, 0x04);
    bus_write8(&bus, 0xFF02, 0xFF);       /* no keyboard column selected */
    bool all_match = true;
    for (int v = 0; v < 64; v++) {
        coco.joy_axis[0] = (uint8_t)v;
        if (read_axis() != v) all_match = false;
    }
    TESTEX("Every position reads back correctly", all_match);
    TESTEX("Fire button up", (bus_read8(&bus, 0xFF00) & 0x01) != 0);
    coco.joy_fire = true;
    TESTEX("Fire button down pulls PA0 low", (bus_read8(&bus, 0xFF00) & 0x01) == 0);
    teardown();

    SUITE("Cartridge");
    setup();
    coco.sys_rom[0x3FFE] = 0xA0;
    coco.sys_rom[0x3FFF] = 0x27;
    TESTEX("No cartridge, no FIRQ", !cart_raises_firq());
    TESTEX("16K cartridge loads", insert_cart(16384, 0x86, 0x06));
    TESTEX("Cartridge is visible at $C000", bus_read8(&bus, 0xC000) == 0x86);
    TESTEX("Cartridge is visible at $FEFF", bus_read8(&bus, 0xFEFF) == 0xEE);
    TESTEX("Reset vector still comes from BASIC", bus_read16(&bus, 0xFFFE) == 0xA027);
    TESTEX("Program Pak raises FIRQ", cart_raises_firq());
    TESTEX("Oversized cartridge is rejected", !insert_cart(16385, 0, 0));
    teardown();

    setup();
    insert_cart(8192, 'D', 'K');
    TESTEX("Disk BASIC does not raise FIRQ", !cart_raises_firq());
    teardown();

    SUITE("64K all-RAM mode");
    setup();
    coco.sys_rom[0x2000] = 0xA1;          /* $A000 */
    coco.sys_rom[0x3FF8] = 0xA1;          /* IRQ vector high byte */
    bus_write8(&bus, 0xA000, 0x55);
    TESTEX("ROM is write-protected", bus_read8(&bus, 0xA000) == 0xA1);
    bus_write8(&bus, 0xFFDF, 0);          /* all-RAM on */
    bus_write8(&bus, 0xA000, 0x55);
    bus_write8(&bus, 0xE000, 0x66);
    TESTEX("RAM at $8000-$FEFF is writable",
           bus_read8(&bus, 0xA000) == 0x55 && bus_read8(&bus, 0xE000) == 0x66);
    TESTEX("Vectors still come from ROM", bus_read8(&bus, 0xFFF8) == 0xA1);
    bus_write8(&bus, 0xFFDE, 0);          /* back to ROM */
    TESTEX("ROM is intact afterwards", bus_read8(&bus, 0xA000) == 0xA1);
    teardown();

#ifdef EMU09_SDL
    SUITE("SDL keyboard events");
    setup();
    if (coco.sdl_display) {
        SDL_Event ev;
        bool down, quit;
        while (sdl_display_poll(coco.sdl_display, &down, &quit)) {}

        memset(&ev, 0, sizeof(ev));
        ev.type = SDL_KEYDOWN;
        ev.key.keysym.sym = SDLK_SEMICOLON;
        ev.key.keysym.scancode = SDL_SCANCODE_SEMICOLON;
        ev.key.keysym.mod = KMOD_LSHIFT;
        SDL_PushEvent(&ev);
        TESTEX("Shift+; presses ':'",
               sdl_display_poll(coco.sdl_display, &down, &quit) == ':' && down);
        ev.key.repeat = 1;
        SDL_PushEvent(&ev);
        TESTEX("Auto-repeat is ignored", sdl_display_poll(coco.sdl_display, &down, &quit) == 0);
        ev.type = SDL_KEYUP;
        ev.key.repeat = 0;
        ev.key.keysym.mod = KMOD_NONE;    /* Shift was let go first */
        SDL_PushEvent(&ev);
        TESTEX("Release matches the press",
               sdl_display_poll(coco.sdl_display, &down, &quit) == ':' && !down);
    }
    teardown();
#endif
}
