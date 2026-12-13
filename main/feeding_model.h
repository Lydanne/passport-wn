#pragma once

#include "movement_log.h"

enum {
    FEEDING_VERSION = 14,
    FEEDING_VERSION_WITH_RECENT = 13,
    FEEDING_VERSION_WITH_PREFILLS = 12,
    FEEDING_VERSION_WITH_DISPLAY = 11,
    FEEDING_VERSION_WITH_RECORD_KEYS = 10,
    FEEDING_VERSION_CENTER_ONLY = 9,
    FEEDING_VERSION_WITHOUT_CONFIRMATION = 5,
    FEEDING_VERSION_WITH_CONFIRMATION = 6,
    FEEDING_VERSION_WITH_PREPARATION_PRESETS = 7,
    FEEDING_VERSION_WITH_BIRTH_GUIDE = 8,
    FEEDING_CAPACITY = 1024,
    FEEDING_WEB_PAGE_SIZE = 8,
    FEEDING_PLAN_SLOTS = 4,
    FEEDING_PREPARATION_SLOT = FEEDING_PLAN_SLOTS - 1,
    FEEDING_SOURCE_CHARS = 20,
    FEEDING_SETTLED_SLOTS = 16,
    FEEDING_MAX_AGE = 36,
    FEEDING_MAX_ML = 999,
    FEEDING_RECORD_COOLDOWN = 60,
    FEED_RECORD_VOLUME_DEFAULT = 45,
    FEED_RECORD_VOLUME_STEP = 5,
    FEEDING_MIN_INTERVAL = 5,
    FEEDING_MAX_INTERVAL = 1440,
};

typedef enum {
    FEED_TYPE_UNKNOWN, FEED_TYPE_NURSING, FEED_TYPE_EXPRESSED,
    FEED_TYPE_POWDER, FEED_TYPE_LIQUID, FEED_TYPE_MIXED, FEED_TYPE_COUNT,
} feeding_type_t;

typedef enum { FEED_UP, FEED_CENTER, FEED_DOWN, FEED_KEY_COUNT } feeding_key_t;

// Store three base-six digits in the former padding byte to keep the record offset unchanged.
enum {
    FEED_KEY_LIMIT = FEED_TYPE_COUNT * FEED_TYPE_COUNT * FEED_TYPE_COUNT,
    FEED_KEY_DEFAULTS = FEED_TYPE_NURSING + FEED_TYPE_COUNT * FEED_TYPE_COUNT * FEED_TYPE_POWDER,
    FEED_KEY_LEGACY = FEED_TYPE_NURSING + FEED_TYPE_COUNT * (FEED_TYPE_POWDER + FEED_TYPE_COUNT * FEED_TYPE_POWDER),
};
_Static_assert(FEED_KEY_LIMIT <= 256, "NVS shortcut capacity");

static inline int feeding_key_weight(feeding_key_t key)
{
    static const int weights[FEED_KEY_COUNT] = {1, FEED_TYPE_COUNT, FEED_TYPE_COUNT * FEED_TYPE_COUNT};
    return weights[key];
}

static inline feeding_type_t feeding_key_type(uint8_t keys, feeding_key_t key)
{
    return (keys / feeding_key_weight(key)) % FEED_TYPE_COUNT;
}

static inline uint8_t feeding_key_set(uint8_t keys, feeding_key_t key, feeding_type_t type)
{
    return keys + ((int)type - (int)feeding_key_type(keys, key)) * feeding_key_weight(key);
}

typedef enum {
    FEED_PATTERN_UNKNOWN, FEED_PATTERN_NURSING, FEED_PATTERN_EXPRESSED,
    FEED_PATTERN_MIXED, FEED_PATTERN_FORMULA, FEED_PATTERN_COUNT,
} feeding_pattern_t;

typedef enum {
    FEED_PLAN_EMPTY, FEED_PLAN_PENDING, FEED_PLAN_VERIFIED, FEED_PLAN_CONFLICT,
    FEED_PLAN_STATUS_COUNT,
} feeding_plan_status_t;

typedef enum {
    FEED_BASIS_NONE, FEED_BASIS_WHO, FEED_BASIS_CDC, FEED_BASIS_CHINA, FEED_BASIS_COUNT,
} feeding_basis_t;

enum {
    FEED_RECORD_DEFAULTS = 1 << 0,
    FEED_RECORD_TYPE_CONFIRMED = 1 << 1,
    FEED_RECORD_AMOUNT_CONFIRMED = 1 << 2,
};

// Keep the timestamp without adding padding to each stored record.
typedef struct __attribute__((packed, aligned(4))) {
    uint32_t stamp;
    uint16_t ml; // Zero means the amount is unknown.
    uint8_t type;
    uint8_t flags;
    uint64_t id;
    uint32_t edited_at; // Local timestamp plus one. Zero means no recorded manual edit.
} feeding_record_t;

typedef struct {
    uint32_t stamp;
    unsigned index;
} feeding_record_order_t;

typedef struct {
    feeding_record_t record;
    unsigned ordinal;
} feeding_record_row_t;

typedef struct {
    unsigned page, total, count;
    feeding_record_row_t rows[FEEDING_WEB_PAGE_SIZE];
} feeding_record_page_t;

typedef struct {
    uint32_t checked_on; // Local civil date at midnight.
    uint16_t min_ml, max_ml;
    uint8_t from_month, through_month;
    uint8_t type, status;
    uint8_t water_c, basis;
    char reference[FEEDING_SOURCE_CHARS + 1]; // Product ID or traceable care plan reference.
    uint8_t interval_units; // Zero leaves the reminder interval unspecified.
} feeding_plan_t;

typedef struct {
    uint32_t first_at;
    uint16_t interval_min;
    uint16_t default_ml; // Legacy global amount, consumed during migration.
    uint8_t enabled, volume, formula_type, special, dark, pattern, birth_defaults_set, use_fixed_fallback;
} feeding_settings_t;

typedef enum {
    // Keep the stored values distinct when loading snapshots from older firmware.
    FEED_INTERVAL_MANUAL, FEED_INTERVAL_LEGACY_PLAN, FEED_INTERVAL_AUTO_FORMULA, FEED_INTERVAL_RECENT,
    FEED_INTERVAL_MODE_COUNT,
} feeding_interval_mode_t;

typedef struct {
    uint16_t birth_day; // Local day index plus one. Zero means unset.
    uint16_t birth_minute; // Local minute of day plus one. Zero means only the date is known.
    uint16_t interval_mode;
} feeding_birth_settings_t;

enum {
    FEED_BRIGHTNESS_MIN = 10,
    FEED_BRIGHTNESS_STEP = 5,
    FEED_TIMEOUT_COUNT = 6,
};

typedef struct {
    uint8_t brightness, timeout_index, power_save;
} feeding_display_settings_t;

typedef struct {
    unsigned brightness, dim_brightness, dim_seconds, off_seconds;
} feeding_display_policy_t;

feeding_display_policy_t feeding_display_policy(feeding_display_settings_t settings);

enum {
    FEED_PREFILL_COUNT = FEED_TYPE_LIQUID - FEED_TYPE_EXPRESSED + 1,
    FEED_PREFILL_AGE = UINT16_MAX, FEED_PREFILL_RECENT = UINT16_MAX - 1,
    FEED_RECENT_MIN = 5, FEED_RECENT_MAX = 20,
};

typedef struct {
    unsigned count[FEED_PREFILL_COUNT], ml[FEED_PREFILL_COUNT];
    unsigned lower[FEED_PREFILL_COUNT], upper[FEED_PREFILL_COUNT];
    unsigned gaps, minutes;
    unsigned days, volume_days, average_count, average_ml;
} feeding_recent_t;

typedef struct {
    uint16_t ml[FEED_PREFILL_COUNT]; // Expressed, powder, liquid. Zero leaves the amount blank.
    uint8_t milk_type, mixed_type;
    uint16_t recent_min; // Explicitly accepted interval, never a live prediction.
    uint8_t stage[2], stage_ml[2]; // Powder and liquid. Only valid for the selected stage.
} feeding_preferences_t;

typedef struct {
    uint64_t record_id;
    uint32_t stamp, due; // A retained zero deadline keeps a paused feed paused.
} feeding_schedule_t;

typedef struct {
    uint32_t version;
    uint32_t clock_seed;
    feeding_settings_t settings;
    feeding_plan_t plans[FEEDING_PLAN_SLOTS];
    uint32_t settled[FEEDING_SETTLED_SLOTS];
    uint16_t count, head;
    uint8_t next_settled;
    uint8_t record_silent;
    uint8_t record_guard_disabled; // Zero keeps protection enabled for older snapshots.
    uint8_t preparation_configured; // The mixing-water settings use the last plan slot.
    feeding_birth_settings_t birth;
    uint8_t birth_guide_done;
    uint8_t record_keys; // Packed Up, Center and Down choices.
    uint64_t next_id;
    feeding_record_t records[FEEDING_CAPACITY];
    feeding_display_settings_t display; // Appended so legacy record offsets remain unchanged.
    feeding_schedule_t retained;
    feeding_preferences_t prefs;
    uint8_t record_volume;
} feeding_data_t;

typedef struct {
    unsigned months, days, minutes, days_in_current_month;
    bool known, time_known;
} feeding_age_t;

typedef struct {
    unsigned count, confirmed_ml, pending_ml;
} feeding_day_t;

typedef struct {
    unsigned counts[MOVEMENT_HOURS_PER_DAY];
    unsigned total, peak, peak_hour, peak_slots;
    uint32_t first, last;
} feeding_hours_t;

// Four samples per hour on a day, one per date on a week. Each
// histogram bin covers exactly the same time span as its samples above.
enum { FEED_TREND_SAMPLES = 96, FEED_TREND_MIN_DAYS = 5 };
typedef struct {
    unsigned increments[FEED_TREND_SAMPLES];
    unsigned total, count, ml, measured, pending_ml, missing, days;
} feeding_series_t;

typedef enum {
    FEED_EST_HISTORY, FEED_EST_GAPS, FEED_EST_CHECK, FEED_EST_COUNTS_ONLY,
    FEED_EST_SPARSE, FEED_EST_READY,
} feeding_estimate_t;

typedef struct {
    feeding_series_t actual, previous;
    unsigned bars[24], previous_bars[24], bins, samples, elapsed, duration;
    unsigned lower, upper, usable_days, volume_days, daily_ml;
    feeding_estimate_t estimate;
    bool volume, current, comparable, counts_comparable;
} feeding_trend_t;

void feeding_trend(const feeding_data_t *data, int end_day, bool week, unsigned type, bool volume,
                   bool clock_ready, uint32_t now, feeding_trend_t *out);
void feeding_week_filtered(const feeding_data_t *data, int end_day, unsigned type, feeding_day_t days[7]);
feeding_hours_t feeding_hours_filtered(const feeding_data_t *data, int day, unsigned type);
bool feeding_adjacent_filtered(const feeding_data_t *data, int day, int direction, unsigned type, int *result);
unsigned feeding_filtered_records(const feeding_data_t *data, uint32_t day, unsigned type,
                                  feeding_record_order_t order[FEEDING_CAPACITY]);

typedef enum {
    FEED_GUIDE_UNSET, FEED_GUIDE_SPECIAL, FEED_GUIDE_NURSING_NEWBORN,
    FEED_GUIDE_NURSING_EARLY, FEED_GUIDE_NURSING_LATER, FEED_GUIDE_BOTTLED,
    FEED_GUIDE_FORMULA_FIRST_DAY, FEED_GUIDE_FORMULA_SECOND_DAY, FEED_GUIDE_FORMULA_THIRD_DAY,
    FEED_GUIDE_FORMULA_FIRST_WEEK, FEED_GUIDE_FORMULA_MONTH_ONE, FEED_GUIDE_MILK_THREE, FEED_GUIDE_FORMULA_EARLY,
    FEED_GUIDE_MILK_SIX, FEED_GUIDE_MILK_EIGHT, FEED_GUIDE_MILK_TWELVE,
    FEED_GUIDE_MILK_EIGHTEEN_OR_TWENTY_FOUR, FEED_GUIDE_COMPLEMENTARY, FEED_GUIDE_TODDLER,
    FEED_GUIDE_FORMULA_FIRST_MONTH, FEED_GUIDE_OUT_OF_RANGE, FEED_GUIDE_MIXED,
} feeding_guide_t;

typedef struct {
    unsigned min_ml, max_ml;
} feeding_amount_range_t;

typedef struct {
    uint32_t due, next_record;
    bool armed;
} feeding_alarm_t;

typedef enum {
    FEED_ALARM_NONE, FEED_ALARM_WAITING, FEED_ALARM_DUE, FEED_ALARM_SETTLED,
    FEED_ALARM_FIRE,
} feeding_alarm_state_t;

void feeding_defaults(feeding_data_t *data);
void feeding_apply_birth_defaults(feeding_settings_t *settings, uint16_t birth_day);
bool feeding_validate(const feeding_data_t *data);
bool feeding_record_valid(feeding_record_t record);
bool feeding_record_same_values(const feeding_record_t *a, const feeding_record_t *b);
void feeding_record_confirm(feeding_record_t *record, uint8_t fields);
bool feeding_plan_valid(const feeding_plan_t *plan);
feeding_type_t feeding_record_type(const feeding_settings_t *settings);
bool feeding_uses_powder(const feeding_settings_t *settings);
uint32_t feeding_birth_stamp(feeding_birth_settings_t birth);
feeding_age_t feeding_birth_age(feeding_birth_settings_t birth, bool clock_valid, uint32_t now);
feeding_plan_t feeding_preparation_for_save(uint8_t water_c, uint8_t basis);
bool feeding_preparation_applies(const feeding_plan_t *preparation,
                                const feeding_settings_t *settings, feeding_age_t age);
feeding_guide_t feeding_guide(const feeding_settings_t *settings, feeding_age_t age);
typedef struct {
    unsigned min_times, max_times, min_ml, max_ml;
} feeding_daily_t;

feeding_daily_t feeding_daily_reference(const feeding_settings_t *settings, feeding_age_t age);
feeding_amount_range_t feeding_general_amount_per_feed(feeding_guide_t guide);
feeding_type_t feeding_resolve_type(const feeding_settings_t *settings, const feeding_preferences_t *prefs,
                                    feeding_type_t selected);
unsigned feeding_prefill_ml(const feeding_settings_t *settings, const feeding_preferences_t *prefs,
                            feeding_type_t type, feeding_age_t age, const feeding_recent_t *recent);
uint8_t feeding_recommended_keys(const feeding_settings_t *settings);
unsigned feeding_interval_minutes(const feeding_settings_t *settings, feeding_birth_settings_t birth,
                                  bool clock_valid, uint32_t now);
unsigned feeding_reminder_minutes(const feeding_settings_t *settings, const feeding_preferences_t *prefs,
                                  feeding_birth_settings_t birth, feeding_type_t type, bool clock_valid, uint32_t now);
feeding_recent_t feeding_recent(const feeding_data_t *data, uint32_t now,
                                feeding_record_order_t scratch[FEEDING_CAPACITY]);
const feeding_record_t *feeding_record_at(const feeding_data_t *data, unsigned index);
const feeding_record_t *feeding_find_record(const feeding_data_t *data, uint64_t id, unsigned *index);
const feeding_record_t *feeding_latest(const feeding_data_t *data);
const feeding_record_t *feeding_latest_through(const feeding_data_t *data, uint32_t now);
unsigned feeding_record_wait(const feeding_data_t *data, uint32_t stamp);
bool feeding_append(feeding_data_t *data, feeding_record_t record);
bool feeding_update(feeding_data_t *data, unsigned index, feeding_record_t record, uint32_t now);
bool feeding_delete(feeding_data_t *data, unsigned index);
bool feeding_undo(feeding_data_t *data);
void feeding_clear_records(feeding_data_t *data);
void feeding_week(const feeding_data_t *data, int end_day, feeding_day_t days[7]);
feeding_hours_t feeding_hours(const feeding_data_t *data, int day);
bool feeding_adjacent_day(const feeding_data_t *data, int day, int direction, int *result);
unsigned feeding_day_records(const feeding_data_t *data, int day,
                             feeding_record_order_t order[FEEDING_CAPACITY]);
// UINT32_MAX matches any day; FEED_TYPE_COUNT matches any feeding type.
feeding_record_page_t feeding_record_page(const feeding_data_t *data, uint32_t day,
                                         unsigned type, unsigned page,
                                         feeding_record_order_t order[FEEDING_CAPACITY]);
void feeding_retain_schedule(feeding_data_t *draft, const feeding_data_t *saved, uint32_t now);
void feeding_alarm_rebase(feeding_alarm_t *alarm, const feeding_data_t *data,
                          bool clock_valid, uint32_t now);
feeding_alarm_state_t feeding_alarm_check(const feeding_alarm_t *alarm, uint32_t now);
bool feeding_settle(feeding_data_t *data, uint32_t due);
