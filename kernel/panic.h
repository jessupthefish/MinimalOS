#ifndef PANIC_H
#define PANIC_H

// Prints msg to serial + VGA, then halts forever. Never returns.
void panic(const char *msg) __attribute__((noreturn));

#endif
