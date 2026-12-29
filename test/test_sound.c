#include <stdlib.h>
#include <string.h>
#include "test.h"
#include "coco.h"
#ifdef EMU09_SDL
#include <SDL.h>
#endif

#ifdef EMU09_SDL
static bus_t bus;
static cpu_t cpu;
static coco_t coco;
static int16_t samples[SOUND_BUFFER_SIZE];

/* Let time pass and return the samples made */
static int play(uint64_t cycles) {
    coco.half_cycles += cycles * 2;
    sound_flush(coco.sound, coco.half_cycles / 2);
    return sound_read(coco.sound, samples, SOUND_BUFFER_SIZE);
}

/* Level after storing this value in a register */
static int level_after(uint16_t addr, uint8_t value) {
    bus_write8(&bus, addr, value);
    play(100);
    return play(100) > 0 ? samples[0] : 0;
}
#endif

void test_sound_main(void) {
    MODULE("Sound");

#ifdef EMU09_SDL
    SUITE("Sample generation");
    sound_t *snd = sound_create();
    uint64_t now = 1000;
    int total = 0, rises = 0;
    int16_t last = -1;
    sound_flush(snd, now);
    for (int i = 0; i < 200; i++) {         /* 0.1 seconds of 1000 Hz */
        sound_set_level(snd, (i & 1) ? 0 : 63, now);
        now += (i & 1) ? 447 : 448;
        sound_flush(snd, now);
        int n = sound_read(snd, samples, SOUND_BUFFER_SIZE);
        for (int j = 0; j < n; j++) {
            if (samples[j] > 0 && last <= 0) rises++;
            last = samples[j];
        }
        total += n;
    }
    TESTEX("Makes 44100 samples per second", total >= 4400 && total <= 4420);
    TESTEX("Keeps the pitch", rises == 100);
    sound_flush(snd, now + 895000 * 10);    /* as after a stop in the monitor */
    TESTEX("A long pause does not fill the buffer",
           sound_read(snd, samples, SOUND_BUFFER_SIZE) <= 1024);
    TESTEX("An empty buffer gives nothing", sound_read(snd, samples, 10) == 0);
    sound_shutdown(snd);

    SUITE("CoCo sound sources");
    memset(&coco, 0, sizeof(coco));
    SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
    bus_init(&bus);
    coco_init(&coco, &cpu, &bus);
    cpu_init(&cpu, &bus);
    sound_shutdown(coco.sound);             /* nothing else may take the samples */
    coco.sound = sound_create();
    bus_write8(&bus, 0xFF20, 0xFC);         /* DAC outputs */
    bus_write8(&bus, 0xFF21, 0x34);
    bus_write8(&bus, 0xFF22, 0xFA);         /* video mode and single-bit sound outputs */
    bus_write8(&bus, 0xFF23, 0x34);         /* sound off */
    bus_write8(&bus, 0xFF01, 0x34);
    bus_write8(&bus, 0xFF03, 0x34);         /* selector on the DAC */
    play(100);
    int quiet = level_after(0xFF20, 0x00);
    TESTEX("DAC is silent while sound is off", level_after(0xFF20, 0xFC) == quiet);
    TESTEX("Turning sound on lets it through", level_after(0xFF23, 0x3C) > quiet);
    int loud = level_after(0xFF20, 0xFC);
    TESTEX("DAC changes the level", level_after(0xFF20, 0x80) < loud);
    int middle = level_after(0xFF20, 0x80);
    bus_write8(&bus, 0xFF01, 0x3C);         /* selector on something else */
    TESTEX("Joystick reading is silent", level_after(0xFF20, 0x00) == middle);
    TESTEX("Single-bit sound", level_after(0xFF22, 0x02) > middle);
    TESTEX("and off again", level_after(0xFF22, 0x00) == middle);
    sound_shutdown(coco.sound);
    sdl_display_shutdown(coco.sdl_display);
#endif
}
