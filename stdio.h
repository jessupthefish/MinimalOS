#ifndef STDIO_H
#define STDIO_H

#include <stddef.h>
#include <stdarg.h>
#include "fs.h"

extern void print_char(char c);
extern void print_string(const char *str);
extern void print_dec(uint32_t n);
extern void print_hex(uint32_t n);

int snprintf(char *str, size_t size, const char *format, ...) {
    if (!str || size == 0) return 0;
    
    va_list args;
    va_start(args, format);
    
    size_t pos = 0;
    const char *p = format;
    
    while (*p && pos < size - 1) {
        if (*p == '%') {
            p++;
            if (*p == 'd' || *p == 'i') {
                int val = va_arg(args, int);
                if (val < 0) {
                    str[pos++] = '-';
                    val = -val;
                }
                char buf[16];
                int i = 0;
                do {
                    buf[i++] = '0' + (val % 10);
                    val /= 10;
                } while (val > 0 && i < 16);
                while (i > 0 && pos < size - 1) {
                    str[pos++] = buf[--i];
                }
            } else if (*p == 's') {
                const char *s = va_arg(args, const char*);
                while (*s && pos < size - 1) {
                    str[pos++] = *s++;
                }
            } else if (*p == 'c') {
                str[pos++] = (char)va_arg(args, int);
            } else if (*p == '%') {
                str[pos++] = '%';
            }
            p++;
        } else {
            str[pos++] = *p++;
        }
    }
    
    str[pos] = '\0';
    va_end(args);
    return pos;
}

int fprintf(FILE *stream, const char *format, ...) {
    (void)stream; 
    
    char buffer[256];
    va_list args;
    va_start(args, format);
    
    print_string(format);
    
    va_end(args);
    return 0;
}

int printf(const char *format, ...) {
    return fprintf(NULL, format);
}

#endif