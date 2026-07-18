#include <stdint.h>
#include <stddef.h>
#include "keyboard.h"
#include "io.h"
#include "../kernel/irq.h"

#define KB_BUFFER_SIZE 256

static volatile char kb_buffer[KB_BUFFER_SIZE];
static volatile unsigned int kb_head = 0;
static volatile unsigned int kb_tail = 0;
static int shift_pressed = 0;

static const char scancode_to_ascii[] = {
    0, 0, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', '\b',
    '\t', 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\n',
    0, 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`', 0, '\\',
    'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/', 0, 0, 0, ' '
};

static const char scancode_to_ascii_shift[] = {
    0, 0, '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', '\b',
    '\t', 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', '\n',
    0, 'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~', 0, '|',
    'Z', 'X', 'C', 'V', 'B', 'N', 'M', '<', '>', '?', 0, 0, 0, ' '
};

// Drops the char if the ring buffer is full rather than overwriting unread
// data - a dropped keystroke under extreme load is preferable to corrupting
// whatever's still queued ahead of it.
static void kb_buffer_push(char c) {
    unsigned int next = (kb_head + 1) % KB_BUFFER_SIZE;
    if (next != kb_tail) {
        kb_buffer[kb_head] = c;
        kb_head = next;
    }
}

static void keyboard_irq_handler(registers_t *regs) {
    (void)regs;
    unsigned char c = (unsigned char)inb(0x60);

    if (c == 0x2A || c == 0x36) {
        shift_pressed = 1;
        return;
    }
    if (c == 0xAA || c == 0xB6) {
        shift_pressed = 0;
        return;
    }

    if (c < sizeof(scancode_to_ascii)) {
        char ascii = shift_pressed ? scancode_to_ascii_shift[c] : scancode_to_ascii[c];
        if (ascii) {
            kb_buffer_push(ascii);
        }
    }
}

void keyboard_init(void) {
    irq_install_handler(1, keyboard_irq_handler);
}

char get_char(void) {
    while (kb_head == kb_tail) {
        asm volatile("hlt");
    }
    char c = kb_buffer[kb_tail];
    kb_tail = (kb_tail + 1) % KB_BUFFER_SIZE;
    return c;
}
