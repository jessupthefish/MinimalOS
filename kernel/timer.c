#include "timer.h"
#include "irq.h"
#include "idt.h"
#include "sched.h"
#include "../drivers/io.h"

#define PIT_CHANNEL0 0x40
#define PIT_COMMAND  0x43
#define PIT_BASE_FREQUENCY 1193182

static volatile uint32_t tick_count = 0;

// Called on every PIT tick (100Hz - a 10ms quantum). yield() here is safe
// even deep inside this IRQ0 handler's call chain: the interrupted task's
// full ISR frame is already sitting on its own stack below where switch_to
// starts saving (see kernel/switch.asm's comment), so switching away and
// back later resumes correctly via the original iret. With only the main
// task in the ring (the common case until something calls task_create),
// yield() is a cheap no-op - see kernel/sched.c.
static void timer_callback(registers_t *regs) {
    (void)regs;
    tick_count++;
    yield();
}

void timer_init(uint32_t frequency) {
    irq_install_handler(0, timer_callback);

    uint32_t divisor = PIT_BASE_FREQUENCY / frequency;
    outb(PIT_COMMAND, 0x36); // channel 0, lobyte/hibyte, mode 3 (square wave)
    outb(PIT_CHANNEL0, (uint8_t)(divisor & 0xFF));
    outb(PIT_CHANNEL0, (uint8_t)((divisor >> 8) & 0xFF));
}

uint32_t timer_get_ticks(void) {
    return tick_count;
}
