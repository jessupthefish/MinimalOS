#include "text.h"
#include "../drivers/vga_font.h"
#include "../drivers/vga_gfx.h"

void gui_draw_char(int x, int y, char ch, unsigned char fg, int bg) {
    const unsigned char *glyph = vga_font_get_glyph((unsigned char)ch);
    for (int row = 0; row < GUI_CHAR_HEIGHT; row++) {
        unsigned char bits = glyph[row];
        for (int col = 0; col < GUI_CHAR_WIDTH; col++) {
            int set = bits & (0x80 >> col);
            if (set) {
                vga_gfx_putpixel(x + col, y + row, fg);
            } else if (bg >= 0) {
                vga_gfx_putpixel(x + col, y + row, (unsigned char)bg);
            }
        }
    }
}

void gui_draw_string(int x, int y, const char *str, unsigned char fg, int bg) {
    int col = x;
    for (const char *p = str; *p; p++) {
        gui_draw_char(col, y, *p, fg, bg);
        col += GUI_CHAR_WIDTH;
    }
}
