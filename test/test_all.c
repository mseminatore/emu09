#include "test.h"

/* Forward declarations for each test module */
void test_cpu_main(void);
void test_6309_main(void);
void test_bus_main(void);
void test_pia_main(void);
void test_sam_main(void);
void test_loader_main(void);
void test_fdc_main(void);
void test_romfind_main(void);
void test_cassette_main(void);
void test_disasm_main(void);
void test_sound_main(void);
void test_coco_main(void);
void test_state_main(void);
void test_printer_main(void);
void test_keyboard_main(void);
void test_throttle_main(void);

void test_main(int argc, char *argv[]) {
    (void)argc; (void)argv;

    test_cpu_main();
    test_6309_main();
    test_bus_main();
    test_pia_main();
    test_sam_main();
    test_loader_main();
    test_fdc_main();
    test_romfind_main();
    test_cassette_main();
    test_disasm_main();
    test_sound_main();
    test_coco_main();
    test_state_main();
    test_printer_main();
    test_keyboard_main();
    test_throttle_main();
}
