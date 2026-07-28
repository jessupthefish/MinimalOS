/* interrupts.h -- IDT, PIC remapping, and exception reporting.
 *
 * Before this existed, any CPU fault triple-faulted and the machine silently
 * rebooted, which meant a bug produced no information at all. Installing an
 * IDT costs about a page of code and converts every fault into a register
 * dump on screen.
 *
 * The PIC also has to be remapped. On boot the 8259s deliver IRQ 0-15 to
 * interrupt vectors 8-15 and 0x70-0x77, and vectors 8-15 collide with the
 * CPU's own exception vectors. So a timer tick and a double fault arrive at
 * the same handler unless you move the IRQs out of the way, which is what
 * every OS does within the first few hundred lines.
 */

#ifndef MINIMALOS_INTERRUPTS_H
#define MINIMALOS_INTERRUPTS_H

#include <stdint.h>
#include "disk.h"   /* outb/inb */

/* Provided by kernel.c. Declared here so this header does not depend on
 * include order. */
extern void print_string(const char *str);
extern void print_dec(uint32_t n);
extern void print_hex(uint32_t n);

/* Register frame as pushed by the stubs in isr.asm. The field order matters:
 * it mirrors the stack layout exactly, lowest address first. */
typedef struct {
    uint32_t ds;
    uint32_t edi, esi, ebp, esp_dummy, ebx, edx, ecx, eax;  /* pusha */
    uint32_t int_no, err_code;
    uint32_t eip, cs, eflags, useresp, ss;                   /* pushed by CPU */
} registers_t;

struct idt_entry {
    uint16_t base_low;
    uint16_t selector;
    uint8_t  always0;
    uint8_t  flags;
    uint16_t base_high;
} __attribute__((packed));

struct idt_ptr {
    uint16_t limit;
    uint32_t base;
} __attribute__((packed));

static struct idt_entry idt[256];
static struct idt_ptr   idtp;

extern void idt_flush(uint32_t);

/* Stubs from isr.asm */
extern void isr0(void);  extern void isr1(void);  extern void isr2(void);
extern void isr3(void);  extern void isr4(void);  extern void isr5(void);
extern void isr6(void);  extern void isr7(void);  extern void isr8(void);
extern void isr9(void);  extern void isr10(void); extern void isr11(void);
extern void isr12(void); extern void isr13(void); extern void isr14(void);
extern void isr15(void); extern void isr16(void); extern void isr17(void);
extern void isr18(void); extern void isr19(void); extern void isr20(void);
extern void isr21(void); extern void isr22(void); extern void isr23(void);
extern void isr24(void); extern void isr25(void); extern void isr26(void);
extern void isr27(void); extern void isr28(void); extern void isr29(void);
extern void isr30(void); extern void isr31(void);

extern void irq0(void);  extern void irq1(void);  extern void irq2(void);
extern void irq3(void);  extern void irq4(void);  extern void irq5(void);
extern void irq6(void);  extern void irq7(void);  extern void irq8(void);
extern void irq9(void);  extern void irq10(void); extern void irq11(void);
extern void irq12(void); extern void irq13(void); extern void irq14(void);
extern void irq15(void);

/* Handlers registered per IRQ line. */
typedef void (*irq_handler_t)(registers_t *);
static irq_handler_t irq_routines[16] = { 0 };

void irq_install_handler(int irq, irq_handler_t handler)
{
    irq_routines[irq] = handler;
}

static void idt_set_gate(uint8_t num, uint32_t base, uint16_t sel, uint8_t flags)
{
    idt[num].base_low  = (uint16_t)(base & 0xFFFF);
    idt[num].base_high = (uint16_t)((base >> 16) & 0xFFFF);
    idt[num].selector  = sel;
    idt[num].always0   = 0;
    idt[num].flags     = flags;
}

/* Move the PICs off vectors 8-15 (which collide with CPU exceptions) up to
 * 32-47. This is the standard ICW1-ICW4 initialisation sequence. */
static void pic_remap(void)
{
    uint8_t mask_master = inb(0x21);
    uint8_t mask_slave  = inb(0xA1);

    outb(0x20, 0x11);   /* ICW1: begin init, expect ICW4 */
    outb(0xA0, 0x11);
    outb(0x21, 0x20);   /* ICW2: master vector offset = 32 */
    outb(0xA1, 0x28);   /* ICW2: slave  vector offset = 40 */
    outb(0x21, 0x04);   /* ICW3: slave is on master IRQ2 */
    outb(0xA1, 0x02);   /* ICW3: slave cascade identity */
    outb(0x21, 0x01);   /* ICW4: 8086 mode */
    outb(0xA1, 0x01);

    outb(0x21, mask_master);
    outb(0xA1, mask_slave);
}

static const char *EXCEPTION_NAME[32] = {
    "Divide by zero", "Debug", "Non-maskable interrupt", "Breakpoint",
    "Overflow", "Bound range exceeded", "Invalid opcode", "Device not available",
    "Double fault", "Coprocessor segment overrun", "Invalid TSS",
    "Segment not present", "Stack segment fault", "General protection fault",
    "Page fault", "Reserved", "x87 floating point", "Alignment check",
    "Machine check", "SIMD floating point", "Virtualization", "Control protection",
    "Reserved", "Reserved", "Reserved", "Reserved", "Reserved", "Reserved",
    "Hypervisor injection", "VMM communication", "Security", "Reserved"
};

/* Called from isr_common. A fault here is fatal; print enough to debug it
 * and stop, rather than triple-faulting into a silent reboot. */
void isr_handler(registers_t *r)
{
    print_string("\n\n*** CPU EXCEPTION ***\n");
    print_string(r->int_no < 32 ? EXCEPTION_NAME[r->int_no] : "Unknown");
    print_string("\n  vector=");
    print_dec(r->int_no);
    print_string("  err=");
    print_hex(r->err_code);
    print_string("\n  eip=");
    print_hex(r->eip);
    print_string("  eflags=");
    print_hex(r->eflags);
    print_string("\n  eax=");
    print_hex(r->eax);
    print_string("  ebx=");
    print_hex(r->ebx);
    print_string("\n  ecx=");
    print_hex(r->ecx);
    print_string("  edx=");
    print_hex(r->edx);
    print_string("\n  esi=");
    print_hex(r->esi);
    print_string("  edi=");
    print_hex(r->edi);
    print_string("\n\nHalted.\n");

    for (;;)
        __asm__ __volatile__("cli; hlt");
}

/* Called from irq_common. Dispatch to a registered handler if there is one,
 * then acknowledge the PIC. The slave needs its own EOI for IRQ 8-15. */
void irq_handler(registers_t *r)
{
    int irq = (int)r->int_no - 32;

    if (irq >= 0 && irq < 16 && irq_routines[irq])
        irq_routines[irq](r);

    if (irq >= 8)
        outb(0xA0, 0x20);
    outb(0x20, 0x20);
}

void idt_install(void)
{
    int i;

    idtp.limit = (uint16_t)(sizeof(struct idt_entry) * 256 - 1);
    idtp.base  = (uint32_t)&idt;

    for (i = 0; i < 256; i++) {
        idt[i].base_low  = 0;
        idt[i].base_high = 0;
        idt[i].selector  = 0;
        idt[i].always0   = 0;
        idt[i].flags     = 0;
    }

    pic_remap();

    /* 0x08 = kernel code selector from the bootloader GDT.
     * 0x8E = present, ring 0, 32-bit interrupt gate. */
    idt_set_gate(0,  (uint32_t)isr0,  0x08, 0x8E);
    idt_set_gate(1,  (uint32_t)isr1,  0x08, 0x8E);
    idt_set_gate(2,  (uint32_t)isr2,  0x08, 0x8E);
    idt_set_gate(3,  (uint32_t)isr3,  0x08, 0x8E);
    idt_set_gate(4,  (uint32_t)isr4,  0x08, 0x8E);
    idt_set_gate(5,  (uint32_t)isr5,  0x08, 0x8E);
    idt_set_gate(6,  (uint32_t)isr6,  0x08, 0x8E);
    idt_set_gate(7,  (uint32_t)isr7,  0x08, 0x8E);
    idt_set_gate(8,  (uint32_t)isr8,  0x08, 0x8E);
    idt_set_gate(9,  (uint32_t)isr9,  0x08, 0x8E);
    idt_set_gate(10, (uint32_t)isr10, 0x08, 0x8E);
    idt_set_gate(11, (uint32_t)isr11, 0x08, 0x8E);
    idt_set_gate(12, (uint32_t)isr12, 0x08, 0x8E);
    idt_set_gate(13, (uint32_t)isr13, 0x08, 0x8E);
    idt_set_gate(14, (uint32_t)isr14, 0x08, 0x8E);
    idt_set_gate(15, (uint32_t)isr15, 0x08, 0x8E);
    idt_set_gate(16, (uint32_t)isr16, 0x08, 0x8E);
    idt_set_gate(17, (uint32_t)isr17, 0x08, 0x8E);
    idt_set_gate(18, (uint32_t)isr18, 0x08, 0x8E);
    idt_set_gate(19, (uint32_t)isr19, 0x08, 0x8E);
    idt_set_gate(20, (uint32_t)isr20, 0x08, 0x8E);
    idt_set_gate(21, (uint32_t)isr21, 0x08, 0x8E);
    idt_set_gate(22, (uint32_t)isr22, 0x08, 0x8E);
    idt_set_gate(23, (uint32_t)isr23, 0x08, 0x8E);
    idt_set_gate(24, (uint32_t)isr24, 0x08, 0x8E);
    idt_set_gate(25, (uint32_t)isr25, 0x08, 0x8E);
    idt_set_gate(26, (uint32_t)isr26, 0x08, 0x8E);
    idt_set_gate(27, (uint32_t)isr27, 0x08, 0x8E);
    idt_set_gate(28, (uint32_t)isr28, 0x08, 0x8E);
    idt_set_gate(29, (uint32_t)isr29, 0x08, 0x8E);
    idt_set_gate(30, (uint32_t)isr30, 0x08, 0x8E);
    idt_set_gate(31, (uint32_t)isr31, 0x08, 0x8E);

    idt_set_gate(32, (uint32_t)irq0,  0x08, 0x8E);
    idt_set_gate(33, (uint32_t)irq1,  0x08, 0x8E);
    idt_set_gate(34, (uint32_t)irq2,  0x08, 0x8E);
    idt_set_gate(35, (uint32_t)irq3,  0x08, 0x8E);
    idt_set_gate(36, (uint32_t)irq4,  0x08, 0x8E);
    idt_set_gate(37, (uint32_t)irq5,  0x08, 0x8E);
    idt_set_gate(38, (uint32_t)irq6,  0x08, 0x8E);
    idt_set_gate(39, (uint32_t)irq7,  0x08, 0x8E);
    idt_set_gate(40, (uint32_t)irq8,  0x08, 0x8E);
    idt_set_gate(41, (uint32_t)irq9,  0x08, 0x8E);
    idt_set_gate(42, (uint32_t)irq10, 0x08, 0x8E);
    idt_set_gate(43, (uint32_t)irq11, 0x08, 0x8E);
    idt_set_gate(44, (uint32_t)irq12, 0x08, 0x8E);
    idt_set_gate(45, (uint32_t)irq13, 0x08, 0x8E);
    idt_set_gate(46, (uint32_t)irq14, 0x08, 0x8E);
    idt_set_gate(47, (uint32_t)irq15, 0x08, 0x8E);

    idt_flush((uint32_t)&idtp);
}

/* Mask every IRQ line except the ones named in the bitmask.
 * The keyboard stays masked deliberately: get_char() polls port 0x60, and
 * masking at the PIC does not stop the controller latching scancodes, so
 * polling keeps working while the timer runs uninterrupted. */
static void pic_set_mask(uint16_t enabled)
{
    outb(0x21, (uint8_t)(~enabled & 0xFF));
    outb(0xA1, (uint8_t)((~enabled >> 8) & 0xFF));
}

#endif /* MINIMALOS_INTERRUPTS_H */
