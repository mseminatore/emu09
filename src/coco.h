#ifndef COCO_H
#define COCO_H

#include "cpu.h"
#include "bus.h"
#include "throttle.h"
#include "devices/pia.h"
#include "devices/sam.h"
#include "devices/vdg.h"
#include "devices/keyboard.h"
#include "devices/fdc.h"
#include "devices/cassette.h"
#include "devices/printer.h"
#include "devices/sound.h"

#ifdef EMU09_SDL
#include "devices/sdl_display.h"
#endif

/* CoCo timing: 6809E at 0.895 MHz. The video signal has 262 lines of 57 CPU
 * cycles, which makes 59.9 frames per second. */
#define COCO_CPU_FREQ          895000
#define COCO_CYCLES_PER_LINE   57
#define COCO_LINES_PER_FRAME   262
/* The 192 visible lines end at vertical sync */
#define COCO_FIRST_VISIBLE_LINE  (COCO_LINES_PER_FRAME - 192)
/* CPU cycles from horizontal sync to the left edge of the picture (approximate) */
#define COCO_CYCLES_TO_PICTURE 16
#define COCO_CYCLES_PER_FRAME  (COCO_CYCLES_PER_LINE * COCO_LINES_PER_FRAME)
#define COCO_FRAME_US          ((unsigned)(COCO_CYCLES_PER_FRAME * 1000000ull / COCO_CPU_FREQ))

#define COCO_CART_BANK_SIZE    0x4000
#define COCO_CART_MAX_SIZE     0x80000 /* 512K */

typedef struct {
    pia_t      pia0;       /* $FF00-$FF03: keyboard, joystick */
    pia_t      pia1;       /* $FF20-$FF23: sound, VDG mode */
    sam_t      sam;        /* $FFC0-$FFDF: address mux */
    vdg_t      vdg;        /* video display generator (ANSI fallback) */
    keyboard_t keyboard;   /* keyboard matrix */

    cpu_t     *cpu;
    bus_t     *bus;

    /* Machine time in half cycles: an instruction cycle takes two at normal
     * speed and one at double speed. Video, sound and interrupts run on this,
     * so they keep their rate when the CPU speeds up. */
    uint64_t   half_cycles;
    uint64_t   last_line;          /* half_cycles at last horizontal sync */
    int        line;               /* lines since last vertical sync */
    bool       line_drawn;         /* picture part of this line has started */
    bool       frame_done;         /* vertical sync happened since last coco_tick */
    throttle_t throttle;           /* paces frames in real time */
    uint64_t   last_present_us;    /* real time the window was last updated */
    const char *state_file;        /* saved state for F5 and F8 */
    bool       unlimited_speed;    /* run as fast as the host allows (for tests) */
    bool       vdg_enabled;        /* whether to render VDG output */
    uint8_t    vdg_latched_mode;   /* VDG mode latched from PIA1 PB writes */

    /* Joystick: 4 axes (0-63), selected by PIA0 CA2/CB2 mux */
    uint8_t    joy_axis[4];        /* [0]=RX, [1]=RY, [2]=LX, [3]=LY */
    uint8_t    joy_mux;            /* current axis select (0-3) */
    bool       joy_fire[2];        /* fire button held: [0]=right, [1]=left */

    /* System ROM at $8000-$BFFF, separate from the RAM beneath it so that
     * programs can use all 64K (SAM all-RAM mode) */
    uint8_t    sys_rom[0x4000];

    /* Cartridge ROM */
    uint8_t   *cart_rom;           /* cartridge ROM data (NULL if none) */
    size_t     cart_rom_size;      /* cartridge ROM size in bytes */
    uint8_t    cart_bank;          /* 16K bank at $C000, for larger cartridges */
    bool       cart_present;       /* cartridge inserted */
    bool       cart_autostart;     /* cartridge drives the CART interrupt line */

    /* Floppy disk controller */
    fdc_t      fdc;                /* WD1793 FDC + DSKREG */

    /* Cassette (.CAS file, through ROM traps or the tape signal) */
    cassette_t cassette;

    printer_t  printer;            /* serial port output to a file */

    sound_t   *sound;              /* audio output; NULL without SDL */
    uint8_t    sound_dac;          /* DAC level on the sound line (0-63) */

#ifdef EMU09_SDL
    sdl_display_t *sdl_display;    /* SDL2 display window */
    bool       sdl_quit;           /* SDL window close requested */
#endif
} coco_t;

void coco_init(coco_t *coco, cpu_t *cpu, bus_t *bus);
void coco_reset(coco_t *coco);       /* devices only; follow with cpu_reset */
void coco_power_cycle(coco_t *coco); /* clear RAM and restart, CPU included */
int  coco_step(coco_t *coco);  /* execute one instruction and advance machine time;
                                * returns CPU cycles (0 for a cassette ROM trap) */
void coco_tick(coco_t *coco);  /* call periodically for input, display and real-time pacing */

/* Show real lowercase letters, as some later CoCo 2s and add-on boards did */
void coco_set_lowercase(coco_t *coco, bool on);

/* Call after replacing the machine's state, to bring sound and display in line */
void coco_state_changed(coco_t *coco);

/* Load a ROM file: into the system ROM at $8000-$BFFF, or write-protected below that */
bool coco_load_rom_file(coco_t *coco, const char *filename, uint16_t addr);

/* Load cartridge ROM at $C000 */
bool coco_load_cartridge(coco_t *coco, const char *filename);

/* Mount a .DSK disk image in drive 0-3 */
bool coco_mount_disk(coco_t *coco, int drive, const char *filename);

/* Mount a .CAS cassette image */
bool coco_mount_cassette(coco_t *coco, const char *filename);

/* Check for cassette ROM traps — returns true if a trap was handled */
bool coco_cassette_trap(coco_t *coco);

#endif /* COCO_H */
