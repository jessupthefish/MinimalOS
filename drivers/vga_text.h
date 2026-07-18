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

#endif
