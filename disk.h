#ifndef DISK_H
#define DISK_H

#include <stdint.h>

#define ATA_PRIMARY_IO 0x1F0
#define ATA_DATA       0x00
#define ATA_STATUS     0x07
#define ATA_COMMAND    0x07
#define ATA_CMD_READ_PIO 0x20

static inline void outb(uint16_t port, uint8_t value) {
    asm volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

static inline uint8_t inb(uint16_t port) {
    uint8_t value;
    asm volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static inline void inw_string(uint16_t port, void *addr, uint32_t count) {
    asm volatile("rep insw" : "+D"(addr), "+c"(count) : "d"(port) : "memory");
}

// Returns 0 on success, -1 if the ATA controller reports an error (ERR/DF).
int disk_read_sector(uint32_t lba, void *buffer) {
    while (inb(ATA_PRIMARY_IO + ATA_STATUS) & 0x80);
    outb(ATA_PRIMARY_IO + 0x06, 0xE0 | ((lba >> 24) & 0x0F));
    outb(ATA_PRIMARY_IO + 0x02, 1);
    outb(ATA_PRIMARY_IO + 0x03, (uint8_t)lba);
    outb(ATA_PRIMARY_IO + 0x04, (uint8_t)(lba >> 8));
    outb(ATA_PRIMARY_IO + 0x05, (uint8_t)(lba >> 16));
    outb(ATA_PRIMARY_IO + ATA_COMMAND, ATA_CMD_READ_PIO);

    uint8_t status;
    while ((status = inb(ATA_PRIMARY_IO + ATA_STATUS)) & 0x80);
    if (status & 0x21) { // ERR (bit 0) or DF (bit 5)
        return -1;
    }
    while (!(inb(ATA_PRIMARY_IO + ATA_STATUS) & 0x08));

    inw_string(ATA_PRIMARY_IO + ATA_DATA, buffer, 256);
    return 0;
}

#endif
