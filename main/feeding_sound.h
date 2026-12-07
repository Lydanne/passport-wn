#pragma once

#include <stdbool.h>
#include <stdint.h>

bool feeding_sound_init(void);
void feeding_sound_saved(void);
void feeding_sound_blocked(void);
void feeding_sound_start(uint8_t volume);
void feeding_sound_stop(void);
bool feeding_sound_failed(void);
