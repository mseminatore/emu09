#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "romfind.h"

#define SYSTEM_ROM_SIZE 8192

/* Conventional names, newest version first */
static const char *const basic_names[]    = { "bas13", "bas12", "bas11", "bas10", NULL };
static const char *const extbasic_names[] = { "extbas11", "extbas10", NULL };
static const char *const disk_names[]     = { "disk11", "disk10", NULL };

/* Upper case matters on case-sensitive file systems */
static const char *const extensions[] = { ".rom", ".ROM", NULL };

static const char *const *names_for(rom_kind_t kind) {
    switch (kind) {
    case ROM_COLOR_BASIC:    return basic_names;
    case ROM_EXTENDED_BASIC: return extbasic_names;
    default:                 return disk_names;
    }
}

static void add_dir(rom_dirs_t *dirs, const char *base, size_t base_len, const char *suffix) {
    if (dirs->count >= ROMFIND_MAX_DIRS)
        return;
    int n = snprintf(dirs->dirs[dirs->count], ROMFIND_PATH_LEN, "%.*s%s",
                     (int)base_len, base, suffix);
    if (n > 0 && n < ROMFIND_PATH_LEN)
        dirs->count++;
}

void romfind_default_dirs(rom_dirs_t *dirs, const char *user_dir, const char *argv0) {
    dirs->count = 0;

    if (user_dir) {
        add_dir(dirs, user_dir, strlen(user_dir), "");
        return;
    }

    add_dir(dirs, "roms", 4, "");
    add_dir(dirs, ".", 1, "");

    /* argv[0] has no separator when launched through PATH; then only the
     * current directory is searched. */
    const char *sep = argv0 ? strrchr(argv0, '/') : NULL;
#ifdef _WIN32
    const char *bsep = argv0 ? strrchr(argv0, '\\') : NULL;
    if (bsep && (!sep || bsep > sep))
        sep = bsep;
#endif
    if (sep) {
        size_t len = (size_t)(sep - argv0) + 1; /* keep the separator */
        add_dir(dirs, argv0, len, "roms");
        add_dir(dirs, argv0, len, "../roms");
        add_dir(dirs, argv0, len, "../../roms");
    }
}

bool romfind_is_valid(rom_kind_t kind, const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f)
        return false;

    uint8_t rom[SYSTEM_ROM_SIZE];
    size_t n = fread(rom, 1, sizeof(rom), f);
    bool longer = fgetc(f) != EOF;
    fclose(f);
    if (n != sizeof(rom) || longer)
        return false;

    switch (kind) {
    case ROM_COLOR_BASIC:
        /* The reset vector must point back into this ROM ($A000-$BFFF) */
        return (rom[SYSTEM_ROM_SIZE - 2] & 0xE0) == 0xA0;
    case ROM_EXTENDED_BASIC:
        /* Signature Color BASIC looks for at $8000 */
        return rom[0] == 'E' && rom[1] == 'X';
    case ROM_DISK_BASIC:
        /* Signature Extended BASIC looks for at $C000 */
        return rom[0] == 'D' && rom[1] == 'K';
    }
    return false;
}

bool romfind_locate(rom_kind_t kind, const rom_dirs_t *dirs, char *out, size_t out_len) {
    for (const char *const *name = names_for(kind); *name; name++) {
        for (int d = 0; d < dirs->count; d++) {
            for (const char *const *ext = extensions; *ext; ext++) {
                int n = snprintf(out, out_len, "%s/%s%s", dirs->dirs[d], *name, *ext);
                if (n < 0 || (size_t)n >= out_len)
                    continue;
                FILE *f = fopen(out, "rb");
                if (!f)
                    continue;
                fclose(f);
                if (romfind_is_valid(kind, out))
                    return true;
                fprintf(stderr, "Warning: ignoring '%s': not a valid 8K %s ROM image\n", out,
                        kind == ROM_COLOR_BASIC ? "Color BASIC" :
                        kind == ROM_EXTENDED_BASIC ? "Extended BASIC" : "Disk BASIC");
                break; /* .ROM is the same file on case-insensitive systems */
            }
        }
    }
    if (out_len > 0)
        out[0] = '\0';
    return false;
}
