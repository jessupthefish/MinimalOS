#include <stdint.h>
#include "vga_gfx.h"
#include "vga_font.h"
#include "io.h"

#define VGA_AC_INDEX        0x3C0
#define VGA_AC_WRITE        0x3C0
#define VGA_MISC_WRITE      0x3C2
#define VGA_SEQ_INDEX       0x3C4
#define VGA_SEQ_DATA        0x3C5
#define VGA_GC_INDEX        0x3CE
#define VGA_GC_DATA         0x3CF
#define VGA_CRTC_INDEX      0x3D4
#define VGA_CRTC_DATA       0x3D5
#define VGA_INSTAT_READ     0x3DA

#define NUM_SEQ_REGS  5
#define NUM_CRTC_REGS 25
#define NUM_GC_REGS   9
#define NUM_AC_REGS   21

#define VGA_FRAMEBUFFER 0xA0000

// Standard mode 13h (320x200x256) register set - misc, then sequencer,
// CRTC, graphics controller, attribute controller in that order. This is
// the well-documented classic register table used across most bare-metal
// VGA tutorials/references (FreeVGA/Bochs-derived).
static const unsigned char mode_13h_regs[] = {
    0x63,
    0x03, 0x01, 0x0F, 0x00, 0x0E,
    0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0xBF, 0x1F,
    0x00, 0x41, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x9C, 0x0E, 0x8F, 0x28, 0x40, 0x96, 0xB9, 0xA3,
    0xFF,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x05, 0x0F,
    0xFF,
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
    0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F,
    0x41, 0x00, 0x0F, 0x00, 0x00
};

// Standard 80x25 16-color text mode (mode 3h) register set - what this
// kernel boots into. Used to restore text mode after a graphics demo.
static const unsigned char text_80x25_regs[] = {
    0x67,
    0x03, 0x00, 0x03, 0x00, 0x02,
    0x5F, 0x4F, 0x50, 0x82, 0x55, 0x81, 0xBF, 0x1F,
    0x00, 0x4F, 0x0D, 0x0E, 0x00, 0x00, 0x00, 0x50,
    0x9C, 0x0E, 0x8F, 0x28, 0x1F, 0x96, 0xB9, 0xA3,
    0xFF,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x0E, 0x00,
    0xFF,
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
    0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F,
    0x0C, 0x00, 0x0F, 0x08, 0x00
};

static void write_regs(const unsigned char *regs) {
    outb(VGA_MISC_WRITE, *regs++);

    for (unsigned i = 0; i < NUM_SEQ_REGS; i++) {
        outb(VGA_SEQ_INDEX, i);
        outb(VGA_SEQ_DATA, *regs++);
    }

    // Unlock CRTC registers 0-7 (bit 7 of index 0x11 write-protects them).
    outb(VGA_CRTC_INDEX, 0x03);
    outb(VGA_CRTC_DATA, inb(VGA_CRTC_DATA) | 0x80);
    outb(VGA_CRTC_INDEX, 0x11);
    outb(VGA_CRTC_DATA, inb(VGA_CRTC_DATA) & ~0x80);

    for (unsigned i = 0; i < NUM_CRTC_REGS; i++) {
        outb(VGA_CRTC_INDEX, i);
        outb(VGA_CRTC_DATA, *regs++);
    }

    for (unsigned i = 0; i < NUM_GC_REGS; i++) {
        outb(VGA_GC_INDEX, i);
        outb(VGA_GC_DATA, *regs++);
    }

    for (unsigned i = 0; i < NUM_AC_REGS; i++) {
        (void)inb(VGA_INSTAT_READ); // reset the AC index/data flip-flop
        outb(VGA_AC_INDEX, i);
        outb(VGA_AC_WRITE, *regs++);
    }

    // Lock the palette and unblank the display.
    (void)inb(VGA_INSTAT_READ);
    outb(VGA_AC_INDEX, 0x20);
}

void vga_gfx_enter(void) {
    write_regs(mode_13h_regs);
}

void vga_gfx_exit(void) {
    write_regs(text_80x25_regs);
    // Mode 13h's chain-4 addressing distributes every pixel write across all
    // four VGA memory planes, including plane 2, which is where the
    // text-mode font glyphs live - so the register restore above alone
    // leaves plane 2 full of pixel garbage instead of font data. Reload the
    // font captured at boot (drivers/vga_font.c) before anything gets typed
    // or printed, otherwise text renders as corrupted/striped glyphs.
    vga_font_restore();
}

void vga_gfx_putpixel(int x, int y, unsigned char color) {
    if (x < 0 || x >= VGA_GFX_WIDTH || y < 0 || y >= VGA_GFX_HEIGHT) {
        return;
    }
    unsigned char *fb = (unsigned char*)VGA_FRAMEBUFFER;
    fb[y * VGA_GFX_WIDTH + x] = color;
}

void vga_gfx_clear(unsigned char color) {
    unsigned char *fb = (unsigned char*)VGA_FRAMEBUFFER;
    for (int i = 0; i < VGA_GFX_WIDTH * VGA_GFX_HEIGHT; i++) {
        fb[i] = color;
    }
}

void vga_gfx_fill_rect(int x, int y, int w, int h, unsigned char color) {
    for (int row = y; row < y + h; row++) {
        for (int col = x; col < x + w; col++) {
            vga_gfx_putpixel(col, row, color);
        }
    }
}

void vga_gfx_draw_rect(int x, int y, int w, int h, unsigned char color) {
    for (int col = x; col < x + w; col++) {
        vga_gfx_putpixel(col, y, color);
        vga_gfx_putpixel(col, y + h - 1, color);
    }
    for (int row = y; row < y + h; row++) {
        vga_gfx_putpixel(x, row, color);
        vga_gfx_putpixel(x + w - 1, row, color);
    }
}
