#pragma once

#include "feeding_model.h"

enum {
    FEED_UI_MAX_ROWS = 11,
    FEED_UI_RECORDS_PER_PAGE = 6,
    FEED_UI_OPTIONS_PER_PAGE = 7,
    FEED_UI_SETTINGS_PER_PAGE = 9,
};

typedef enum {
    FEED_UI_HOME, FEED_UI_LIST, FEED_UI_WEEK, FEED_UI_HOURS, FEED_UI_REFERENCE,
} feeding_ui_kind_t;

typedef enum {
    FEED_REF_OVERVIEW, FEED_REF_PREPARATION, FEED_REF_NOTES, FEED_REF_COUNT,
} feeding_reference_page_t;

typedef enum {
    FEED_ROW_NO_STATUS, FEED_ROW_UNEDITED, FEED_ROW_EDITED,
} feeding_row_status_t;

typedef enum {
    FEED_ALARM_PROMPT_NONE, FEED_ALARM_PROMPT_RECORD, FEED_ALARM_PROMPT_RETRY,
} feeding_alarm_prompt_t;

typedef struct {
    const char *name;
    char value[48];
    feeding_row_status_t status;
    bool needs_review;
} feeding_ui_row_t;

typedef struct {
    unsigned major, minor;
    const char *unit;
} feeding_elapsed_t;

typedef struct {
    feeding_ui_kind_t kind;
    const char *title, *subtitle, *subtitle_detail, *footer, *notice, *interval_hint;
    bool attention, sound_failed, reminders_off, clock_ready, dark;
    bool alarm_confirmed, alarm_muted;
    feeding_alarm_prompt_t alarm_prompt;
    int battery;
    uint32_t now, latest, due;
    bool has_latest, future_only, storage_ready;
    feeding_type_t record_types[FEED_KEY_COUNT];
    unsigned today_count, latest_ml, record_wait;
    const char *review_key;
    feeding_type_t latest_type;
    feeding_elapsed_t elapsed;
    bool show_amount, amount_prefilled;
    const char *latest_amount_source;
    feeding_age_t birth_age;
    feeding_alarm_state_t alarm;
    unsigned focus, row_count;
    unsigned page_number, page_count;
    bool editing, hints_below, noise_playing;
    bool settings_list, dirty;
    feeding_ui_row_t rows[FEED_UI_MAX_ROWS];
    const feeding_trend_t *trend;
    const char *filter;
    bool filter_focus;
    int week_end, week_last_day;
    feeding_day_t week[MOVEMENT_WEEK_DAYS];
    feeding_hours_t hours;
    const feeding_plan_t *preparation;
    bool preparation_saved;
    feeding_guide_t guide;
    feeding_reference_page_t reference_page;
    unsigned reference_type, reference_month;
    bool powdered, reference_age_known;
} feeding_view_t;

static inline unsigned feeding_ui_page_size(const feeding_view_t *view)
{
    return view->settings_list ? FEED_UI_SETTINGS_PER_PAGE : FEED_UI_OPTIONS_PER_PAGE;
}

void feeding_ui_draw(const feeding_view_t *view);
const char *feeding_ui_type(unsigned type);
const char *feeding_ui_basis(unsigned basis);
void feeding_ui_time(char *buffer, size_t size, uint32_t stamp, bool include_date);
