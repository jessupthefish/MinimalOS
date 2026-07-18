#ifndef STRING_H
#define STRING_H

#include <stddef.h>

size_t strlen(const char *s);
char* strcpy(char *dest, const char *src);
char* strncpy(char *dest, const char *src, size_t n);
char* strcat(char *dest, const char *src);
int strcmp(const char *s1, const char *s2);
int strncmp(const char *s1, const char *s2, size_t n);
char* strchr(const char *s, int c);
char* strrchr(const char *s, int c);
char* strstr(const char *haystack, const char *needle);

// In-place ASCII lowercase (only touches 'A'-'Z'; leaves anything else,
// including non-ASCII bytes, untouched). Added for nlp/nlp.c's
// case-insensitive phrase matching.
void str_tolower(char *s);

void* memset(void *s, int c, size_t n);
void* memcpy(void *dest, const void *src, size_t n);

#endif
