#include "test.h"

/* Forward declarations for each test module */
void test_cpu_main(void);
void test_bus_main(void);
void test_pia_main(void);
void test_sam_main(void);
void test_loader_main(void);
void test_fdc_main(void);

void test_main(int argc, char *argv[]) {
    (void)argc; (void)argv;

    test_cpu_main();
    test_bus_main();
    test_pia_main();
    test_sam_main();
    test_loader_main();
    test_fdc_main();
}
