#ifndef VGA_GFX_H
#define VGA_GFX_H

#define VGA_GFX_WIDTH  320
#define VGA_GFX_HEIGHT 200

// Switches to VGA mode 13h (320x200, 256 color, linear framebuffer at
// 0xA0000) via direct CRTC/sequencer/graphics-controller/attribute-
// controller register programming - there's no BIOS INT 10h available from
// this protected-mode kernel (no real-mode/v86 bridge), and VBE would be
// more complexity for no benefit this demo needs.
void vga_gfx_enter(void);

// Switches back to the 80x25 16-color text mode the kernel boots into.
void vga_gfx_exit(void);

void vga_gfx_putpixel(int x, int y, unsigned char color);
void vga_gfx_clear(unsigned char color);

// Filled and outlined rectangles, built on vga_gfx_putpixel (bounds-checked
// the same way). w/h are the rectangle's full width/height, not a second
// corner - matches how the GUI's window_t/button_t (gui/gui.h) describe
// their own bounds.
void vga_gfx_fill_rect(int x, int y, int w, int h, unsigned char color);
void vga_gfx_draw_rect(int x, int y, int w, int h, unsigned char color);

#endif
