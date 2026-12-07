#pragma once

#include "feeding_model.h"

enum { FEED_UI_MAX_ROWS = 8, FEED_UI_ROWS_ON_SCREEN = 4 };

typedef enum {
    FEED_UI_HOME, FEED_UI_LIST, FEED_UI_WEEK, FEED_UI_HOURS, FEED_UI_REFERENCE, FEED_UI_SOURCE,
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
} feeding_ui_row_t;

typedef struct {
    feeding_ui_kind_t kind;
    const char *title, *subtitle, *subtitle_detail, *footer, *notice, *interval_hint;
    bool attention, sound_failed, silent, clock_ready, dark;
    feeding_alarm_prompt_t alarm_prompt;
    int battery;
    uint32_t now, latest, due;
    bool has_latest, storage_ready, quick_fill;
    unsigned today_count, latest_ml, record_wait;
    const char *latest_amount_source;
    feeding_age_t birth_age;
    feeding_alarm_state_t alarm;
    unsigned focus, row_count;
    unsigned page_number, page_count;
    bool editing;
    feeding_ui_row_t rows[FEED_UI_MAX_ROWS];
    int week_end;
    feeding_day_t week[7];
    feeding_hours_t hours;
    const feeding_plan_t *preparation;
    feeding_guide_t guide;
    feeding_reference_page_t reference_page;
    unsigned reference_type, reference_month;
    bool powdered, reference_age_known;
    char source_edit[FEEDING_SOURCE_CHARS + 1];
    unsigned source_cursor;
} feeding_view_t;

void feeding_ui_draw(const feeding_view_t *view);
const char *feeding_ui_type(unsigned type);
const char *feeding_ui_basis(unsigned basis);
void feeding_ui_time(char *buffer, size_t size, uint32_t stamp, bool include_date);
