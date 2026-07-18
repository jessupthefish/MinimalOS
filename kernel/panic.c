#include "panic.h"
#include "../drivers/serial.h"
#include "../drivers/vga_text.h"

void panic(const char *msg) {
    serial_write_string("\n*** KERNEL PANIC: ");
    serial_write_string(msg);
    serial_write_string(" ***\n");

    print_string("\n*** KERNEL PANIC: ");
    print_string(msg);
    print_string(" ***\n");

    asm volatile("cli");
    while (1) {
        asm volatile("hlt");
    }
}
