#include <stdint.h>
#include <stddef.h>
#include "disk.h"
#include "malloc.h"
#define FS_IMPLEMENTATION
#include "fs.h"
#include "string.h"
#include "stdio.h"
#include "interrupts.h"
#include "timer.h"

//LLM Interface
extern void llama_init();
extern int llama_load_model(const char* checkpoint_path);
extern void llama_generate(const char* prompt, int steps);
extern int get_model_vocab_size();
extern int tokenizer_load(const char* tokenizer_path, int vocab_size);

//VGA Display Constants
#define VGA_MEMORY 0xB8000
#define VGA_WIDTH 80
#define VGA_HEIGHT 25
#define WHITE_ON_BLACK 0x0F

//Global State
unsigned int cursor_x = 0;
unsigned int cursor_y = 0;
char input_buffer[512];
unsigned int input_pos = 0;

//VGA Cursor
void enable_cursor(uint8_t cursor_start, uint8_t cursor_end) {
    outb(0x3D4, 0x0A);
    outb(0x3D5, (inb(0x3D5) & 0xC0) | cursor_start);
    outb(0x3D4, 0x0B);
    outb(0x3D5, (inb(0x3D5) & 0xE0) | cursor_end);
}

void update_cursor(int x, int y) {
    uint16_t pos = y * VGA_WIDTH + x;
    outb(0x3D4, 0x0F);
    outb(0x3D5, (uint8_t)(pos & 0xFF));
    outb(0x3D4, 0x0E);
    outb(0x3D5, (uint8_t)((pos >> 8) & 0xFF));
}

//VGA Display
void print_char(char c) {
    unsigned short *vga = (unsigned short *)VGA_MEMORY;
    
    if (c == '\n') {
        cursor_x = 0;
        cursor_y++;
    } else if (c == '\b') {
        if (cursor_x > 0) {
            cursor_x--;
            vga[cursor_y * VGA_WIDTH + cursor_x] = ' ' | (WHITE_ON_BLACK << 8);
        }
    } else {
        vga[cursor_y * VGA_WIDTH + cursor_x] = c | (WHITE_ON_BLACK << 8);
        cursor_x++;
        if (cursor_x >= VGA_WIDTH) {
            cursor_x = 0;
            cursor_y++;
        }
    }
    
    if (cursor_y >= VGA_HEIGHT) {
        for (int i = 0; i < VGA_WIDTH * (VGA_HEIGHT - 1); i++) {
            vga[i] = vga[i + VGA_WIDTH];
        }
        for (int i = 0; i < VGA_WIDTH; i++) {
            vga[(VGA_HEIGHT - 1) * VGA_WIDTH + i] = ' ' | (WHITE_ON_BLACK << 8);
        }
        cursor_y = VGA_HEIGHT - 1;
    }
    
    update_cursor(cursor_x, cursor_y);
}

void print_string(const char *str) {
    while (*str) {
        print_char(*str++);
    }
}

void print_hex(uint32_t n) {
    const char hex[] = "0123456789ABCDEF";
    print_string("0x");
    for (int i = 28; i >= 0; i -= 4) {
        print_char(hex[(n >> i) & 0xF]);
    }
}

void print_dec(uint32_t n) {
    if (n == 0) {
        print_char('0');
        return;
    }
    
    char buf[16];
    int i = 0;
    while (n > 0) {
        buf[i++] = '0' + (n % 10);
        n /= 10;
    }
    
    while (i > 0) {
        print_char(buf[--i]);
    }
}

void clear_screen() {
    unsigned short *vga = (unsigned short *)VGA_MEMORY;
    for (int i = 0; i < VGA_WIDTH * VGA_HEIGHT; i++) {
        vga[i] = ' ' | (WHITE_ON_BLACK << 8);
    }
    cursor_x = 0;
    cursor_y = 0;
}

//Keyboard Input
char get_char() {
    static int shift_pressed = 0;
    unsigned char c = 0;
    while (!(inb(0x64) & 1));
    c = (unsigned char)inb(0x60);
    
    if (c == 0x2A || c == 0x36) { 
        shift_pressed = 1;
        return 0;
    }
    if (c == 0xAA || c == 0xB6) {
        shift_pressed = 0;
        return 0;
    }
    
    const char scancode_to_ascii[] = {
        0, 0, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', '\b',
        '\t', 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\n',
        0, 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`', 0, '\\',
        'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/', 0, 0, 0, ' '
    };
    
    const char scancode_to_ascii_shift[] = {
        0, 0, '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', '\b',
        '\t', 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', '\n',
        0, 'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~', 0, '|',
        'Z', 'X', 'C', 'V', 'B', 'N', 'M', '<', '>', '?', 0, 0, 0, ' '
    };
    
    if (c < sizeof(scancode_to_ascii)) {
        return shift_pressed ? scancode_to_ascii_shift[c] : scancode_to_ascii[c];
    }
    return 0;
}

//Filesystem Helper
void file_list_callback(const char *name, uint32_t size) {
    print_string("  ");
    print_string(name);
    print_string(" (");
    print_dec(size);
    print_string(" bytes)\n");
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
        print_string("  load     - Load file test\n");
        print_string("  llm      - LLM commands (load/chat)\n");
        print_string("  exit     - Halt system\n");
        
    } else if (strcmp(cmd, "clear") == 0) {
        clear_screen();
        
    } else if (strcmp(cmd, "hello") == 0) {
        print_string("Hello from MinimalOS!\n");
        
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
            
            uint32_t ld_t0 = timer_ms();

            if (llama_load_model(model_path) != 0) {
                print_string("Error: Failed to load model\n");
                return;
            }

            uint32_t ld_model = timer_ms();

            print_string("Loading tokenizer...\n");
            int vocab_size = get_model_vocab_size();
            if (tokenizer_load("tokenizer.bin", vocab_size) != 0) {
                print_string("Error: Failed to load tokenizer\n");
                return;
            }

            uint32_t ld_done = timer_ms();

            //Report load time. The model dominates the tokenizer by orders of
            //magnitude, so splitting them shows which one is worth optimising.
            print_string("\n--- load ---\n  model:     ");
            print_dec(ld_model - ld_t0);
            print_string(" ms\n  tokenizer: ");
            print_dec(ld_done - ld_model);
            print_string(" ms\n  total:     ");
            print_dec(ld_done - ld_t0);
            print_string(" ms\n");
            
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
        
    } else if (cmd[0] != '\0') {
        print_string("Unknown command: ");
        print_string(cmd);
        print_string("\n");
    }
}

//Kernel Main
void kernel_main() {
    clear_screen();
    enable_cursor(0, 15);
    
    print_string("MinimalOS v1.0\n");
    print_string("==============\n\n");
    
    print_string("Initializing systems...\n");
    
    //Initialize memory allocator
    print_string("  [*] Memory allocator... ");
    malloc_init();
    print_string("OK\n");
    
    //Initialize filesystem
    print_string("  [*] Filesystem... ");
    if (fs_init() == 0) {
        print_string("OK (");
        print_dec(num_files);
        print_string(" files)\n");
    } else {
        print_string("FAILED\n");
    }

    //Initialize interrupts: IDT, PIC remap, exception handlers
    print_string("  [*] Interrupts (IDT + PIC)... ");
    idt_install();
    print_string("OK\n");

    //Initialize timer. Only IRQ0 is unmasked: get_char() polls port 0x60
    //directly, and masking at the PIC does not stop the keyboard controller
    //latching scancodes, so polled input keeps working.
    print_string("  [*] Timer (PIT @ 1kHz)... ");
    timer_init(1000);
    pic_set_mask(0x0001);
    __asm__ __volatile__("sti");
    print_string("OK\n");

    //Initialize LLM
    print_string("  [*] LLM subsystem... ");
    llama_init();
    print_string("OK\n");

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
