#include <stdint.h>
#include "vga_font.h"
#include "io.h"

#define VGA_SEQ_INDEX 0x3C4
#define VGA_SEQ_DATA  0x3C5
#define VGA_GC_INDEX  0x3CE
#define VGA_GC_DATA   0x3CF
#define VGA_FONT_MEM  0xA0000

static unsigned char font_buf[VGA_FONT_GLYPH_COUNT * VGA_FONT_GLYPH_STRIDE];
static int captured = 0;

// Repoints the CPU's view of VGA memory at plane 2 through the 0xA0000
// window (the standard "font access" register recipe from VGA programming
// references: Sequencer Map Mask selects the plane, Sequencer Memory Mode
// switches to sequential/non-chained addressing, and GC Miscellaneous moves
// the memory map window from 0xB8000 to 0xA0000).
static void select_plane2_window(void) {
    outb(VGA_SEQ_INDEX, 0x02); outb(VGA_SEQ_DATA, 0x04); // Map Mask: plane 2 only
    outb(VGA_SEQ_INDEX, 0x04); outb(VGA_SEQ_DATA, 0x06); // Memory Mode: sequential, ext mem
    outb(VGA_GC_INDEX, 0x04); outb(VGA_GC_DATA, 0x02);   // Read Map Select: plane 2
    outb(VGA_GC_INDEX, 0x05); outb(VGA_GC_DATA, 0x00);   // Mode: write mode 0, no odd/even
    outb(VGA_GC_INDEX, 0x06); outb(VGA_GC_DATA, 0x04);   // Misc: map at 0xA0000
}

// Restores the addressing registers to the same values drivers/vga_gfx.c's
// text_80x25_regs[] already establishes for Sequencer index 2/4 and GC
// index 4/5/6, so this can never leave text mode in a different addressing
// state than that already-verified table sets up.
static void restore_text_addressing(void) {
    outb(VGA_SEQ_INDEX, 0x02); outb(VGA_SEQ_DATA, 0x03); // Map Mask: planes 0+1
    outb(VGA_SEQ_INDEX, 0x04); outb(VGA_SEQ_DATA, 0x02); // Memory Mode: matches text_80x25_regs
    outb(VGA_GC_INDEX, 0x04); outb(VGA_GC_DATA, 0x00);   // Read Map Select: plane 0
    outb(VGA_GC_INDEX, 0x05); outb(VGA_GC_DATA, 0x10);   // Mode: odd/even enabled
    outb(VGA_GC_INDEX, 0x06); outb(VGA_GC_DATA, 0x0E);   // Misc: map at 0xB8000, alphanumeric
}

void vga_font_capture(void) {
    if (captured) return;
    select_plane2_window();
    unsigned char *mem = (unsigned char*)VGA_FONT_MEM;
    for (unsigned i = 0; i < sizeof(font_buf); i++) {
        font_buf[i] = mem[i];
    }
    restore_text_addressing();
    captured = 1;
}

void vga_font_restore(void) {
    if (!captured) return; // nothing captured yet, leave whatever is there
    select_plane2_window();
    unsigned char *mem = (unsigned char*)VGA_FONT_MEM;
    for (unsigned i = 0; i < sizeof(font_buf); i++) {
        mem[i] = font_buf[i];
    }
    restore_text_addressing();
}

const unsigned char* vga_font_get_glyph(unsigned char ch) {
    return &font_buf[(unsigned)ch * VGA_FONT_GLYPH_STRIDE];
}
