#ifndef STDIO_H
#define STDIO_H

#include <stddef.h>
#include <stdarg.h>
#include "fs.h"

extern void print_char(char c);
extern void print_string(const char *str);
extern void print_dec(uint32_t n);
extern void print_hex(uint32_t n);

int vsnprintf(char *str, size_t size, const char *format, va_list args) {
    if (!str || size == 0) return 0;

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
    return pos;
}

int snprintf(char *str, size_t size, const char *format, ...) {
    va_list args;
    va_start(args, format);
    int result = vsnprintf(str, size, format, args);
    va_end(args);
    return result;
}

int fprintf(FILE *stream, const char *format, ...) {
    (void)stream;

    char buffer[256];
    va_list args;
    va_start(args, format);
    int result = vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);

    print_string(buffer);
    return result;
}

int printf(const char *format, ...) {
    char buffer[256];
    va_list args;
    va_start(args, format);
    int result = vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);

    print_string(buffer);
    return result;
}

#endif