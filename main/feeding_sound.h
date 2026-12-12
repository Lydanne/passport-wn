#pragma once

#include <stdbool.h>
#include <stdint.h>

bool feeding_sound_init(void);
void feeding_sound_saved(uint8_t volume);
void feeding_sound_blocked(uint8_t volume);
void feeding_sound_start(uint8_t volume);
bool feeding_sound_noise(uint8_t volume, unsigned minutes);
void feeding_noise_set_volume(uint8_t volume);
bool feeding_noise_failed(void);
void feeding_sound_stop(void);
bool feeding_sound_failed(void);
