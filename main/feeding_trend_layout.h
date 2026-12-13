#pragma once

// Hourly bars and the previous day's marks use one scale. Keep one feed
// the same height on quiet days, and fit larger peaks in the same strip.
enum { FEED_BAR_HEIGHT = 24, FEED_HOURLY_MIN_SCALE = 2 };

typedef struct {
    int fill, mark;
} feeding_bar_t;

static inline int feeding_bar_height(unsigned value, unsigned peak)
{
    if (!value || !peak) {
        return 0;
    }
    int pixels = (int)((value * FEED_BAR_HEIGHT + peak / 2) / peak);
    return pixels < 3 ? 3 : pixels;
}

static inline feeding_bar_t feeding_bar(unsigned value, unsigned previous, unsigned peak)
{
    feeding_bar_t bar = {feeding_bar_height(value, peak), feeding_bar_height(previous, peak)};
    // Reserve the marker's thickness when pixel rounding would make
    // different counts look equal. A missing count stays at zero.
    if (value && previous && value != previous) {
        int *taller = value > previous ? &bar.fill : &bar.mark;
        int *shorter = value > previous ? &bar.mark : &bar.fill;
        if (*taller - *shorter < 3) {
            if (*shorter <= FEED_BAR_HEIGHT - 3) {
                *taller = *shorter + 3;
            } else {
                *shorter = *taller - 3;
            }
        }
    }
    return bar;
}
