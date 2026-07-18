#ifndef DISK_H
#define DISK_H

#include <stdint.h>

// Returns 0 on success, -1 if the ATA controller reports an error (ERR/DF).
int disk_read_sector(uint32_t lba, void *buffer);
int disk_write_sector(uint32_t lba, const void *buffer);

#endif
