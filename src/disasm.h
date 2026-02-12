#ifndef DISASM_H
#define DISASM_H

#include <stdint.h>
#include "bus.h"

/* Disassemble one instruction at addr.
   Writes mnemonic to buf (buf_size chars max).
   Returns the number of bytes consumed. */
int disasm_instruction(bus_t *bus, uint16_t addr, char *buf, int buf_size);

#endif /* DISASM_H */
