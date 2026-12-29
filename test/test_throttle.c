#include "test.h"
#include "throttle.h"

void test_throttle_main(void) {
    MODULE("Throttle");

    SUITE("Frame timing");
    throttle_t t = {0};
    uint64_t start = throttle_now_us();
    for (int i = 0; i <= 12; i++) /* the first call returns at once */
        throttle_wait(&t, 16667);
    uint64_t elapsed = throttle_now_us() - start;
    TESTEX("12 frames take at least 0.2 seconds", elapsed >= 195000);

    t.next_us = throttle_now_us() - 5000000; /* as after a stop in the monitor */
    throttle_wait(&t, 16667);
    TESTEX("A long stop is not caught up", t.next_us > throttle_now_us());
}
