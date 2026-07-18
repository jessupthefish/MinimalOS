[BITS 16]
[ORG 0x7C00]

; Must match MAX_KERNEL_SECTORS in build.sh. The kernel is loaded at 0x1000,
; and this boot sector itself is still resident (and running) at 0x7C00-0x7DFF
; in real mode — so the read must not reach 0x7C00, or it clobbers this code
; mid-execution and hangs. (0x7C00 - 0x1000) / 512 = 54 sectors is the hard
; ceiling; 52 keeps a small margin below that.
%define KERNEL_SECTORS 52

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

    ;Load kernel from disk
    mov bx, 0x1000      ; Load at 0x1000
    mov dh, 0           ; Head 0
    mov dl, [boot_drive]; Use saved boot drive
    mov ch, 0           ; Cylinder 0
    mov cl, 2           ; Sector 2
    mov ah, 0x02        ; Read sectors
    mov al, KERNEL_SECTORS ; Read KERNEL_SECTORS sectors (must match build.sh's MAX_KERNEL_SECTORS,
                            ; and stay below the file table at LBA sector 100)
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
    jmp 0x1000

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