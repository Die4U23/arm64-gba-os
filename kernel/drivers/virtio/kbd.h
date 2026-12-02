#ifndef KERNBOY_KBD_H
#define KERNBOY_KBD_H

#include <stdbool.h>
#include <stdint.h>

struct key_event { uint16_t code; bool down; };
enum kbd_result { KBD_ERROR, KBD_EMPTY, KBD_EVENT };

bool kbd_init(uintptr_t base, unsigned irq);
enum kbd_result kbd_next_event(struct key_event *out);
bool kbd_key_down(uint16_t code);

#endif
