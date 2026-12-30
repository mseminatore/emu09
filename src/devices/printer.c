#include <string.h>
#include "printer.h"

#define CPU_HZ 895000

#define PAUSE_CYCLES (CPU_HZ / 2)  /* the program may have changed the rate after this */

/* Limits for the length of a bit, with some tolerance */
#define MIN_BIT (CPU_HZ / 9600 * 0.7)
#define MAX_BIT (CPU_HZ / 300 * 1.4)

void printer_init(printer_t *prn) {
    memset(prn, 0, sizeof(*prn));
    prn->high = true;
}

bool printer_open(printer_t *prn, const char *filename) {
    FILE *fp = fopen(filename, "ab");
    if (!fp) {
        fprintf(stderr, "Printer: cannot write to '%s'\n", filename);
        return false;
    }
    printer_close(prn);
    prn->fp = fp;
    printf("Printer: printing to '%s'\n", filename);
    return true;
}

void printer_close(printer_t *prn) {
    if (prn->fp)
        fclose(prn->fp);
    prn->fp = NULL;
    prn->after_cr = false;
    prn->receiving = false;
}

/* The CoCo ends lines with CR, some programs with CR and LF */
static void print_char(printer_t *prn, uint8_t c) {
    if (c == '\r')
        fputc('\n', prn->fp);
    else if (c != '\n' || !prn->after_cr)
        fputc(c, prn->fp);
    prn->after_cr = (c == '\r');
    fflush(prn->fp);
}

static void drop_pulses(printer_t *prn, int count) {
    prn->pulse_count -= count;
    memmove(prn->pulses, prn->pulses + count, (size_t)prn->pulse_count * sizeof(prn->pulses[0]));
}

static void stop_receiving(printer_t *prn) {
    prn->pulse_count = 0;
    prn->receiving = false;
}

/* Take the shortest pulses for single bits. Hardly any character is without one.
 * If there is none yet, all bits seem longer than they are, and the character
 * seems incomplete until one comes. */
static double estimate_bit(const printer_t *prn) {
    uint32_t shortest = UINT32_MAX;
    for (int i = 0; i < prn->pulse_count; i++)
        if (prn->pulses[i] < shortest)
            shortest = prn->pulses[i];
    double sum = 0;
    int count = 0;
    for (int i = 0; i < prn->pulse_count; i++) {
        if (prn->pulses[i] < shortest * 1.4) {
            sum += prn->pulses[i];
            count++;
        }
    }
    return sum / count;
}

typedef enum { CHAR_INCOMPLETE, CHAR_DONE, CHAR_BAD } char_status_t;

/* Take one character from the pulses. Each is a whole number of bits, so timing
 * errors don't add up. */
static char_status_t take_char(printer_t *prn) {
    double bit = prn->bit > 0 ? prn->bit : estimate_bit(prn);
    double time = 0;
    unsigned bits = 0;
    int pos = 0;

    for (int i = 0; i < prn->pulse_count; i++) {
        bool high = (i & 1) != 0;
        double length = prn->pulses[i] / bit + 0.5;
        int count = length < 1 ? 1 : length > 20 ? 20 : (int)length;
        for (int n = 0; n < count && pos + n < 10; n++)
            bits |= (unsigned)high << (pos + n);
        if (pos + count < 10) {
            pos += count;
            time += prn->pulses[i];
            continue;
        }
        if (!high || bit > MAX_BIT) /* no stop bit */
            return CHAR_BAD;
        print_char(prn, (uint8_t)(bits >> 1)); /* between the start and stop bits */
        prn->bit = time / pos; /* without the last pulse, as there may be a pause in it */
        drop_pulses(prn, i + 1);
        return CHAR_DONE;
    }
    return CHAR_INCOMPLETE;
}

static void take_chars(printer_t *prn) {
    while (prn->pulse_count > 0) {
        char_status_t status = take_char(prn);
        if (status == CHAR_INCOMPLETE)
            return;
        if (status == CHAR_BAD) {
            if (prn->bit > 0)
                prn->bit = 0; /* the rate has changed: try again */
            else
                stop_receiving(prn); /* not a character at all */
        }
    }
}

void printer_set_line(printer_t *prn, bool high, uint64_t cycles) {
    if (!prn->fp || high == prn->high)
        return;
    uint64_t length = cycles - prn->last_edge;
    if (length > PAUSE_CYCLES)
        prn->bit = 0;
    prn->last_edge = cycles;
    prn->high = high;

    if (prn->receiving) {
        uint32_t pulse = length > UINT32_MAX ? UINT32_MAX : (uint32_t)length;
        if (pulse < prn->bit * 0.7)
            prn->bit = 0; /* the rate is higher now */
        if (pulse < MIN_BIT || prn->pulse_count == PRINTER_MAX_PULSES) {
            /* Not serial data; perhaps sound, which uses the same port */
            prn->bit = 0;
            stop_receiving(prn);
        } else {
            prn->pulses[prn->pulse_count++] = pulse;
            take_chars(prn);
        }
    }
    if (!high && !prn->receiving) {
        prn->receiving = true; /* start bit */
        prn->pulse_count = 0;
    }
}

void printer_tick(printer_t *prn, uint64_t cycles) {
    if (!prn->fp || !prn->receiving || !prn->high || prn->pulse_count == 0)
        return;
    uint64_t idle = cycles - prn->last_edge;
    double bit = prn->bit > 0 ? prn->bit : estimate_bit(prn);
    if (idle < bit * 10)
        return;
    if (prn->pulse_count < PRINTER_MAX_PULSES)
        prn->pulses[prn->pulse_count++] = (uint32_t)(idle > UINT32_MAX ? UINT32_MAX : idle);
    take_chars(prn);
    stop_receiving(prn);
}

void printer_resync(printer_t *prn, bool high, uint64_t cycles) {
    prn->high = high;
    prn->last_edge = cycles;
    prn->bit = 0;
    stop_receiving(prn);
}
