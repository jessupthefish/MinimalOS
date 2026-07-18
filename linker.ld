ENTRY(_start)

SECTIONS
{
    . = 0x1000;

    /* boot.asm jumps to the raw address 0x1000 after objcopy strips the ELF
       headers, so whatever lands first here is what actually executes first.
       _start (entry.asm) must be first regardless of link-line object order. */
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