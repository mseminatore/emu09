#ifndef SOUND_H
#define SOUND_H

#include <stdint.h>
#include <stdbool.h>

/*
 * CoCo sound output
 *
 * Turns the level on the sound line into 44100 Hz audio. coco.c works the level
 * out from the 6-bit DAC and single-bit sound.
 */

#define SOUND_SAMPLE_RATE  44100
#define SOUND_BUFFER_SIZE  8192  /* ring buffer size in samples */

typedef struct sound sound_t;

/* Initialize SDL audio and return sound context (NULL if unavailable) */
sound_t *sound_init(void);

/* Sound context without an audio device: samples stay in the buffer until
 * sound_read takes them */
sound_t *sound_create(void);

/* Take up to `samples` samples from the buffer. Returns how many there were. */
int sound_read(sound_t *snd, int16_t *out, int samples);

/* Change the level (0-95; the DAC gives 0-63 and single-bit sound adds 32).
 * cpu_cycles is needed to flush pending samples at the old level
 * before switching — this captures waveforms sample-accurately. */
void sound_set_level(sound_t *snd, uint8_t level, uint64_t cpu_cycles);

/* Generate audio samples for elapsed CPU cycles, call from coco_tick */
void sound_flush(sound_t *snd, uint64_t cpu_cycles);

/* Pass over the time up to cpu_cycles without making sound */
void sound_skip(sound_t *snd, uint64_t cpu_cycles);

/* Clean up SDL audio */
void sound_shutdown(sound_t *snd);

#endif /* SOUND_H */
