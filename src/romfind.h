#ifndef ROMFIND_H
#define ROMFIND_H

#include <stdbool.h>
#include <stddef.h>

/*
 * Locates the standard CoCo system ROMs by their conventional file names
 * (bas13.rom, extbas11.rom, disk11.rom, ...), newest version first.
 */

typedef enum {
    ROM_COLOR_BASIC,    /* $A000 */
    ROM_EXTENDED_BASIC, /* $8000 */
    ROM_DISK_BASIC      /* $C000 */
} rom_kind_t;

#define ROMFIND_MAX_DIRS 8
#define ROMFIND_PATH_LEN 1024

typedef struct {
    char dirs[ROMFIND_MAX_DIRS][ROMFIND_PATH_LEN];
    int  count;
} rom_dirs_t;

/* Build the search list. If user_dir is given it is the only entry; otherwise
 * ./roms, the current directory, then roms/ beside the executable and in its
 * parent directories (so build/emu09 and build/Release/emu09.exe find the
 * project's roms/). */
void romfind_default_dirs(rom_dirs_t *dirs, const char *user_dir, const char *argv0);

/* Check that a file really is the given kind of ROM, not just named like it. */
bool romfind_is_valid(rom_kind_t kind, const char *path);

/* Write the path of the first valid ROM of this kind to out. Files with a
 * matching name but the wrong contents are reported on stderr and skipped. */
bool romfind_locate(rom_kind_t kind, const rom_dirs_t *dirs, char *out, size_t out_len);

#endif /* ROMFIND_H */
