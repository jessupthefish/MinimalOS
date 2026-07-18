#ifndef VGA_TEXT_H
#define VGA_TEXT_H

#include <stdint.h>

void enable_cursor(uint8_t cursor_start, uint8_t cursor_end);
void update_cursor(int x, int y);
void print_char(char c);
void print_string(const char *str);
void print_hex(uint32_t n);
void print_dec(uint32_t n);
void clear_screen(void);

// Writes a single character at a fixed (x, y) cell, bypassing the shared
// cursor entirely - for status displays/demos that shouldn't interact with
// the scrolling text-output cursor (e.g. the Phase 7 task-interleaving demo).
void vga_put_at(int x, int y, char c);

#endif
