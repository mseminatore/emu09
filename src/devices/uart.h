#ifndef UART_H
#define UART_H

#include <stdint.h>
#include "bus.h"

#define UART_DEFAULT_BASE  0xFF00

/* UART registers (offsets from base) */
#define UART_DATA    0x00   /* read: RX data, write: TX data */
#define UART_STATUS  0x01   /* bit 0: RX ready, bit 1: TX ready */

typedef struct {
    uint16_t base_addr;
    uint8_t  rx_data;
    bool     rx_ready;
} uart_t;

void uart_init(uart_t *uart, bus_t *bus, uint16_t base_addr);

#endif /* UART_H */
