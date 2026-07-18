#include <stdint.h>
#include <stddef.h>
#include "shell.h"
#include "../drivers/vga_text.h"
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
            const char *prompt = subcmd + 5;
            llama_generate(prompt, 100);

        } else if (strcmp(subcmd, "help") == 0) {
            print_string("LLM commands:\n");
            print_string("  llm load <model>  - Load a model file\n");
            print_string("  llm chat <prompt> - Generate text\n");

        } else {
            print_string("Unknown llm command. Try 'llm help'\n");
        }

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

        while (1) {
            char c = get_char();

            if (c == '\n') {
                print_char('\n');
                input_buffer[input_pos] = '\0';

                if (input_buffer[0] != '\0') {
                    eval_command(input_buffer);
                }
                break;
            } else if (c == '\b') {
                if (input_pos > 0) {
                    input_pos--;
                    print_char('\b');
                }
            } else if (c >= 32 && c < 127 && input_pos < 511) {
                input_buffer[input_pos++] = c;
                print_char(c);
            }
        }
    }
}
