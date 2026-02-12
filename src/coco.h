#ifndef COCO_H
#define COCO_H

#include "cpu.h"
#include "bus.h"
#include "devices/pia.h"
#include "devices/sam.h"
#include "devices/vdg.h"
#include "devices/keyboard.h"

#ifdef EMU09_SDL
#include "devices/sdl_display.h"
#endif

/* CoCo timing: 6809E at 0.895 MHz, 60 Hz frame rate */
#define COCO_CPU_FREQ     895000
#define COCO_FRAME_RATE   60
#define COCO_CYCLES_PER_FRAME  (COCO_CPU_FREQ / COCO_FRAME_RATE)

typedef struct {
    pia_t      pia0;       /* $FF00-$FF03: keyboard, joystick */
    pia_t      pia1;       /* $FF20-$FF23: sound, VDG mode */
    sam_t      sam;        /* $FFC0-$FFDF: address mux */
    vdg_t      vdg;        /* video display generator (ANSI fallback) */
    keyboard_t keyboard;   /* keyboard matrix */

    cpu_t     *cpu;
    bus_t     *bus;

    uint64_t   last_frame_cycles;  /* cycle count at last frame */
    bool       vdg_enabled;        /* whether to render VDG output */
    bool       refresh_pending;    /* display refresh deferred until after FIRQ */
    uint8_t    vdg_stable_mode;    /* latched VDG mode (filters transient PB writes) */
    uint8_t    vdg_candidate;      /* candidate mode from last frame */
    uint8_t    vdg_confirm_count;  /* how many frames candidate has been stable */

#ifdef EMU09_SDL
    sdl_display_t *sdl_display;    /* SDL2 display window */
    bool       sdl_quit;           /* SDL window close requested */
#endif
} coco_t;

void coco_init(coco_t *coco, cpu_t *cpu, bus_t *bus);
void coco_reset(coco_t *coco);
void coco_tick(coco_t *coco);  /* call periodically to handle frame timing */

/* Load ROM file into bus with write-protection */
bool coco_load_rom_file(coco_t *coco, const char *filename, uint16_t addr);

#endif /* COCO_H */
