[BITS 32]

; CPU exception ISR stubs (vectors 0-31), a common trampoline into C, and
; idt_flush (loads the IDT via lidt). This kernel runs entirely in ring 0
; with no privilege-level transitions anywhere (no ring 3 code exists), so
; the CPU never pushes SS:ESP on an interrupt - only EIP/CS/EFLAGS. The
; registers_t struct in kernel/idt.h deliberately omits useresp/ss for this
; reason; a struct copied from a ring-3-aware tutorial would misalign every
; field after eflags.

global idt_flush
extern isr_handler

idt_flush:
    mov eax, [esp+4]
    lidt [eax]
    ret

%macro ISR_NOERRCODE 1
global isr%1
isr%1:
    cli
    push dword 0        ; dummy error code, so the stack layout is uniform
    push dword %1
    jmp isr_common_stub
%endmacro

%macro ISR_ERRCODE 1
global isr%1
isr%1:
    cli
    push dword %1        ; vector number pushed after the CPU's real error code
    jmp isr_common_stub
%endmacro

ISR_NOERRCODE 0
ISR_NOERRCODE 1
ISR_NOERRCODE 2
ISR_NOERRCODE 3
ISR_NOERRCODE 4
ISR_NOERRCODE 5
ISR_NOERRCODE 6
ISR_NOERRCODE 7
ISR_ERRCODE   8
ISR_NOERRCODE 9
ISR_ERRCODE   10
ISR_ERRCODE   11
ISR_ERRCODE   12
ISR_ERRCODE   13
ISR_ERRCODE   14
ISR_NOERRCODE 15
ISR_NOERRCODE 16
ISR_NOERRCODE 17
ISR_NOERRCODE 18
ISR_NOERRCODE 19
ISR_NOERRCODE 20
ISR_NOERRCODE 21
ISR_NOERRCODE 22
ISR_NOERRCODE 23
ISR_NOERRCODE 24
ISR_NOERRCODE 25
ISR_NOERRCODE 26
ISR_NOERRCODE 27
ISR_NOERRCODE 28
ISR_NOERRCODE 29
ISR_NOERRCODE 30
ISR_NOERRCODE 31

; Stack layout at entry (low address -> high address), given no privilege
; change ever occurs in this kernel:
;   [esp+0]  ds (pushed below)
;   [esp+4..32] edi,esi,ebp,esp_dummy,ebx,edx,ecx,eax (pushed by pusha)
;   [esp+36] int_no
;   [esp+40] err_code
;   [esp+44] eip   \
;   [esp+48] cs     } pushed by the CPU automatically
;   [esp+52] eflags/
isr_common_stub:
    pusha

    mov ax, ds
    push eax

    mov ax, 0x10        ; kernel data selector (see boot/stage2.asm's GDT)
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax

    push esp             ; pass registers_t* to isr_handler
    call isr_handler
    add esp, 4

    pop eax
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax

    popa
    add esp, 8           ; discard int_no and err_code
    iret                 ; restores EFLAGS (incl. IF) as the CPU saved it -
                          ; no explicit sti needed or wanted here
