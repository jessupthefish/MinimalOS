#include <stdint.h>
#include "pmm.h"

typedef struct mem_block {
    size_t size;
    struct mem_block *next;
    int free;
} mem_block_t;

static mem_block_t *heap_start = NULL;

// The free-list is shared, unsynchronized global state. Now that Phase 7
// makes real preemption possible, every function that walks or mutates it
// needs to be atomic w.r.t. a timer-IRQ-triggered task switch landing
// mid-traversal - a plain cli/sti pair around each function body is a
// coarse but correct lock for a single-CPU kernel like this one (no need to
// save/restore the previous IF state; these functions are never called with
// interrupts already disabled anywhere in this codebase).

void malloc_init(void) {
    asm volatile("cli");
    heap_start = (mem_block_t*)HEAP_START;
    heap_start->size = HEAP_SIZE - sizeof(mem_block_t);
    heap_start->next = NULL;
    heap_start->free = 1;
    asm volatile("sti");
}

void* malloc(size_t size) {
    if (!heap_start) malloc_init();
    size = (size + 15) & ~15;

    asm volatile("cli");
    mem_block_t *current = heap_start;
    while (current) {
        if (current->free && current->size >= size) {
            if (current->size >= size + sizeof(mem_block_t) + 64) {
                mem_block_t *new_block = (mem_block_t*)((uint8_t*)current + sizeof(mem_block_t) + size);
                new_block->size = current->size - size - sizeof(mem_block_t);
                new_block->next = current->next;
                new_block->free = 1;

                current->size = size;
                current->next = new_block;
            }

            current->free = 0;
            asm volatile("sti");
            return (void*)((uint8_t*)current + sizeof(mem_block_t));
        }
        current = current->next;
    }
    asm volatile("sti");
    return NULL;
}

void free(void *ptr) {
    if (!ptr) return;

    asm volatile("cli");
    mem_block_t *block = (mem_block_t*)((uint8_t*)ptr - sizeof(mem_block_t));
    block->free = 1;

    // Coalesce with next block if also free.
    if (block->next && block->next->free) {
        block->size += sizeof(mem_block_t) + block->next->size;
        block->next = block->next->next;
    }

    // Coalesce with previous block if also free. This is a singly-linked
    // list (no prev pointer), so find it by scanning from the start - free()
    // isn't hot-path enough in this kernel to justify a doubly-linked list
    // just to make this O(1). Previously this only coalesced forward, which
    // could leave the heap needlessly fragmented after a free/alloc/free
    // pattern; fixed while already touching this function for the locking.
    mem_block_t *prev = NULL;
    for (mem_block_t *cur = heap_start; cur && cur != block; cur = cur->next) {
        prev = cur;
    }
    if (prev && prev->free) {
        prev->size += sizeof(mem_block_t) + block->size;
        prev->next = block->next;
    }
    asm volatile("sti");
}
