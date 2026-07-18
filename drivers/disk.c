#include "disk.h"
#include "io.h"

#define ATA_PRIMARY_IO 0x1F0
#define ATA_DATA       0x00
#define ATA_STATUS     0x07
#define ATA_COMMAND    0x07
#define ATA_CMD_READ_PIO   0x20
#define ATA_CMD_WRITE_PIO  0x30
#define ATA_CMD_CACHE_FLUSH 0xE7

int disk_read_sector(uint32_t lba, void *buffer) {
    // The ATA PIO command/status/data port sequence below is not reentrant -
    // two tasks reading concurrently (now possible post-Phase-7 preemption)
    // would interleave their port writes and corrupt both transfers. cli for
    // the whole function is a coarse lock (it also stalls the timer/
    // scheduler for the duration of a read), but the plan calls this out as
    // the correct choice for a single-CPU kernel with polled PIO and no
    // blocking/wait-queue primitive yet - not a shortcut.
    asm volatile("cli");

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
        asm volatile("sti");
        return -1;
    }
    while (!(inb(ATA_PRIMARY_IO + ATA_STATUS) & 0x08));

    inw_string(ATA_PRIMARY_IO + ATA_DATA, buffer, 256);
    asm volatile("sti");
    return 0;
}

// Mirrors disk_read_sector's structure. Ends with a CACHE FLUSH command so
// writes are actually committed rather than sitting in the drive's write
// cache - matters for persistence testing across QEMU restarts (rebuilding
// wipes os.img, so the only way to prove a write survived is relaunching
// QEMU against the same image without rebuilding).
int disk_write_sector(uint32_t lba, const void *buffer) {
    asm volatile("cli");

    while (inb(ATA_PRIMARY_IO + ATA_STATUS) & 0x80);
    outb(ATA_PRIMARY_IO + 0x06, 0xE0 | ((lba >> 24) & 0x0F));
    outb(ATA_PRIMARY_IO + 0x02, 1);
    outb(ATA_PRIMARY_IO + 0x03, (uint8_t)lba);
    outb(ATA_PRIMARY_IO + 0x04, (uint8_t)(lba >> 8));
    outb(ATA_PRIMARY_IO + 0x05, (uint8_t)(lba >> 16));
    outb(ATA_PRIMARY_IO + ATA_COMMAND, ATA_CMD_WRITE_PIO);

    uint8_t status;
    while ((status = inb(ATA_PRIMARY_IO + ATA_STATUS)) & 0x80);
    if (status & 0x21) { // ERR (bit 0) or DF (bit 5)
        asm volatile("sti");
        return -1;
    }
    while (!(inb(ATA_PRIMARY_IO + ATA_STATUS) & 0x08));

    outw_string(ATA_PRIMARY_IO + ATA_DATA, buffer, 256);

    while ((status = inb(ATA_PRIMARY_IO + ATA_STATUS)) & 0x80);
    if (status & 0x21) {
        asm volatile("sti");
        return -1;
    }

    outb(ATA_PRIMARY_IO + ATA_COMMAND, ATA_CMD_CACHE_FLUSH);
    while (inb(ATA_PRIMARY_IO + ATA_STATUS) & 0x80);

    asm volatile("sti");
    return 0;
}
