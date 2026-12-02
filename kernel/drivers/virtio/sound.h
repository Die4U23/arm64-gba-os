#ifndef KERNBOY_SOUND_H
#define KERNBOY_SOUND_H

#include <stdbool.h>
#include <stdint.h>

/* Single-client playback: 48 kHz signed 16-bit little-endian stereo, six
 * periods of 10 ms. A submitted slot and its samples belong to the device
 * until sound_complete returns that slot, or sound_reset finishes. */
enum { SOUND_FRAMES = 480, SOUND_PERIODS = 6 };

bool sound_open(uintptr_t base, unsigned irq);
bool sound_prepare(void);
bool sound_start(void);
bool sound_stop(void);
bool sound_release(void);
void sound_reset(void);
bool sound_submit(unsigned slot, const int16_t samples[SOUND_FRAMES][2]);
bool sound_complete(unsigned *slot);
/* Returns 1 for a completed period, 0 if none is ready, -1 on device error. */
int sound_reap(unsigned *slot);
unsigned sound_queued_periods(void);
void sound_set_tx_irq(void (*notify)(void *), void *arg);

#endif
