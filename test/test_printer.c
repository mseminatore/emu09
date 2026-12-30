#include <stdio.h>
#include <string.h>
#include "test.h"
#include "devices/printer.h"

#define OUT_FILE "test_printer.txt"

static printer_t prn;
static uint64_t now;

/* Send characters. `speed` stretches the timing, as programs are never exact;
 * `stop` is the number of stop bits, or longer pauses. */
static void send(const char *text, size_t len, int baud, double speed, double stop) {
    double bit = 895000.0 / baud * speed, t = (double)now;
    for (size_t c = 0; c < len; c++) {
        unsigned bits = (unsigned)(uint8_t)text[c] << 1; /* start bit 0 */
        for (int i = 0; i < 9; i++) {
            printer_set_line(&prn, (bits >> i) & 1, (uint64_t)t);
            t += bit;
        }
        printer_set_line(&prn, true, (uint64_t)t);
        t += bit * stop;
    }
    now = (uint64_t)t;
}

static void start(void) {
    remove(OUT_FILE);
    printer_init(&prn);
    now = 1000000;
    printer_open(&prn, OUT_FILE);
}

/* Stop, and compare what was printed */
static bool printed(const char *expected, size_t len) {
    char got[512];
    now += 100000;
    printer_tick(&prn, now);
    printer_close(&prn);
    FILE *f = fopen(OUT_FILE, "rb");
    size_t n = f ? fread(got, 1, sizeof(got), f) : 0;
    if (f) fclose(f);
    remove(OUT_FILE);
    return n == len && memcmp(got, expected, len) == 0;
}

static bool prints(const char *text, int baud, double speed, double stop) {
    start();
    send(text, strlen(text), baud, speed, stop);
    return printed(text, strlen(text));
}

void test_printer_main(void) {
    static const char text[] = "10 PRINT \"HELLO, 0123456789 <UUU> ~wf3\"";
    char all[254];

    MODULE("Printer");
    SUITE("Baud rates");
    TESTEX("600 baud", prints(text, 600, 1.0, 1));
    TESTEX("1200 baud", prints(text, 1200, 1.0, 1));
    TESTEX("2400 baud", prints(text, 2400, 1.0, 1));
    TESTEX("4800 baud", prints(text, 4800, 1.0, 1));
    TESTEX("9600 baud", prints(text, 9600, 1.0, 1));
    TESTEX("5 percent slow", prints(text, 600, 1.05, 1));
    TESTEX("5 percent fast", prints(text, 600, 0.95, 1));
    TESTEX("Two stop bits", prints(text, 1200, 1.0, 2));
    TESTEX("Pauses between characters", prints(text, 1200, 1.0, 37.3));
    TESTEX("840 baud, as NitrOS-9 for the 6309 sends", prints(text, 840, 1.0, 5));
    TESTEX("300 baud", prints("HELLO", 300, 1.0, 1));

    start();
    send(text, strlen(text), 600, 1.0, 1);
    send("+", 1, 600, 1.0, 50);
    send(text, strlen(text), 2400, 1.0, 1);
    char both[128];
    snprintf(both, sizeof(both), "%s+%s", text, text);
    TESTEX("A higher rate from one line to the next", printed(both, strlen(both)));

    start();
    send(text, strlen(text), 4800, 1.0, 1);
    send("+", 1, 4800, 1.0, 3000);
    printer_tick(&prn, now);
    send(text, strlen(text), 600, 1.0, 1);
    TESTEX("A lower rate after a pause", printed(both, strlen(both)));

    SUITE("Characters");
    size_t n = 0;
    for (int c = 0; c < 256; c++)
        if (c != '\r' && c != '\n')
            all[n++] = (char)c;
    start();
    send(all, n, 600, 1.0, 1);
    TESTEX("All codes at 600 baud", printed(all, n));
    start();
    send("\x55", 1, 4800, 1.0, 1);
    send(all, n, 4800, 1.0, 1);
    now += 100000;
    printer_tick(&prn, now);
    TESTEX("All codes at 4800 baud", ftell(prn.fp) == (long)n + 1);
    printer_close(&prn);

    start();
    send("A\rB\r\nC\nD\r\r", 10, 600, 1.0, 1);
    TESTEX("CR and CR LF end a line", printed("A\nB\nC\nD\n\n", 9));

    SUITE("Printer file");
    start();
    send("A", 1, 600, 1.0, 1);
    now += 100000;
    printer_tick(&prn, now);
    printer_close(&prn);
    printer_open(&prn, OUT_FILE);
    printer_resync(&prn, true, now);
    send("B", 1, 600, 1.0, 1);
    TESTEX("New text is added at the end", printed("AB", 2));
    TESTEX("Unusable file name", !printer_open(&prn, "test_missing/x.txt"));

    start();
    for (int i = 0; i < 2000; i++) {   /* sound on the same port */
        printer_set_line(&prn, i & 1, now);
        now += 20;
    }
    now += 100000;
    printer_set_line(&prn, true, now);
    now += 100000;
    printer_tick(&prn, now);
    TESTEX("Fast noise is not text", ftell(prn.fp) == 0);
    send("OK", 2, 600, 1.0, 1);
    TESTEX("and text after it is fine", printed("OK", 2));
}
