#ifndef KERNBOY_APP_GBA_H
#define KERNBOY_APP_GBA_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool gba_open(void);
bool gba_frame(void);
/* Run on the game thread between frames. The state is uncompressed. */
size_t gba_state_size(void);
bool gba_save_state(void *state, size_t size);
bool gba_load_state(const void *state, size_t size);
void game_slot_rom(uint32_t size, uint32_t crc);
const char *game_slot_save(void);
const char *game_slot_load(void);
void game_slot_limit(bool enabled);
size_t game_slot_budget(void);
uint64_t game_slot_writes(void);
#endif
