#ifndef PMM_H
#define PMM_H

#include <stddef.h>

#define HEAP_START 0x00500000
#define HEAP_SIZE  0x1F000000

void malloc_init(void);
void* malloc(size_t size);
void free(void *ptr);

#endif
