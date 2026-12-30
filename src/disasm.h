#ifndef DISASM_H
#define DISASM_H

#include <stdbool.h>
#include <stdint.h>
#include "bus.h"

/* Disassemble one instruction at addr, for the 6809 or the 6309.
   Writes mnemonic to buf (buf_size chars max).
   Returns the number of bytes consumed. */
int disasm_instruction(bus_t *bus, bool is_6309, uint16_t addr, char *buf, int buf_size);

#endif /* DISASM_H */
