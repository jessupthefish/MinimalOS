#ifndef DISK_H
#define DISK_H

#include <stdint.h>

/* ATA PIO block driver, primary channel.
 *
 * The original version issued one READ SECTORS command per 512 bytes. Loading
 * the 58 MB model that way costs ~118,800 separate commands, and the per-command
 * overhead (drive select, four LBA writes, command write, BSY poll) dominates
 * the actual data transfer. READ SECTORS accepts a count of up to 256, so a
 * bulk read amortises that overhead across the whole transfer.
 *
 * The waits here are also stricter than before. The old code tested DRQ without
 * first waiting for BSY to clear, and never checked ERR or DF. Status read back
 * immediately after a command write is stale on real silicon, so the old
 * sequence worked only under emulation.
 */

#define ATA_PRIMARY_IO   0x1F0
#define ATA_DATA         0x00
#define ATA_SECCOUNT     0x02
#define ATA_LBA_LOW      0x03
#define ATA_LBA_MID      0x04
#define ATA_LBA_HIGH     0x05
#define ATA_DRIVE        0x06
#define ATA_STATUS       0x07
#define ATA_COMMAND      0x07
#define ATA_ALT_STATUS   0x3F6      /* reading this does not clear the IRQ */

#define ATA_CMD_READ_PIO 0x20

#define ATA_SR_BSY  0x80
#define ATA_SR_DRQ  0x08
#define ATA_SR_DF   0x20
#define ATA_SR_ERR  0x01

/* Bounded so a drive that never asserts DRQ fails instead of wedging the
 * machine. Polled PIO with no timeout is a hang, not an error. */
#define ATA_TIMEOUT 20000000u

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

/* ~400 ns settle after a drive select. Four alt-status reads is the
 * conventional way to spend it without a calibrated delay loop. */
static inline void ata_delay_400ns(void) {
    inb(ATA_ALT_STATUS);
    inb(ATA_ALT_STATUS);
    inb(ATA_ALT_STATUS);
    inb(ATA_ALT_STATUS);
}

/* Wait until the drive is ready to hand over a sector.
 * Returns 0 on success, -1 on error or timeout. */
static int ata_wait_drq(void) {
    uint32_t spins = ATA_TIMEOUT;

    while (spins--) {
        uint8_t st = inb(ATA_PRIMARY_IO + ATA_STATUS);

        if (st & (ATA_SR_ERR | ATA_SR_DF))
            return -1;
        if (!(st & ATA_SR_BSY) && (st & ATA_SR_DRQ))
            return 0;
    }
    return -1;
}

static int ata_wait_not_busy(void) {
    uint32_t spins = ATA_TIMEOUT;

    while (spins--) {
        if (!(inb(ATA_PRIMARY_IO + ATA_STATUS) & ATA_SR_BSY))
            return 0;
    }
    return -1;
}

/* Read up to 256 contiguous sectors with a single command.
 * count == 0 is the ATA encoding for 256. Returns 0 on success. */
int disk_read_sectors(uint32_t lba, uint8_t count, void *buffer) {
    uint8_t *dst = (uint8_t *)buffer;
    uint32_t sectors = (count == 0) ? 256u : (uint32_t)count;
    uint32_t i;

    if (ata_wait_not_busy() != 0)
        return -1;

    outb(ATA_PRIMARY_IO + ATA_DRIVE, (uint8_t)(0xE0 | ((lba >> 24) & 0x0F)));
    ata_delay_400ns();

    outb(ATA_PRIMARY_IO + ATA_SECCOUNT, count);
    outb(ATA_PRIMARY_IO + ATA_LBA_LOW,  (uint8_t)lba);
    outb(ATA_PRIMARY_IO + ATA_LBA_MID,  (uint8_t)(lba >> 8));
    outb(ATA_PRIMARY_IO + ATA_LBA_HIGH, (uint8_t)(lba >> 16));
    outb(ATA_PRIMARY_IO + ATA_COMMAND,  ATA_CMD_READ_PIO);

    /* One DRQ handshake per sector, but only one command for all of them. */
    for (i = 0; i < sectors; i++) {
        if (ata_wait_drq() != 0)
            return -1;
        inw_string(ATA_PRIMARY_IO + ATA_DATA, dst, 256);
        dst += 512;
    }

    return 0;
}

void disk_read_sector(uint32_t lba, void *buffer) {
    disk_read_sectors(lba, 1, buffer);
}

#endif
