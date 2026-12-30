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

/* Write an image whose sectors are filled with their index in the file */
static void create_image(const char *header, int header_len, int sectors) {
    FILE *f = fopen(TEST_DSK, "wb");
    if (!f) return;
    fwrite(header, 1, (size_t)header_len, f);
    for (int i = 0; i < sectors * 256; i++)
        fputc((i / 256) & 0xFF, f);
    fclose(f);
}

/* First byte of a sector, or -1 on error */
static int first_byte(bus_t *bus, uint8_t dskreg, uint8_t track, uint8_t sector) {
    bus_write8(bus, 0xFF40, dskreg);
    bus_write8(bus, 0xFF48, 0x00);        /* Restore */
    bus_write8(bus, 0xFF4B, track);
    bus_write8(bus, 0xFF48, 0x10);        /* Seek */
    bus_write8(bus, 0xFF4A, sector);
    bus_write8(bus, 0xFF48, 0x80);        /* Read Sector */
    if (bus_read8(bus, 0xFF48) & FDC_STAT_RNF) return -1;
    return bus_read8(bus, 0xFF4B);
}

static void test_layouts(void) {
    static bus_t bus;
    static fdc_t fdc;
    const uint8_t side0 = DSKREG_DRIVE0, side1 = DSKREG_DRIVE0 | DSKREG_DRIVE3;
    bus_init(&bus);
    fdc_init(&fdc, &bus);
    fdc_reset(&fdc);

    SUITE("Disk image layouts");
    create_image("\x12\x01", 2, 35 * 18);
    TESTEX("Header is recognized", fdc_mount_disk(&fdc, 0, TEST_DSK) &&
           fdc.drives[0].num_tracks == 35 && fdc.drives[0].data_offset == 2);
    TESTEX("and skipped", first_byte(&bus, side0, 2, 3) == 2 * 18 + 2);
    TESTEX("Single-sided disk has no side 1", first_byte(&bus, side1, 0, 1) == -1);

    create_image("\x12\x02", 2, 3 * 2 * 18);
    fdc_mount_disk(&fdc, 0, TEST_DSK);
    TESTEX("Side 0 of a double-sided disk", first_byte(&bus, side0, 1, 1) == 36);
    TESTEX("Side 1 of a double-sided disk", first_byte(&bus, side1, 1, 1) == 54);
    bus_write8(&bus, 0xFF48, 0xC0);       /* Read Address */
    bus_read8(&bus, 0xFF4B);
    TESTEX("Read Address reports side 1", bus_read8(&bus, 0xFF4B) == 1);
    bus_write8(&bus, 0xFF4A, 2);
    bus_write8(&bus, 0xFF48, 0xA0);       /* Write Sector */
    for (int i = 0; i < 256; i++) bus_write8(&bus, 0xFF4B, 0xEE);
    TESTEX("Writing side 1 leaves side 0 alone",
           first_byte(&bus, side1, 1, 2) == 0xEE && first_byte(&bus, side0, 1, 2) == 37);
    first_byte(&bus, side0, 1, 3);
    bus_write8(&bus, 0xFF48, 0x80);       /* Read Sector */
    bus_write8(&bus, 0xFF40, side1);
    TESTEX("The side can be selected just after the command", bus_read8(&bus, 0xFF4B) == 56);
    bus_write8(&bus, 0xFF40, side0);
    for (int i = 1; i < 255; i++) bus_read8(&bus, 0xFF4B);
    TESTEX("but not once data has been read", bus_read8(&bus, 0xFF4B) == 56);
    bus_write8(&bus, 0xFF48, 0xA0);       /* Write Sector */
    bus_write8(&bus, 0xFF40, side1);
    for (int i = 0; i < 256; i++) bus_write8(&bus, 0xFF4B, 0xDD);
    TESTEX("Also for writing", first_byte(&bus, side1, 1, 3) == 0xDD &&
           first_byte(&bus, side0, 1, 3) == 38);

    create_image("\x0A\x01\x01\x00", 4, 4 * 10);
    fdc_mount_disk(&fdc, 0, TEST_DSK);
    TESTEX("10 sectors numbered from 0", first_byte(&bus, side0, 1, 0) == 10 &&
           first_byte(&bus, side0, 1, 9) == 19 && first_byte(&bus, side0, 1, 10) == -1);

    create_image("\x12\x01\x02", 3, 18);
    TESTEX("Unsupported sector size is refused", !fdc_mount_disk(&fdc, 0, TEST_DSK));
    TESTEX("and the old disk stays in", fdc.drives[0].file != NULL && fdc.drives[0].sectors == 10);

    create_image("", 0, 80 * 18);
    fdc_mount_disk(&fdc, 0, TEST_DSK);
    TESTEX("360K without a header is 80 tracks on one side",
           fdc.drives[0].num_tracks == 80 && fdc.drives[0].num_sides == 1);
    {
        FILE *f = fopen(TEST_DSK, "r+b"); /* as OS-9 formats it: 1440 sectors, 18 per track */
        if (f) {
            fwrite("\x00\x05\xA0\x12", 1, 4, f);
            fseek(f, 16, SEEK_SET);
            fputc(0x03, f);
            fclose(f);
        }
    }
    fdc_mount_disk(&fdc, 0, TEST_DSK);
    TESTEX("unless OS-9 says it is 40 on two",
           fdc.drives[0].num_tracks == 40 && fdc.drives[0].num_sides == 2);
    create_image("", 0, 160 * 18);
    fdc_mount_disk(&fdc, 0, TEST_DSK);
    TESTEX("720K is 80 tracks on two sides",
           fdc.drives[0].num_tracks == 80 && fdc.drives[0].num_sides == 2);

    fdc_mount_disk(&fdc, 3, TEST_DSK);
    TESTEX("Drive 3 still works alone", first_byte(&bus, DSKREG_DRIVE3, 0, 5) == 4);
    fdc_unmount_disk(&fdc, 0);
    fdc_unmount_disk(&fdc, 3);
    cleanup_test_dsk();
}

static void test_multiple_sectors(void) {
    static bus_t bus;
    static fdc_t fdc;
    bus_init(&bus);
    fdc_init(&fdc, &bus);
    fdc_reset(&fdc);
    fdc_set_callbacks(&fdc, NULL, test_intrq_cb, test_drq_cb);
    create_image("", 0, 2 * 18);
    fdc_mount_disk(&fdc, 0, TEST_DSK);

    SUITE("Multiple sectors");
    first_byte(&bus, DSKREG_DRIVE0, 1, 1);
    bus_write8(&bus, 0xFF4A, 16);
    test_intrq_fired = false;
    bus_write8(&bus, 0xFF48, 0x90);       /* Read Sector, multiple */
    bool ok = true;
    for (int i = 0; i < 3 * 256; i++) {
        if (!(bus_read8(&bus, 0xFF48) & FDC_STAT_DRQ) ||
            bus_read8(&bus, 0xFF4B) != 18 + 15 + i / 256) ok = false;
        fdc_tick(&fdc);
    }
    TESTEX("Reads to the end of the track", ok);
    fdc_tick(&fdc);
    TESTEX("Ends with Record Not Found",
           test_intrq_fired && bus_read8(&bus, 0xFF48) == FDC_STAT_RNF);
    TESTEX("after sector 18", bus_read8(&bus, 0xFF4A) == 19);

    bus_write8(&bus, 0xFF4A, 17);
    test_intrq_fired = false;
    bus_write8(&bus, 0xFF48, 0xB0);       /* Write Sector, multiple */
    for (int i = 0; i < 2 * 256; i++) {
        bus_write8(&bus, 0xFF4B, (uint8_t)(0xA0 + i / 256));
        fdc_tick(&fdc);
    }
    TESTEX("Write ends the same way",
           test_intrq_fired && bus_read8(&bus, 0xFF48) == FDC_STAT_RNF);
    TESTEX("Both sectors are written, others not",
           first_byte(&bus, DSKREG_DRIVE0, 1, 16) == 33 &&
           first_byte(&bus, DSKREG_DRIVE0, 1, 17) == 0xA0 &&
           first_byte(&bus, DSKREG_DRIVE0, 1, 18) == 0xA1);

    bus_write8(&bus, 0xFF4A, 1);
    bus_write8(&bus, 0xFF48, 0x90);
    for (int i = 0; i < 256 + 10; i++) bus_read8(&bus, 0xFF4B);
    bus_write8(&bus, 0xFF48, 0xD0);       /* Force Interrupt */
    TESTEX("Force Interrupt stops it",
           (bus_read8(&bus, 0xFF48) & (FDC_STAT_BUSY | FDC_STAT_DRQ)) == 0 &&
           bus_read8(&bus, 0xFF4A) == 2);
    fdc_unmount_disk(&fdc, 0);
    cleanup_test_dsk();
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

    SUITE("Read Address and Read Track");

    {
        FILE *f = fopen(TEST_DSK, "wb");  /* 2 tracks; each byte is its sector's index */
        for (int i = 0; f && i < 2 * 18 * 256; i++) fputc(i / 256, f);
        if (f) fclose(f);
    }
    bus_init(&bus);
    fdc_init(&fdc, &bus);
    fdc_reset(&fdc);
    fdc_set_callbacks(&fdc, NULL, test_intrq_cb, test_drq_cb);
    fdc_mount_disk(&fdc, 0, TEST_DSK);
    bus_write8(&bus, 0xFF40, DSKREG_DRIVE0);

    bus_write8(&bus, 0xFF48, 0x43);       /* Step In, track register unchanged */
    TESTEX("Step without update keeps the track register", bus_read8(&bus, 0xFF49) == 0);
    bus_write8(&bus, 0xFF4A, 1);
    bus_write8(&bus, 0xFF48, 0x80);
    TESTEX("Read fails when the track register is wrong",
           (bus_read8(&bus, 0xFF48) & FDC_STAT_RNF) != 0);
    bus_write8(&bus, 0xFF48, 0xA0);
    TESTEX("Write fails when the track register is wrong",
           (bus_read8(&bus, 0xFF48) & FDC_STAT_RNF) != 0);

    test_intrq_fired = false;
    bus_write8(&bus, 0xFF48, 0xC0);       /* Read Address */
    uint8_t id[6];
    for (int i = 0; i < 6; i++)
        id[i] = bus_read8(&bus, 0xFF4B);
    TESTEX("ID gives track 1, side 0, sector 1, size 256",
           id[0] == 1 && id[1] == 0 && id[2] == 1 && id[3] == 1);
    TESTEX("ID has the right CRC", id[4] == 0x8C && id[5] == 0xB8);
    fdc_tick(&fdc);
    fdc_tick(&fdc);
    TESTEX("Finishes after 6 bytes",
           test_intrq_fired && (bus_read8(&bus, 0xFF48) & (FDC_STAT_BUSY | FDC_STAT_DRQ)) == 0);
    TESTEX("Track number is put in the sector register", bus_read8(&bus, 0xFF4A) == 1);
    bus_write8(&bus, 0xFF48, 0xC0);
    bus_read8(&bus, 0xFF4B);
    bus_read8(&bus, 0xFF4B);
    TESTEX("The next one gives sector 2", bus_read8(&bus, 0xFF4B) == 2);

    test_intrq_fired = false;
    bus_write8(&bus, 0xFF48, 0xC0);       /* DSKINI does this, without reading the ID */
    for (int i = 0; i < 1000; i++)
        fdc_tick(&fdc);
    TESTEX("Finishes with lost data if nothing reads it",
           test_intrq_fired && bus_read8(&bus, 0xFF48) == FDC_STAT_LOST_DATA);

    bus_write8(&bus, 0xFF48, 0xE0);       /* Read Track */
    static uint8_t raw[FDC_TRACK_BYTES];
    int raw_len = 0;
    while ((fdc.status & FDC_STAT_BUSY) && raw_len < FDC_TRACK_BYTES)
        raw[raw_len++] = bus_read8(&bus, 0xFF4B);
    TESTEX("Read Track sends a whole revolution",
           raw_len == FDC_TRACK_BYTES && !(fdc.status & FDC_STAT_BUSY));
    int good_sectors = 0;
    for (int i = 0; i + 300 < raw_len; i++) {
        if (raw[i] == 0xA1 && raw[i + 1] == 0xFE && raw[i + 2] == 1) {
            const uint8_t *mark = memchr(&raw[i + 10], 0xFB, 60);
            if (mark && raw[i + 4] == good_sectors + 1 &&
                mark[1] == 18 + good_sectors && mark[256] == 18 + good_sectors)
                good_sectors++;
        }
    }
    TESTEX("It has all 18 sectors with their data", good_sectors == 18);

    bus_write8(&bus, 0xFF40, DSKREG_DRIVE1);
    bus_write8(&bus, 0xFF48, 0xC0);
    TESTEX("Read Address on an empty drive fails",
           (bus_read8(&bus, 0xFF48) & FDC_STAT_RNF) != 0);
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

    test_layouts();
    test_multiple_sectors();
}
