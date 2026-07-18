#include "vga_text.h"
#include "io.h"

#define VGA_MEMORY 0xB8000
#define VGA_WIDTH 80
#define VGA_HEIGHT 25
#define WHITE_ON_BLACK 0x0F

static unsigned int cursor_x = 0;
static unsigned int cursor_y = 0;

void enable_cursor(uint8_t cursor_start, uint8_t cursor_end) {
    outb(0x3D4, 0x0A);
    outb(0x3D5, (inb(0x3D5) & 0xC0) | cursor_start);
    outb(0x3D4, 0x0B);
    outb(0x3D5, (inb(0x3D5) & 0xE0) | cursor_end);
}

void update_cursor(int x, int y) {
    uint16_t pos = y * VGA_WIDTH + x;
    outb(0x3D4, 0x0F);
    outb(0x3D5, (uint8_t)(pos & 0xFF));
    outb(0x3D4, 0x0E);
    outb(0x3D5, (uint8_t)((pos >> 8) & 0xFF));
}

void print_char(char c) {
    // cursor_x/cursor_y plus the VGA memory writes below are shared mutable
    // state - two tasks both calling print_string() (post-Phase-7
    // preemption) without this guard could interleave mid-character and
    // corrupt the cursor position or scroll state. Guard per-character
    // (not per print_string call) so output from different tasks can still
    // interleave at character granularity rather than one task hogging the
    // console for an entire string - the same trade-off a real console
    // driver's line-buffering vs. char-at-a-time locking makes.
    asm volatile("cli");

    unsigned short *vga = (unsigned short *)VGA_MEMORY;

    if (c == '\n') {
        cursor_x = 0;
        cursor_y++;
    } else if (c == '\b') {
        if (cursor_x > 0) {
            cursor_x--;
            vga[cursor_y * VGA_WIDTH + cursor_x] = ' ' | (WHITE_ON_BLACK << 8);
        }
    } else {
        vga[cursor_y * VGA_WIDTH + cursor_x] = c | (WHITE_ON_BLACK << 8);
        cursor_x++;
        if (cursor_x >= VGA_WIDTH) {
            cursor_x = 0;
            cursor_y++;
        }
    }

    if (cursor_y >= VGA_HEIGHT) {
        for (int i = 0; i < VGA_WIDTH * (VGA_HEIGHT - 1); i++) {
            vga[i] = vga[i + VGA_WIDTH];
        }
        for (int i = 0; i < VGA_WIDTH; i++) {
            vga[(VGA_HEIGHT - 1) * VGA_WIDTH + i] = ' ' | (WHITE_ON_BLACK << 8);
        }
        cursor_y = VGA_HEIGHT - 1;
    }

    update_cursor(cursor_x, cursor_y);
    asm volatile("sti");
}

void vga_put_at(int x, int y, char c) {
    if (x < 0 || x >= VGA_WIDTH || y < 0 || y >= VGA_HEIGHT) {
        return;
    }
    unsigned short *vga = (unsigned short *)VGA_MEMORY;
    vga[y * VGA_WIDTH + x] = c | (WHITE_ON_BLACK << 8);
}

void print_string(const char *str) {
    while (*str) {
        print_char(*str++);
    }
}

void print_hex(uint32_t n) {
    const char hex[] = "0123456789ABCDEF";
    print_string("0x");
    for (int i = 28; i >= 0; i -= 4) {
        print_char(hex[(n >> i) & 0xF]);
    }
}

void print_dec(uint32_t n) {
    if (n == 0) {
        print_char('0');
        return;
    }

    char buf[16];
    int i = 0;
    while (n > 0) {
        buf[i++] = '0' + (n % 10);
        n /= 10;
    }

    while (i > 0) {
        print_char(buf[--i]);
    }
}

void clear_screen(void) {
    unsigned short *vga = (unsigned short *)VGA_MEMORY;
    for (int i = 0; i < VGA_WIDTH * VGA_HEIGHT; i++) {
        vga[i] = ' ' | (WHITE_ON_BLACK << 8);
    }
    cursor_x = 0;
    cursor_y = 0;
}
