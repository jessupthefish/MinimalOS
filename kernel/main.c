#include "../drivers/vga_text.h"
#include "../drivers/serial.h"
#include "../drivers/pic.h"
#include "../drivers/keyboard.h"
#include "../fs/fs.h"
#include "../mm/pmm.h"
#include "../llm/llama_kernel.h"
#include "shell.h"
#include "idt.h"
#include "irq.h"
#include "timer.h"
#include "sched.h"

void kernel_main(void) {
    serial_init();
    serial_write_string("MinimalOS boot: kernel_main entered\n");

    clear_screen();
    enable_cursor(0, 15);

    print_string("MinimalOS v1.0\n");
    print_string("==============\n\n");

    print_string("Initializing systems...\n");

    //Set up exception handling before anything else that could fault -
    //remains no-sti (interrupts stay globally off; only synchronous CPU
    //exceptions can fire from here, not external IRQs).
    print_string("  [*] IDT + exceptions... ");
    idt_init();
    pic_remap(0x20, 0x28); // remap IRQs to 32-47, then mask all of them
    print_string("OK\n");

    //Timer: first point in this kernel's history where interrupts are ever
    //enabled. irq_init() wires vectors 32-47 to the IRQ dispatch stubs
    //without unmasking anything; timer_init() registers IRQ0's handler and
    //programs the PIT; only then do we unmask IRQ0 specifically and sti.
    print_string("  [*] Timer (IRQ0)... ");
    irq_init();
    timer_init(100);
    pic_unmask_irq(0);
    asm volatile("sti");
    print_string("OK\n");

    //Keyboard: same install-then-unmask pattern as the timer above. Once
    //this is unmasked, get_char() (drivers/keyboard.c) blocks on the IRQ1
    //ring buffer instead of busy-polling ports 0x60/0x64 directly.
    print_string("  [*] Keyboard (IRQ1)... ");
    keyboard_init();
    pic_unmask_irq(1);
    print_string("OK\n");

    //Initialize memory allocator
    print_string("  [*] Memory allocator... ");
    malloc_init();
    print_string("OK\n");

    //Scheduler: turns this very execution context into "the main task" -
    //task_create()/yield() only work after this. Cooperative-only for now;
    //Phase 7's preemptive follow-up hooks yield() into the timer callback.
    print_string("  [*] Scheduler... ");
    sched_init();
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
