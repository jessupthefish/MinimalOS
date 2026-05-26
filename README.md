# MinimalOS — x86 OS with Integrated LLM

A minimal x86 operating system that runs LLM inference directly in kernel space with no underlying OS.

## Overview

**MinimalOS** is a custom-built operating system written from scratch in x86 assembly and C. It boots via a custom bootloader, initializes memory and a sector-based filesystem, then runs a 15-million parameter Llama 2 transformer for text generation — all in a freestanding environment with no standard library.

### Key Features

- **Custom Bootloader** — x86 assembly, loads the kernel from disk via BIOS int 13h
- **Freestanding C Kernel** — no libc, no OS underneath; everything implemented from scratch
- **Memory Allocator** — first-fit allocator with block splitting and coalescing (~496MB heap)
- **Sector-based Filesystem** — simple flat filesystem stored on a raw disk image
- **LLM Inference Engine** — complete Llama 2 transformer: RMSNorm, RoPE, multi-head attention, SiLU FFN
- **BPE Tokenizer** — byte-pair encoding with 32K vocabulary
- **Interactive Shell** — command-line interface with keyboard driver
- **Custom Math** — `sqrtf` (Newton's method) and `expf` (Taylor series), no libm

### Technical Specifications

| Property | Value |
|---|---|
| Architecture | x86 (32-bit protected mode) |
| Language | C (kernel, LLM), x86 Assembly (boot, entry) |
| Model | stories15M — 15M parameters, 6 layers, 288 dimensions |
| Tokenizer | BPE, 32,768 token vocabulary |
| Heap | 496MB (0x500000 – 0x1F500000) |
| Disk Image | 100MB raw, sector-based |
| Runs in | QEMU (`qemu-system-i386`) |

## Project Structure

```
minimalos/
├── boot.asm          # Stage 1 bootloader (real mode → protected mode)
├── entry.asm         # Kernel entry point (calls kernel_main)
├── kernel.c          # Shell, VGA driver, keyboard, command dispatch
├── llama_kernel.c    # Transformer inference engine (adapted from llama2.c)
├── tokenizer.c       # BPE tokenizer
├── disk.h            # ATA PIO disk driver
├── fs.h              # Filesystem (fopen/fread/fseek/fclose)
├── malloc.h          # Memory allocator (malloc/free/memset/memcpy)
├── math.h            # Math functions (sqrtf, expf, fabsf)
├── stdio.h           # VGA printf-style output
├── string.h          # String utilities (strcmp, strncmp, strlen)
├── linker.ld         # Linker script — kernel loads at 0x1000
├── build.sh          # Build + disk image creation script
├── stories15m.bin    # Model weights — NOT in repo, see Download below
└── tokenizer.bin     # BPE vocabulary — NOT in repo, see Download below
```

## Build

### Prerequisites

```bash
# macOS
brew install i686-elf-gcc i686-elf-binutils nasm qemu

# Ubuntu/Debian
sudo apt install gcc-i686-linux-gnu binutils-i686-linux-gnu nasm qemu-system-x86
```

### Download Model Files

The model and tokenizer are not stored in this repo (binary files, 58MB+).

```bash
# stories15M model weights
wget https://huggingface.co/karpathy/tinyllamas/resolve/main/stories15M.bin -O stories15m.bin

# BPE tokenizer (from karpathy/llama2.c)
wget https://github.com/karpathy/llama2.c/raw/master/tokenizer.bin
```

### Build and Run

```bash
./build.sh
qemu-system-i386 -m 1G -drive file=os.img,format=raw
```

## Shell Commands

```
help                        Show available commands
ls                          List files in filesystem
clear                       Clear screen
meminfo                     Show heap address and size
hello                       Print greeting
load [filename]             Load and preview a file (default: test.txt)
llm load stories15m.bin     Load the language model and tokenizer
llm chat <prompt>           Generate text from a prompt
exit                        Halt the system
```

### Example session

```
MinimalOS v1.0
==============

Initializing systems...
  [*] Memory allocator... OK
  [*] Filesystem... OK (3 files)
  [*] LLM subsystem... OK

Type 'help' for commands

> llm load stories15m.bin
Loading model: stories15m.bin
Loading tokenizer...
Model loaded (15M parameters)

> llm chat Once upon a time
Generating up to 100 tokens...

Once upon a time there was a little girl named Lily...
```

## LLM Implementation

The inference engine in `llama_kernel.c` is a port of [Karpathy's llama2.c](https://github.com/karpathy/llama2.c) adapted for a freestanding kernel environment:

- All `stdio.h`/`stdlib.h` calls replaced with custom kernel implementations
- File I/O uses the kernel's sector-based filesystem
- Memory allocation uses the kernel's custom allocator
- `sqrtf` and `expf` implemented from scratch in `math.h`

**Transformer architecture** (per forward pass):
1. Token embedding lookup
2. For each of 6 layers: RMSNorm → multi-head attention (RoPE) → residual → RMSNorm → FFN (SiLU) → residual
3. Final RMSNorm → linear projection → greedy argmax sampling

## References

- [llama2.c](https://github.com/karpathy/llama2.c) — Andrej Karpathy's minimal Llama 2 inference
- [OSDev Wiki](https://wiki.osdev.org/) — bare metal x86 development reference
- [Llama 2](https://arxiv.org/abs/2307.09288) — Touvron et al., Meta AI
