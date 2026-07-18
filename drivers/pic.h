#ifndef PIC_H
#define PIC_H

#include <stdint.h>

// Remaps the 8259 PIC so IRQs land at vectors [offset1, offset1+8) (master)
// and [offset2, offset2+8) (slave) instead of the BIOS default 0x08/0x70,
// which collides with CPU exception vectors 0-31. Masks all IRQs afterward
// (nothing is unmasked/handled until later phases enable specific lines).
void pic_remap(int offset1, int offset2);

// Unmasks (enables) a single IRQ line (0-15).
void pic_unmask_irq(uint8_t irq);

// Sends End-Of-Interrupt for the given IRQ (0-15). Must be called once per
// handled hardware interrupt, or the PIC won't deliver any more on that line
// (or, for IRQ >= 8, on the whole cascade).
void pic_send_eoi(uint8_t irq);

#endif
