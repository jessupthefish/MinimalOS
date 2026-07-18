#include "speaker.h"
#include "io.h"

#define PIT_CHANNEL2  0x42
#define PIT_COMMAND   0x43
#define PIT_BASE_FREQUENCY 1193182
#define SPEAKER_PORT  0x61

void speaker_on(uint32_t frequency) {
    if (frequency == 0) return;
    uint32_t divisor = PIT_BASE_FREQUENCY / frequency;

    outb(PIT_COMMAND, 0xB6); // channel 2, lobyte/hibyte, mode 3 (square wave)
    outb(PIT_CHANNEL2, (uint8_t)(divisor & 0xFF));
    outb(PIT_CHANNEL2, (uint8_t)((divisor >> 8) & 0xFF));

    uint8_t tmp = inb(SPEAKER_PORT);
    if (tmp != (tmp | 3)) {
        outb(SPEAKER_PORT, tmp | 3); // bit 0: timer2 gate, bit 1: speaker data enable
    }
}

void speaker_off(void) {
    uint8_t tmp = inb(SPEAKER_PORT) & 0xFC;
    outb(SPEAKER_PORT, tmp);
}
