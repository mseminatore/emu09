#include <stddef.h>
#include "sound.h"

#ifdef EMU09_SDL
#include <SDL.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

struct sound {
    SDL_AudioDeviceID dev;
    int16_t  buffer[SOUND_BUFFER_SIZE];
    volatile int write_pos;
    volatile int read_pos;
    volatile int count;        /* samples in buffer */
    uint64_t last_cycle;       /* CPU cycle of last flush */
    uint64_t cycle_accum;      /* fractional cycle accumulator */
    int16_t  current_sample;   /* current DAC output level */
    int16_t  last_played;      /* last sample sent to speaker (for hold on underrun) */
};

/* CPU cycles per audio sample: 895000 / 44100 ≈ 20.29 */
#define CYCLES_PER_SAMPLE_X256  ((895000 * 256) / SOUND_SAMPLE_RATE)

int sound_read(sound_t *snd, int16_t *out, int samples) {
    int n = 0;
    for (; n < samples && snd->count > 0; n++) {
        out[n] = snd->buffer[snd->read_pos];
        snd->read_pos = (snd->read_pos + 1) % SOUND_BUFFER_SIZE;
        snd->count--;
    }
    return n;
}

/* SDL audio callback */
static void audio_callback(void *userdata, Uint8 *stream, int len) {
    sound_t *snd = (sound_t *)userdata;
    int16_t *out = (int16_t *)stream;
    int samples = len / (int)sizeof(int16_t);

    int n = sound_read(snd, out, samples);
    if (n > 0)
        snd->last_played = out[n - 1];
    /* Hold last sample to avoid pop from abrupt transition to 0.
     * This happens when the main loop stalls (e.g. title bar click
     * on Windows enters a modal loop, blocking sample generation). */
    for (; n < samples; n++)
        out[n] = snd->last_played;
}

sound_t *sound_create(void) {
    return (sound_t *)calloc(1, sizeof(sound_t));
}

sound_t *sound_init(void) {
    if (!(SDL_WasInit(SDL_INIT_AUDIO))) {
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) < 0) {
            fprintf(stderr, "SDL audio init failed: %s\n", SDL_GetError());
            return NULL;
        }
    }

    sound_t *snd = sound_create();
    if (!snd) return NULL;

    SDL_AudioSpec want, have;
    memset(&want, 0, sizeof(want));
    want.freq = SOUND_SAMPLE_RATE;
    want.format = AUDIO_S16SYS;
    want.channels = 1;
    want.samples = 1024;  /* larger buffer reduces crackling during UI stalls */
    want.callback = audio_callback;
    want.userdata = snd;

    snd->dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (snd->dev == 0) {
        fprintf(stderr, "SDL audio open failed: %s\n", SDL_GetError());
        free(snd);
        return NULL;
    }

    SDL_PauseAudioDevice(snd->dev, 0); /* start playback */
    return snd;
}

void sound_set_level(sound_t *snd, uint8_t level, uint64_t cpu_cycles) {
    if (!snd) return;
    /* Flush pending samples at the OLD level up to this cycle, so the
     * transition is captured at the right moment in the audio stream. */
    sound_flush(snd, cpu_cycles);
    snd->current_sample = (int16_t)(((int)level - 32) * 512);
}

void sound_flush(sound_t *snd, uint64_t cpu_cycles) {
    if (!snd) return;

    /* First call — initialize timing */
    if (snd->last_cycle == 0) {
        snd->last_cycle = cpu_cycles;
        return;
    }

    /* Accumulate elapsed CPU cycles (fixed-point 24.8) */
    uint64_t elapsed = cpu_cycles - snd->last_cycle;
    snd->last_cycle = cpu_cycles;
    snd->cycle_accum += elapsed * 256;

    /* Cap to avoid runaway loops */
    uint64_t max_accum = (uint64_t)CYCLES_PER_SAMPLE_X256 * 1024;
    if (snd->cycle_accum > max_accum)
        snd->cycle_accum = max_accum;

    if (snd->cycle_accum < CYCLES_PER_SAMPLE_X256)
        return;

    /* If buffer is nearly full, skip — don't block the emulation loop */
    if (snd->count >= SOUND_BUFFER_SIZE - 128)
        return;

    SDL_LockAudioDevice(snd->dev);
    while (snd->cycle_accum >= CYCLES_PER_SAMPLE_X256) {
        snd->cycle_accum -= CYCLES_PER_SAMPLE_X256;
        if (snd->count < SOUND_BUFFER_SIZE) {
            snd->buffer[snd->write_pos] = snd->current_sample;
            snd->write_pos = (snd->write_pos + 1) % SOUND_BUFFER_SIZE;
            snd->count++;
        }
    }
    SDL_UnlockAudioDevice(snd->dev);
}

void sound_skip(sound_t *snd, uint64_t cpu_cycles) {
    if (snd)
        snd->last_cycle = cpu_cycles;
}

void sound_shutdown(sound_t *snd) {
    if (!snd) return;
    if (snd->dev)
        SDL_CloseAudioDevice(snd->dev);
    free(snd);
}

#else /* !EMU09_SDL */

/* Stubs when SDL is not available */
struct sound { int dummy; };
sound_t *sound_create(void) { return NULL; }
sound_t *sound_init(void) { return NULL; }
int sound_read(sound_t *snd, int16_t *out, int samples) {
    (void)snd; (void)out; (void)samples;
    return 0;
}
void sound_set_level(sound_t *snd, uint8_t level, uint64_t cpu_cycles) {
    (void)snd; (void)level; (void)cpu_cycles;
}
void sound_flush(sound_t *snd, uint64_t cpu_cycles) {
    (void)snd; (void)cpu_cycles;
}
void sound_skip(sound_t *snd, uint64_t cpu_cycles) {
    (void)snd; (void)cpu_cycles;
}
void sound_shutdown(sound_t *snd) { (void)snd; }

#endif /* EMU09_SDL */
