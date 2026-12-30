#include "test.h"
#include "bus.h"
#include "devices/sam.h"

void test_sam_main(void) {
    MODULE("SAM");

    bus_t bus;
    sam_t sam;

    SUITE("Initialization");

    bus_init(&bus);
    sam_init(&sam, &bus, SAM_BASE_ADDR);

    TESTEX("SAM register starts at 0", sam.reg == 0);
    TESTEX("Video mode starts at 0", sam_get_video_mode(&sam) == 0);
    TESTEX("Video base starts at $0000", sam_get_video_base(&sam) == 0);

    SUITE("Set/Clear bit pairs");

    COMMENT("Setting V0 (bit 0)...");
    bus_write8(&bus, 0xFFC1, 0); /* set V0 */
    TESTEX("V0 set: video mode = 1", sam_get_video_mode(&sam) == 1);

    bus_write8(&bus, 0xFFC0, 0); /* clear V0 */
    TESTEX("V0 cleared: video mode = 0", sam_get_video_mode(&sam) == 0);

    COMMENT("Setting V2,V1,V0 to mode 7...");
    bus_write8(&bus, 0xFFC1, 0); /* set V0 */
    bus_write8(&bus, 0xFFC3, 0); /* set V1 */
    bus_write8(&bus, 0xFFC5, 0); /* set V2 */
    TESTEX("All V bits set: mode = 7", sam_get_video_mode(&sam) == 7);

    SUITE("Video base address");

    sam_reset(&sam);
    COMMENT("Setting F0 (bit 3)...");
    bus_write8(&bus, 0xFFC7, 0); /* set F0 */
    TESTEX("F0 set: video base = $0200", sam_get_video_base(&sam) == 0x0200);

    COMMENT("Setting F1 (bit 4)...");
    sam_reset(&sam);
    bus_write8(&bus, 0xFFC9, 0); /* set F1 */
    TESTEX("F1 set: video base = $0400", sam_get_video_base(&sam) == 0x0400);

    COMMENT("Default CoCo video base $0400...");
    sam_reset(&sam);
    bus_write8(&bus, 0xFFC9, 0); /* set F1 → base = 2*512 = 0x400 */
    TESTEX("CoCo default video base $0400", sam_get_video_base(&sam) == 0x0400);

    SUITE("Memory size and CPU rate");

    sam_reset(&sam);
    bus_write8(&bus, 0xFFDB, 0); /* set M0 */
    TESTEX("M0 set: memory size = 1", sam_get_memory_size(&sam) == 1);

    bus_write8(&bus, 0xFFDD, 0); /* set M1 */
    TESTEX("M0+M1 set: memory size = 3", sam_get_memory_size(&sam) == 3);

    sam_reset(&sam);
    bus_write8(&bus, 0xFFD7, 0); /* set R0: POKE 65495,0 */
    TESTEX("R0 set: CPU rate = 1", sam_get_cpu_rate(&sam) == 1);
    TESTEX("R0 does not affect memory size", sam_get_memory_size(&sam) == 0);
    bus_write8(&bus, 0xFFD9, 0); /* set R1 */
    TESTEX("R0+R1 set: CPU rate = 3", sam_get_cpu_rate(&sam) == 3);

    SUITE("All-RAM mode");

    sam_reset(&sam);
    TESTEX("TY clear: all-RAM = false", sam_get_all_ram(&sam) == false);
    bus_write8(&bus, 0xFFDF, 0); /* set TY */
    TESTEX("TY set: all-RAM = true", sam_get_all_ram(&sam) == true);
    bus_write8(&bus, 0xFFDE, 0); /* clear TY */
    TESTEX("TY cleared: all-RAM = false", sam_get_all_ram(&sam) == false);

    SUITE("RAM page");

    sam_reset(&sam);
    bus_write8(&bus, 0x1234, 0x11);
    bus_write8(&bus, 0xFFD5, 0x99); /* set P1 */
    TESTEX("P1 set: other memory at $0000-$7FFF", bus_read8(&bus, 0x1234) == 0);
    TESTEX("Register writes don't reach it", bus_read8(&bus, 0x7FD5) == 0);
    bus_write8(&bus, 0x1234, 0x22);
    TESTEX("It is the upper 32K", bus.ram[0x9234] == 0x22 && bus.ram[0x1234] == 0x11);
    bus_write8(&bus, 0xFFDF, 0);    /* set TY */
    TESTEX("P1 does nothing in all-RAM mode", bus_read8(&bus, 0x1234) == 0x11);
    bus_write8(&bus, 0xFFDE, 0);
    TESTEX("and works again after it", bus_read8(&bus, 0x1234) == 0x22);
    bus_write8(&bus, 0xFFD4, 0);    /* clear P1 */
    TESTEX("P1 cleared: lower 32K is back", bus_read8(&bus, 0x1234) == 0x11);
    bus_write8(&bus, 0xFFD5, 0);
    sam_reset(&sam);
    TESTEX("Reset brings it back too", bus_read8(&bus, 0x1234) == 0x11);
}
