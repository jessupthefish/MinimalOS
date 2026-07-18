#ifndef KEYBOARD_H
#define KEYBOARD_H

// Sentinel values get_char() can return for non-ASCII keys (arrows, Home/
// End), decoded from the 0xE0-prefixed extended scancodes. Chosen as small
// negative ints - char is signed by default on this target, and no real
// ASCII/backspace/tab/newline value is ever negative, so these can't
// collide with anything get_char() legitimately returns.
#define KEY_UP    (-100)
#define KEY_DOWN  (-101)
#define KEY_LEFT  (-102)
#define KEY_RIGHT (-103)
#define KEY_HOME  (-104)
#define KEY_END   (-105)

// Installs the IRQ1 handler (does not unmask IRQ1 - see kernel/main.c,
// matching the same install-then-unmask-separately pattern kernel/timer.c
// established for IRQ0 in Phase 5).
void keyboard_init(void);

// Blocks (via hlt, not a busy spin) until a key is available, translates it
// through the scancode tables, and returns it. Same signature as the old
// polled version, so kernel/shell.c's call site needed no changes. May
// return a KEY_* sentinel instead of an ASCII character - see above.
char get_char(void);

// Non-blocking peek: 1 if a key is waiting in the ring buffer, 0 otherwise.
// get_char()'s hlt-blocking design can't be used inside a redraw loop (the
// GUI event loop, kernel/main.c), which needs to check for a keypress
// without ever stalling the frame.
int keyboard_has_char(void);

#endif
