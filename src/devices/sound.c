#include "sound.h"

#ifdef EMU09_SDL
#include <SDL.h>
#include <string.h>
#include <stdio.h>

struct sound {
    SDL_AudioDeviceID dev;
    int16_t  buffer[SOUND_BUFFER_SIZE];
    volatile int write_pos;
    volatile int read_pos;
    volatile int count;        /* samples in buffer */
    uint64_t last_cycle;       /* CPU cycle of last flush */
    uint64_t cycle_accum;      /* fractional cycle accumulator */
    int16_t  current_sample;   /* current DAC output level */
    uint8_t  prev_dac;         /* previous DAC write */
    uint8_t  prev_prev_dac;    /* DAC write before previous */
};

/* CPU cycles per audio sample: 895000 / 44100 ≈ 20.29 */
#define CYCLES_PER_SAMPLE_X256  ((895000 * 256) / SOUND_SAMPLE_RATE)

/* SDL audio callback — pull samples from ring buffer */
static void audio_callback(void *userdata, Uint8 *stream, int len) {
    sound_t *snd = (sound_t *)userdata;
    int16_t *out = (int16_t *)stream;
    int samples = len / (int)sizeof(int16_t);

    for (int i = 0; i < samples; i++) {
        if (snd->count > 0) {
            out[i] = snd->buffer[snd->read_pos];
            snd->read_pos = (snd->read_pos + 1) % SOUND_BUFFER_SIZE;
            snd->count--;
        } else {
            out[i] = 0; /* silence when buffer empty */
        }
    }
}

sound_t *sound_init(void) {
    if (!(SDL_WasInit(SDL_INIT_AUDIO))) {
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) < 0) {
            fprintf(stderr, "SDL audio init failed: %s\n", SDL_GetError());
            return NULL;
        }
    }

    sound_t *snd = (sound_t *)calloc(1, sizeof(sound_t));
    if (!snd) return NULL;

    SDL_AudioSpec want, have;
    memset(&want, 0, sizeof(want));
    want.freq = SOUND_SAMPLE_RATE;
    want.format = AUDIO_S16SYS;
    want.channels = 1;
    want.samples = 512;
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

void sound_update_dac(sound_t *snd, uint8_t dac6, uint64_t cpu_cycles) {
    if (!snd) return;
    /* Flush pending samples at the OLD level up to this cycle, so the
     * transition is captured at the right moment in the audio stream. */
    sound_flush(snd, cpu_cycles);
    /* Filter joystick DAC noise: the SOUND command alternates between two
     * values (square wave), so each write matches either the previous or
     * the one before that. Joystick binary search writes a monotonic sweep
     * of unique values that never repeat. Only update audio for repeating
     * or alternating patterns. */
    if (dac6 == snd->prev_dac || dac6 == snd->prev_prev_dac) {
        snd->current_sample = (int16_t)(((int)dac6 - 32) * 512);
    }
    snd->prev_prev_dac = snd->prev_dac;
    snd->prev_dac = dac6;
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

void sound_shutdown(sound_t *snd) {
    if (!snd) return;
    SDL_CloseAudioDevice(snd->dev);
    free(snd);
}

#else /* !EMU09_SDL */

/* Stubs when SDL is not available */
struct sound { int dummy; };
sound_t *sound_init(void) { return NULL; }
void sound_update_dac(sound_t *snd, uint8_t dac6, uint64_t cpu_cycles) {
    (void)snd; (void)dac6; (void)cpu_cycles;
}
void sound_flush(sound_t *snd, uint64_t cpu_cycles) {
    (void)snd; (void)cpu_cycles;
}
void sound_shutdown(sound_t *snd) { (void)snd; }

#endif /* EMU09_SDL */
