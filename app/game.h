#ifndef KERNBOY_GAME_H
#define KERNBOY_GAME_H
#include "platform.h"
enum play_mode { PLAY_INTERACTIVE, PLAY_INPUT_TEST, PLAY_AUDIO_TEST, PLAY_STRESS_TEST,
                 PLAY_HOTKEY_TEST, PLAY_MISSING_TEST };
bool run_game(const struct mmio_node *devices, enum play_mode mode);
#endif
