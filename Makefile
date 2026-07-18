CC      := i686-elf-gcc
LD      := i686-elf-ld
OBJCOPY := i686-elf-objcopy
NASM    := nasm

CFLAGS  := -std=gnu11 -ffreestanding -nostdlib -O2 -Wall -MMD -MP

# The kernel loads at 1MB now (boot/stage2.asm stages it via BIOS extended
# reads, then copies it up in protected mode - see that file for why). Stage2
# always reads a fixed KERNEL_SECTORS_TOTAL ceiling regardless of the actual
# kernel.bin size, so this guard exists to catch kernel.bin ever silently
# growing past what stage2 will actually read (which would truncate it in
# memory with no error) - not to gate boot itself. Must match
# KERNEL_SECTORS_TOTAL in boot/stage2.asm, and must stay under 983 sectors
# (LBA 17 where the kernel starts, up to LBA 1000 where the file table
# starts - see scripts/mkimage.sh).
MAX_KERNEL_SECTORS := 900

# Stage2 itself must fit in the STAGE2_SECTORS sectors boot/boot.asm loads it
# in (16 sectors / 8KB - generous headroom for what stage2.asm actually needs).
MAX_STAGE2_SECTORS := 16

C_SRCS := $(wildcard kernel/*.c drivers/*.c fs/*.c mm/*.c llm/*.c lib/*.c userland/*.c gui/*.c nlp/*.c)
C_OBJS := $(C_SRCS:.c=.o)
# kernel/*.asm (entry.asm, isr.asm, ...) assemble to elf32 objects and link
# alongside the C objects. boot/*.asm is separate - raw flat binaries, not
# linked into kernel.elf at all (see the boot.bin/stage2.bin rules below).
ASM_SRCS := $(wildcard kernel/*.asm)
ASM_OBJS := $(ASM_SRCS:.asm=.o)
ALL_OBJS := $(ASM_OBJS) $(C_OBJS)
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

stage2.bin: boot/stage2.asm
	$(NASM) -f bin $< -o $@
	@size=$$(stat -f%z $@ 2>/dev/null || stat -c%s $@); \
	sectors=$$(( (size + 511) / 512 )); \
	if [ $$sectors -gt $(MAX_STAGE2_SECTORS) ]; then \
		echo "ERROR: stage2.bin is $$size bytes ($$sectors sectors)," >&2; \
		echo "       exceeding the $(MAX_STAGE2_SECTORS) sectors boot/boot.asm loads." >&2; \
		echo "       Bump STAGE2_SECTORS in boot/boot.asm and MAX_STAGE2_SECTORS here." >&2; \
		exit 1; \
	fi; \
	echo "Stage2 size OK: $$size bytes ($$sectors/$(MAX_STAGE2_SECTORS) sectors)"

kernel/%.o: kernel/%.asm
	$(NASM) -f elf32 $< -o $@

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

image: boot.bin stage2.bin kernel.bin
	./scripts/mkimage.sh boot.bin stage2.bin kernel.bin os.img

run: image
	qemu-system-i386 -m 1G -drive file=os.img,format=raw

test: image
	./scripts/qemu-test.sh start

clean:
	rm -f kernel.elf kernel.bin boot.bin stage2.bin os.img
	rm -f $(ALL_OBJS) $(DEPS)

-include $(DEPS)
