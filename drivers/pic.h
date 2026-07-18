#ifndef PIC_H
#define PIC_H

// Remaps the 8259 PIC so IRQs land at vectors [offset1, offset1+8) (master)
// and [offset2, offset2+8) (slave) instead of the BIOS default 0x08/0x70,
// which collides with CPU exception vectors 0-31. Masks all IRQs afterward
// (nothing is unmasked/handled until later phases enable specific lines).
void pic_remap(int offset1, int offset2);

#endif
