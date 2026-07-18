#ifndef TIMER_H
#define TIMER_H

#include <stdint.h>

// Programs PIT channel 0 to fire at `frequency` Hz and registers the IRQ0
// tick handler. Does NOT unmask IRQ0 or enable interrupts globally - the
// caller does that once it's ready (see kernel/main.c).
void timer_init(uint32_t frequency);

uint32_t timer_get_ticks(void);

#endif
