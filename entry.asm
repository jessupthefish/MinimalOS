[BITS 32]
[EXTERN kernel_main]

global _start
_start:

    ; Call the C kernel
    call kernel_main
    
    ; If kernel_main returns, halt
.hang:
    hlt
    jmp .hang
