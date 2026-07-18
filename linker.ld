ENTRY(_start)

SECTIONS
{
    /* Kernel now loads at 1MB, not 0x1000 - boot/stage2.asm stages it low via
       BIOS extended reads, then copies it up here in protected mode before
       jumping in. 0x1000 only had ~27KB of headroom before colliding with
       the boot sector itself; 1MB gives ~450KB (see boot/stage2.asm and the
       Makefile's KERNEL_SECTORS_TOTAL/MAX_KERNEL_SECTORS). */
    . = 0x100000;

    /* boot/stage2.asm jumps to the raw address 0x100000 after objcopy strips
       the ELF headers, so whatever lands first here is what actually
       executes first. _start (entry.asm) must be first regardless of
       link-line object order. */
    .text : {
        *(.text.entry)
        *(.text*)
    }
    
    .rodata : {
        *(.rodata*)
    }
    
    .data : {
        *(.data*)
    }
    
    .bss : {
        *(.bss*)
    }
}