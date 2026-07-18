#include <stdint.h>
#include <stddef.h>
#include "shell.h"
#include "../drivers/vga_text.h"
#include "../drivers/vga_gfx.h"
#include "../drivers/keyboard.h"
#include "../drivers/disk.h"
#include "../fs/fs.h"
#include "../fs/minfs.h"
#include "../mm/pmm.h"
#include "../lib/string.h"
#include "../llm/llama_kernel.h"
#include "../llm/tokenizer.h"
#include "panic.h"
#include "timer.h"
#include "sched.h"
#include "../drivers/speaker.h"
#include "../drivers/pci.h"
#include "../drivers/mouse.h"
#include "../gui/text.h"
#include "../gui/gui.h"
#include "../nlp/nlp.h"

static char input_buffer[512];
static unsigned int input_pos = 0;

// Current-directory state. Deliberately single-level: cwd_inode is always
// either MINFS_ROOT_INODE or a directory found directly under root - "cd"
// resolves target names against root, not against whatever cwd currently
// is, so there's no need for a parent-pointer chain (which would mean
// growing minfs_inode_t past its established 64-byte/8-per-sector layout,
// real risk to an already-solid filesystem for a feature that, so far,
// only needs root <-> one subdirectory). Every MinFS-touching command uses
// cwd_inode instead of the MINFS_ROOT_INODE constant so "cd" actually
// changes where files land; cwd_name is cached at cd-time purely so the
// prompt can show it without a reverse inode->name lookup.
static uint32_t cwd_inode = MINFS_ROOT_INODE;
static char cwd_name[MINFS_MAX_NAME + 1] = "";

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

static void pci_list_callback(const pci_device_t *dev) {
    print_string("  ");
    print_dec(dev->bus);
    print_string(":");
    print_dec(dev->device);
    print_string(".");
    print_dec(dev->function);
    print_string(" vendor=");
    print_hex(dev->vendor_id);
    print_string(" device=");
    print_hex(dev->device_id);
    print_string(" class=");
    print_hex(dev->class_code);
    print_string(" subclass=");
    print_hex(dev->subclass);
    print_string("\n");
}

static void minfs_list_callback(const minfs_dirinfo_t *info) {
    print_string(info->type == MINFS_TYPE_DIR ? "  [DIR] " : "  ");
    print_string(info->name);
    if (info->type != MINFS_TYPE_DIR) {
        print_string(" (");
        print_dec(info->size);
        print_string(" bytes)");
    }
    print_string("\n");
}

// Shared by "cp" and "mv" - copies src_inode's content into dst_inode.
static void minfs_copy_content(uint32_t src_inode, uint32_t dst_inode) {
    uint32_t size = minfs_size(src_inode);
    char buf[512];
    uint32_t total = 0;
    while (total < size) {
        uint32_t chunk = size - total;
        if (chunk > sizeof(buf)) {
            chunk = sizeof(buf);
        }
        int got = minfs_read(src_inode, total, buf, chunk);
        if (got <= 0) {
            break;
        }
        minfs_write(dst_inode, total, buf, (uint32_t)got);
        total += (uint32_t)got;
    }
}

// Splits "a b" (single space) into two null-terminated names, each capped
// at MINFS_MAX_NAME. Returns 0 on success, -1 if there's no space separator.
// Shared by "cp"/"mv" argument parsing.
static int split_two_names(const char *args, char *a, char *b) {
    const char *space = strchr(args, ' ');
    if (!space) {
        return -1;
    }
    size_t a_len = (size_t)(space - args);
    if (a_len > MINFS_MAX_NAME) {
        a_len = MINFS_MAX_NAME;
    }
    for (size_t i = 0; i < a_len; i++) {
        a[i] = args[i];
    }
    a[a_len] = '\0';

    strncpy(b, space + 1, MINFS_MAX_NAME);
    b[MINFS_MAX_NAME] = '\0';
    return 0;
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
// GUI Phase E demo desktop: a "System Info" window with live heap/uptime
// text, and a "Paint" canvas window (click-drag to draw, Clear/Beep
// buttons) - the two concrete demonstrations of real widget/mouse
// interaction called for in the plan.

// Minimal decimal-to-string conversion for GUI text (gui_draw_string wants
// a string, unlike print_dec which writes straight to the VGA text-mode
// console this kernel already has elsewhere).
static void dec_to_str(uint32_t n, char *out) {
    char tmp[11];
    int i = 0;
    if (n == 0) { out[0] = '0'; out[1] = '\0'; return; }
    while (n > 0) { tmp[i++] = '0' + (n % 10); n /= 10; }
    int j = 0;
    while (i > 0) { out[j++] = tmp[--i]; }
    out[j] = '\0';
}

static void sysinfo_draw(window_t *self) {
    char buf[16];
    int cx = self->x + 8;
    int y = self->y + GUI_TITLEBAR_HEIGHT + 10;

    gui_draw_string(cx, y, "Heap:", 0, -1);
    dec_to_str(HEAP_SIZE / 1024 / 1024, buf);
    gui_draw_string(cx + 56, y, buf, 0, -1);
    gui_draw_string(cx + 56 + (int)strlen(buf) * GUI_CHAR_WIDTH, y, "MB", 0, -1);

    y += 20;
    gui_draw_string(cx, y, "Uptime:", 0, -1);
    dec_to_str(timer_get_ticks() / 100, buf);
    gui_draw_string(cx + 56, y, buf, 0, -1);
    gui_draw_string(cx + 56 + (int)strlen(buf) * GUI_CHAR_WIDTH, y, "s", 0, -1);
}

// Paint canvas: a persistent bitmap rather than drawing straight to the
// framebuffer, since gui_run() redraws the whole screen from scratch every
// frame - anything not re-emitted by an on_draw callback each iteration
// would be wiped on the very next frame.
#define PAINT_CANVAS_W 130
#define PAINT_CANVAS_H 90
#define PAINT_CANVAS_Y_OFFSET 24 // reserves room for the Clear/Beep button row above the canvas
static unsigned char paint_canvas[PAINT_CANVAS_H][PAINT_CANVAS_W];

static void paint_clear_clicked(void) {
    for (int y = 0; y < PAINT_CANVAS_H; y++) {
        for (int x = 0; x < PAINT_CANVAS_W; x++) {
            paint_canvas[y][x] = 0;
        }
    }
}

static void paint_beep_clicked(void) {
    speaker_on(880);
    uint32_t start = timer_get_ticks();
    while (timer_get_ticks() - start < 15) { } // ~150ms
    speaker_off();
}

static void paint_content_event(window_t *self, int local_x, int local_y) {
    (void)self;
    int cx = local_x;
    int cy = local_y - PAINT_CANVAS_Y_OFFSET;
    if (cx < 0 || cx >= PAINT_CANVAS_W || cy < 0 || cy >= PAINT_CANVAS_H) return;
    paint_canvas[cy][cx] = 1;
}

static void paint_draw(window_t *self) {
    int base_x = self->x;
    int base_y = self->y + GUI_TITLEBAR_HEIGHT + PAINT_CANVAS_Y_OFFSET;
    for (int y = 0; y < PAINT_CANVAS_H; y++) {
        for (int x = 0; x < PAINT_CANVAS_W; x++) {
            if (paint_canvas[y][x]) {
                vga_gfx_putpixel(base_x + x, base_y + y, 0);
            }
        }
    }
}

static void gui_demo_run(void) {
    gui_init();
    paint_clear_clicked(); // start each session with a blank canvas

    gui_add_window(10, 10, 140, 60, "System Info", sysinfo_draw);

    window_t *paint = gui_add_window(160, 10, 150, 130, "Paint", paint_draw);
    gui_add_button(paint, 4, 2, 50, 16, "Clear", paint_clear_clicked);
    gui_add_button(paint, 60, 2, 50, 16, "Beep", paint_beep_clicked);
    gui_set_content_handler(paint, paint_content_event);

    gui_run();
}

void eval_command(const char *cmd) {
    while (*cmd == ' ' || *cmd == '\n') cmd++;

    if (strcmp(cmd, "help") == 0) {
        print_string("You can also just say what you want in plain English,\n");
        print_string("e.g. 'move to desktop' or 'make a folder called notes'.\n\n");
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
        print_string("  beep     - PC speaker beep (880Hz, ~300ms)\n");
        print_string("  lspci    - List PCI devices\n");
        print_string("  gui      - Mouse-driven desktop (Esc or Quit to exit)\n");
        print_string("  lsm      - List MinFS (writable) filesystem\n");
        print_string("  cd <name>          - Change to a directory (cd .. or cd / for root)\n");
        print_string("  mkdir <name>       - Create a directory in MinFS\n");
        print_string("  touch <name>       - Create an empty file in MinFS\n");
        print_string("  write <name> <txt> - Write text to a MinFS file\n");
        print_string("  cat <name>         - Print a MinFS file's content\n");
        print_string("  rm <name>          - Delete a MinFS file/directory\n");
        print_string("  cp <src> <dst>     - Copy a MinFS file\n");
        print_string("  mv <src> <dst>     - Rename/move a MinFS file\n");
        print_string("  edit <name>        - Simple line-mode editor ('.' to save)\n");
        print_string("  run/source <name>  - Execute a MinFS file as a script\n");
        print_string("  echo <txt> > <name> - Write text to a MinFS file\n");
        print_string("  cmd1 ; cmd2        - Run multiple commands on one line\n");
        print_string("  history  - Show command history\n");
        print_string("  ps       - List scheduler tasks\n");
        print_string("  exit     - Halt system\n");

    } else if (strcmp(cmd, "clear") == 0) {
        clear_screen();

    } else if (strcmp(cmd, "hello") == 0) {
        print_string("Hello from NaturalLanguageOS! Try saying what you want.\n");

    } else if (strcmp(cmd, "echo") == 0) {
        print_string("\n");

    } else if (strncmp(cmd, "echo ", 5) == 0) {
        const char *rest = cmd + 5;
        const char *redirect = strstr(rest, " > ");
        if (redirect) {
            char text[256];
            size_t text_len = (size_t)(redirect - rest);
            if (text_len > sizeof(text) - 1) {
                text_len = sizeof(text) - 1;
            }
            for (size_t i = 0; i < text_len; i++) {
                text[i] = rest[i];
            }
            text[text_len] = '\0';

            const char *filename = redirect + 3;
            uint32_t inode = minfs_lookup(cwd_inode, filename);
            if (inode == 0) {
                inode = minfs_create(cwd_inode, filename, MINFS_TYPE_FILE);
            }
            if (inode == 0) {
                print_string("Error: couldn't create file\n");
            } else {
                int written = minfs_write(inode, 0, text, (uint32_t)strlen(text));
                print_string("Wrote ");
                print_dec((uint32_t)written);
                print_string(" bytes.\n");
            }
        } else {
            print_string(rest);
            print_string("\n");
        }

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

    } else if (strcmp(cmd, "cd") == 0 || strcmp(cmd, "cd ..") == 0 || strcmp(cmd, "cd /") == 0) {
        cwd_inode = MINFS_ROOT_INODE;
        cwd_name[0] = '\0';

    } else if (strncmp(cmd, "cd ", 3) == 0) {
        // Single-level only: always resolves against root, not against
        // whatever cwd currently is - see the cwd_inode comment near the
        // top of this file for why.
        const char *name = cmd + 3;
        uint32_t inode = minfs_lookup(MINFS_ROOT_INODE, name);
        if (inode == 0) {
            print_string("Error: no such directory: ");
            print_string(name);
            print_string("\n");
        } else if (minfs_type(inode) != MINFS_TYPE_DIR) {
            print_string("Error: not a directory: ");
            print_string(name);
            print_string("\n");
        } else {
            cwd_inode = inode;
            strncpy(cwd_name, name, MINFS_MAX_NAME);
            cwd_name[MINFS_MAX_NAME] = '\0';
        }

    } else if (strcmp(cmd, "lsm") == 0) {
        // Lists the current directory's contents - a distinct command from
        // "ls" (which lists the separate flat/read-only bundled-asset
        // mechanism, see fs/fs.c) rather than merging the two, to avoid
        // touching ls's already-tested behavior.
        print_string("MinFS ");
        print_string(cwd_inode == MINFS_ROOT_INODE ? "root" : cwd_name);
        print_string(":\n");
        minfs_readdir(cwd_inode, minfs_list_callback);

    } else if (strncmp(cmd, "mkdir ", 6) == 0) {
        const char *name = cmd + 6;
        if (minfs_create(cwd_inode, name, MINFS_TYPE_DIR) == 0) {
            print_string("Error: couldn't create directory (exists, or out of inodes)\n");
        } else {
            print_string("Created.\n");
        }

    } else if (strncmp(cmd, "touch ", 6) == 0) {
        const char *name = cmd + 6;
        if (minfs_create(cwd_inode, name, MINFS_TYPE_FILE) == 0) {
            print_string("Error: couldn't create file (exists, or out of inodes)\n");
        } else {
            print_string("Created.\n");
        }

    } else if (strncmp(cmd, "rm ", 3) == 0) {
        const char *name = cmd + 3;
        if (minfs_unlink(cwd_inode, name) != 0) {
            print_string("Error: file not found\n");
        } else {
            print_string("Removed.\n");
        }

    } else if (strncmp(cmd, "write ", 6) == 0) {
        // "write <name> <text>" - creates the file if it doesn't exist yet,
        // then overwrites its content with <text> (single space-separated
        // arg, not a full editor - Phase 9 adds a real one).
        const char *rest = cmd + 6;
        const char *space = strchr(rest, ' ');
        if (!space) {
            print_string("Usage: write <name> <text>\n");
        } else {
            char name[MINFS_MAX_NAME + 1];
            size_t name_len = (size_t)(space - rest);
            if (name_len > MINFS_MAX_NAME) {
                name_len = MINFS_MAX_NAME;
            }
            for (size_t i = 0; i < name_len; i++) {
                name[i] = rest[i];
            }
            name[name_len] = '\0';

            const char *text = space + 1;
            uint32_t inode = minfs_lookup(cwd_inode, name);
            if (inode == 0) {
                inode = minfs_create(cwd_inode, name, MINFS_TYPE_FILE);
            }
            if (inode == 0) {
                print_string("Error: couldn't create file\n");
            } else {
                int written = minfs_write(inode, 0, text, (uint32_t)strlen(text));
                print_string("Wrote ");
                print_dec((uint32_t)written);
                print_string(" bytes.\n");
            }
        }

    } else if (strncmp(cmd, "cat ", 4) == 0) {
        const char *name = cmd + 4;
        uint32_t inode = minfs_lookup(cwd_inode, name);
        if (inode == 0) {
            print_string("Error: file not found\n");
        } else {
            uint32_t size = minfs_size(inode);
            char buf[513];
            uint32_t total = 0;
            while (total < size) {
                uint32_t chunk = size - total;
                if (chunk > 512) {
                    chunk = 512;
                }
                int got = minfs_read(inode, total, buf, chunk);
                if (got <= 0) {
                    break;
                }
                buf[got] = '\0';
                print_string(buf);
                total += (uint32_t)got;
            }
            print_string("\n");
        }

    } else if (strncmp(cmd, "cp ", 3) == 0) {
        char src_name[MINFS_MAX_NAME + 1], dst_name[MINFS_MAX_NAME + 1];
        if (split_two_names(cmd + 3, src_name, dst_name) != 0) {
            print_string("Usage: cp <src> <dst>\n");
        } else {
            uint32_t src_inode = minfs_lookup(cwd_inode, src_name);
            if (src_inode == 0) {
                print_string("Error: source not found\n");
            } else {
                uint32_t dst_inode = minfs_lookup(cwd_inode, dst_name);
                if (dst_inode == 0) {
                    dst_inode = minfs_create(cwd_inode, dst_name, MINFS_TYPE_FILE);
                }
                if (dst_inode == 0) {
                    print_string("Error: couldn't create destination\n");
                } else {
                    minfs_copy_content(src_inode, dst_inode);
                    print_string("Copied.\n");
                }
            }
        }

    } else if (strncmp(cmd, "mv ", 3) == 0) {
        char src_name[MINFS_MAX_NAME + 1], dst_name[MINFS_MAX_NAME + 1];
        if (split_two_names(cmd + 3, src_name, dst_name) != 0) {
            print_string("Usage: mv <src> <dst>\n");
        } else {
            uint32_t src_inode = minfs_lookup(cwd_inode, src_name);
            if (src_inode == 0) {
                print_string("Error: source not found\n");
            } else {
                uint32_t dst_inode = minfs_lookup(cwd_inode, dst_name);
                if (dst_inode == 0) {
                    dst_inode = minfs_create(cwd_inode, dst_name, MINFS_TYPE_FILE);
                }
                if (dst_inode == 0) {
                    print_string("Error: couldn't create destination\n");
                } else {
                    minfs_copy_content(src_inode, dst_inode);
                    minfs_unlink(cwd_inode, src_name);
                    print_string("Moved.\n");
                }
            }
        }

    } else if (strncmp(cmd, "edit ", 5) == 0) {
        // Simple line-mode editor, not a full-screen visual one (scoped
        // down deliberately - true cursor-addressable multi-line editing
        // is real complexity that didn't fit this phase's time-box, see
        // docs/PROGRESS.md). Each line typed is appended until a lone "."
        // on its own line, then the whole buffer is saved in one write -
        // the same interaction model as classic ed/copy-con line editors.
        const char *filename = cmd + 5;
        print_string("Line editor for '");
        print_string(filename);
        print_string("'. Type '.' alone on a line to save and exit.\n");

        static char editor_buf[4096];
        uint32_t total = 0;
        while (1) {
            print_string("edit> ");
            char line[256];
            unsigned int pos = 0;
            while (1) {
                char c = get_char();
                if (c == '\n') {
                    line[pos] = '\0';
                    print_char('\n');
                    break;
                } else if (c == '\b') {
                    if (pos > 0) {
                        pos--;
                        print_char('\b');
                    }
                } else if (c >= 32 && c < 127 && pos < sizeof(line) - 1) {
                    line[pos++] = c;
                    print_char(c);
                }
            }
            if (strcmp(line, ".") == 0) {
                break;
            }
            size_t line_len = strlen(line);
            if (total + line_len + 1 < sizeof(editor_buf)) {
                for (size_t i = 0; i < line_len; i++) {
                    editor_buf[total++] = line[i];
                }
                editor_buf[total++] = '\n';
            } else {
                print_string("(buffer full, ignoring further input)\n");
            }
        }

        uint32_t inode = minfs_lookup(cwd_inode, filename);
        if (inode == 0) {
            inode = minfs_create(cwd_inode, filename, MINFS_TYPE_FILE);
        }
        if (inode == 0) {
            print_string("Error: couldn't create file\n");
        } else {
            int written = minfs_write(inode, 0, editor_buf, total);
            print_string("Saved ");
            print_dec((uint32_t)written);
            print_string(" bytes.\n");
        }

    } else if (strncmp(cmd, "run ", 4) == 0 || strncmp(cmd, "source ", 7) == 0) {
        // Runs a MinFS file as a script: one shell command per line,
        // executed in order via a recursive eval_command call per line.
        const char *filename = (strncmp(cmd, "run ", 4) == 0) ? cmd + 4 : cmd + 7;
        uint32_t inode = minfs_lookup(cwd_inode, filename);
        if (inode == 0) {
            print_string("Error: script not found\n");
        } else {
            uint32_t size = minfs_size(inode);
            static char script_buf[4096];
            if (size >= sizeof(script_buf)) {
                size = sizeof(script_buf) - 1;
            }
            int got = minfs_read(inode, 0, script_buf, size);
            if (got > 0) {
                script_buf[got] = '\0';
                char *line_start = script_buf;
                for (char *p = script_buf; ; p++) {
                    if (*p == '\n' || *p == '\0') {
                        int is_end = (*p == '\0');
                        *p = '\0';
                        if (*line_start) {
                            print_string("+ ");
                            print_string(line_start);
                            print_string("\n");
                            eval_command(line_start);
                        }
                        if (is_end) {
                            break;
                        }
                        line_start = p + 1;
                    }
                }
            }
        }

    } else if (strcmp(cmd, "history") == 0) {
        for (int i = history_count; i >= 1; i--) {
            int idx = (history_next - i + MAX_HISTORY) % MAX_HISTORY;
            print_dec((uint32_t)(history_count - i + 1));
            print_string("  ");
            print_string(history[idx]);
            print_string("\n");
        }

    } else if (strcmp(cmd, "ps") == 0) {
        const char *names[8];
        int states[8];
        int count = sched_list_tasks(names, states, 8);
        print_string("Tasks (");
        print_dec((uint32_t)count);
        print_string("):\n");
        for (int i = 0; i < count && i < 8; i++) {
            print_string("  ");
            print_string(names[i]);
            print_string(states[i] ? " (running/ready)\n" : " (dead)\n");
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

        } else if (strcmp(subcmd, "unload") == 0) {
            // Frees the current model's memory without loading a
            // replacement - llama_load_model() already frees the previous
            // model internally before loading a new one (fixed this phase:
            // it never used to), so this is mostly useful to reclaim memory
            // between sessions rather than something you need before "llm
            // load" specifically.
            if (!llama_is_loaded()) {
                print_string("No model currently loaded.\n");
            } else {
                llama_unload_model();
                print_string("Model unloaded.\n");
            }

        } else if (strcmp(subcmd, "models") == 0) {
            print_string("Bundled model files:\n");
            fs_list(file_list_callback);
            print_string("(loaded via 'llm load <name>'; only one model resident at a time)\n");

        } else if (strcmp(subcmd, "demo-tool") == 0) {
            // Deterministic demo of the tool-use marker mechanism: forces
            // the model's first few generated tokens to literally be
            // "[[MEMINFO]]" (stories15M isn't instruction-tuned, so it
            // won't reliably choose to emit this on its own - the point
            // here is the interception mechanism, not the model's
            // judgment). Watch for the kernel splicing " heap=496MB free "
            // into the output mid-generation and the model continuing from
            // that injected context afterward.
            if (!llama_is_loaded()) {
                print_string("Error: no model loaded (try 'llm load stories15m.bin' first)\n");
            } else {
                llama_debug_force_tool_marker();
                llama_set_seed(timer_get_ticks());
                llama_generate("The kernel status is ", 60, 0.0f);
            }

        } else if (strcmp(subcmd, "help") == 0) {
            print_string("LLM commands:\n");
            print_string("  llm load <model>          - Load a model file (frees any previous one)\n");
            print_string("  llm unload                - Free the current model's memory\n");
            print_string("  llm models                - List bundled model files\n");
            print_string("  llm chat [-t N] <prompt>   - Generate text (N=temperature, e.g. 0.8)\n");
            print_string("  llm chatbg [-t N] <prompt> - Generate in the background\n");
            print_string("  llm demo-tool             - Deterministic tool-use marker demo\n");

        } else {
            print_string("Unknown llm command. Try 'llm help'\n");
        }

    } else if (strcmp(cmd, "gfx-demo") == 0) {
        // Switches to VGA mode 13h via direct register programming (no
        // BIOS INT 10h available from protected mode), draws a diagonal
        // gradient across the full 320x200 framebuffer, waits for any
        // keypress, then switches back to the 80x25 text mode this kernel
        // boots into. The old known issue here (text mode coming back
        // corrupted) was root-caused and fixed in GUI Phase A - see
        // docs/PROGRESS.md and drivers/vga_font.c.
        print_string("Entering graphics mode. Press any key to continue...\n");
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

    } else if (strcmp(cmd, "gfx-text-test") == 0) {
        // Hidden diagnostic: isolated check for gui/text.c's font rendering
        // (built on GUI Phase A's captured glyphs) before the window
        // manager (GUI Phase D) is built on top of it - same "verify the
        // primitive standalone first" precedent as disk-test/mouse-test.
        print_string("Entering graphics mode. Press any key to continue...\n");
        get_char();

        vga_gfx_enter();
        vga_gfx_clear(1); // blue background
        vga_gfx_fill_rect(20, 20, 200, 40, 15);   // white rect
        vga_gfx_draw_rect(20, 80, 200, 40, 14);   // yellow outline
        gui_draw_string(28, 34, "Hello, NaturalLanguageOS!", 0, -1);
        gui_draw_string(28, 94, "abcXYZ 0123 !?.,", 15, -1);
        get_char();
        vga_gfx_exit();
        clear_screen();
        print_string("Back in text mode.\n");

    } else if (strcmp(cmd, "beep") == 0) {
        // PC speaker beep via PIT channel 2 + port 0x61 (drivers/speaker.c).
        // No optional frequency/duration args parsed here - keeps this a
        // simple fixed-tone smoke test rather than a general tone-player.
        // Duration is a busy-wait on timer_get_ticks() (100Hz) rather than a
        // blocking sleep primitive, since this kernel doesn't have one.
        //
        // NOTE (low-confidence verification): the QEMU test harness this
        // whole overnight build was verified through is screenshot/serial-log
        // only, so there is no way to confirm audio actually plays - this
        // command is verified by the fact that it programs the PIT/port
        // 0x61 registers per the documented sequence and returns cleanly
        // with no crash/hang, not by having heard a beep.
        print_string("Beeping (880Hz, ~300ms)...\n");
        speaker_on(880);
        uint32_t start = timer_get_ticks();
        while (timer_get_ticks() - start < 30) { /* ~300ms at 100Hz */ }
        speaker_off();
        print_string("Done.\n");

    } else if (strcmp(cmd, "lspci") == 0) {
        // Brute-force scans every bus/device/function slot via config-space
        // ports 0xCF8/0xCFC (drivers/pci.c) - Phase 12's PCI enumeration
        // checkpoint. Deliberately stops here: the full e1000 NIC driver +
        // ARP/ICMP stack this was meant to lead into is a much larger,
        // higher-risk undertaking that the plan explicitly scoped as
        // optional stretch work, and this enumeration alone is a complete,
        // independently useful diagnostic (a real "lspci") regardless of
        // whether networking ever gets built on top of it.
        print_string("Scanning PCI bus...\n");
        pci_scan(pci_list_callback);

    } else if (strcmp(cmd, "gui") == 0) {
        // Mouse-driven desktop (gui/gui.c): drag windows by their titlebar,
        // click buttons, Esc or the Quit button to return here. Demo
        // content is wired up in kernel/main.c-adjacent setup - see
        // gui_demo_run() below.
        gui_demo_run();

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

    } else if (strcmp(cmd, "disk-test") == 0) {
        // Hidden diagnostic: writes a known pattern to a scratch sector far
        // outside any file's range, reads it back, verifies it matches.
        // Isolated smoke test for disk_write_sector before building MinFS
        // on top of it.
        static uint8_t test_buf[512];
        static uint8_t read_buf[512];
        for (int i = 0; i < 512; i++) {
            test_buf[i] = (uint8_t)(i ^ 0xA5);
        }
        int wr = disk_write_sector(150000, test_buf);
        int rd = disk_read_sector(150000, read_buf);
        int match = 1;
        for (int i = 0; i < 512; i++) {
            if (test_buf[i] != read_buf[i]) {
                match = 0;
                break;
            }
        }
        print_string("write: "); print_string(wr == 0 ? "OK" : "FAIL"); print_string("\n");
        print_string("read:  "); print_string(rd == 0 ? "OK" : "FAIL"); print_string("\n");
        print_string("match: "); print_string(match ? "OK" : "FAIL"); print_string("\n");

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

    } else if (strcmp(cmd, "mouse-test") == 0) {
        // Hidden diagnostic: prints live x/y/buttons from the PS/2 mouse
        // driver for a few seconds, or until a key is pressed. Isolated
        // check for drivers/mouse.c before the GUI window manager is built
        // on top of it - matches disk-test/sched-test's precedent of
        // verifying a primitive standalone first.
        print_string("Mouse test: move the mouse or click. Press any key to stop.\n");
        mouse_state_t last = {-1, -1, 0xFF};
        uint32_t start = timer_get_ticks();
        while (timer_get_ticks() - start < 1000) { // ~10s at 100Hz
            if (keyboard_has_char()) {
                get_char();
                break;
            }
            mouse_state_t s;
            mouse_get_state(&s);
            if (s.x != last.x || s.y != last.y || s.buttons != last.buttons) {
                print_string("x="); print_dec((uint32_t)s.x);
                print_string(" y="); print_dec((uint32_t)s.y);
                print_string(" buttons="); print_dec((uint32_t)s.buttons);
                print_string("\n");
                last = s;
            }
        }
        print_string("Mouse test done.\n");

    } else if (strcmp(cmd, "nlp-test") == 0) {
        // Hidden diagnostic: runs a phrase set through nlp_try_translate()
        // against expected translations, reporting layer 1 (pattern) and
        // layer 2 (embedding similarity) pass/fail counts separately - how
        // layer 2's real accuracy gets measured instead of assumed. The
        // layer 2 cases are deliberately worded to avoid every layer 1
        // trigger phrase, so a pass there only happens if the embedding
        // layer is actually doing the work.
        static const struct { const char *input; const char *expected; } layer1_cases[] = {
            {"move to Desktop", "cd Desktop"},
            {"go to Documents", "cd Documents"},
            {"make a folder called Photos", "mkdir Photos"},
            {"create a file called notes.txt", "touch notes.txt"},
            {"show me notes.txt", "cat notes.txt"},
            {"delete notes.txt", "rm notes.txt"},
            {"copy a.txt to b.txt", "cp a.txt b.txt"},
            {"rename a.txt to c.txt", "mv a.txt c.txt"},
            {"list files", "lsm"},
            {"how much memory", "meminfo"},
            {"clear the screen", "clear"},
            {"say hello", "echo hello"},
            {"go back", "cd .."},
        };
        static const struct { const char *input; const char *expected; } layer2_cases[] = {
            {"take me to the Desktop", "cd Desktop"},
            {"I want to see notes.txt", "cat notes.txt"},
            {"erase notes.txt", "rm notes.txt"},
            {"duplicate a.txt into b.txt", "cp a.txt b.txt"},
            {"get me into the Documents folder", "cd Documents"},
        };

        print_string("Layer 1 (pattern):\n");
        int pass1 = 0;
        int n1 = sizeof(layer1_cases) / sizeof(layer1_cases[0]);
        for (int i = 0; i < n1; i++) {
            char out[NLP_OUT_SIZE];
            int ok = nlp_try_translate(layer1_cases[i].input, out) && strcmp(out, layer1_cases[i].expected) == 0;
            print_string(ok ? "  OK   " : "  FAIL ");
            print_string(layer1_cases[i].input);
            print_string(" -> ");
            print_string(ok ? out : "(no match)");
            print_string("\n");
            if (ok) pass1++;
        }
        print_string("Layer 1: "); print_dec((uint32_t)pass1); print_string("/"); print_dec((uint32_t)n1); print_string("\n\n");

        print_string("Layer 2 (embedding similarity):\n");
        int pass2 = 0;
        int n2 = sizeof(layer2_cases) / sizeof(layer2_cases[0]);
        for (int i = 0; i < n2; i++) {
            char out[NLP_OUT_SIZE];
            int ok = nlp_try_translate(layer2_cases[i].input, out) && strcmp(out, layer2_cases[i].expected) == 0;
            print_string(ok ? "  OK   " : "  FAIL ");
            print_string(layer2_cases[i].input);
            print_string(" -> ");
            print_string(ok ? out : "(no match)");
            print_string("\n");
            if (ok) pass2++;
        }
        print_string("Layer 2: "); print_dec((uint32_t)pass2); print_string("/"); print_dec((uint32_t)n2); print_string("\n");

    } else if (cmd[0] != '\0') {
        char translated[NLP_OUT_SIZE];
        if (nlp_try_translate(cmd, translated)) {
            print_string("-> ");
            print_string(translated);
            print_string("\n");
            eval_command(translated);
        } else {
            print_string("Unknown command: ");
            print_string(cmd);
            print_string("\n");
        }
    }
}

// Splits a line on ';' and runs each segment through eval_command in turn.
// Unconditional chaining only - no "&&"/exit-status short-circuiting, since
// commands here don't return a status code to check. Mutates line in place
// (writes '\0' at each ';'), which is safe since input_buffer is about to
// be reset for the next prompt anyway and history_add already snapshotted
// the original text before this runs.
static void eval_line(char *line) {
    char *seg = line;
    while (1) {
        char *semi = strchr(seg, ';');
        if (semi) {
            *semi = '\0';
        }
        if (*seg) {
            eval_command(seg);
        }
        if (!semi) {
            break;
        }
        seg = semi + 1;
    }
}

void shell_run(void) {
    print_string("\nType 'help' for commands\n\n");

    while (1) {
        if (cwd_inode != MINFS_ROOT_INODE) {
            print_string(cwd_name);
        }
        print_string("> ");
        input_pos = 0;
        history_browse = 0;

        while (1) {
            char c = get_char();

            if (c == '\n') {
                print_char('\n');
                input_buffer[input_pos] = '\0';

                if (input_buffer[0] != '\0') {
                    history_add(input_buffer); // snapshot before ';'-splitting mutates it
                    eval_line(input_buffer);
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
