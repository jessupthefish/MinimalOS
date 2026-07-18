CC      := i686-elf-gcc
LD      := i686-elf-ld
OBJCOPY := i686-elf-objcopy
NASM    := nasm

CFLAGS  := -std=gnu11 -ffreestanding -nostdlib -O2 -Wall -MMD -MP

# boot/boot.asm uses classic CHS INT 13h/AH=02h starting at sector 2 to load
# the kernel at 0x1000, while the boot sector itself is still resident and
# running at 0x7C00-0x7DFF; a read that reaches 0x7C00 clobbers the running
# bootloader mid-execution. (0x7C00-0x1000)/512 = 54 sectors is the hard
# ceiling, 52 keeps a small margin below that. Must match KERNEL_SECTORS in
# boot/boot.asm.
MAX_KERNEL_SECTORS := 52

C_SRCS := $(wildcard kernel/*.c drivers/*.c fs/*.c mm/*.c llm/*.c lib/*.c userland/*.c)
C_OBJS := $(C_SRCS:.c=.o)
ASM_ENTRY_OBJ := kernel/entry.o
ALL_OBJS := $(ASM_ENTRY_OBJ) $(C_OBJS)
DEPS := $(C_OBJS:.o=.d)

.PHONY: all image run test clean

all: image

kernel.elf: $(ALL_OBJS) linker.ld
	$(LD) -T linker.ld -o $@ $(ALL_OBJS)

kernel.bin: kernel.elf
	$(OBJCOPY) -O binary $< $@
	@size=$$(stat -f%z $@ 2>/dev/null || stat -c%s $@); \
	sectors=$$(( (size + 511) / 512 )); \
	if [ $$sectors -gt $(MAX_KERNEL_SECTORS) ]; then \
		echo "ERROR: kernel.bin is $$size bytes ($$sectors sectors)," >&2; \
		echo "       exceeding the $(MAX_KERNEL_SECTORS) sectors boot/boot.asm loads." >&2; \
		echo "       Bump KERNEL_SECTORS in boot/boot.asm and MAX_KERNEL_SECTORS here (keep both < 100)." >&2; \
		exit 1; \
	fi; \
	echo "Kernel size OK: $$size bytes ($$sectors/$(MAX_KERNEL_SECTORS) sectors)"

boot.bin: boot/boot.asm
	$(NASM) -f bin $< -o $@

kernel/entry.o: kernel/entry.asm
	$(NASM) -f elf32 $< -o $@

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

image: boot.bin kernel.bin
	./scripts/mkimage.sh boot.bin kernel.bin os.img

run: image
	qemu-system-i386 -m 1G -drive file=os.img,format=raw

test: image
	./scripts/qemu-test.sh start

clean:
	rm -f kernel.elf kernel.bin boot.bin os.img
	rm -f $(ALL_OBJS) $(DEPS)

-include $(DEPS)
