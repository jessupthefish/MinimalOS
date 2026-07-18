#!/bin/bash
# Builds os.img with the post-Phase-3 disk layout:
#   LBA 0        boot sector (boot.bin)
#   LBA 1-16     stage2 (stage2.bin, up to 16 sectors / 8KB)
#   LBA 17-999   kernel (kernel.bin, up to 900 sectors / ~450KB - see Makefile)
#   LBA 1000     file table
#   LBA 1001     test.txt
#   LBA 1100     stories15m.bin
#   LBA 120000   tokenizer.bin
# Sector numbers here must match KERNEL_START_LBA/STAGE2_SECTORS in
# boot/stage2.asm and FILE_TABLE_SECTOR in fs/fs.h.
set -euo pipefail

BOOT_BIN="${1:?usage: mkimage.sh <boot.bin> <stage2.bin> <kernel.bin> <out.img>}"
STAGE2_BIN="${2:?usage: mkimage.sh <boot.bin> <stage2.bin> <kernel.bin> <out.img>}"
KERNEL_BIN="${3:?usage: mkimage.sh <boot.bin> <stage2.bin> <kernel.bin> <out.img>}"
OUT_IMG="${4:?usage: mkimage.sh <boot.bin> <stage2.bin> <kernel.bin> <out.img>}"

dd if=/dev/zero of="$OUT_IMG" bs=1M count=100 2>/dev/null

dd if="$BOOT_BIN" of="$OUT_IMG" conv=notrunc 2>/dev/null
dd if="$STAGE2_BIN" of="$OUT_IMG" bs=512 seek=1 conv=notrunc 2>/dev/null
dd if="$KERNEL_BIN" of="$OUT_IMG" bs=512 seek=17 conv=notrunc 2>/dev/null

write_le32() {
    printf "\\x$(printf '%02x' $(($1 & 0xFF)))"
    printf "\\x$(printf '%02x' $(($1 >> 8 & 0xFF)))"
    printf "\\x$(printf '%02x' $(($1 >> 16 & 0xFF)))"
    printf "\\x$(printf '%02x' $(($1 >> 24 & 0xFF)))"
}

# File sizes
SIZE_15M=60816028
SIZE_TOK=433869

# Create file table at sector 1000
{
    write_le32 3

    # test.txt
    printf "test.txt"
    printf '\0%.0s' {1..24}
    write_le32 1001
    write_le32 12  # "I'M ALIVE!!\n" is 12 bytes (see file write below)

    # stories15m.bin
    printf "stories15m.bin"
    printf '\0%.0s' {1..18}
    write_le32 1100
    write_le32 $SIZE_15M

    # tokenizer.bin
    printf "tokenizer.bin"
    printf '\0%.0s' {1..19}
    write_le32 120000
    write_le32 $SIZE_TOK
} | dd of="$OUT_IMG" bs=512 seek=1000 conv=notrunc 2>/dev/null

# Write files
echo "I'M ALIVE!!" | dd of="$OUT_IMG" bs=512 seek=1001 conv=notrunc 2>/dev/null
if [ -f stories15m.bin ]; then
    dd if=stories15m.bin of="$OUT_IMG" bs=512 seek=1100 conv=notrunc 2>/dev/null
fi
if [ -f tokenizer.bin ]; then
    dd if=tokenizer.bin of="$OUT_IMG" bs=512 seek=120000 conv=notrunc 2>/dev/null
fi

echo "image built: $OUT_IMG"
