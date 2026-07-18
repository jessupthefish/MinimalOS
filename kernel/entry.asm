[BITS 32]
[EXTERN kernel_main]

; Placed in its own named section so linker.ld can force it to the very
; start of the flat binary regardless of object file order on the link line.
section .text.entry
global _start
_start:
    ; No IDT is installed anywhere in this kernel, so interrupts must stay
    ; disabled for the whole kernel lifetime. boot.asm already leaves IF=0
    ; when it jumps here, but that's an implicit dependency on boot.asm's
    ; state; disable explicitly so this doesn't rely on that staying true.
    cli

    ; Call the C kernel
    call kernel_main
    
    ; If kernel_main returns, halt
.hang:
    hlt
    jmp .hang
