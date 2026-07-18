#ifndef KEYBOARD_H
#define KEYBOARD_H

// Installs the IRQ1 handler (does not unmask IRQ1 - see kernel/main.c,
// matching the same install-then-unmask-separately pattern kernel/timer.c
// established for IRQ0 in Phase 5).
void keyboard_init(void);

// Blocks (via hlt, not a busy spin) until a key is available, translates it
// through the scancode tables, and returns it. Same signature as the old
// polled version, so kernel/shell.c's call site needed no changes.
char get_char(void);

#endif
