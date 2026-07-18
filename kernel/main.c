#include "../drivers/vga_text.h"
#include "../drivers/serial.h"
#include "../drivers/pic.h"
#include "../drivers/keyboard.h"
#include "../drivers/vga_font.h"
#include "../drivers/mouse.h"
#include "../fs/fs.h"
#include "../fs/minfs.h"
#include "../mm/pmm.h"
#include "../llm/llama_kernel.h"
#include "shell.h"
#include "idt.h"
#include "irq.h"
#include "timer.h"
#include "sched.h"

void kernel_main(void) {
    serial_init();
    serial_write_string("NaturalLanguageOS boot: kernel_main entered\n");

    clear_screen();
    enable_cursor(0, 15);

    // Capture the BIOS/QEMU-loaded text-mode font out of VGA plane 2 before
    // anything can touch graphics mode - see drivers/vga_font.h for why this
    // has to happen now, this early, or not at all.
    vga_font_capture();

    print_string("NaturalLanguageOS v1.0\n");
    print_string("======================\n");
    print_string("Speak your commands.\n\n");

    print_string("Initializing systems...\n");

    //Set up exception handling before anything else that could fault -
    //remains no-sti (interrupts stay globally off; only synchronous CPU
    //exceptions can fire from here, not external IRQs).
    print_string("  [*] IDT + exceptions... ");
    idt_init();
    pic_remap(0x20, 0x28); // remap IRQs to 32-47, then mask all of them
    print_string("OK\n");

    //Scheduler must exist before the timer is ever allowed to fire, since
    //the timer callback now preempts via yield() on every tick (Phase 7b) -
    //turns this very execution context into "the main task" in the
    //round-robin ring. Deliberately placed before Timer/sti below, not
    //after, for exactly this ordering reason.
    print_string("  [*] Scheduler... ");
    sched_init();
    print_string("OK\n");

    //Timer: first point in this kernel's history where interrupts are ever
    //enabled. irq_init() wires vectors 32-47 to the IRQ dispatch stubs
    //without unmasking anything; timer_init() registers IRQ0's handler and
    //programs the PIT; only then do we unmask IRQ0 specifically and sti.
    //timer_callback (kernel/timer.c) now calls yield() every tick, making
    //this the point preemptive multitasking actually begins.
    print_string("  [*] Timer (IRQ0, preemptive)... ");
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

    //Mouse: IRQ12 lives on the slave PIC, which is itself wired to the
    //master PIC through IRQ2 (the cascade line, see drivers/pic.c's ICW3).
    //pic_remap() masks everything at boot, and nothing before this point
    //ever unmasks IRQ2 - without it, slave-PIC interrupts (IRQ8-15) can
    //never reach the CPU no matter what pic_unmask_irq(12) does on its own.
    print_string("  [*] Mouse (IRQ12, PS/2)... ");
    mouse_init();
    pic_unmask_irq(2);
    pic_unmask_irq(12);
    print_string("OK\n");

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

    //MinFS: a real writable filesystem in its own disk region, alongside
    //(not replacing) the flat read-only mechanism above, which still owns
    //the bundled model/tokenizer/test files. Formats itself fresh on first
    //boot if no valid superblock is found.
    print_string("  [*] MinFS... ");
    if (minfs_init() == 1) {
        print_string("OK (formatted fresh)\n");
    } else {
        print_string("OK (mounted existing)\n");
    }

    // Demo directories for the natural-language interpreter ("move to
    // desktop" needs a Desktop to move to) - created idempotently via a
    // lookup first, so booting against an already-persisted image doesn't
    // duplicate them.
    if (minfs_lookup(MINFS_ROOT_INODE, "Desktop") == 0) {
        minfs_create(MINFS_ROOT_INODE, "Desktop", MINFS_TYPE_DIR);
    }
    if (minfs_lookup(MINFS_ROOT_INODE, "Documents") == 0) {
        minfs_create(MINFS_ROOT_INODE, "Documents", MINFS_TYPE_DIR);
    }

    serial_write_string("KERNEL READY\n");

    shell_run();
}
