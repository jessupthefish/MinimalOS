#include <stdint.h>
#include "mouse.h"
#include "io.h"
#include "../kernel/irq.h"

#define PS2_DATA    0x60
#define PS2_STATUS  0x64
#define PS2_COMMAND 0x64

static volatile mouse_state_t state = {MOUSE_MAX_X / 2, MOUSE_MAX_Y / 2, 0};
static uint8_t packet[3];
static int packet_index = 0;

static void wait_input_clear(void) {
    int timeout = 100000;
    while (timeout-- && (inb(PS2_STATUS) & 0x02)) { }
}

static void wait_output_full(void) {
    int timeout = 100000;
    while (timeout-- && !(inb(PS2_STATUS) & 0x01)) { }
}

static void mouse_write(uint8_t data) {
    wait_input_clear();
    outb(PS2_COMMAND, 0xD4); // next byte written to 0x60 goes to the mouse
    wait_input_clear();
    outb(PS2_DATA, data);
}

static uint8_t mouse_read(void) {
    wait_output_full();
    return inb(PS2_DATA);
}

static void mouse_irq_handler(registers_t *regs) {
    (void)regs;
    uint8_t data = (uint8_t)inb(PS2_DATA);

    // Byte 0 of a standard packet always has bit 3 set. If we see a byte
    // without it set where byte 0 was expected, we are out of sync (e.g.
    // came up mid-stream) - drop it and wait for a valid first byte rather
    // than misinterpreting the rest of the stream.
    if (packet_index == 0 && !(data & 0x08)) {
        return;
    }

    packet[packet_index++] = data;
    if (packet_index < 3) {
        return;
    }
    packet_index = 0;

    uint8_t flags = packet[0];

    // Both overflow bits set is essentially never genuine for an ordinary
    // small movement - in practice this only ever showed up as a symptom
    // of a byte-0 misdetection (packet[0] wasn't really a flags byte, just
    // happened to have bit 3 set too). Discarding the *whole* packet here,
    // not just zeroing the movement, matters: applying even the button
    // bits from a corrupt flags byte can fabricate a fake click transition
    // that a caller's press/release edge detector (gui/gui.c) would
    // otherwise see and never recover from until a real button event
    // happens to land on a 0->1 edge again.
    if (flags & 0xC0) {
        return;
    }

    int dx = packet[1];
    int dy = packet[2];
    if (flags & 0x10) dx -= 256; // sign-extend X delta
    if (flags & 0x20) dy -= 256; // sign-extend Y delta

    int new_x = state.x + dx;
    int new_y = state.y - dy; // PS/2 Y is inverted relative to screen coords (positive = up)
    if (new_x < 0) new_x = 0;
    if (new_x >= MOUSE_MAX_X) new_x = MOUSE_MAX_X - 1;
    if (new_y < 0) new_y = 0;
    if (new_y >= MOUSE_MAX_Y) new_y = MOUSE_MAX_Y - 1;

    state.x = new_x;
    state.y = new_y;
    state.buttons = flags & 0x07;
}

void mouse_init(void) {
    wait_input_clear();
    outb(PS2_COMMAND, 0xA8); // enable auxiliary (mouse) device

    wait_input_clear();
    outb(PS2_COMMAND, 0x20); // "get compaq status byte"
    uint8_t status = mouse_read();
    status |= 0x02;  // enable IRQ12
    status &= ~0x20; // enable mouse clock (bit 5, 0 = enabled)
    wait_input_clear();
    outb(PS2_COMMAND, 0x60); // "set compaq status byte"
    wait_input_clear();
    outb(PS2_DATA, status);

    mouse_write(0xF6); mouse_read(); // set defaults, consume ack (0xFA)
    mouse_write(0xF4); mouse_read(); // enable data reporting (streaming), consume ack

    // The mouse can start streaming movement packets immediately once
    // reporting is enabled, before IRQ12 is ever unmasked (that happens
    // later, back in kernel_main). Any bytes it sends in that window sit in
    // the PS/2 controller's output buffer until the IRQ handler eventually
    // reads them - which, without this drain, means the handler's very
    // first read can land on an arbitrary byte instead of true packet byte
    // 0, permanently desyncing the 3-byte packet framing for the rest of
    // the session (observed: a stray 0xFA read as a flags byte, which by
    // coincidence always trips the overflow-discard check, silently
    // zeroing every reported movement from then on).
    while (inb(PS2_STATUS) & 0x01) {
        inb(PS2_DATA);
    }

    irq_install_handler(12, mouse_irq_handler);
}

void mouse_get_state(mouse_state_t *out) {
    asm volatile("cli");
    out->x = state.x;
    out->y = state.y;
    out->buttons = state.buttons;
    asm volatile("sti");
}
