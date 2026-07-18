#ifndef GUI_TEXT_H
#define GUI_TEXT_H

#define GUI_CHAR_WIDTH  8
#define GUI_CHAR_HEIGHT 16

// Draws one glyph from the captured VGA font (drivers/vga_font.h) at (x, y)
// in mode 13h. bg < 0 means transparent (only foreground pixels are drawn,
// existing background pixels are left alone); otherwise bg is a VGA
// palette index drawn behind every unset bit.
void gui_draw_char(int x, int y, char ch, unsigned char fg, int bg);

// Draws a string left to right, each glyph GUI_CHAR_WIDTH pixels apart, no
// wrapping - callers position multi-line text themselves (this stays a thin
// primitive, not a text-layout engine).
void gui_draw_string(int x, int y, const char *str, unsigned char fg, int bg);

#endif
