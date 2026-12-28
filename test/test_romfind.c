#include <stdio.h>
#include <string.h>
#include "test.h"
#include "romfind.h"

static void write_rom(const char *path, size_t size, int b0, int b1, int reset_hi) {
    FILE *f = fopen(path, "wb");
    if (!f) return;
    for (size_t i = 0; i < size; i++)
        fputc(i == 0 ? b0 : i == 1 ? b1 : i == size - 2 ? reset_hi : 0, f);
    fclose(f);
}

void test_romfind_main(void) {
    MODULE("ROM discovery");

    rom_dirs_t dirs;
    char path[ROMFIND_PATH_LEN];

    SUITE("Search directories");
    romfind_default_dirs(&dirs, NULL, "build/emu09");
    TESTEX("./roms is searched first", strcmp(dirs.dirs[0], "roms") == 0);
    TESTEX("roms/ above the executable is searched",
           dirs.count == 5 && strcmp(dirs.dirs[3], "build/../roms") == 0);
    romfind_default_dirs(&dirs, NULL, "emu09");
    TESTEX("No executable directory when run from PATH", dirs.count == 2);
    romfind_default_dirs(&dirs, "myroms", "build/emu09");
    TESTEX("User directory replaces the defaults",
           dirs.count == 1 && strcmp(dirs.dirs[0], "myroms") == 0);

    SUITE("Locating ROMs");
    romfind_default_dirs(&dirs, ".", NULL);

    write_rom("bas11.rom", 8192, 0xA1, 0xC1, 0xA0);
    TESTEX("Finds Color BASIC", romfind_locate(ROM_COLOR_BASIC, &dirs, path, sizeof(path)) &&
                                strcmp(path, "./bas11.rom") == 0);
    write_rom("bas12.rom", 8192, 0xA1, 0xC1, 0xA0);
    TESTEX("Prefers the newer version",
           romfind_locate(ROM_COLOR_BASIC, &dirs, path, sizeof(path)) &&
           strcmp(path, "./bas12.rom") == 0);
    write_rom("bas12.rom", 4096, 0xA1, 0xC1, 0xA0);
    TESTEX("Skips a truncated ROM",
           romfind_locate(ROM_COLOR_BASIC, &dirs, path, sizeof(path)) &&
           strcmp(path, "./bas11.rom") == 0);

    write_rom("disk11.rom", 8192, 0xEC, 0x84, 0);
    TESTEX("Rejects Disk BASIC without DK signature",
           !romfind_locate(ROM_DISK_BASIC, &dirs, path, sizeof(path)));
    write_rom("disk10.rom", 8192, 'D', 'K', 0);
    TESTEX("Falls back to an older valid Disk BASIC",
           romfind_locate(ROM_DISK_BASIC, &dirs, path, sizeof(path)) &&
           strcmp(path, "./disk10.rom") == 0);

    TESTEX("Reports a missing ROM",
           !romfind_locate(ROM_EXTENDED_BASIC, &dirs, path, sizeof(path)) && path[0] == '\0');

    remove("bas11.rom");
    remove("bas12.rom");
    remove("disk11.rom");
    remove("disk10.rom");
}
