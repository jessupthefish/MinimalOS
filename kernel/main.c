#include "../drivers/vga_text.h"
#include "../drivers/serial.h"
#include "../fs/fs.h"
#include "../mm/pmm.h"
#include "../llm/llama_kernel.h"
#include "shell.h"

void kernel_main(void) {
    serial_init();
    serial_write_string("MinimalOS boot: kernel_main entered\n");

    clear_screen();
    enable_cursor(0, 15);

    print_string("MinimalOS v1.0\n");
    print_string("==============\n\n");

    print_string("Initializing systems...\n");

    //Initialize memory allocator
    print_string("  [*] Memory allocator... ");
    malloc_init();
    print_string("OK\n");

    //Initialize filesystem
    print_string("  [*] Filesystem... ");
    if (fs_init() == 0) {
        print_string("OK (");
        print_dec(num_files);
        print_string(" files)\n");
    } else {
        print_string("FAILED\n");
    }

    //Initialize LLM
    print_string("  [*] LLM subsystem... ");
    llama_init();
    print_string("OK\n");

    serial_write_string("KERNEL READY\n");

    shell_run();
}
