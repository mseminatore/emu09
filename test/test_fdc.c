#include "test.h"
#include "bus.h"
#include "devices/fdc.h"
#include <string.h>
#include <stdio.h>

/* Track INTRQ and DRQ callbacks */
static bool test_intrq_fired;
static bool test_drq_active;

static void test_intrq_cb(void *ctx, bool active) {
    (void)ctx;
    if (active) test_intrq_fired = true;
}

static void test_drq_cb(void *ctx, bool active) {
    (void)ctx;
    test_drq_active = active;
}

/* Create a small test .DSK file (1 track, 18 sectors) */
static const char *TEST_DSK = "test_fdc.dsk";

static void create_test_dsk(void) {
    FILE *f = fopen(TEST_DSK, "wb");
    if (!f) return;
    uint8_t sector[256];
    for (int s = 0; s < 18; s++) {
        memset(sector, 0, sizeof(sector));
        sector[0] = (uint8_t)(s + 1);
        sector[1] = 0;
        fwrite(sector, 1, 256, f);
    }
    fclose(f);
}

static void cleanup_test_dsk(void) {
    remove(TEST_DSK);
}

void test_fdc_main(void) {
    MODULE("FDC");

    SUITE("Register access");

    bus_t bus;
    fdc_t fdc;
    bus_init(&bus);
    fdc_init(&fdc, &bus);
    fdc_reset(&fdc);

    bus_write8(&bus, 0xFF49, 0x10);
    TESTEX("Track register read/write", bus_read8(&bus, 0xFF49) == 0x10);

    bus_write8(&bus, 0xFF4A, 0x05);
    TESTEX("Sector register read/write", bus_read8(&bus, 0xFF4A) == 0x05);

    bus_write8(&bus, 0xFF4B, 0xAB);
    TESTEX("Data register read/write", bus_read8(&bus, 0xFF4B) == 0xAB);

    bus_write8(&bus, 0xFF40, 0x88);
    TESTEX("DSKREG write/read", bus_read8(&bus, 0xFF40) == 0x88);

    SUITE("Type I commands");

    bus_init(&bus);
    fdc_init(&fdc, &bus);
    fdc_reset(&fdc);
    fdc_set_callbacks(&fdc, NULL, test_intrq_cb, test_drq_cb);

    COMMENT("Restore command...");
    bus_write8(&bus, 0xFF49, 0x10); /* track = 16 */
    test_intrq_fired = false;
    bus_write8(&bus, 0xFF48, 0x00); /* Restore command */
    TESTEX("Restore sets track to 0", fdc.track == 0);
    TESTEX("Restore fires INTRQ", test_intrq_fired);
    {
        uint8_t status = bus_read8(&bus, 0xFF48);
        TESTEX("Restore sets TRACK0 status", (status & FDC_STAT_TRACK0) != 0);
    }

    COMMENT("Seek command...");
    bus_write8(&bus, 0xFF4B, 5);    /* data = target track */
    test_intrq_fired = false;
    bus_write8(&bus, 0xFF48, 0x10); /* Seek command */
    TESTEX("Seek to track 5", fdc.track == 5);
    TESTEX("Seek fires INTRQ", test_intrq_fired);
    {
        uint8_t status = bus_read8(&bus, 0xFF48);
        TESTEX("Seek clears TRACK0", (status & FDC_STAT_TRACK0) == 0);
    }

    SUITE("Sector read");

    create_test_dsk();

    bus_init(&bus);
    fdc_init(&fdc, &bus);
    fdc_reset(&fdc);
    fdc_set_callbacks(&fdc, NULL, test_intrq_cb, test_drq_cb);

    {
        bool mounted = fdc_mount_disk(&fdc, 0, TEST_DSK);
        bus_write8(&bus, 0xFF40, DSKREG_DRIVE0);
        TESTEX("Disk mounts successfully", mounted);
    }

    COMMENT("Read sector 1...");
    bus_write8(&bus, 0xFF49, 0);    /* track 0 */
    bus_write8(&bus, 0xFF4A, 1);    /* sector 1 */
    test_intrq_fired = false;
    test_drq_active = false;
    bus_write8(&bus, 0xFF48, 0x80); /* Read Sector */

    TESTEX("DRQ active after Read Sector", test_drq_active);

    {
        uint8_t first = bus_read8(&bus, 0xFF4B);
        TESTEX("First byte is sector number (1)", first == 1);
    }
    {
        uint8_t second = bus_read8(&bus, 0xFF4B);
        TESTEX("Second byte is track number (0)", second == 0);
    }

    /* Read remaining 254 bytes */
    for (int i = 0; i < 254; i++)
        (void)bus_read8(&bus, 0xFF4B);
    TESTEX("DRQ cleared after full sector read", !test_drq_active);
    /* INTRQ is deferred by 2 fdc_tick calls to let the CPU store the last byte */
    fdc_tick(&fdc);
    fdc_tick(&fdc);
    TESTEX("INTRQ fired after sector read complete", test_intrq_fired);

    COMMENT("Read sector 3...");
    bus_write8(&bus, 0xFF4A, 3);    /* sector 3 */
    test_intrq_fired = false;
    bus_write8(&bus, 0xFF48, 0x80); /* Read Sector */
    {
        uint8_t first = bus_read8(&bus, 0xFF4B);
        TESTEX("Sector 3 first byte is 3", first == 3);
    }

    fdc_unmount_disk(&fdc, 0);
    cleanup_test_dsk();

    SUITE("Sector write");

    create_test_dsk();

    bus_init(&bus);
    fdc_init(&fdc, &bus);
    fdc_reset(&fdc);
    fdc_set_callbacks(&fdc, NULL, test_intrq_cb, test_drq_cb);

    {
        bool mounted = fdc_mount_disk(&fdc, 0, TEST_DSK);
        bus_write8(&bus, 0xFF40, DSKREG_DRIVE0);
        TESTEX("Disk mounts for write test", mounted);
    }

    bus_write8(&bus, 0xFF49, 0);    /* track 0 */
    bus_write8(&bus, 0xFF4A, 2);    /* sector 2 */
    test_intrq_fired = false;
    bus_write8(&bus, 0xFF48, 0xA0); /* Write Sector */

    for (int i = 0; i < 256; i++)
        bus_write8(&bus, 0xFF4B, 0xBB);

    TESTEX("Write sector fires INTRQ", test_intrq_fired);

    /* Read it back */
    bus_write8(&bus, 0xFF4A, 2);    /* sector 2 */
    bus_write8(&bus, 0xFF48, 0x80); /* Read Sector */
    {
        uint8_t first = bus_read8(&bus, 0xFF4B);
        TESTEX("Written data reads back correctly", first == 0xBB);
    }

    fdc_unmount_disk(&fdc, 0);
    cleanup_test_dsk();

    SUITE("Force Interrupt");

    bus_init(&bus);
    fdc_init(&fdc, &bus);
    fdc_reset(&fdc);
    fdc_set_callbacks(&fdc, NULL, test_intrq_cb, test_drq_cb);

    fdc.status = FDC_STAT_BUSY;
    bus_write8(&bus, 0xFF48, 0xD0); /* Force Interrupt */
    {
        uint8_t status = bus_read8(&bus, 0xFF48);
        TESTEX("Force Interrupt clears busy", (status & FDC_STAT_BUSY) == 0);
    }

    SUITE("No disk mounted");

    bus_init(&bus);
    fdc_init(&fdc, &bus);
    fdc_reset(&fdc);
    fdc_set_callbacks(&fdc, NULL, test_intrq_cb, test_drq_cb);

    bus_write8(&bus, 0xFF4A, 1);
    test_intrq_fired = false;
    bus_write8(&bus, 0xFF48, 0x80); /* Read Sector */
    {
        uint8_t status = bus_read8(&bus, 0xFF48);
        TESTEX("Read with no disk returns RNF", (status & FDC_STAT_RNF) != 0);
    }

    SUITE("Drive select");

    create_test_dsk();
    bus_init(&bus);
    fdc_init(&fdc, &bus);
    fdc_reset(&fdc);
    fdc_set_callbacks(&fdc, NULL, test_intrq_cb, test_drq_cb);
    fdc_mount_disk(&fdc, 0, TEST_DSK);
    bus_write8(&bus, 0xFF4A, 1);

    bus_write8(&bus, 0xFF40, DSKREG_DRIVE1);
    bus_write8(&bus, 0xFF48, 0x80); /* Read Sector */
    TESTEX("Read from an empty drive fails", (bus_read8(&bus, 0xFF48) & FDC_STAT_RNF) != 0);
    bus_write8(&bus, 0xFF48, 0xA0); /* Write Sector */
    TESTEX("Write to an empty drive fails", (bus_read8(&bus, 0xFF48) & FDC_STAT_NOT_READY) != 0);
    bus_write8(&bus, 0xFF48, 0xF0); /* Write Track */
    TESTEX("Format of an empty drive fails", (bus_read8(&bus, 0xFF48) & FDC_STAT_NOT_READY) != 0);

    fdc_mount_disk(&fdc, 1, "test_fdc1.dsk"); /* missing: must not disturb drive 0 */
    {
        FILE *f = fopen("test_fdc1.dsk", "wb");
        for (int i = 0; f && i < 18 * 256; i++) fputc(0x77, f);
        if (f) fclose(f);
    }
    fdc_mount_disk(&fdc, 1, "test_fdc1.dsk");
    bus_write8(&bus, 0xFF48, 0xA0); /* Write Sector on drive 1 */
    for (int i = 0; i < 256; i++)
        bus_write8(&bus, 0xFF4B, 0xCC);
    bus_write8(&bus, 0xFF48, 0x80);
    TESTEX("Drive 1 has the written data", bus_read8(&bus, 0xFF4B) == 0xCC);
    bus_write8(&bus, 0xFF40, DSKREG_DRIVE0);
    bus_write8(&bus, 0xFF48, 0x80);
    TESTEX("Drive 0 is unchanged", bus_read8(&bus, 0xFF4B) == 1);

    fdc_unmount_disk(&fdc, 0);
    fdc_unmount_disk(&fdc, 1);
    cleanup_test_dsk();
    remove("test_fdc1.dsk");
}
