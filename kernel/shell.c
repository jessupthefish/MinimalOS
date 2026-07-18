#include <stdint.h>
#include <stddef.h>
#include "shell.h"
#include "../drivers/vga_text.h"
#include "../drivers/vga_gfx.h"
#include "../drivers/keyboard.h"
#include "../fs/fs.h"
#include "../mm/pmm.h"
#include "../lib/string.h"
#include "../llm/llama_kernel.h"
#include "../llm/tokenizer.h"
#include "panic.h"
#include "timer.h"
#include "sched.h"

static char input_buffer[512];
static unsigned int input_pos = 0;

// Command history (up/down arrow recall only - not full mid-line editing).
// Deliberately scoped this way: arbitrary-position cursor editing (left/
// right arrow, insert/delete mid-line) needs precise terminal cursor-
// position tracking across edits, which is real complexity for a first
// pass; history recall only ever replaces the *whole* current line, so the
// cursor is always at the end and the existing backspace-based erase
// already does the right thing. drivers/keyboard.c decodes left/right/Home/
// End too (KEY_LEFT etc.), ready for a future pass to wire up.
#define MAX_HISTORY 16
static char history[MAX_HISTORY][512];
static int history_count = 0;
static int history_next = 0;    // circular: next slot to write
static int history_browse = 0;  // 0 = not browsing; N = N entries back from most recent

static void history_add(const char *cmd) {
    if (cmd[0] == '\0') {
        return;
    }
    strncpy(history[history_next], cmd, sizeof(history[0]) - 1);
    history[history_next][sizeof(history[0]) - 1] = '\0';
    history_next = (history_next + 1) % MAX_HISTORY;
    if (history_count < MAX_HISTORY) {
        history_count++;
    }
}

// Replaces the currently-displayed (and always cursor-at-end) input line
// with new_content: backspaces back to the prompt, prints new_content.
static void redraw_input(const char *new_content) {
    for (unsigned int i = 0; i < input_pos; i++) {
        print_char('\b');
    }
    unsigned int len = strlen(new_content);
    if (len > sizeof(input_buffer) - 1) {
        len = sizeof(input_buffer) - 1;
    }
    for (unsigned int i = 0; i < len; i++) {
        input_buffer[i] = new_content[i];
        print_char(new_content[i]);
    }
    input_pos = len;
}

//Filesystem Helper
static void file_list_callback(const char *name, uint32_t size) {
    print_string("  ");
    print_string(name);
    print_string(" (");
    print_dec(size);
    print_string(" bytes)\n");
}

// Phase 7 scheduler demo: two tasks writing an incrementing counter to fixed
// screen positions, interleaved purely by cooperative yield() calls. Proves
// the context-switch mechanism (kernel/switch.asm + kernel/sched.c) works
// before the riskier step of also calling yield() from inside the timer IRQ.
// Deliberately asymmetric (A does 10 iterations, B does 20) and the shell
// command below stops partway through B's run - if switching were broken
// (e.g. tasks actually ran sequentially instead of interleaving), we'd see
// A blank/unfinished while B ran, not "A finished, B still mid-progress"
// simultaneously. Neither task ever "exits" (no task-teardown yet) - they
// idle-yield forever once their own loop is done.
static void demo_task_a(void) {
    for (int i = 0; i < 10; i++) {
        vga_put_at(10, 20, '0' + i);
        yield();
    }
    while (1) { yield(); }
}

static void demo_task_b(void) {
    for (int i = 0; i < 20; i++) {
        vga_put_at(10, 21, '0' + (i % 10));
        yield();
    }
    while (1) { yield(); }
}

// Background LLM generation ("llm chatbg <prompt>"): the killer-feature
// deliverable for Phase 7's preemptive scheduler. task_create() only
// supports zero-argument entry points, so the prompt is stashed in this
// static buffer before spawning the task rather than threading it through a
// real argument - a single background generation at a time is all this
// phase needs to demonstrate, not a general task-argument mechanism.
// llama_generate() itself never calls yield() anywhere in its generation
// loop, so this only works at all if the timer's preemption (kernel/
// timer.c) is genuinely interrupting it, not falling back to cooperative
// switching - the shell staying responsive while this runs is the real proof.
static char bg_llm_prompt[256];
static float bg_llm_temperature = 0.0f;

static void bg_llm_task_entry(void) {
    llama_generate(bg_llm_prompt, 100, bg_llm_temperature);
    while (1) { yield(); }
}

// Parses an optional leading "-t <float> " flag (e.g. "-t 0.8 Once upon a
// time"), returning the temperature (0.0f/greedy if no flag is present) via
// return value and the remaining prompt text via *prompt_out. Simple
// [-]digits[.digits] parser, no exponent notation - this freestanding libc
// has no strtof and the full generality isn't needed for a shell flag.
static float parse_prompt_temp(const char *rest, const char **prompt_out) {
    float temperature = 0.0f;
    if (strncmp(rest, "-t ", 3) == 0) {
        rest += 3;
        float sign = 1.0f;
        if (*rest == '-') {
            sign = -1.0f;
            rest++;
        }
        float value = 0.0f;
        while (*rest >= '0' && *rest <= '9') {
            value = value * 10.0f + (*rest - '0');
            rest++;
        }
        if (*rest == '.') {
            rest++;
            float frac = 0.1f;
            while (*rest >= '0' && *rest <= '9') {
                value += (*rest - '0') * frac;
                frac *= 0.1f;
                rest++;
            }
        }
        temperature = sign * value;
        if (*rest == ' ') {
            rest++;
        }
    }
    *prompt_out = rest;
    return temperature;
}

//Command Processing
void eval_command(const char *cmd) {
    while (*cmd == ' ' || *cmd == '\n') cmd++;

    if (strcmp(cmd, "help") == 0) {
        print_string("Available commands:\n");
        print_string("  help     - Show this help\n");
        print_string("  clear    - Clear screen\n");
        print_string("  hello    - Print greeting\n");
        print_string("  echo     - Echo text\n");
        print_string("  ls       - List files\n");
        print_string("  meminfo  - Show memory info\n");
        print_string("  uptime   - Show ticks/seconds since boot\n");
        print_string("  load     - Load file test\n");
        print_string("  llm      - LLM commands (load/chat)\n");
        print_string("  gfx-demo - VGA mode 13h graphics demo\n");
        print_string("  exit     - Halt system\n");

    } else if (strcmp(cmd, "clear") == 0) {
        clear_screen();

    } else if (strcmp(cmd, "hello") == 0) {
        print_string("Hello from MinimalOS!\n");

    } else if (strcmp(cmd, "echo") == 0) {
        print_string("\n");

    } else if (strncmp(cmd, "echo ", 5) == 0) {
        print_string(cmd + 5);
        print_string("\n");

    } else if (strcmp(cmd, "ls") == 0) {
        print_string("Files:\n");
        fs_list(file_list_callback);

    } else if (strcmp(cmd, "meminfo") == 0) {
        print_string("Heap start: ");
        print_hex(HEAP_START);
        print_string("\nHeap size:  ");
        print_dec(HEAP_SIZE / 1024 / 1024);
        print_string(" MB\n");

    } else if (strcmp(cmd, "uptime") == 0) {
        uint32_t ticks = timer_get_ticks();
        print_string("Ticks: ");
        print_dec(ticks);
        print_string("  (~");
        print_dec(ticks / 100); // timer runs at 100Hz (see kernel/main.c)
        print_string("s)\n");

    } else if (strcmp(cmd, "load") == 0 || strncmp(cmd, "load ", 5) == 0) {
        const char *filename = "test.txt";
        if (strncmp(cmd, "load ", 5) == 0) {
            filename = cmd + 5;
        }

        print_string("Loading ");
        print_string(filename);
        print_string("...\n");

        FILE *f = fopen(filename, "rb");
        if (!f) {
            print_string("Error: File not found\n");
        } else {
            fseek(f, 0, 2);
            long size = ftell(f);
            fseek(f, 0, 0);

            print_string("Size: ");
            print_dec(size);
            print_string(" bytes\n");

            void *buffer = malloc(size + 1);
            if (!buffer) {
                print_string("malloc failed\n");
                fclose(f);
            } else {
                size_t read = fread(buffer, 1, size, f);
                print_string("Read ");
                print_dec(read);
                print_string(" bytes\n");

                print_string("Preview:\n");
                char *data = (char*)buffer;
                for (int i = 0; i < 100 && i < size; i++) {
                    if (data[i] >= 32 && data[i] < 127) {
                        print_char(data[i]);
                    } else if (data[i] == '\n') {
                        print_char('\n');
                    } else {
                        print_char('.');
                    }
                }
                print_string("\n");

                free(buffer);
                fclose(f);
                print_string("Memory freed\n");
            }
        }

    } else if (strncmp(cmd, "llm ", 4) == 0) {
        const char *subcmd = cmd + 4;

        if (strncmp(subcmd, "load ", 5) == 0) {
            const char *model_path = subcmd + 5;

            print_string("Loading model: ");
            print_string(model_path);
            print_string("\n");

            if (llama_load_model(model_path) != 0) {
                print_string("Error: Failed to load model\n");
                return;
            }

            print_string("Loading tokenizer...\n");
            int vocab_size = get_model_vocab_size();
            if (tokenizer_load("tokenizer.bin", vocab_size) != 0) {
                print_string("Error: Failed to load tokenizer\n");
                return;
            }

        } else if (strncmp(subcmd, "chat ", 5) == 0) {
            const char *prompt;
            float temperature = parse_prompt_temp(subcmd + 5, &prompt);
            llama_set_seed(timer_get_ticks());
            llama_generate(prompt, 100, temperature);

        } else if (strncmp(subcmd, "chatbg ", 7) == 0) {
            const char *prompt;
            bg_llm_temperature = parse_prompt_temp(subcmd + 7, &prompt);
            size_t len = strlen(prompt);
            if (len >= sizeof(bg_llm_prompt)) {
                len = sizeof(bg_llm_prompt) - 1;
            }
            for (size_t i = 0; i < len; i++) {
                bg_llm_prompt[i] = prompt[i];
            }
            bg_llm_prompt[len] = '\0';

            llama_set_seed(timer_get_ticks());
            if (task_create("llm-bg", bg_llm_task_entry) == NULL) {
                print_string("Error: too many tasks already running\n");
            } else {
                print_string("Started background generation (task 'llm-bg').\n");
                print_string("Shell stays responsive - try other commands now.\n");
            }

        } else if (strcmp(subcmd, "help") == 0) {
            print_string("LLM commands:\n");
            print_string("  llm load <model>          - Load a model file\n");
            print_string("  llm chat [-t N] <prompt>   - Generate text (N=temperature, e.g. 0.8)\n");
            print_string("  llm chatbg [-t N] <prompt> - Generate in the background\n");

        } else {
            print_string("Unknown llm command. Try 'llm help'\n");
        }

    } else if (strcmp(cmd, "gfx-demo") == 0) {
        // Switches to VGA mode 13h via direct register programming (no
        // BIOS INT 10h available from protected mode), draws a diagonal
        // gradient across the full 320x200 framebuffer, waits for any
        // keypress, then switches back to the 80x25 text mode this kernel
        // boots into.
        //
        // KNOWN ISSUE: the mode-13h switch itself is solid (verified), but
        // vga_gfx_exit()'s register table for returning to text mode has an
        // uncertain bug somewhere - text mode comes back with a corrupted/
        // striped character display (a font-rendering glitch, not a crash;
        // the shell keeps working underneath - "exit" still halts cleanly
        // even with the display garbled). Not resolved before committing
        // this, given the time already spent on VGA register-level
        // debugging without a reference to check against - see docs/
        // PROGRESS.md for the reasoning. Warn clearly rather than silently
        // leaving the console broken.
        print_string("Entering graphics mode - NOTE: the return-to-text-mode\n");
        print_string("path has a known display glitch (see docs/PROGRESS.md);\n");
        print_string("'exit' still works cleanly even if the screen looks broken.\n");
        print_string("Press any key to continue...\n");
        get_char();

        vga_gfx_enter();
        for (int y = 0; y < VGA_GFX_HEIGHT; y++) {
            for (int x = 0; x < VGA_GFX_WIDTH; x++) {
                vga_gfx_putpixel(x, y, (unsigned char)((x + y) % 256));
            }
        }
        get_char(); // block for any keypress before returning to text mode
        vga_gfx_exit();
        clear_screen();
        print_string("Back in text mode.\n");

    } else if (strcmp(cmd, "exit") == 0) {
        print_string("Halting system...\n");
        while(1) { asm volatile("hlt"); }

    } else if (strcmp(cmd, "panic-test") == 0) {
        // Hidden diagnostic: deliberately trigger the panic path so it can
        // be regression-tested after every later phase touches serial/VGA.
        panic("manual panic-test command");

    } else if (strcmp(cmd, "exc-test") == 0) {
        // Hidden diagnostic: deliberately trigger a CPU exception (#DE,
        // vector 0) to regression-test the IDT/ISR path. volatile forces a
        // real idiv at runtime instead of being folded away at compile time.
        volatile int a = 1;
        volatile int b = 0;
        volatile int c = a / b;
        (void)c;

    } else if (strcmp(cmd, "sched-test") == 0) {
        // Hidden diagnostic: spawns two cooperative tasks (A: 10 iterations,
        // B: 20) and stops after 15 rounds - partway through B's run. Row 20
        // should show A finished at '9', row 21 should show B mid-progress
        // (not '9' and not blank) if round-robin switching is really
        // interleaving them rather than running one to completion first.
        //
        // clear_screen() first is required, not cosmetic: vga_put_at()
        // writes to a fixed hardware row, but the console scrolls as text
        // prints. Without resetting the cursor to row 0 here, enough prior
        // output (e.g. running a few other commands first) scrolls earlier
        // text up into rows 20-21, where the demo tasks' single-character
        // writes then corrupt column 10 of whatever scrolled there - this
        // was caught as a real, reproducible bug during Phase 7 testing
        // before this clear_screen() call was added. It's a bug in this
        // demo's fixed-coordinate visualization, not in the scheduler
        // itself (confirmed separately: the digit values it eventually
        // produces are always mathematically correct).
        clear_screen();
        print_string("Spawning 2 tasks (A:10 iters, B:20), stopping mid-way...\n");
        task_create("demo-a", demo_task_a);
        task_create("demo-b", demo_task_b);
        for (int i = 0; i < 15; i++) {
            yield();
        }
        print_string("Done - row 20 should show 9 (A finished), row 21 mid-progress (B still running).\n");

    } else if (cmd[0] != '\0') {
        print_string("Unknown command: ");
        print_string(cmd);
        print_string("\n");
    }
}

void shell_run(void) {
    print_string("\nType 'help' for commands\n\n");

    while (1) {
        print_string("> ");
        input_pos = 0;
        history_browse = 0;

        while (1) {
            char c = get_char();

            if (c == '\n') {
                print_char('\n');
                input_buffer[input_pos] = '\0';

                if (input_buffer[0] != '\0') {
                    history_add(input_buffer);
                    eval_command(input_buffer);
                }
                break;
            } else if (c == '\b') {
                if (input_pos > 0) {
                    input_pos--;
                    print_char('\b');
                }
            } else if (c == KEY_UP) {
                if (history_browse < history_count) {
                    history_browse++;
                    int idx = (history_next - history_browse + MAX_HISTORY) % MAX_HISTORY;
                    redraw_input(history[idx]);
                }
            } else if (c == KEY_DOWN) {
                if (history_browse > 1) {
                    history_browse--;
                    int idx = (history_next - history_browse + MAX_HISTORY) % MAX_HISTORY;
                    redraw_input(history[idx]);
                } else if (history_browse == 1) {
                    history_browse = 0;
                    redraw_input(""); // back to a fresh, empty line
                }
            } else if (c >= 32 && c < 127 && input_pos < 511) {
                input_buffer[input_pos++] = c;
                print_char(c);
            }
        }
    }
}
