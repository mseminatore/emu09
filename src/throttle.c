#include "throttle.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

/* Give up on catching up when further behind than this, for example after a
 * stop in the monitor */
#define MAX_LAG_US 100000

#ifdef _WIN32
uint64_t throttle_now_us(void) {
    LARGE_INTEGER count, freq;
    QueryPerformanceCounter(&count);
    QueryPerformanceFrequency(&freq);
    uint64_t c = (uint64_t)count.QuadPart, f = (uint64_t)freq.QuadPart;
    return c / f * 1000000 + c % f * 1000000 / f;
}

static void sleep_us(uint64_t us) {
    Sleep((DWORD)((us + 999) / 1000));
}
#else
uint64_t throttle_now_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000 + (uint64_t)ts.tv_nsec / 1000;
}

static void sleep_us(uint64_t us) {
    struct timespec ts = { (time_t)(us / 1000000), (long)(us % 1000000) * 1000 };
    nanosleep(&ts, NULL); /* Ctrl+C cuts this short, which is what we want */
}
#endif

void throttle_wait(throttle_t *throttle, unsigned frame_rate) {
    uint64_t now = throttle_now_us();

    if (throttle->next_us == 0 || now > throttle->next_us + MAX_LAG_US)
        throttle->next_us = now;
    else if (now < throttle->next_us)
        sleep_us(throttle->next_us - now);

    throttle->next_us += 1000000 / frame_rate;
}
