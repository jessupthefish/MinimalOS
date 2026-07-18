[BITS 16]
[ORG 0x8000]

; Stage 2 bootloader. Loaded by boot/boot.asm at physical 0x8000, still in
; real mode. Does the work that doesn't fit in a 512-byte boot sector:
;   1. Enable the A20 line (required to address anything above 1MB).
;   2. Load the kernel via BIOS INT 13h extensions (AH=42h, LBA-mode) into a
;      low staging buffer. Extended reads were chosen over classic CHS
;      (AH=02h) specifically to avoid hand-rolling CHS track/head/cylinder
;      increment logic across a read spanning many sectors - SeaBIOS/QEMU
;      supports extensions, and this removes a whole class of "silently
;      wraps at a track boundary" bugs.
;   3. Enter 32-bit protected mode.
;   4. Copy the staged kernel up to 0x100000 (1MB) and jump to it.
;
; Every real-mode step logs a breadcrumb to COM1 (raw port I/O, mirroring
; drivers/serial.c's protocol) so a hang here shows up in serial.log instead
; of just a frozen screen - this is exactly the highest-risk phase Phase 2's
; serial driver was built ahead of.

%define KERNEL_START_LBA     17     ; 1 (boot sector) + 16 (stage2 sectors)
%define KERNEL_SECTORS_TOTAL 900    ; fixed ceiling always read, regardless
                                    ; of actual kernel.bin size - see Makefile
%define STAGING_SEG          0x1000 ; physical 0x10000
%define KERNEL_LOAD_ADDR     0x100000
%define CHUNK_SECTORS        64     ; 32KB/chunk, safely under the 64KB
                                    ; real-mode segment window per read

stage2_start:
    mov [boot_drive], dl   ; boot drive passed in dl from stage1's far jump

    call serial_init
    mov si, msg_stage2
    call serial_puts
    mov si, msg_stage2
    call print

    ; --- Enable A20 (fast A20 via port 0x92) ---
    in al, 0x92
    or al, 2
    and al, 0xFE        ; don't touch bit 0 (fast reset)
    out 0x92, al
    mov si, msg_a20
    call serial_puts

    ; --- Confirm INT 13h extensions are present ---
    mov ah, 0x41
    mov bx, 0x55AA
    mov dl, [boot_drive]
    int 0x13
    jc no_extensions
    mov si, msg_ext_ok
    call serial_puts

    ; --- Load kernel into staging buffer (0x10000+) in 32KB chunks ---
    mov word [sectors_remaining], KERNEL_SECTORS_TOTAL
    mov dword [current_lba], KERNEL_START_LBA
    mov word [current_seg], STAGING_SEG

.read_loop:
    cmp word [sectors_remaining], 0
    je .read_done

    mov ax, [sectors_remaining]
    cmp ax, CHUNK_SECTORS
    jbe .chunk_size_ok
    mov ax, CHUNK_SECTORS
.chunk_size_ok:
    mov [dap_count], ax

    mov ax, [current_seg]
    mov [dap_seg], ax
    mov word [dap_offset], 0

    mov eax, [current_lba]
    mov [dap_lba_lo], eax
    mov dword [dap_lba_hi], 0

    mov si, dap
    mov ah, 0x42
    mov dl, [boot_drive]
    int 0x13
    jc disk_error

    movzx eax, word [dap_count]
    sub [sectors_remaining], ax
    add [current_lba], eax
    ; Advance dest by exactly CHUNK_SECTORS*512 = 32KB, matching what this
    ; chunk actually wrote. This was 0x1000 (64KB) until a real bug was
    ; found here: for any kernel over 64 sectors (CHUNK_SECTORS) - which
    ; nothing had been until Phase 9's growth - the segment jumped a full
    ; 64KB per chunk while each chunk only wrote 32KB, leaving a 32KB gap of
    ; stale/zeroed memory between chunks that the later contiguous
    ; rep movsb copy read right through, silently dropping every byte of
    ; kernel data from the second chunk onward. 0x800 segment units * 16
    ; bytes/unit = 0x8000 = 32768 bytes = CHUNK_SECTORS*512, exactly.
    add word [current_seg], 0x800

    jmp .read_loop

.read_done:
    mov si, msg_kernel_loaded
    call serial_puts

    ; --- Enter protected mode ---
    mov si, msg_pm
    call serial_puts
    cli
    lgdt [gdt_desc]
    mov eax, cr0
    or al, 1
    mov cr0, eax
    jmp CODE_SEL:pm_entry

no_extensions:
    mov si, msg_no_ext
    call serial_puts
    mov si, msg_no_ext
    call print
    jmp hang

disk_error:
    mov si, msg_disk_err
    call serial_puts
    jmp hang

hang:
    mov si, msg_error
    call print
.loop:
    hlt
    jmp .loop

; ---- real-mode helpers ----

print:
    push ax
.loop:
    lodsb
    test al, al
    jz .done
    mov ah, 0x0E
    int 0x10
    jmp .loop
.done:
    pop ax
    ret

serial_init:
    push ax
    push dx
    mov dx, 0x3F9
    mov al, 0x00
    out dx, al
    mov dx, 0x3FB
    mov al, 0x80
    out dx, al
    mov dx, 0x3F8
    mov al, 0x03
    out dx, al
    mov dx, 0x3F9
    mov al, 0x00
    out dx, al
    mov dx, 0x3FB
    mov al, 0x03
    out dx, al
    mov dx, 0x3FA
    mov al, 0xC7
    out dx, al
    mov dx, 0x3FC
    mov al, 0x03
    out dx, al
    pop dx
    pop ax
    ret

serial_putc:        ; al = char
    push dx
    push ax
.wait:
    mov dx, 0x3FD
    in al, dx
    test al, 0x20
    jz .wait
    pop ax
    push ax
    mov dx, 0x3F8
    out dx, al
    pop ax
    pop dx
    ret

serial_puts:         ; si = pointer to null-terminated string
    push ax
    push si
.loop:
    lodsb
    test al, al
    jz .done
    call serial_putc
    jmp .loop
.done:
    pop si
    pop ax
    ret

;Data
boot_drive: db 0
msg_stage2: db 'Stage2 running', 13, 10, 0
msg_a20: db 'A20 enabled', 13, 10, 0
msg_ext_ok: db 'INT13h extensions OK', 13, 10, 0
msg_no_ext: db 'ERROR: no INT13h extensions', 13, 10, 0
msg_kernel_loaded: db 'Kernel staged', 13, 10, 0
msg_pm: db 'Entering protected mode', 13, 10, 0
msg_disk_err: db 'ERROR: disk read failed', 13, 10, 0
msg_error: db 'STAGE2 ERROR', 13, 10, 0

sectors_remaining: dw 0
current_lba: dd 0
current_seg: dw 0

; Disk Address Packet for INT 13h AH=42h extended read
align 4
dap:
    db 0x10             ; packet size
    db 0                 ; reserved
dap_count: dw 0          ; sector count for this chunk
dap_offset: dw 0         ; dest offset (always 0)
dap_seg: dw 0             ; dest segment
dap_lba_lo: dd 0          ; starting LBA (low 32 bits)
dap_lba_hi: dd 0          ; starting LBA (high 32 bits, always 0)

;GDT (flat code/data descriptors, same as the pre-Phase-3 bootloader used)
gdt_start:
    dq 0
gdt_code:
    dw 0xFFFF, 0
    db 0, 0x9A, 0xCF, 0
gdt_data:
    dw 0xFFFF, 0
    db 0, 0x92, 0xCF, 0
gdt_end:

CODE_SEL equ gdt_code - gdt_start
DATA_SEL equ gdt_data - gdt_start

gdt_desc:
    dw gdt_end - gdt_start - 1
    dd gdt_start

[BITS 32]
pm_entry:
    mov ax, DATA_SEL
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, 0x90000

    ; Copy the staged kernel from 0x10000 up to 0x100000 (1MB).
    mov esi, 0x10000
    mov edi, KERNEL_LOAD_ADDR
    mov ecx, KERNEL_SECTORS_TOTAL * 512
    rep movsb

    jmp KERNEL_LOAD_ADDR
