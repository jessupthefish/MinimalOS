#ifndef SPEAKER_H
#define SPEAKER_H

#include <stdint.h>

// Starts the PC speaker buzzing at the given frequency (Hz) via PIT channel 2
// gated through port 0x61. Keeps buzzing until speaker_off() is called -
// callers that want a timed beep should call this, spin-wait using their own
// clock, then call speaker_off() (kept dependency-free of kernel/timer.h,
// matching every other driver in this directory).
void speaker_on(uint32_t frequency);
void speaker_off(void);

#endif
