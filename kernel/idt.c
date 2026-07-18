#include <stdint.h>
#include <stddef.h>
#include "idt.h"
#include "panic.h"
#include "../drivers/serial.h"
#include "../drivers/vga_text.h"

typedef struct idt_entry {
    uint16_t base_lo;
    uint16_t sel;
    uint8_t  always0;
    uint8_t  flags;
    uint16_t base_hi;
} __attribute__((packed)) idt_entry_t;

typedef struct idt_ptr {
    uint16_t limit;
    uint32_t base;
} __attribute__((packed)) idt_ptr_t;

static idt_entry_t idt_entries[256];
static idt_ptr_t idt_ptr;

extern void idt_flush(uint32_t);

// One stub per CPU exception vector (kernel/isr.asm).
extern void isr0(void);  extern void isr1(void);  extern void isr2(void);  extern void isr3(void);
extern void isr4(void);  extern void isr5(void);  extern void isr6(void);  extern void isr7(void);
extern void isr8(void);  extern void isr9(void);  extern void isr10(void); extern void isr11(void);
extern void isr12(void); extern void isr13(void); extern void isr14(void); extern void isr15(void);
extern void isr16(void); extern void isr17(void); extern void isr18(void); extern void isr19(void);
extern void isr20(void); extern void isr21(void); extern void isr22(void); extern void isr23(void);
extern void isr24(void); extern void isr25(void); extern void isr26(void); extern void isr27(void);
extern void isr28(void); extern void isr29(void); extern void isr30(void); extern void isr31(void);

#define KERNEL_CODE_SEL 0x08
#define IDT_FLAG_INT32  0x8E // present, ring0, 32-bit interrupt gate

static void idt_set_gate(uint8_t num, uint32_t base, uint16_t sel, uint8_t flags) {
    idt_entries[num].base_lo = base & 0xFFFF;
    idt_entries[num].base_hi = (base >> 16) & 0xFFFF;
    idt_entries[num].sel = sel;
    idt_entries[num].always0 = 0;
    idt_entries[num].flags = flags;
}

// Lets kernel/irq.c install gates 32-47 without exposing idt_entries/
// idt_set_gate's signature (sel/flags) to callers outside this file - IRQ
// gates always use the same kernel code selector and 32-bit interrupt-gate
// flags as the exception gates below.
void idt_set_gate_irq(uint8_t num, uint32_t base) {
    idt_set_gate(num, base, KERNEL_CODE_SEL, IDT_FLAG_INT32);
}

void idt_init(void) {
    idt_ptr.limit = sizeof(idt_entries) - 1;
    idt_ptr.base = (uint32_t)&idt_entries;

    for (int i = 0; i < 256; i++) {
        idt_entries[i].base_lo = 0;
        idt_entries[i].base_hi = 0;
        idt_entries[i].sel = 0;
        idt_entries[i].always0 = 0;
        idt_entries[i].flags = 0; // not present - unhandled vectors triple-fault
                                  // loudly rather than silently, until a later
                                  // phase gives them real handlers
    }

    idt_set_gate(0,  (uint32_t)isr0,  KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(1,  (uint32_t)isr1,  KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(2,  (uint32_t)isr2,  KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(3,  (uint32_t)isr3,  KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(4,  (uint32_t)isr4,  KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(5,  (uint32_t)isr5,  KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(6,  (uint32_t)isr6,  KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(7,  (uint32_t)isr7,  KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(8,  (uint32_t)isr8,  KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(9,  (uint32_t)isr9,  KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(10, (uint32_t)isr10, KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(11, (uint32_t)isr11, KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(12, (uint32_t)isr12, KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(13, (uint32_t)isr13, KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(14, (uint32_t)isr14, KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(15, (uint32_t)isr15, KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(16, (uint32_t)isr16, KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(17, (uint32_t)isr17, KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(18, (uint32_t)isr18, KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(19, (uint32_t)isr19, KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(20, (uint32_t)isr20, KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(21, (uint32_t)isr21, KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(22, (uint32_t)isr22, KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(23, (uint32_t)isr23, KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(24, (uint32_t)isr24, KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(25, (uint32_t)isr25, KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(26, (uint32_t)isr26, KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(27, (uint32_t)isr27, KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(28, (uint32_t)isr28, KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(29, (uint32_t)isr29, KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(30, (uint32_t)isr30, KERNEL_CODE_SEL, IDT_FLAG_INT32);
    idt_set_gate(31, (uint32_t)isr31, KERNEL_CODE_SEL, IDT_FLAG_INT32);

    idt_flush((uint32_t)&idt_ptr);
}

static const char *exception_name(uint32_t int_no) {
    static const char *names[32] = {
        "Divide-by-zero", "Debug", "Non-maskable Interrupt", "Breakpoint",
        "Overflow", "Bound Range Exceeded", "Invalid Opcode", "Device Not Available",
        "Double Fault", "Coprocessor Segment Overrun", "Invalid TSS", "Segment Not Present",
        "Stack-Segment Fault", "General Protection Fault", "Page Fault", "Reserved",
        "x87 FPU Error", "Alignment Check", "Machine Check", "SIMD FP Exception",
        "Virtualization Exception", "Reserved", "Reserved", "Reserved",
        "Reserved", "Reserved", "Reserved", "Reserved",
        "Reserved", "Reserved", "Security Exception", "Reserved"
    };
    if (int_no < 32) return names[int_no];
    return "Unknown";
}

// Called from kernel/isr.asm's common stub. No recovery for any exception
// yet - just report clearly (serial + VGA) and halt, instead of the silent
// freeze/reset a triple fault produced before this phase existed.
void isr_handler(registers_t *regs) {
    serial_write_string("\n*** EXCEPTION ");
    serial_write_dec(regs->int_no);
    serial_write_string(": ");
    serial_write_string(exception_name(regs->int_no));
    serial_write_string(" ***\n");
    serial_write_string("  error_code="); serial_write_hex(regs->err_code);
    serial_write_string("  eip="); serial_write_hex(regs->eip);
    serial_write_string("  cs="); serial_write_hex(regs->cs);
    serial_write_string("\n  eflags="); serial_write_hex(regs->eflags);

    if (regs->int_no == 14) { // page fault: CR2 holds the faulting address
        uint32_t cr2;
        asm volatile("mov %%cr2, %0" : "=r"(cr2));
        serial_write_string("  cr2="); serial_write_hex(cr2);
    }
    serial_write_string("\n");

    print_string("\n*** EXCEPTION ");
    print_dec(regs->int_no);
    print_string(": ");
    print_string(exception_name(regs->int_no));
    print_string(" ***\n");
    print_string("  eip="); print_hex(regs->eip);
    print_string("  err="); print_hex(regs->err_code);
    print_string("\n");

    panic("unhandled CPU exception");
}
