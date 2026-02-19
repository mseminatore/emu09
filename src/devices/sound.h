#ifndef SOUND_H
#define SOUND_H

#include <stdint.h>
#include <stdbool.h>

/*
 * CoCo sound output via 6-bit DAC
 *
 * The CoCo's DAC is formed by PIA1 PA bits 7-2 (6 bits) at $FF20.
 * The DAC value is updated on every PIA write; audio samples are
 * generated at 44100 Hz by calling sound_flush() from coco_tick.
 */

#define SOUND_SAMPLE_RATE  44100
#define SOUND_BUFFER_SIZE  8192  /* ring buffer size in samples */

typedef struct sound sound_t;

/* Initialize SDL audio and return sound context (NULL if unavailable) */
sound_t *sound_init(void);

/* Update the current DAC level (0-63), call on every PIA write.
 * cpu_cycles is needed to flush pending samples at the old level
 * before switching — this captures waveforms sample-accurately. */
void sound_update_dac(sound_t *snd, uint8_t dac6, uint64_t cpu_cycles);

/* Generate audio samples for elapsed CPU cycles, call from coco_tick */
void sound_flush(sound_t *snd, uint64_t cpu_cycles);

/* Clean up SDL audio */
void sound_shutdown(sound_t *snd);

#endif /* SOUND_H */
