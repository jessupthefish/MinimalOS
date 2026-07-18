#!/bin/bash

echo "=== Building MinimalOS ==="

#Assemble bootloader
nasm -f bin boot.asm -o boot.bin || exit 1

#Assemble entry
nasm -f elf32 entry.asm -o entry.o || exit 1

#Compile kernel
i686-elf-gcc -c kernel.c -o kernel.o -ffreestanding -nostdlib -O2 -I. || exit 1

#Compile LLM
i686-elf-gcc -c llama_kernel.c -o llama_kernel.o -ffreestanding -nostdlib -O2 -I. || exit 1

#Compile tokenizer
i686-elf-gcc -c tokenizer.c -o tokenizer.o -std=c11 -ffreestanding -O2 || exit 1

#Link kernel
i686-elf-ld -T linker.ld -o kernel.elf entry.o kernel.o llama_kernel.o tokenizer.o || exit 1

#Convert to binary
i686-elf-objcopy -O binary kernel.elf kernel.bin || exit 1

#Guard against boot.asm's fixed-size sector load silently truncating the kernel.
#MAX_KERNEL_SECTORS must match KERNEL_SECTORS in boot.asm. Capped at 52: the
#kernel loads at 0x1000 while the boot sector itself is still running at
#0x7C00-0x7DFF, so the read must stay below (0x7C00-0x1000)/512 = 54 sectors
#or it clobbers the running bootloader mid-execution and hangs (also
#comfortably below the file table at LBA sector 100).
MAX_KERNEL_SECTORS=52
KERNEL_SIZE=$(stat -f%z kernel.bin 2>/dev/null || stat -c%s kernel.bin)
KERNEL_SECTORS=$(( (KERNEL_SIZE + 511) / 512 ))
if [ "$KERNEL_SECTORS" -gt "$MAX_KERNEL_SECTORS" ]; then
    echo "ERROR: kernel.bin is $KERNEL_SIZE bytes ($KERNEL_SECTORS sectors)," >&2
    echo "       exceeding the $MAX_KERNEL_SECTORS sectors boot.asm loads." >&2
    echo "       Bump KERNEL_SECTORS in boot.asm and MAX_KERNEL_SECTORS here (keep both < 100)." >&2
    exit 1
fi
echo "Kernel size OK: $KERNEL_SIZE bytes ($KERNEL_SECTORS/$MAX_KERNEL_SECTORS sectors)"

echo "=== Creating Filesystem ==="

#Create disk image
dd if=/dev/zero of=os.img bs=1M count=100 2>/dev/null

#Write bootloader and kernel
dd if=boot.bin of=os.img conv=notrunc 2>/dev/null
dd if=kernel.bin of=os.img bs=512 seek=1 conv=notrunc 2>/dev/null

#Helper function
write_le32() {
    printf "\\x$(printf '%02x' $(($1 & 0xFF)))"
    printf "\\x$(printf '%02x' $(($1 >> 8 & 0xFF)))"
    printf "\\x$(printf '%02x' $(($1 >> 16 & 0xFF)))"
    printf "\\x$(printf '%02x' $(($1 >> 24 & 0xFF)))"
}

# File sizes
SIZE_15M=60816028
SIZE_TOK=433869

#Create file table at sector 100
{
    write_le32 3
    
    #test.txt
    printf "test.txt"
    printf '\0%.0s' {1..24}
    write_le32 101
    write_le32 12  # "I'M ALIVE!!\n" is 12 bytes (see file write below)
    
    #stories15m.bin
    printf "stories15m.bin"
    printf '\0%.0s' {1..18}
    write_le32 200
    write_le32 $SIZE_15M
    
    #tokenizer.bin
    printf "tokenizer.bin"
    printf '\0%.0s' {1..19}
    write_le32 120000
    write_le32 $SIZE_TOK
} | dd of=os.img bs=512 seek=100 conv=notrunc 2>/dev/null

#Write files
echo "I'M ALIVE!!" | dd of=os.img bs=512 seek=101 conv=notrunc 2>/dev/null
dd if=stories15m.bin of=os.img bs=512 seek=200 conv=notrunc 2>/dev/null
dd if=tokenizer.bin of=os.img bs=512 seek=120000 conv=notrunc 2>/dev/null

echo ""
echo "✓ Build complete!"
echo "Run: qemu-system-i386 -m 1G -hda os.img"
echo ""