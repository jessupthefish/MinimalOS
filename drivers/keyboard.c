#include "keyboard.h"
#include "io.h"
#include <stddef.h>

char get_char(void) {
    static int shift_pressed = 0;
    unsigned char c = 0;
    while (!(inb(0x64) & 1));
    c = (unsigned char)inb(0x60);

    if (c == 0x2A || c == 0x36) {
        shift_pressed = 1;
        return 0;
    }
    if (c == 0xAA || c == 0xB6) {
        shift_pressed = 0;
        return 0;
    }

    const char scancode_to_ascii[] = {
        0, 0, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', '\b',
        '\t', 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\n',
        0, 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`', 0, '\\',
        'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/', 0, 0, 0, ' '
    };

    const char scancode_to_ascii_shift[] = {
        0, 0, '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', '\b',
        '\t', 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', '\n',
        0, 'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~', 0, '|',
        'Z', 'X', 'C', 'V', 'B', 'N', 'M', '<', '>', '?', 0, 0, 0, ' '
    };

    if (c < sizeof(scancode_to_ascii)) {
        return shift_pressed ? scancode_to_ascii_shift[c] : scancode_to_ascii[c];
    }
    return 0;
}
