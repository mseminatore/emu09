#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "test.h"
#include "coco.h"
#include "state.h"
#ifdef EMU09_SDL
#include <SDL.h>
#endif

#define STATE_FILE "test_state.state"
#define DISK_FILE  "test_state.dsk"
#define TAPE_FILE  "test_state.cas"

static bus_t bus;
static cpu_t cpu;
static coco_t coco;

static void setup(void) {
    memset(&coco, 0, sizeof(coco));
    bus_init(&bus);
    coco_init(&coco, &cpu, &bus);
    cpu_init(&cpu, &bus);
    coco.vdg_enabled = false;
    coco.unlimited_speed = true;
}

static void teardown(void) {
    free(coco.cart_rom);
    for (int i = 0; i < FDC_NUM_DRIVES; i++)
        fdc_unmount_disk(&coco.fdc, i);
    cassette_unmount(&coco.cassette);
#ifdef EMU09_SDL
    sound_shutdown(coco.sound);
    sdl_display_shutdown(coco.sdl_display);
#endif
}

static void write_bytes(const char *name, size_t size, int value) {
    FILE *f = fopen(name, "wb");
    for (size_t i = 0; f && i < size; i++)
        fputc(value, f);
    if (f) fclose(f);
}

/* Change one byte of a file. Negative offsets count from the end. */
static void patch_file(const char *name, long offset, int value) {
    FILE *f = fopen(name, "r+b");
    if (!f) return;
    fseek(f, offset, offset < 0 ? SEEK_END : SEEK_SET);
    fputc(value, f);
    fclose(f);
}

static void truncate_state(size_t keep) {
    static uint8_t data[200000];
    FILE *f = fopen(STATE_FILE, "rb");
    size_t n = f ? fread(data, 1, sizeof(data), f) : 0;
    if (f) fclose(f);
    f = fopen(STATE_FILE, "wb");
    if (f) {
        fwrite(data, 1, n < keep ? n : keep, f);
        fclose(f);
    }
}

/* A program that keeps changing registers, memory, video mode and sound, with
 * interrupts from horizontal and vertical sync */
static void start_program(void) {
    static const uint8_t program[] = {
        0x8E, 0x04, 0x00,       /* LDX  #$0400      */
        0x86, 0x05,             /* LDA  #$05        */
        0xB7, 0xFF, 0x01,       /* STA  $FF01 (hsync IRQ) */
        0xB7, 0xFF, 0x03,       /* STA  $FF03 (vsync IRQ) */
        0xC6, 0xFE,             /* LDB  #$FE        */
        0xF7, 0xFF, 0x20,       /* STB  $FF20 (DDR) */
        0xB7, 0xFF, 0x21,       /* STA  $FF21       */
        0x1C, 0xEF,             /* ANDCC #$EF       */
        0x6C, 0x80,             /* INC  ,X+         */
        0xE8, 0x84,             /* EORB ,X          */
        0xF7, 0xFF, 0x20,       /* STB  $FF20       */
        0x8C, 0x30, 0x00,       /* CMPX #$3000      */
        0x26, 0xF4,             /* BNE  -12         */
        0x8E, 0x04, 0x00,       /* LDX  #$0400      */
        0x20, 0xEF,             /* BRA  -17         */
    };
    static const uint8_t handler[] = {
        0xB6, 0xFF, 0x00,       /* LDA  $FF00       */
        0xB6, 0xFF, 0x02,       /* LDA  $FF02       */
        0x7C, 0x02, 0x00,       /* INC  $0200       */
        0x3B,                   /* RTI              */
    };
    memcpy(&bus.ram[0x3000], program, sizeof(program));
    memcpy(&bus.ram[0x3100], handler, sizeof(handler));
    coco.sys_rom[0x3FF8] = 0x31; /* IRQ vector */
    coco.sys_rom[0x3FF9] = 0x00;
    cpu.pc = 0x3000;
    cpu.s = 0x7F00;
}

static void run_steps(int steps) {
    for (int i = 0; i < steps; i++) {
        coco_step(&coco);
        if ((i & 0xFF) == 0)
            coco_tick(&coco);
    }
}

static bool same_cpu(const cpu_t *a, const cpu_t *b) {
    return a->a == b->a && a->b == b->b && a->x == b->x && a->y == b->y && a->u == b->u &&
           a->s == b->s && a->pc == b->pc && a->dp == b->dp && a->cc == b->cc &&
           a->is_6309 == b->is_6309 && a->e == b->e && a->f == b->f && a->v == b->v &&
           a->md == b->md && a->repeating == b->repeating && a->cycles == b->cycles &&
           a->irq_line == b->irq_line && a->firq_line == b->firq_line;
}

static void test_continue(void) {
    static uint8_t ram[BUS_MEM_SIZE];

    SUITE("Continuing from a saved state");
    setup();
    start_program();
    run_steps(50000);
    TESTEX("State is saved", state_save(&coco, STATE_FILE));
    run_steps(50000);
    cpu_t end = cpu;
    uint64_t end_time = coco.half_cycles;
    int end_line = coco.line;
    memcpy(ram, bus.ram, sizeof(ram));
    TESTEX("The program took interrupts", ram[0x0200] != 0);
    teardown();

    setup(); /* as after starting the emulator anew, even without ROMs */
    TESTEX("State is loaded", state_load(&coco, STATE_FILE));
    run_steps(50000);
    TESTEX("The CPU ends up the same", same_cpu(&cpu, &end));
    TESTEX("memory too", memcmp(ram, bus.ram, sizeof(ram)) == 0);
    TESTEX("and the time", coco.half_cycles == end_time && coco.line == end_line);
    TESTEX("The machine is still wired together", coco.cpu == &cpu && coco.bus == &bus &&
           cpu.bus == &bus && coco.sam.bus == &bus);
    teardown();
}

static void test_contents(void) {
    SUITE("Contents of a saved state");
    setup();
    coco.sys_rom[0x2000] = 0x12;
    write_bytes("test_cart.ccc", 0x9000, 0x34);
    patch_file("test_cart.ccc", 0x8005, 0x35);
    coco_load_cartridge(&coco, "test_cart.ccc");
    bus_write8(&bus, 0xFF40, 2);
    remove("test_cart.ccc");
    uint8_t low_rom[2] = { 0x56, 0x78 };
    bus_load_rom(&bus, 0x7000, low_rom, 2);
    bus_write8(&bus, 0xFFD5, 0);            /* upper page of RAM at $0000 */
    bus_write8(&bus, 0x1000, 0x9A);
    cpu.is_6309 = true;
    cpu.e = 1; cpu.f = 2; cpu.v = 0x0304; cpu.md = MD_NM;
    cpu.repeating = cpu.halted = cpu.wait_irq = cpu.cwai = true;
    cpu.nmi_armed = cpu.nmi_pending = true;
    state_save(&coco, STATE_FILE);
    teardown();

    setup();
    write_bytes("test_cart.ccc", 0x1000, 0xEE);
    coco_load_cartridge(&coco, "test_cart.ccc");
    remove("test_cart.ccc");
    state_load(&coco, STATE_FILE);
    TESTEX("System ROM", bus_read8(&bus, 0xA000) == 0x12);
    TESTEX("Cartridge", coco.cart_present && coco.cart_autostart &&
           coco.cart_rom_size == 0x9000 && bus_read8(&bus, 0xCFFF) == 0x34 &&
           bus_read8(&bus, 0xC005) == 0x35);
    TESTEX("ROM below $8000", bus_is_rom(&bus, 0x7001) && bus.ram[0x7001] == 0x78 &&
           !bus_is_rom(&bus, 0x7002));
    TESTEX("Memory page", bus.ram_page == 0x8000 && bus_read8(&bus, 0x1000) == 0x9A);
    TESTEX("6309 registers", cpu.is_6309 && CPU_W(&cpu) == 0x0102 && cpu.v == 0x0304 &&
           cpu.md == MD_NM);
    TESTEX("CPU in the middle of something", cpu.repeating && cpu.halted && cpu.wait_irq &&
           cpu.cwai && cpu.nmi_armed && cpu.nmi_pending);

    keyboard_key_event(&coco.keyboard, 'A', true);
    state_load(&coco, STATE_FILE);
    TESTEX("Keys are let go", keyboard_read(&coco.keyboard, 0) == 0xFF);
    teardown();
}

static void test_bad_files(void) {
    SUITE("Files that can't be loaded");
    setup();
    cpu.x = 0x1111;
    state_save(&coco, STATE_FILE);
    cpu.x = 0x2222;
    TESTEX("Missing file", !state_load(&coco, "test_missing.state"));
    patch_file(STATE_FILE, 5000, 0x5A);
    TESTEX("Damaged file", !state_load(&coco, STATE_FILE));
    remove(STATE_FILE);
    state_save(&coco, STATE_FILE);
    truncate_state(50000);
    TESTEX("Cut off file", !state_load(&coco, STATE_FILE));
    truncate_state(10);
    TESTEX("Very short file", !state_load(&coco, STATE_FILE));
    remove(STATE_FILE);
    state_save(&coco, STATE_FILE);
    patch_file(STATE_FILE, 15, 99);
    TESTEX("Other version", !state_load(&coco, STATE_FILE));
    TESTEX("The machine is left alone", cpu.x == 0x2222);

    write_bytes(DISK_FILE, 256, 0x11);
    TESTEX("Saving never replaces another file", !state_save(&coco, DISK_FILE));
    FILE *f = fopen(DISK_FILE, "rb");
    TESTEX("which stays as it was", f && fgetc(f) == 0x11);
    if (f) fclose(f);
    remove(DISK_FILE);
    TESTEX("Folder doesn't exist", !state_save(&coco, "test_missing/x.state"));
    teardown();
}

static void test_disks(void) {
    SUITE("Disks in a saved state");
    setup();
    write_bytes(DISK_FILE, 35 * 18 * 256, 0x11);
    coco_mount_disk(&coco, 1, DISK_FILE);
    bus_write8(&bus, 0xFF40, DSKREG_DRIVE1);
    bus_write8(&bus, 0xFF4B, 17);
    bus_write8(&bus, 0xFF48, 0x10);         /* Seek */
    bus_write8(&bus, 0xFF4A, 3);
    bus_write8(&bus, 0xFF48, 0xA0);         /* Write Sector */
    for (int i = 0; i < 100; i++) bus_write8(&bus, 0xFF4B, 0x22);
    state_save(&coco, STATE_FILE);
    fdc_unmount_disk(&coco.fdc, 1);
    write_bytes("test_other.dsk", 35 * 18 * 256, 0x33);
    coco_mount_disk(&coco, 0, "test_other.dsk");

    TESTEX("State is loaded", state_load(&coco, STATE_FILE));
    TESTEX("The disk is back in its drive", coco.fdc.drives[1].file != NULL &&
           coco.fdc.drives[1].head == 17 && !coco.fdc.drives[1].write_protect);
    TESTEX("A drive that was empty is empty", coco.fdc.drives[0].file == NULL);
    for (int i = 0; i < 156; i++) bus_write8(&bus, 0xFF4B, 0x22);
    bus_write8(&bus, 0xFF48, 0x80);         /* Read Sector */
    int good = 0;
    for (int i = 0; i < 256; i++) good += bus_read8(&bus, 0xFF4B) == 0x22;
    TESTEX("Writing a sector goes on where it was", good == 256);

    state_load(&coco, STATE_FILE);
    TESTEX("A disk that has changed is read-only", coco.fdc.drives[1].file != NULL &&
           coco.fdc.drives[1].write_protect);
    fdc_unmount_disk(&coco.fdc, 1);
    remove(DISK_FILE);
    coco_mount_disk(&coco, 1, "test_other.dsk");
    TESTEX("Loads without the disk", state_load(&coco, STATE_FILE));
    TESTEX("and leaves no other in its place", coco.fdc.drives[1].file == NULL);
    teardown();
    remove("test_other.dsk");
}

static void test_tape(void) {
    static const uint8_t data[3] = { 1, 2, 3 };
    uint8_t type, length, block[256];

    SUITE("Tape in a saved state");
    remove(TAPE_FILE);
    setup();
    coco_mount_cassette(&coco, TAPE_FILE);
    cassette_write_block(&coco.cassette, 0, 1, data);
    cassette_write_block(&coco.cassette, 1, 2, data);
    cassette_write_block(&coco.cassette, 1, 3, data);
    cassette_rewind(&coco.cassette);
    cassette_read_block(&coco.cassette, &type, &length, block);
    cassette_set_motor(&coco.cassette, true);
    state_save(&coco, STATE_FILE);
    cassette_write_block(&coco.cassette, 0, 3, data); /* something added later */
    cassette_unmount(&coco.cassette);

    state_load(&coco, STATE_FILE);
    TESTEX("The tape is back", coco.cassette.fp != NULL && coco.cassette.motor);
    TESTEX("and can be written, even if longer", !coco.cassette.read_only);
    TESTEX("It is where it was", cassette_read_block(&coco.cassette, &type, &length, block) &&
           length == 2);
    cassette_unmount(&coco.cassette);
    patch_file(TAPE_FILE, 3, 0x99);
    state_load(&coco, STATE_FILE);
    TESTEX("A changed tape is read-only", coco.cassette.fp != NULL && coco.cassette.read_only);
    cassette_unmount(&coco.cassette);
    remove(TAPE_FILE);
    state_load(&coco, STATE_FILE);
    FILE *f = fopen(TAPE_FILE, "rb");
    TESTEX("A missing tape is not made anew", coco.cassette.fp == NULL && f == NULL);
    if (f) fclose(f);
    teardown();
}

#ifdef EMU09_SDL
static void press(SDL_Keycode sym, SDL_Scancode scancode) {
    SDL_Event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = SDL_KEYDOWN;
    ev.key.keysym.sym = sym;
    ev.key.keysym.scancode = scancode;
    SDL_PushEvent(&ev);
    coco.half_cycles += COCO_CYCLES_PER_FRAME * 2;
    coco_tick(&coco);
    coco_tick(&coco);
}

static void test_keys(void) {
    SUITE("Saved state keys");
    setup();
    if (coco.sdl_display) {
        coco.state_file = STATE_FILE;
        cpu.x = 0x1234;
        press(SDLK_F5, SDL_SCANCODE_F5);
        cpu.x = 0;
        press(SDLK_F8, SDL_SCANCODE_F8);
        TESTEX("F5 saves and F8 loads", cpu.x == 0x1234);
        TESTEX("The file name is kept", strcmp(coco.state_file, STATE_FILE) == 0);
    }
    teardown();
}
#endif

void test_state_main(void) {
    MODULE("Saved states");
#ifdef EMU09_SDL
    SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
#endif
    remove(STATE_FILE);
    test_continue();
    test_contents();
    test_bad_files();
    remove(STATE_FILE);
    test_disks();
    test_tape();
#ifdef EMU09_SDL
    test_keys();
#endif
    remove(STATE_FILE);
}
