#ifndef VGA_FONT_H
#define VGA_FONT_H

#define VGA_FONT_GLYPH_COUNT  256
#define VGA_FONT_GLYPH_STRIDE 32 // VGA character generator RAM always reserves
                                  // 32 bytes per glyph slot, regardless of how
                                  // many scan lines are actually used.
#define VGA_FONT_GLYPH_HEIGHT 16 // this kernel boots into 8x16 text mode
                                  // (confirmed via CRTC Maximum Scan Line).

// Captures the BIOS/QEMU-loaded text-mode font out of VGA plane 2 into a
// kernel-owned buffer. Call exactly once, at boot, before the first
// vga_gfx_enter() call: mode 13h's chain-4 addressing distributes every
// pixel write across all four VGA memory planes, including plane 2 (the
// font plane), so the original glyphs are unrecoverable once anything has
// been drawn in graphics mode.
void vga_font_capture(void);

// Writes the captured font back into plane 2. Called by vga_gfx_exit()
// (drivers/vga_gfx.c) right after it restores the text-mode registers, so
// text typed or printed after leaving graphics mode renders correctly
// instead of with mode 13h's corrupted glyphs.
void vga_font_restore(void);

// Returns a pointer to the given character's raw glyph rows: top to bottom,
// VGA_FONT_GLYPH_HEIGHT bytes, one bit per pixel, MSB = leftmost pixel. Used
// by the GUI's own text rendering (gui/text.c) so it draws the same font the
// text-mode shell uses instead of a second, separately authored one.
const unsigned char* vga_font_get_glyph(unsigned char ch);

#endif
