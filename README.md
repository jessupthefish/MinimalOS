# NaturalLanguageOS - speak your commands

A bare-metal x86 operating system, written from scratch, that understands plain English at the command line. Type `move to desktop` and it runs `cd Desktop`. Type `make a folder called notes` and it runs `mkdir notes`. No shell scripting to memorize - just say what you want.

Under the hood it's still a real, from-scratch kernel: a custom two-stage bootloader, preemptive multitasking, a writable filesystem, a mouse-driven GUI, and a 15-million-parameter LLM running entirely in kernel space with no host OS underneath - the natural-language interpreter reuses that model's real neural embeddings to understand intent, not a hardcoded lookup table.

## How the natural-language interpreter works

Every command you type is checked against the kernel's exact command set first (so `cd Desktop`, `mkdir notes`, etc. all still work exactly as typed - this is additive, not a replacement). Anything that doesn't match falls through to a two-layer interpreter:

1. **Pattern layer** (instant, no model needed): a trigger-phrase table covers common phrasings - "move/go/navigate to X", "make a folder called X", "show me X", "delete X", "copy X to Y", and more - translating them into the equivalent real command.
2. **Embedding-similarity layer** (only tried if the pattern layer finds no match): reuses the loaded LLM's actual token embedding table as a similarity engine. Your sentence and a reference phrase for each known command both get embedded the same way; whichever command's reference phrase is closest by cosine similarity wins. This is genuine model-driven understanding, not string matching, and generalizes to phrasings nobody explicitly wrote a pattern for.

Every translation is echoed before it runs (`-> cd Desktop`) so you always see what the system understood.

**Why not just ask the model to generate the command?** The bundled model (stories15M) was trained purely on children's stories, never instruction-tuned - a genuinely bigger instruction-following model isn't practical in this environment (no GPU, no quantization, CPU-only float32 math in QEMU's software emulation; even a "small" 1B-parameter model would need ~4GB of weights and take minutes per response). Embedding similarity gets real, model-driven intent understanding out of the model that's actually usable here.

## Overview

Boots via a custom two-stage bootloader, initializes a real IDT/PIC/preemptive scheduler, mounts a writable filesystem, and drops into a shell backed by the natural-language interpreter above. A 15-million-parameter Llama 2 transformer runs inference directly in kernel space (`llm chat <prompt>`), and a mouse-driven GUI desktop (`gui`) runs on top of a hand-rolled VGA driver stack - all in a freestanding environment with no standard library.

### Key Features

- **Natural-language shell** - plain English commands, pattern + embedding-similarity interpretation (see above)
- **Custom two-stage bootloader** - x86 assembly, loads the kernel at 1MB via BIOS extended reads
- **Freestanding C kernel** - no libc, no OS underneath
- **Preemptive multitasking** - a real scheduler, context switching, timer-IRQ-driven preemption
- **MinFS** - a writable filesystem (directories, persistence across reboots) alongside a flat read-only asset mechanism for bundled files
- **Mouse-driven GUI** - PS/2 mouse, draggable windows, click-driven widgets, a paint canvas, all in VGA mode 13h
- **LLM inference engine** - Llama 2 transformer: RMSNorm, RoPE, multi-head attention, SiLU FFN
- **BPE tokenizer** - byte-pair encoding with 32K vocabulary
- **Drivers** - PS/2 keyboard and mouse, PC speaker, PCI bus enumeration, ATA PIO disk, serial debug console
- **Memory allocator** - first-fit allocator with block splitting and coalescing (~496MB heap)
- **Custom math** - `sqrtf` (Newton's method) and `expf` (Taylor series), no libm

### Technical Specifications

| Property | Value |
|---|---|
| Architecture | x86 (32-bit protected mode) |
| Language | C (kernel, LLM, GUI, NL interpreter), x86 Assembly (boot, entry, context switch) |
| Model | stories15M - 15M parameters, 6 layers, 288 dimensions |
| Tokenizer | BPE, 32,768 token vocabulary |
| Heap | 496MB (0x500000 -> 0x1F500000) |
| Disk Image | 100MB raw, sector-based |
| Runs in | QEMU (`qemu-system-i386`) |

## Project Structure

```
naturallanguageos/
├── boot/             boot.asm, stage2.asm      # Two-stage bootloader (real mode -> protected mode, kernel loads at 1MB)
├── kernel/           entry.asm, main.c, shell.c, sched.c, switch.asm, idt.c, irq.c, timer.c, panic.c
├── drivers/          vga_text.c, vga_gfx.c, vga_font.c, keyboard.c, mouse.c, speaker.c, pci.c, disk.c, pic.c, serial.c
├── fs/               fs.c (flat read-only assets), minfs.c (writable filesystem, directories)
├── mm/               pmm.c              # Memory allocator (malloc/free)
├── llm/              llama_kernel.c, tokenizer.c   # Transformer inference engine + BPE tokenizer
├── nlp/              nlp.c              # Natural-language interpreter (pattern + embedding-similarity layers)
├── gui/              gui.c, text.c      # Mouse-driven window manager and font rendering
├── lib/              string.c, math.h, stdio.c     # Freestanding libc-alikes
├── docs/             PROGRESS.md        # Build-out plan and running progress log
├── scripts/          qemu-test.sh, mkimage.sh      # QEMU test harness, disk image builder
├── linker.ld         # Linker script - kernel loads at 0x100000 (1MB)
├── Makefile          # Build + disk image creation (incremental, dependency-tracked)
├── stories15m.bin    # Model weights - NOT in repo, see Download below
└── tokenizer.bin     # BPE vocabulary - NOT in repo, see Download below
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
make            # builds os.img (incremental — only rebuilds changed files)
make run         # builds (if needed) and boots in qemu-system-i386
```

`scripts/qemu-test.sh` wraps a headless QEMU instance with a monitor socket for scripted testing (screenshots, simulated keystrokes/mouse) — see that file for usage.

## Try it

```
> move to Desktop
-> cd Desktop
Desktop> make a folder called Photos
-> mkdir Photos
Desktop> what files are here
-> lsm
MinFS Desktop:
  [DIR] Photos
Desktop> gui
```

Type `help` at the shell prompt for the full native command list (still there, and still works exactly as typed) alongside the natural-language interpreter.

## LLM Implementation

The inference engine in `llm/llama_kernel.c` is a port of [Karpathy's llama2.c](https://github.com/karpathy/llama2.c) adapted for a freestanding kernel environment:

- All `stdio.h`/`stdlib.h` calls replaced with custom kernel implementations
- File I/O uses the kernel's sector-based filesystem
- Memory allocation uses the kernel's custom allocator
- `sqrtf` and `expf` implemented from scratch in `lib/math.h`

**Transformer architecture** (per forward pass):
1. Token embedding lookup
2. For each of 6 layers: RMSNorm -> multi-head attention (RoPE) -> residual -> RMSNorm -> FFN (SiLU) -> residual
3. Final RMSNorm -> linear projection -> sampling (greedy or temperature-scaled)

The natural-language interpreter's embedding-similarity layer (`nlp/nlp.c`) reuses this same model's token embedding table directly - no separate model, no forward pass, just embedding lookups and cosine similarity.

## References

- [llama2.c](https://github.com/karpathy/llama2.c) - Andrej Karpathy's minimal Llama 2 inference
- [OSDev Wiki](https://wiki.osdev.org/) - bare metal x86 development reference
- [Llama 2](https://arxiv.org/abs/2307.09288) - Touvron et al., Meta AI
