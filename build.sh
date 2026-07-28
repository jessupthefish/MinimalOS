#!/bin/bash

echo "=== Building MinimalOS ==="

#Assemble bootloader
nasm -f bin boot.asm -o boot.bin || exit 1

#Assemble entry
nasm -f elf32 entry.asm -o entry.o || exit 1

#Assemble interrupt stubs
nasm -f elf32 isr.asm -o isr.o || exit 1

#Compile kernel
i686-elf-gcc -c kernel.c -o kernel.o -ffreestanding -nostdlib -O2 -I. || exit 1

#Compile LLM
i686-elf-gcc -c llama_kernel.c -o llama_kernel.o -ffreestanding -nostdlib -O2 -I. || exit 1

#Compile tokenizer
i686-elf-gcc -c tokenizer.c -o tokenizer.o -std=c11 -ffreestanding -O2 || exit 1

#Link kernel
i686-elf-ld -T linker.ld -o kernel.elf entry.o isr.o kernel.o llama_kernel.o tokenizer.o || exit 1

#Convert to binary
i686-elf-objcopy -O binary kernel.elf kernel.bin || exit 1

#Guard: the bootloader reads a fixed sector count with a single int 13h call.
#Exceeding it truncates the kernel silently and the machine hangs with no
#diagnostic, so fail loudly here instead.
BOOT_SECTORS=128
KERNEL_BYTES=$(stat -c%s kernel.bin)
KERNEL_SECTORS=$(( (KERNEL_BYTES + 511) / 512 ))
echo "  kernel.bin: ${KERNEL_BYTES} bytes = ${KERNEL_SECTORS} sectors (loader reads ${BOOT_SECTORS})"
if [ "$KERNEL_SECTORS" -gt "$BOOT_SECTORS" ]; then
    echo "  ERROR: kernel exceeds what boot.asm loads. Raise the sector count in the DAP in boot.asm."
  
  
    exit 1
fi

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
    write_le32 123
    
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