; isr.asm -- interrupt stubs.
;
; The CPU pushes EFLAGS, CS and EIP on every interrupt, plus an error code for
; a subset of exceptions. To give the C handler one uniform stack layout we
; push a dummy error code for the exceptions that do not supply one, then push
; the vector number, so every entry into isr_common looks identical.

[BITS 32]

extern isr_handler
extern irq_handler

; Exceptions that do NOT push an error code
%macro ISR_NOERR 1
global isr%1
isr%1:
    cli
    push dword 0        ; dummy error code, keeps the frame uniform
    push dword %1
    jmp isr_common
%endmacro

; Exceptions where the CPU already pushed an error code
%macro ISR_ERR 1
global isr%1
isr%1:
    cli
    push dword %1
    jmp isr_common
%endmacro

; IRQ n, remapped to vector m
%macro IRQ 2
global irq%1
irq%1:
    cli
    push dword 0
    push dword %2
    jmp irq_common
%endmacro

ISR_NOERR 0     ; divide by zero
ISR_NOERR 1     ; debug
ISR_NOERR 2     ; NMI
ISR_NOERR 3     ; breakpoint
ISR_NOERR 4     ; overflow
ISR_NOERR 5     ; bound range exceeded
ISR_NOERR 6     ; invalid opcode
ISR_NOERR 7     ; device not available
ISR_ERR   8     ; double fault
ISR_NOERR 9     ; coprocessor segment overrun
ISR_ERR   10    ; invalid TSS
ISR_ERR   11    ; segment not present
ISR_ERR   12    ; stack segment fault
ISR_ERR   13    ; general protection fault
ISR_ERR   14    ; page fault
ISR_NOERR 15    ; reserved
ISR_NOERR 16    ; x87 floating point
ISR_ERR   17    ; alignment check
ISR_NOERR 18    ; machine check
ISR_NOERR 19    ; SIMD floating point
ISR_NOERR 20
ISR_NOERR 21
ISR_NOERR 22
ISR_NOERR 23
ISR_NOERR 24
ISR_NOERR 25
ISR_NOERR 26
ISR_NOERR 27
ISR_NOERR 28
ISR_NOERR 29
ISR_NOERR 30
ISR_NOERR 31

IRQ 0,  32      ; PIT
IRQ 1,  33      ; keyboard
IRQ 2,  34
IRQ 3,  35
IRQ 4,  36
IRQ 5,  37
IRQ 6,  38
IRQ 7,  39
IRQ 8,  40
IRQ 9,  41
IRQ 10, 42
IRQ 11, 43
IRQ 12, 44
IRQ 13, 45
IRQ 14, 46
IRQ 15, 47

; Save state, switch to kernel data segments, hand a pointer to the saved
; frame to C, then unwind. The two stubs differ only in which C function
; they call; irq_handler additionally has to acknowledge the PIC.
isr_common:
    pusha                   ; eax ecx edx ebx esp ebp esi edi
    mov ax, ds
    push eax                ; preserve the caller's data selector
    mov ax, 0x10            ; kernel data segment from the bootloader GDT
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    push esp                ; argument: pointer to registers_t
    call isr_handler
    add esp, 4
    pop eax
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    popa
    add esp, 8              ; discard vector and error code
    sti
    iret

irq_common:
    pusha
    mov ax, ds
    push eax
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    push esp
    call irq_handler
    add esp, 4
    pop eax
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    popa
    add esp, 8
    sti
    iret

; Load the IDT register. Takes a pointer to the six-byte descriptor.
global idt_flush
idt_flush:
    mov eax, [esp+4]
    lidt [eax]
    ret
