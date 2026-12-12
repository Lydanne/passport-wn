#include "movement_idle.h"

void movement_idle_update(movement_idle_t *idle, int64_t now_us)
{
    movement_idle_update_timed(idle, now_us, MOVEMENT_DIM_AFTER_US, MOVEMENT_SLEEP_AFTER_US);
}

void movement_idle_update_timed(movement_idle_t *idle, int64_t now_us, int64_t dim_us, int64_t off_us)
{
    int64_t inactive_us = now_us - idle->last_input_us;
    if (idle->pressed) {
        return;
    }
    if (inactive_us >= off_us) {
        idle->screen = MOVEMENT_SCREEN_OFF;
    } else if (inactive_us >= dim_us) {
        idle->screen = MOVEMENT_SCREEN_DIM;
    } else {
        idle->screen = MOVEMENT_SCREEN_BRIGHT;
    }
}

static void clear_home_hold(movement_idle_t *idle)
{
    idle->home_button = 0;
    idle->home_deadline_us = 0;
}

bool movement_idle_poll_home(movement_idle_t *idle, int64_t at_us)
{
    if (!idle->home_button || at_us < idle->home_deadline_us) {
        return false;
    }
    idle->consumed |= idle->home_button;
    idle->last_input_us = at_us;
    clear_home_hold(idle);
    return true;
}

movement_key_action_t movement_idle_key(movement_idle_t *idle, unsigned button,
                                        movement_key_event_t event, int64_t at_us, bool allow_home_hold)
{
    uint32_t bit = UINT32_C(1) << button;
    if (event == MOVEMENT_KEY_PRESS) {
        if (idle->pressed & bit) {
            return MOVEMENT_KEY_NONE;
        }
        if (idle->screen == MOVEMENT_SCREEN_OFF) {
            // Consume the entire wake gesture, including its long press and release.
            idle->consumed |= bit;
        } else {
            idle->consumed &= ~bit;
            if (allow_home_hold) {
                idle->home_button = bit;
                idle->home_deadline_us = at_us + MOVEMENT_HOME_HOLD_US;
            }
        }
        idle->pressed |= bit;
        idle->last_input_us = at_us;
        idle->screen = MOVEMENT_SCREEN_BRIGHT;
        return MOVEMENT_KEY_NONE;
    }
    if (!(idle->pressed & bit)) {
        return MOVEMENT_KEY_NONE;
    }
    idle->last_input_us = at_us;
    if (event == MOVEMENT_KEY_RELEASE) {
        idle->pressed &= ~bit;
        if (idle->home_button == bit) {
            if (movement_idle_poll_home(idle, at_us)) {
                return MOVEMENT_KEY_HOME_ACTION;
            }
            clear_home_hold(idle);
            return idle->consumed & bit ? MOVEMENT_KEY_LONG_ACTION : MOVEMENT_KEY_SHORT_ACTION;
        }
        return idle->consumed & bit ? MOVEMENT_KEY_NONE : MOVEMENT_KEY_SHORT_ACTION;
    }
    if (idle->consumed & bit) {
        return MOVEMENT_KEY_NONE;
    }
    idle->consumed |= bit;
    // On a subpage, defer back until release so a longer hold makes a single jump.
    return idle->home_button == bit ? MOVEMENT_KEY_NONE : MOVEMENT_KEY_LONG_ACTION;
}
