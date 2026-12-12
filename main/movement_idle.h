#pragma once

#include <stdbool.h>
#include <stdint.h>

#define MOVEMENT_DIM_AFTER_US (INT64_C(20) * 1000000)
#define MOVEMENT_SLEEP_AFTER_US (INT64_C(45) * 1000000)
#define MOVEMENT_HOME_HOLD_US (INT64_C(1500) * 1000)

typedef enum {
    MOVEMENT_SCREEN_BRIGHT,
    MOVEMENT_SCREEN_DIM,
    MOVEMENT_SCREEN_OFF,
} movement_screen_t;

typedef enum {
    MOVEMENT_KEY_PRESS,
    MOVEMENT_KEY_LONG,
    MOVEMENT_KEY_RELEASE,
} movement_key_event_t;

typedef enum {
    MOVEMENT_KEY_NONE,
    MOVEMENT_KEY_SHORT_ACTION,
    MOVEMENT_KEY_LONG_ACTION,
    MOVEMENT_KEY_HOME_ACTION,
} movement_key_action_t;

typedef struct {
    int64_t last_input_us;
    int64_t home_deadline_us;
    uint32_t pressed;
    uint32_t consumed;
    uint32_t home_button;
    movement_screen_t screen;
} movement_idle_t;

// All transitions belong to the input worker. Event timestamps use the monotonic clock.
void movement_idle_update(movement_idle_t *idle, int64_t now_us);
void movement_idle_update_timed(movement_idle_t *idle, int64_t now_us, int64_t dim_us, int64_t off_us);
// Enable the home gesture on a center-key press that starts on a subpage.
movement_key_action_t movement_idle_key(movement_idle_t *idle, unsigned button,
                                        movement_key_event_t event, int64_t at_us, bool allow_home_hold);
bool movement_idle_poll_home(movement_idle_t *idle, int64_t at_us);
