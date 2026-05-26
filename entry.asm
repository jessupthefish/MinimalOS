[BITS 32]
[EXTERN kernel_main]

global _start
_start:
    ; Already in protected mode from bootloader
    ; Stack already set up at 0x90000
    
    ; Call the C kernel
    call kernel_main
    
    ; If kernel_main returns, halt
.hang:
    hlt
    jmp .hang