#ifndef STATE_H
#define STATE_H

#include <stdbool.h>
#include "coco.h"

/*
 * Save states: everything in the CoCo, ROMs included, in one file.
 *
 * Disks and tapes are not in it, only where they are and a checksum. One that has
 * changed since is mounted read-only: the program may remember its old directory
 * and would damage it.
 *
 * Numbers are big-endian with fixed sizes, so files work on any host. Whenever the
 * contents change, so must STATE_VERSION (state.c); older versions still load.
 */

#define STATE_DEFAULT_FILE "emu09.state"

/* Replaces an older state, but no other kind of file */
bool state_save(coco_t *coco, const char *filename);

/* The machine is left as it was if this fails */
bool state_load(coco_t *coco, const char *filename);

#endif /* STATE_H */
