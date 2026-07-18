#include <stddef.h>
#include "irq.h"
#include "idt.h"
#include "../drivers/pic.h"

extern void idt_set_gate_irq(uint8_t num, uint32_t base); // see kernel/idt.c

extern void irq0(void);  extern void irq1(void);  extern void irq2(void);  extern void irq3(void);
extern void irq4(void);  extern void irq5(void);  extern void irq6(void);  extern void irq7(void);
extern void irq8(void);  extern void irq9(void);  extern void irq10(void); extern void irq11(void);
extern void irq12(void); extern void irq13(void); extern void irq14(void); extern void irq15(void);

static irq_handler_t handlers[16] = { NULL };

void irq_init(void) {
    idt_set_gate_irq(32, (uint32_t)irq0);
    idt_set_gate_irq(33, (uint32_t)irq1);
    idt_set_gate_irq(34, (uint32_t)irq2);
    idt_set_gate_irq(35, (uint32_t)irq3);
    idt_set_gate_irq(36, (uint32_t)irq4);
    idt_set_gate_irq(37, (uint32_t)irq5);
    idt_set_gate_irq(38, (uint32_t)irq6);
    idt_set_gate_irq(39, (uint32_t)irq7);
    idt_set_gate_irq(40, (uint32_t)irq8);
    idt_set_gate_irq(41, (uint32_t)irq9);
    idt_set_gate_irq(42, (uint32_t)irq10);
    idt_set_gate_irq(43, (uint32_t)irq11);
    idt_set_gate_irq(44, (uint32_t)irq12);
    idt_set_gate_irq(45, (uint32_t)irq13);
    idt_set_gate_irq(46, (uint32_t)irq14);
    idt_set_gate_irq(47, (uint32_t)irq15);
}

void irq_install_handler(int irq, irq_handler_t handler) {
    if (irq >= 0 && irq < 16) {
        handlers[irq] = handler;
    }
}

void irq_uninstall_handler(int irq) {
    if (irq >= 0 && irq < 16) {
        handlers[irq] = NULL;
    }
}

// Called from kernel/irq_stubs.asm's common stub.
void irq_handler(registers_t *regs) {
    int irq = regs->int_no - 32;
    if (irq >= 0 && irq < 16 && handlers[irq]) {
        handlers[irq](regs);
    }
    pic_send_eoi((uint8_t)irq);
}
