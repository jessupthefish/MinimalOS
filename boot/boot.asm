[BITS 16]
[ORG 0x7C00]

; Stage 1 bootloader. Must fit in exactly 512 bytes (BIOS boot sector
; constraint). Its only job is to load Stage 2 (which has real headroom to
; do A20/protected-mode/extended-disk-read work) and jump to it, still in
; real mode. See boot/stage2.asm for why the kernel no longer loads directly
; at 0x1000 the way it used to.
%define STAGE2_LOAD_SEG 0x0000
%define STAGE2_LOAD_OFF 0x8000   ; physical 0x8000 - above this boot sector
                                 ; (0x7C00-0x7DFF), no collision risk
%define STAGE2_SECTORS  16       ; 8KB - generous headroom for stage2 code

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

    ;Load stage2 from disk (LBA 1, right after this boot sector)
    mov bx, STAGE2_LOAD_OFF
    mov dh, 0           ; Head 0
    mov dl, [boot_drive]
    mov ch, 0           ; Cylinder 0
    mov cl, 2            ; Sector 2 (LBA 1, 1-indexed CHS sector)
    mov ah, 0x02
    mov al, STAGE2_SECTORS
    int 0x13
    jc error

    mov si, msg_ok
    call print

    ; Jump into stage2, still in real mode. Pass the boot drive in dl.
    mov dl, [boot_drive]
    jmp STAGE2_LOAD_SEG:STAGE2_LOAD_OFF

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

;Data
boot_drive: db 0
msg_loading: db 'Loading stage2...', 0
msg_ok: db 'OK', 13, 10, 0
msg_error: db 'ERROR!', 13, 10, 0

times 510-($-$$) db 0
dw 0xAA55
