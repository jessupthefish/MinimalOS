#!/bin/bash
# Builds os.img: bootloader at sector 0, kernel at sector 1, a hand-built
# file table at sector 100, and the file contents after that. Split out of
# the old build.sh so the Makefile can call it as a single step.
set -euo pipefail

BOOT_BIN="${1:?usage: mkimage.sh <boot.bin> <kernel.bin> <out.img>}"
KERNEL_BIN="${2:?usage: mkimage.sh <boot.bin> <kernel.bin> <out.img>}"
OUT_IMG="${3:?usage: mkimage.sh <boot.bin> <kernel.bin> <out.img>}"

dd if=/dev/zero of="$OUT_IMG" bs=1M count=100 2>/dev/null

dd if="$BOOT_BIN" of="$OUT_IMG" conv=notrunc 2>/dev/null
dd if="$KERNEL_BIN" of="$OUT_IMG" bs=512 seek=1 conv=notrunc 2>/dev/null

write_le32() {
    printf "\\x$(printf '%02x' $(($1 & 0xFF)))"
    printf "\\x$(printf '%02x' $(($1 >> 8 & 0xFF)))"
    printf "\\x$(printf '%02x' $(($1 >> 16 & 0xFF)))"
    printf "\\x$(printf '%02x' $(($1 >> 24 & 0xFF)))"
}

# File sizes
SIZE_15M=60816028
SIZE_TOK=433869

# Create file table at sector 100
{
    write_le32 3

    # test.txt
    printf "test.txt"
    printf '\0%.0s' {1..24}
    write_le32 101
    write_le32 12  # "I'M ALIVE!!\n" is 12 bytes (see file write below)

    # stories15m.bin
    printf "stories15m.bin"
    printf '\0%.0s' {1..18}
    write_le32 200
    write_le32 $SIZE_15M

    # tokenizer.bin
    printf "tokenizer.bin"
    printf '\0%.0s' {1..19}
    write_le32 120000
    write_le32 $SIZE_TOK
} | dd of="$OUT_IMG" bs=512 seek=100 conv=notrunc 2>/dev/null

# Write files
echo "I'M ALIVE!!" | dd of="$OUT_IMG" bs=512 seek=101 conv=notrunc 2>/dev/null
if [ -f stories15m.bin ]; then
    dd if=stories15m.bin of="$OUT_IMG" bs=512 seek=200 conv=notrunc 2>/dev/null
fi
if [ -f tokenizer.bin ]; then
    dd if=tokenizer.bin of="$OUT_IMG" bs=512 seek=120000 conv=notrunc 2>/dev/null
fi

echo "image built: $OUT_IMG"
