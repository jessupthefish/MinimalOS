#ifndef MOUSE_H
#define MOUSE_H

#define MOUSE_MAX_X 320
#define MOUSE_MAX_Y 200

typedef struct {
    int x;
    int y;
    unsigned char buttons; // bit0 left, bit1 right, bit2 middle
} mouse_state_t;

// Runs the standard PS/2 controller + mouse init sequence (enable aux
// device, enable IRQ12 in the controller status byte, set mouse defaults,
// enable streaming), and installs the IRQ12 handler. Does not unmask any
// IRQ - see kernel/main.c, matching the install-then-unmask pattern every
// other IRQ-driven driver in this codebase already follows. Callers must
// unmask both IRQ12 and IRQ2 (the master PIC's cascade line IRQ8-15
// physically depend on) for packets to actually arrive.
void mouse_init(void);

// Non-blocking copy-out of the live cursor position/button state, updated
// by the IRQ12 handler as packets arrive. cli/sti-guarded like every other
// shared-IRQ-state read in this codebase (drivers/keyboard.c, mm/pmm.c).
void mouse_get_state(mouse_state_t *out);

#endif
