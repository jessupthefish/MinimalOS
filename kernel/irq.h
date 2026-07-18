#ifndef IRQ_H
#define IRQ_H

#include "idt.h"

typedef void (*irq_handler_t)(registers_t *regs);

// Installs vectors 32-47 in the IDT (does not unmask or enable any IRQ -
// callers still need drivers/pic.h's pic_unmask_irq for the specific line
// they're ready to handle).
void irq_init(void);

// Registers a C handler for IRQ line n (0-15). Overwrites any previous
// handler for that line.
void irq_install_handler(int irq, irq_handler_t handler);
void irq_uninstall_handler(int irq);

#endif
