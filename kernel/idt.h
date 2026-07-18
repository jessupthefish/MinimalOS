#ifndef IDT_H
#define IDT_H

#include <stdint.h>

// Register snapshot passed to isr_handler by kernel/isr.asm's common stub.
// This kernel runs entirely in ring 0 with no privilege-level transitions,
// so the CPU never pushes SS:ESP on an interrupt - deliberately omitted
// here (a struct copied from a ring-3-aware tutorial would misalign eip/cs/
// eflags by two fields).
typedef struct registers {
    uint32_t ds;
    uint32_t edi, esi, ebp, esp_dummy, ebx, edx, ecx, eax;
    uint32_t int_no, err_code;
    uint32_t eip, cs, eflags;
} registers_t;

void idt_init(void);

#endif
