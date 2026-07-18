#include "serial.h"
#include "io.h"

// Polled 16550 UART driver on COM1. Write-only (debug output) - no RX
// handling, no interrupts. This is deliberately the first driver written in
// the overnight build-out: every phase after this one becomes debuggable via
// this log (poll scripts/qemu-test.sh's serial.log for a breadcrumb) instead
// of "the screen froze, no idea why."
#define COM1 0x3F8

void serial_init(void) {
    outb(COM1 + 1, 0x00); // disable all interrupts
    outb(COM1 + 3, 0x80); // enable DLAB (set baud rate divisor)
    outb(COM1 + 0, 0x03); // divisor low byte: 38400 baud
    outb(COM1 + 1, 0x00); // divisor high byte
    outb(COM1 + 3, 0x03); // 8 bits, no parity, one stop bit, DLAB off
    outb(COM1 + 2, 0xC7); // enable FIFO, clear them, 14-byte threshold
    outb(COM1 + 4, 0x03); // RTS/DSR set, no IRQ routing (polled only)
}

static int transmit_empty(void) {
    return inb(COM1 + 5) & 0x20;
}

void serial_write_char(char c) {
    if (c == '\n') {
        while (!transmit_empty());
        outb(COM1, '\r');
    }
    while (!transmit_empty());
    outb(COM1, c);
}

void serial_write_string(const char *str) {
    while (*str) {
        serial_write_char(*str++);
    }
}

void serial_write_hex(uint32_t n) {
    const char hex[] = "0123456789ABCDEF";
    serial_write_string("0x");
    for (int i = 28; i >= 0; i -= 4) {
        serial_write_char(hex[(n >> i) & 0xF]);
    }
}

void serial_write_dec(uint32_t n) {
    if (n == 0) {
        serial_write_char('0');
        return;
    }

    char buf[16];
    int i = 0;
    while (n > 0) {
        buf[i++] = '0' + (n % 10);
        n /= 10;
    }

    while (i > 0) {
        serial_write_char(buf[--i]);
    }
}
