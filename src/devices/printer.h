#ifndef PRINTER_H
#define PRINTER_H

#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>

/*
 * A printer on the CoCo's serial port, which prints to a file.
 *
 * The CoCo has no serial chip: programs time each bit themselves on PIA1 PA1. The
 * characters (8 data bits, no parity) are worked out from that signal, so any
 * program can print. So is the length of a bit: any rate from 300 to 9600 baud
 * works, also odd ones. NitrOS-9 for the 6309 sends at 840 baud instead of 600.
 */

#define PRINTER_MAX_PULSES 64  /* several characters, until the rate is clear */

typedef struct {
    FILE    *fp;               /* NULL without a printer */
    bool     after_cr;         /* the last character was a carriage return */

    double   bit;              /* CPU cycles per bit, or 0 if not known */
    bool     high;             /* level of the line; high when idle */
    uint64_t last_edge;        /* CPU cycle when it last changed */
    uint32_t pulses[PRINTER_MAX_PULSES]; /* CPU cycles low, high, low... since a start bit */
    int      pulse_count;
    bool     receiving;        /* a start bit has begun */
} printer_t;

void printer_init(printer_t *prn);

/* Adds to the file if it exists */
bool printer_open(printer_t *prn, const char *filename);
void printer_close(printer_t *prn);

/* The program set the serial output line */
void printer_set_line(printer_t *prn, bool high, uint64_t cycles);

/* Finish the last character when nothing follows it. Call now and then. */
void printer_tick(printer_t *prn, uint64_t cycles);

/* Start afresh, after the time has jumped */
void printer_resync(printer_t *prn, bool high, uint64_t cycles);

#endif /* PRINTER_H */
