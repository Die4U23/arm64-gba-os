#ifndef KERNBOY_BGM_H
#define KERNBOY_BGM_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Mount packfs and initialize the scheduler before calling from thread context. */
bool bgm_start(uintptr_t base, unsigned irq);
const char *bgm_error(void);
/* Called on a physical key-down edge by the system hotkey dispatcher. */
bool bgm_key(unsigned evdev, char *message, size_t cap);
void bgm_pause(bool paused);
void bgm_set_volume(unsigned percent);
bool bgm_select(unsigned track_number); /* 1 or 2, applied to the next free period */

#endif
