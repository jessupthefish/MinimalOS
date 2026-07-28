[BITS 16]
[ORG 0x7C00]

start:
    ;Set up segments
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00
    sti

    ;Save boot drive
    mov [boot_drive], dl

    ;Print loading message
    mov si, msg_loading
    call print

    ;Load kernel from disk using LBA (int 13h AH=42h).
    ;CHS reads (AH=02h) are capped at one track per call, so the sector count
    ;silently becomes a hard ceiling as the kernel grows, and they also fail
    ;under some USB-HDD boot emulations. The extended read has neither problem.
    mov si, dap
    mov ah, 0x42
    mov dl, [boot_drive]
    int 0x13
    jc error

    mov si, msg_ok
    call print

    cli
    lgdt [gdt_desc]
    mov eax, cr0
    or al, 1
    mov cr0, eax
    jmp 0x08:start_pm

error:
    mov si, msg_error
    call print
.hang:
    hlt
    jmp .hang

print:
    lodsb
    test al, al
    jz .done
    mov ah, 0x0E
    int 0x10
    jmp print
.done:
    ret

[BITS 32]
start_pm:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, 0x90000
    jmp 0x10000

;Disk Address Packet for the extended read
align 4
dap:
    db 0x10             ; packet size
    db 0                ; reserved
    dw 128              ; sectors to read (64 KB)
    dw 0x0000           ; destination offset
    dw 0x1000           ; destination segment -> 1000:0000 = 0x10000
    dd 1                ; starting LBA (kernel begins at LBA 1)
    dd 0                ; LBA high dword

;Data
boot_drive: db 0
msg_loading: db 'Loading...', 0
msg_ok: db 'OK', 13, 10, 0
msg_error: db 'ERROR!', 13, 10, 0

;GDT
gdt_start:
    dq 0
gdt_code:
    dw 0xFFFF, 0
    db 0, 0x9A, 0xCF, 0
gdt_data:
    dw 0xFFFF, 0
    db 0, 0x92, 0xCF, 0
gdt_end:

gdt_desc:
    dw gdt_end - gdt_start - 1
    dd gdt_start

times 510-($-$$) db 0
dw 0xAA55