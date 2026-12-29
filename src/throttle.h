#ifndef THROTTLE_H
#define THROTTLE_H

#include <stdint.h>

/* Keeps the emulator at real speed by waiting between frames */
typedef struct {
    uint64_t next_us;   /* when the next frame is due; 0 before the first */
} throttle_t;

/* Monotonic host time in microseconds */
uint64_t throttle_now_us(void);

/* Wait until the next of `frame_rate` frames per second is due. Due times are
 * evenly spaced, so a late wake-up is made up on the next frame. */
void throttle_wait(throttle_t *throttle, unsigned frame_rate);

#endif /* THROTTLE_H */
