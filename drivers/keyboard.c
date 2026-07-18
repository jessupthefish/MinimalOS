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
static int extended_prefix = 0; // set after seeing the 0xE0 byte that
                                 // precedes arrow/Home/End scancodes

// Index 1 (scancode 0x01) is Escape - mapped to ASCII 27 so callers like
// gui/gui.c can treat get_char() == 27 as an Esc keypress the same way they
// already check for '\n'/'\b'. Previously left as 0 ("no character"), which
// silently swallowed every Escape press.
static const char scancode_to_ascii[] = {
    0, 27, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', '\b',
    '\t', 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\n',
    0, 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`', 0, '\\',
    'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/', 0, 0, 0, ' '
};

static const char scancode_to_ascii_shift[] = {
    0, 27, '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', '\b',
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

    if (c == 0xE0) {
        extended_prefix = 1;
        return;
    }

    if (extended_prefix) {
        extended_prefix = 0;
        if (c & 0x80) {
            return; // key-release of an extended key - ignore
        }
        char special;
        switch (c) {
            case 0x48: special = KEY_UP;    break;
            case 0x50: special = KEY_DOWN;  break;
            case 0x4B: special = KEY_LEFT;  break;
            case 0x4D: special = KEY_RIGHT; break;
            case 0x47: special = KEY_HOME;  break;
            case 0x4F: special = KEY_END;   break;
            default: return; // unhandled extended scancode
        }
        kb_buffer_push(special);
        return;
    }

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

int keyboard_has_char(void) {
    return kb_head != kb_tail;
}
