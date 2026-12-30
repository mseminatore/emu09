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
    coco.unlimited_speed = true;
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
    coco.half_cycles += COCO_CYCLES_PER_FRAME * 2;
    coco_tick(&coco);
    return cpu.firq_line;
}

/* Machine time, in half cycles, to execute the instruction at this address */
static int time_of(uint16_t addr) {
    uint64_t before = coco.half_cycles;
    cpu.pc = addr;
    coco_step(&coco);
    return (int)(coco.half_cycles - before);
}

#ifdef EMU09_SDL
static bool controller_connected(void) {
    for (int i = 0; i < SDL_NumJoysticks(); i++)
        if (SDL_IsGameController(i))
            return true;
    return false;
}

static void send_key(SDL_Keycode sym, SDL_Scancode scancode, bool down) {
    SDL_Event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    ev.key.keysym.sym = sym;
    ev.key.keysym.scancode = scancode;
    SDL_PushEvent(&ev);
}

static void drop_file(const char *name) {
    /* Not SDL_PushEvent: sdl2-compat crashes on application-made drop events */
    sdl_display_add_drop(coco.sdl_display, SDL_strdup(name));
}

static void drop_disk(const char *name) {
    FILE *f = fopen(name, "wb");
    if (f) fclose(f);
    drop_file(name);
}

static void run_frame(void) {
    coco.half_cycles += COCO_CYCLES_PER_FRAME * 2;
    coco_tick(&coco); /* frame boundary */
    coco_tick(&coco); /* input and display */
}
#endif

static void run_lines(int lines) {
    coco.half_cycles += (uint64_t)lines * COCO_CYCLES_PER_LINE * 2;
    coco_tick(&coco);
}

/* Show memory at $0400 as text, from the start of a frame */
static void setup_video(void) {
    setup();
    memset(&bus.ram[0x0400], 0x8F, 0x2000); /* green blocks; %10001111 as graphics */
    bus_write8(&bus, 0xFF22, 0xF8);
    bus_write8(&bus, 0xFF23, 0x04);
    bus_write8(&bus, 0xFF22, 0x00);
    bus_write8(&bus, 0xFFC9, 0);            /* display offset $0400 */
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
    coco.joy_fire[0] = true;
    TESTEX("Right fire button pulls PA0 low", (bus_read8(&bus, 0xFF00) & 0x03) == 0x02);
    coco.joy_fire[0] = false;
    coco.joy_fire[1] = true;
    TESTEX("Left fire button pulls PA1 low", (bus_read8(&bus, 0xFF00) & 0x03) == 0x01);
    coco.joy_axis[0] = 10;
    coco.joy_axis[2] = 50;
    bus_write8(&bus, 0xFF03, 0x3C);       /* CB2 high selects the left joystick */
    TESTEX("Left joystick is read through the selector", read_axis() == 50);
    teardown();

    SUITE("Video sync");
    setup();
    bus_write8(&bus, 0xFF01, 0x04);
    bus_write8(&bus, 0xFF03, 0x04);
    coco.half_cycles = COCO_CYCLES_PER_LINE * 2 - 1;
    coco_tick(&coco);
    TESTEX("No horizontal sync before the line ends", (bus_read8(&bus, 0xFF01) & 0x80) == 0);
    coco.half_cycles++;
    coco_tick(&coco);
    TESTEX("Horizontal sync sets the CA1 flag", (bus_read8(&bus, 0xFF01) & 0x80) != 0);
    TESTEX("No IRQ unless enabled", !cpu.irq_line);
    bus_write8(&bus, 0xFF01, 0x05);
    TESTEX("IRQ when enabled", cpu.irq_line);
    bus_read8(&bus, 0xFF00);
    TESTEX("Reading $FF00 clears it", !cpu.irq_line);

    /* Count lines between two vertical syncs, as split-screen programs do */
    static const uint8_t count_lines[] = {
        0x1A, 0x50,             /*       ORCC #$50               */
        0xB6, 0xFF, 0x02,       /*       LDA  $FF02  clear vsync */
        0x7D, 0xFF, 0x03,       /* WAIT  TST  $FF03              */
        0x2A, 0xFB,             /*       BPL  WAIT               */
        0xB6, 0xFF, 0x02,       /*       LDA  $FF02              */
        0xB6, 0xFF, 0x00,       /*       LDA  $FF00  clear hsync */
        0x8E, 0x00, 0x00,       /*       LDX  #0                 */
        0x13,                   /* LINE  SYNC                    */
        0xB6, 0xFF, 0x00,       /*       LDA  $FF00              */
        0x30, 0x01,             /*       LEAX 1,X                */
        0x7D, 0xFF, 0x03,       /*       TST  $FF03              */
        0x2A, 0xF5,             /*       BPL  LINE               */
    };
    const uint16_t end = 0x1000 + sizeof(count_lines);
    for (size_t i = 0; i < sizeof(count_lines); i++)
        bus_write8(&bus, (uint16_t)(0x1000 + i), count_lines[i]);
    for (int speed = 0; speed < 2; speed++) {
        if (speed) bus_write8(&bus, 0xFFD9, 0); /* POKE 65497,0 */
        cpu.pc = 0x1000;
        for (int i = 0; i < 100000 && cpu.pc != end; i++)
            coco_step(&coco);
        bool counted = cpu.pc == end && cpu.x == COCO_LINES_PER_FRAME;
        if (speed) {
            TESTEX("Still 262 lines at double speed", counted);
        } else {
            TESTEX("262 lines from vsync to vsync", counted);
        }
    }
    teardown();

    SUITE("Line-by-line video");
    setup_video();
    run_lines(COCO_FIRST_VISIBLE_LINE + 96);
    TESTEX("Half a text screen is 8 rows", coco.sam.video_addr == 0x0400 + 8 * 32);
    bus_write8(&bus, 0xFF22, 0xF0);         /* RG6 for the lower half */
    bus_write8(&bus, 0xFFC3, 0);
    bus_write8(&bus, 0xFFC5, 0);
    bus_write8(&bus, 0xFFCB, 0);            /* page flip: from the next frame */
    run_lines(96);
    TESTEX("Then graphics continues with a new row on each line",
           coco.sam.video_addr == 0x0400 + 8 * 32 + 96 * 32);
#ifdef EMU09_SDL
    if (coco.sdl_display) {
        const uint32_t *pixels = sdl_display_get_pixels(coco.sdl_display);
        TESTEX("The last text line is text",
               pixels[95 * COCO_SCREEN_W + 1] == pixels[95 * COCO_SCREEN_W]);
        TESTEX("The first graphics line is graphics",
               pixels[96 * COCO_SCREEN_W + 1] != pixels[96 * COCO_SCREEN_W]);
    }
#endif
    run_lines(COCO_FIRST_VISIBLE_LINE + 1);
    TESTEX("The next frame starts at the new offset", coco.sam.video_addr == 0x0C00 + 32);
    teardown();

    setup_video();
    bus_write8(&bus, 0xFFC3, 0);            /* SG24: text with a row for each line */
    bus_write8(&bus, 0xFFC5, 0);
    bus.ram[0x0420] = 0x80;
    run_lines(COCO_LINES_PER_FRAME);
    TESTEX("SG24 uses 6K", coco.sam.video_addr == 0x0400 + 192 * 32);
#ifdef EMU09_SDL
    if (coco.sdl_display) {
        const uint32_t *pixels = sdl_display_get_pixels(coco.sdl_display);
        TESTEX("SG24 blocks can differ on every line",
               pixels[0] != pixels[COCO_SCREEN_W] && pixels[0] == pixels[2 * COCO_SCREEN_W]);
    }
#endif
    teardown();

#ifdef EMU09_SDL
    setup_video();
    if (coco.sdl_display) {
        const uint32_t *pixels = sdl_display_get_pixels(coco.sdl_display);
        bus_write8(&bus, 0xFF22, 0x10);     /* SG6 */
        bus.ram[0x0400] = 0x80 | 0x26;      /* top left, middle right, bottom left: blue */
        bus.ram[0x0401] = 0xC0 | 0x3F;      /* all: red */
        run_lines(COCO_LINES_PER_FRAME);
        uint32_t blue = pixels[0], red = pixels[8], black = pixels[4];
        bool ok = blue != black && red != black && red != blue;
        static const char shape[] = "#..##.";
        for (int y = 0; y < 12; y++)
            for (int x = 0; x < 8; x++)
                if (pixels[y * COCO_SCREEN_W + x] != (shape[y / 4 * 2 + x / 4] == '#' ? blue : black))
                    ok = false;
        TESTEX("SG6 blocks have 2 by 3 parts", ok);
        bus_write8(&bus, 0xFF22, 0x18);
        run_lines(COCO_LINES_PER_FRAME);
        TESTEX("The other color set changes them", pixels[0] != blue && pixels[8] != red);
    }
    teardown();

    SUITE("Lowercase letters");
    setup_video();
    if (coco.sdl_display) {
        static uint32_t before[12 * 256];
        const uint32_t *pixels = sdl_display_get_pixels(coco.sdl_display);
        bus.ram[0x0400] = 0x41;             /* A */
        bus.ram[0x0401] = 0x01;             /* a */
        bus.ram[0x0402] = 0x31;             /* reversed 1 */
        bus.ram[0x0403] = 0x60;             /* space */
        run_frame();
        memcpy(before, pixels, sizeof(before));
        uint32_t paper = pixels[24];
        TESTEX("Shown as reversed capitals", pixels[8] != paper);
        coco_reset(&coco);
        bus_write8(&bus, 0xFFC9, 0);
        send_key(SDLK_F6, SDL_SCANCODE_F6, true);
        run_frame();
        run_frame();
        TESTEX("F6 gives them the paper color of capitals", pixels[8] == paper &&
               pixels[3 * 256 + 10] != paper);
        bool same = true;
        for (int y = 0; y < 12; y++)
            for (int x = 0; x < 32; x++)
                if (x / 8 != 1 && pixels[y * 256 + x] != before[y * 256 + x]) same = false;
        TESTEX("Other characters stay the same", same);
        send_key(SDLK_F6, SDL_SCANCODE_F6, true);
        run_frame();
        run_frame();
        TESTEX("F6 again goes back", memcmp(before, pixels, sizeof(before)) == 0);
    }
    teardown();

    SUITE("TV colors in PMODE 4");
    setup_video();
    if (coco.sdl_display) {
        const uint32_t *pixels = sdl_display_get_pixels(coco.sdl_display);
        const uint32_t black = 0xFF000000, white = 0xFFFFFFFF;
        bus_write8(&bus, 0xFF22, 0xF8);
        memset(&bus.ram[0x0400], 0, 32);
        bus.ram[0x0400] = 0x55;             /* odd columns, on into the next byte */
        bus.ram[0x0401] = 0x55;
        bus.ram[0x0403] = 0xAA;             /* even columns */
        bus.ram[0x0405] = 0x3C;             /* four together */
        bus.ram[0x041F] = 0x01;             /* the last column */
        run_frame();
        uint32_t odd = pixels[1], even = pixels[24];
        bool solid = true;
        for (int x = 1; x < 16; x++) if (pixels[x] != odd) solid = false;
        for (int x = 24; x < 31; x++) if (pixels[x] != even) solid = false;
        TESTEX("Stripes become solid colors", solid && pixels[0] == black && pixels[16] == black);
        TESTEX("Odd and even columns have different colors",
               odd != even && odd != white && even != white && odd != black && even != black);
        TESTEX("Wider shapes stay white", pixels[41] == black && pixels[42] == white &&
                                          pixels[45] == white && pixels[46] == black);
        TESTEX("The last column is colored", pixels[255] == odd && pixels[254] == black);
        send_key(SDLK_F3, SDL_SCANCODE_F3, true);
        run_frame();
        run_frame();
        TESTEX("F3 swaps the colors", pixels[1] == even && pixels[24] == odd);
        send_key(SDLK_F3, SDL_SCANCODE_F3, true);
        run_frame();
        run_frame();
        TESTEX("F3 again is black and white", pixels[0] == black && pixels[1] == white &&
                                              pixels[2] == black && pixels[24] == white);
        send_key(SDLK_F3, SDL_SCANCODE_F3, true);
        run_frame();
        run_frame();
        TESTEX("and then back to the start", pixels[1] == odd && pixels[24] == even);
        bus_write8(&bus, 0xFF22, 0xF0);
        run_frame();
        TESTEX("Green and black is not affected", pixels[1] == pixels[3] && pixels[2] == black &&
                                                  pixels[1] == pixels[24]);
    }
    teardown();
#endif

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
    TESTEX("Oversized cartridge is rejected", !insert_cart(COCO_CART_MAX_SIZE + 1, 0, 0));
    teardown();

    setup();
    insert_cart(8192, 'D', 'K');
    TESTEX("Disk BASIC does not raise FIRQ", !cart_raises_firq());
    teardown();

    SUITE("Cartridge over 16K");
    setup();
    {
        FILE *f = fopen("test_cart.ccc", "wb");
        for (int i = 0; f && i < 0xC000; i++)
            fputc(0xA0 + i / 0x4000, f); /* three banks */
        if (f) fclose(f);
        TESTEX("48K cartridge loads", coco_load_cartridge(&coco, "test_cart.ccc"));
        remove("test_cart.ccc");
    }
    TESTEX("It starts with the first 16K", bus_read8(&bus, 0xC000) == 0xA0 && cart_raises_firq());
    bus_write8(&bus, 0xFF40, 2);
    TESTEX("$FF40 selects another", bus_read8(&bus, 0xC000) == 0xA2 &&
           bus_read8(&bus, 0xFEFF) == 0xA2);
    bus_write8(&bus, 0xFF40, 4);
    TESTEX("Numbers wrap around", bus_read8(&bus, 0xC000) == 0xA1);
    TESTEX("and don't reach the disk controller", coco.fdc.dskreg == 0);
    coco_reset(&coco);
    TESTEX("Reset goes back to the first", bus_read8(&bus, 0xC000) == 0xA0);
    insert_cart(0x4000, 'D', 'K');
    bus_write8(&bus, 0xFF40, 2);
    TESTEX("A 16K cartridge has no banks", bus_read8(&bus, 0xC002) == 0xEE &&
           coco.fdc.dskreg == 2 && bus_read8(&bus, 0xFF40) == 2);
    teardown();

    SUITE("Serial port status");
    setup();
    bus_write8(&bus, 0xFF22, 0xF8);         /* directions, as BASIC sets them */
    bus_write8(&bus, 0xFF23, 0x04);
    bus_write8(&bus, 0xFF22, 0xFF);
    TESTEX("The printer is never busy", (bus_read8(&bus, 0xFF22) & 1) == 0);
    TESTEX("Outputs read back", (bus_read8(&bus, 0xFF22) & 0xF8) == 0xF8);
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

    SUITE("Disk controller halting the CPU");
    setup();
    bus_write8(&bus, 0xFF40, 0xA9);       /* halt and NMI enabled, drive 0 (empty) */
    bus_write8(&bus, 0xFF48, 0x80);       /* read sector: fails at once */
    TESTEX("The CPU runs after a command ends", !cpu.halted);
    bus_write8(&bus, 0xFF48, 0xD0);       /* force interrupt, as OS-9 starts with */
    TESTEX("and is not halted by the next one", !cpu.halted);
    teardown();

    SUITE("Double speed");
    setup();
    coco.sys_rom[0x2000] = 0x12;          /* $A000: NOP */
    coco.sys_rom[0x2001] = 0x96;          /* $A001: LDA <$00 */
    coco.sys_rom[0x2002] = 0x00;
    TESTEX("Normal speed: NOP takes 2 cycles", time_of(0xA000) == 4);
    bus_write8(&bus, 0xFFD7, 0);          /* POKE 65495,0 */
    TESTEX("$FFD7: ROM code takes half the time", time_of(0xA000) == 2);
    TESTEX("$FFD7: a RAM access is not sped up", time_of(0xA001) == 4 + 1);
    bus_write8(&bus, 0xFFD9, 0);          /* POKE 65497,0 */
    TESTEX("$FFD9: RAM is sped up too", time_of(0xA001) == 4);
    bus_write8(&bus, 0xFFD8, 0);
    bus_write8(&bus, 0xFFD6, 0);          /* POKE 65494,0 */
    TESTEX("$FFD6 returns to normal speed", time_of(0xA000) == 4);
    teardown();

#ifdef EMU09_SDL
    SUITE("Files dropped on the window");
    setup();
    if (coco.sdl_display) {
        drop_disk("test_drop0.dsk");
        drop_disk("test_drop1.DSK");
        coco.fdc.status = FDC_STAT_BUSY;
        run_frame();
        TESTEX("Waits while the disk is busy", coco.fdc.drives[0].file == NULL);
        coco.fdc.status = 0;
        run_frame();
        TESTEX("Two disks go in drives 0 and 1",
               strcmp(coco.fdc.drives[0].name, "test_drop0.dsk") == 0 &&
               strcmp(coco.fdc.drives[1].name, "test_drop1.DSK") == 0);
        drop_file("test_drop.txt");
        run_frame();
        TESTEX("Other files are ignored",
               strcmp(coco.fdc.drives[0].name, "test_drop0.dsk") == 0);
        fdc_unmount_disk(&coco.fdc, 0);
        fdc_unmount_disk(&coco.fdc, 1);
        remove("test_drop0.dsk");
        remove("test_drop1.DSK");
    }
    teardown();

    SUITE("Left joystick keys");
    setup();
    if (coco.sdl_display) {
        run_frame();
        if (controller_connected()) {    /* a real one: put the keys on the left */
            send_key(SDLK_F2, SDL_SCANCODE_F2, true);
            run_frame();
        }
        TESTEX("Centered at rest", coco.joy_axis[2] == 31 && coco.joy_axis[3] == 31 &&
                                   !coco.joy_fire[1]);
        send_key(SDLK_KP_7, SDL_SCANCODE_KP_7, true);
        send_key(SDLK_KP_0, SDL_SCANCODE_KP_0, true);
        run_frame();
        TESTEX("Keypad 7 is up and left, 0 is fire",
               coco.joy_axis[2] == 0 && coco.joy_axis[3] == 0 && coco.joy_fire[1]);
        send_key(SDLK_KP_7, SDL_SCANCODE_KP_7, false);
        send_key(SDLK_KP_0, SDL_SCANCODE_KP_0, false);
        run_frame();
        TESTEX("Returns to the center", coco.joy_axis[2] == 31 && coco.joy_axis[3] == 31 &&
                                        !coco.joy_fire[1]);

        send_key(SDLK_RIGHT, SDL_SCANCODE_RIGHT, true);
        run_frame();
        TESTEX("Arrow keys normally type", coco.joy_axis[2] == 31 && coco.keyboard.key_count == 1);
        send_key(SDLK_RIGHT, SDL_SCANCODE_RIGHT, false);
        send_key(SDLK_F1, SDL_SCANCODE_F1, true);
        for (int i = 0; i < 10; i++) run_frame();
        send_key(SDLK_RIGHT, SDL_SCANCODE_RIGHT, true);
        send_key(SDLK_LALT, SDL_SCANCODE_LALT, true);
        run_frame();
        TESTEX("After F1 they move the joystick",
               coco.joy_axis[2] == 63 && coco.joy_fire[1] && coco.keyboard.key_count == 0);

        SDL_Event ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SDL_MOUSEMOTION;            /* to the top left corner */
        SDL_PushEvent(&ev);
        run_frame();
        TESTEX("The mouse is the right joystick",
               coco.joy_axis[0] == 0 && coco.joy_axis[1] == 0 && !coco.joy_fire[0]);
        send_key(SDLK_F2, SDL_SCANCODE_F2, true);
        run_frame();
        TESTEX("F2 makes the keys the right joystick",
               coco.joy_axis[0] == 63 && coco.joy_axis[1] == 31 && coco.joy_fire[0]);
        TESTEX("and the mouse the left one",
               coco.joy_axis[2] == 0 && coco.joy_axis[3] == 0 && !coco.joy_fire[1]);
        send_key(SDLK_F2, SDL_SCANCODE_F2, true);
        run_frame();
        TESTEX("F2 again swaps them back", coco.joy_axis[0] == 0 && coco.joy_axis[2] == 63);
    }
    teardown();

#if SDL_VERSION_ATLEAST(2, 0, 14)
    SUITE("Game controller");
    setup();
    if (coco.sdl_display && !controller_connected()) { /* a real one would be used instead */
        send_key(SDLK_F2, SDL_SCANCODE_F2, true);  /* undone by connecting */
        run_frame();
        int index = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER,
                                              SDL_CONTROLLER_AXIS_MAX,
                                              SDL_CONTROLLER_BUTTON_MAX, 0);
        SDL_Joystick *stick = index < 0 ? NULL : SDL_JoystickOpen(index);
        if (stick) {
            SDL_Event ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = SDL_MOUSEMOTION;        /* to the top left corner */
            SDL_PushEvent(&ev);
            SDL_JoystickSetVirtualAxis(stick, SDL_CONTROLLER_AXIS_LEFTX, 32767);
            SDL_JoystickSetVirtualButton(stick, SDL_CONTROLLER_BUTTON_A, 1);
            for (int i = 0; i < 3; i++) run_frame();
            TESTEX("A controller is the right joystick",
                   coco.joy_axis[0] == 63 && coco.joy_axis[1] == 31 && coco.joy_fire[0]);
            TESTEX("and the mouse the left one",
                   coco.joy_axis[2] == 0 && coco.joy_axis[3] == 0 && !coco.joy_fire[1]);
            send_key(SDLK_F2, SDL_SCANCODE_F2, true);
            run_frame();
            TESTEX("F2 swaps them", coco.joy_axis[0] == 0 && coco.joy_axis[2] == 63);
            send_key(SDLK_F2, SDL_SCANCODE_F2, true);
            SDL_JoystickClose(stick);
            SDL_JoystickDetachVirtual(index);
            for (int i = 0; i < 3; i++) run_frame();
            TESTEX("Without it the mouse is the right one again",
                   coco.joy_axis[0] == 0 && coco.joy_axis[2] == 31 && !coco.joy_fire[1]);
        }
    }
    teardown();
#endif

    SUITE("Window size");
    setup();
    SDL_Window *window = SDL_GetWindowFromID(1);
    for (Uint32 id = 1; !window && id < 1000; id++)
        window = SDL_GetWindowFromID(id);
    if (coco.sdl_display && window && !controller_connected()) {
        SDL_Event ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SDL_MOUSEMOTION;
        SDL_SetWindowSize(window, 1000, 480);   /* picture is 640 wide, from x=180 */
        ev.motion.x = 180 + 639;
        ev.motion.y = 479;
        SDL_PushEvent(&ev);
        run_frame();
        TESTEX("The mouse covers the picture, not the window",
               coco.joy_axis[0] == 63 && coco.joy_axis[1] == 63);
        ev.motion.x = 180;
        ev.motion.y = 0;
        SDL_PushEvent(&ev);
        run_frame();
        TESTEX("from its left edge", coco.joy_axis[0] == 0 && coco.joy_axis[1] == 0);
        ev.motion.x = 180 + 320;
        ev.motion.y = 240;
        SDL_PushEvent(&ev);
        run_frame();
        TESTEX("and the middle is the middle",
               coco.joy_axis[0] == 31 && coco.joy_axis[1] == 31);
    }
    teardown();

    SUITE("Reset key");
    setup();
    if (coco.sdl_display) {
        coco.sys_rom[0x3FFE] = 0xA0;
        coco.sys_rom[0x3FFF] = 0x27;
        bus_write8(&bus, 0x1234, 0x56);
        bus_write8(&bus, 0xFFDF, 0);            /* all-RAM on */
        bus_write8(&bus, 0x9000, 0x78);
        cpu.pc = 0x4000;
        cpu.halted = true;
        send_key(SDLK_F10, SDL_SCANCODE_F10, true);
        run_frame();
        TESTEX("F10 restarts the CPU", cpu.pc == 0xA027 && !cpu.halted);
        TESTEX("puts the ROM back", !sam_get_all_ram(&coco.sam));
        TESTEX("and keeps memory", bus.ram[0x1234] == 0x56 && bus.ram[0x9000] == 0x78);
        SDL_Event ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SDL_KEYDOWN;
        ev.key.keysym.sym = SDLK_F10;
        ev.key.keysym.scancode = SDL_SCANCODE_F10;
        ev.key.keysym.mod = KMOD_LSHIFT;
        cpu.pc = 0x4000;
        SDL_PushEvent(&ev);
        run_frame();
        TESTEX("Shift+F10 also clears memory", cpu.pc == 0xA027 && bus.ram[0x1234] == 0 &&
                                               bus.ram[0x9000] == 0);
    }
    teardown();

    SUITE("Pasting from the clipboard");
    setup();
    if (coco.sdl_display && SDL_SetClipboardText("ab") == 0) {
        SDL_Event ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SDL_KEYDOWN;
        ev.key.keysym.sym = SDLK_v;
        ev.key.keysym.scancode = SDL_SCANCODE_V;
        ev.key.keysym.mod = KMOD_LCTRL;
        SDL_PushEvent(&ev);
        run_frame();
        TESTEX("Ctrl+V pastes instead of typing V",
               keyboard_is_pasting(&coco.keyboard) && coco.keyboard.key_count == 0);
        for (int i = 0; i < 200; i++) run_frame(); /* nothing reads it: normal speed again */
        send_key(SDLK_ESCAPE, SDL_SCANCODE_ESCAPE, true);
        run_frame();
        TESTEX("Escape ends it", !keyboard_is_pasting(&coco.keyboard));
    }
    teardown();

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
