#include <stdio.h>
#include "uart.h"

#ifdef _WIN32
#include <conio.h>
#include <windows.h>
#else
#include <unistd.h>
#include <fcntl.h>
#include <termios.h>
#include <sys/select.h>
#endif

static bool uart_char_available(void) {
#ifdef _WIN32
    return _kbhit() != 0;
#else
    struct timeval tv = {0, 0};
    fd_set fds;
    FD_ZERO(&fds);
    FD_SET(STDIN_FILENO, &fds);
    return select(1, &fds, NULL, NULL, &tv) > 0;
#endif
}

static uint8_t uart_read_char(void) {
#ifdef _WIN32
    return (uint8_t)_getch();
#else
    uint8_t c;
    if (read(STDIN_FILENO, &c, 1) == 1)
        return c;
    return 0;
#endif
}

static uint8_t uart_device_read(void *ctx, uint16_t addr) {
    uart_t *uart = (uart_t *)ctx;
    uint16_t reg = addr - uart->base_addr;

    switch (reg) {
    case UART_DATA:
        uart->rx_ready = false;
        return uart->rx_data;
    case UART_STATUS: {
        uint8_t status = 0x02; /* TX always ready */
        if (uart_char_available()) {
            uart->rx_data = uart_read_char();
            uart->rx_ready = true;
        }
        if (uart->rx_ready)
            status |= 0x01;
        return status;
    }
    default:
        return 0;
    }
}

static void uart_device_write(void *ctx, uint16_t addr, uint8_t val) {
    uart_t *uart = (uart_t *)ctx;
    uint16_t reg = addr - uart->base_addr;

    switch (reg) {
    case UART_DATA:
        putchar(val);
        fflush(stdout);
        break;
    default:
        break;
    }
}

void uart_init(uart_t *uart, bus_t *bus, uint16_t base_addr) {
    uart->base_addr = base_addr;
    uart->rx_data = 0;
    uart->rx_ready = false;
    bus_register_device(bus, base_addr, (uint16_t)(base_addr + 1),
                        uart, uart_device_read, uart_device_write);
}
