#include <stdio.h>
#include <string.h>
#include "test.h"
#include "bus.h"
#include "loader.h"

void test_loader_main(void) {
    MODULE("Loader");

    bus_t bus;
    load_result_t result;

    SUITE("Intel HEX loader");

    COMMENT("Load valid hex file...");
    bus_init(&bus);

    /* Create a temp hex file */
    {
        FILE *f = fopen("_test_temp.hex", "w");
        if (f) {
            fprintf(f, ":0C1000008641B7FF00C642F7FF0020FE4B\n");
            fprintf(f, ":00000001FF\n");
            fclose(f);
        }
    }

    bool ok = loader_load_ihex(&bus, "_test_temp.hex", &result);
    TESTEX("Intel HEX load succeeds", ok);
    TESTEX("First byte is $86 (LDA)", bus_read8(&bus, 0x1000) == 0x86);
    TESTEX("Second byte is $41", bus_read8(&bus, 0x1001) == 0x41);
    TESTEX("Last byte is $FE", bus_read8(&bus, 0x100B) == 0xFE);

    COMMENT("Bad checksum...");
    bus_init(&bus);
    {
        FILE *f = fopen("_test_temp_bad.hex", "w");
        if (f) {
            fprintf(f, ":0C1000008641B7FF00C642F7FF0020FEFF\n");
            fprintf(f, ":00000001FF\n");
            fclose(f);
        }
    }
    ok = loader_load_ihex(&bus, "_test_temp_bad.hex", &result);
    TESTEX("Bad checksum hex file fails", !ok);

    COMMENT("Start address records...");
    {
        FILE *f = fopen("_test_temp_bad.hex", "w");
        if (f) {
            fprintf(f, ":0400000300001000E9\n:00000001FF\n");
            fclose(f);
        }
    }
    ok = loader_load_ihex(&bus, "_test_temp_bad.hex", &result);
    TESTEX("Type 03 sets the entry point", ok && result.has_entry && result.entry_addr == 0x1000);
    {
        FILE *f = fopen("_test_temp_bad.hex", "w");
        if (f) {
            fprintf(f, ":0400000500002000D7\n:00000001FF\n");
            fclose(f);
        }
    }
    ok = loader_load_ihex(&bus, "_test_temp_bad.hex", &result);
    TESTEX("Type 05 sets the entry point", ok && result.has_entry && result.entry_addr == 0x2000);

    SUITE("DECB .bin loader");

    COMMENT("Load valid DECB file...");
    bus_init(&bus);
    {
        FILE *f = fopen("_test_temp.bin", "wb");
        if (f) {
            /* Preamble: type=0x00, length=4, load_addr=$2000 */
            fputc(0x00, f);
            fputc(0x00, f); fputc(0x04, f); /* length = 4 */
            fputc(0x20, f); fputc(0x00, f); /* addr = $2000 */
            fputc(0x86, f); fputc(0x41, f); /* LDA #$41 */
            fputc(0x20, f); fputc(0xFE, f); /* BRA * */
            /* Postamble: type=0xFF, 00 00, exec=$2000 */
            fputc(0xFF, f);
            fputc(0x00, f); fputc(0x00, f);
            fputc(0x20, f); fputc(0x00, f); /* exec addr */
            fclose(f);
        }
    }

    ok = loader_load_decb(&bus, "_test_temp.bin", &result);
    TESTEX("DECB load succeeds", ok);
    TESTEX("Has entry point", result.has_entry);
    TESTEX("Entry address is $2000", result.entry_addr == 0x2000);
    TESTEX("Data loaded at $2000", bus_read8(&bus, 0x2000) == 0x86);
    TESTEX("Data loaded at $2003", bus_read8(&bus, 0x2003) == 0xFE);

    SUITE("Auto-detection");

    TESTEX("Auto-detect .hex extension", loader_load(&bus, "_test_temp.hex", LOAD_FMT_AUTO, &result));
    TESTEX("Auto-detect .bin extension", loader_load(&bus, "_test_temp.bin", LOAD_FMT_AUTO, &result));

    /* Cleanup temp files */
    remove("_test_temp.hex");
    remove("_test_temp_bad.hex");
    remove("_test_temp.bin");
}
