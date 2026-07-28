/* timer.h -- 8253/8254 programmable interval timer.
 *
 * This exists so the kernel can answer "how long did that take". Without it
 * every performance claim about in-kernel inference is unmeasurable, which is
 * a worse gap than any missing OS feature: running a transformer on bare metal
 * and not knowing the throughput means the systems half was done and the
 * engineering half was skipped.
 *
 * The PIT input clock is 1193182 Hz. Dividing by 1193 gives 1000.15 Hz, so a
 * tick is one millisecond to within 0.015%. timer_ms() corrects for the real
 * divisor rather than assuming exactly 1000 Hz, because at 60 seconds the
 * uncorrected error is already ~9 ms and throughput numbers should not carry
 * avoidable bias.
 */

#ifndef MINIMALOS_TIMER_H
#define MINIMALOS_TIMER_H

#include <stdint.h>

#define PIT_INPUT_HZ   1193182u
#define PIT_CHANNEL0   0x40
#define PIT_COMMAND    0x43

static volatile uint32_t timer_ticks = 0;
static uint32_t timer_divisor = 0;

static void timer_callback(registers_t *r)
{
    (void)r;
    timer_ticks++;
}

/* Program channel 0 for a periodic square wave at approximately hz. */
void timer_init(uint32_t hz)
{
    uint32_t divisor = PIT_INPUT_HZ / hz;

    if (divisor == 0)      divisor = 1;
    if (divisor > 0xFFFF)  divisor = 0xFFFF;

    timer_divisor = divisor;
    timer_ticks   = 0;

    irq_install_handler(0, timer_callback);

    /* 0x36 = channel 0, lobyte/hibyte access, mode 3 (square wave), binary */
    outb(PIT_COMMAND, 0x36);
    outb(PIT_CHANNEL0, (uint8_t)(divisor & 0xFF));
    outb(PIT_CHANNEL0, (uint8_t)((divisor >> 8) & 0xFF));
}

uint32_t timer_get_ticks(void)
{
    return timer_ticks;
}

/* Elapsed milliseconds, corrected for the actual divisor.
 *
 * ms = ticks * divisor / (PIT_INPUT_HZ / 1000). The naive form needs a 64-bit
 * intermediate, which pulls __udivdi3 out of libgcc, and a freestanding link
 * has no libgcc. Splitting into quotient and remainder terms keeps everything
 * in 32 bits and is exact:
 *
 *     t*d/n  ==  (t/n)*d + ((t%n)*d)/n
 *
 * Overflow bounds: the remainder term peaks at (n-1)*d = 1192*65535 ~ 78M,
 * comfortably inside 32 bits. The quotient term only overflows once ticks
 * approaches 2^32, which at 1 kHz is about 49 days of uptime. */
uint32_t timer_ms(void)
{
    const uint32_t n = PIT_INPUT_HZ / 1000u;   /* 1193 */
    uint32_t t = timer_ticks;
    return (t / n) * timer_divisor + ((t % n) * timer_divisor) / n;
}

/* Busy-wait. Only safe once interrupts are enabled, since the tick counter
 * is advanced by the IRQ0 handler. */
void timer_sleep_ms(uint32_t ms)
{
    uint32_t target = timer_ms() + ms;
    while (timer_ms() < target)
        __asm__ __volatile__("hlt");
}

#endif /* MINIMALOS_TIMER_H */
