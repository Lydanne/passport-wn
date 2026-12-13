#include "feeding_model.h"

#include <stdlib.h>
#include <string.h>

_Static_assert(sizeof(feeding_record_t) == 20 && offsetof(feeding_record_t, edited_at) == 16,
               "NVS record layout");
_Static_assert(sizeof(feeding_plan_t) == 36, "NVS plan layout");
_Static_assert(sizeof(feeding_settings_t) == 16, "NVS settings layout");
_Static_assert(offsetof(feeding_data_t, preparation_configured) == 239, "NVS preparation flag offset");
_Static_assert(offsetof(feeding_data_t, birth) == 240, "NVS birth settings offset");
_Static_assert(offsetof(feeding_data_t, birth_guide_done) == 246, "NVS birth guide flag offset");
_Static_assert(offsetof(feeding_data_t, record_keys) == 247, "NVS record keys offset");
_Static_assert(offsetof(feeding_data_t, records) == 256, "NVS record offset");
_Static_assert(offsetof(feeding_data_t, display) == 20736, "NVS v10 snapshot layout");
_Static_assert(offsetof(feeding_data_t, retained) == 20744, "NVS v11 snapshot layout");
_Static_assert(offsetof(feeding_data_t, prefs.recent_min) == 20768, "NVS v12 snapshot layout");
_Static_assert(offsetof(feeding_data_t, record_volume) == 20774, "NVS v13 trailing padding");
_Static_assert(sizeof(feeding_data_t) == 20776, "NVS snapshot layout");

// Limit CDC's first-days reminder example to the first three days.
enum { FORMULA_FIRST_DAYS = 3, FORMULA_FIRST_WEEK = 7 };
enum { INFANT_FORMULA_END_MONTH = 12, CDC_ROUTINE_MIN_MONTH = 2 };

feeding_display_policy_t feeding_display_policy(feeding_display_settings_t settings)
{
    // Indices are persisted. Keep the existing order when adding options.
    static const struct {
        unsigned dim, off;
    } times[] = {{7, 15}, {15, 30}, {20, 45}, {35, 60}, {95, 120}, {275, 300}};
    _Static_assert(sizeof(times) / sizeof(*times) == FEED_TIMEOUT_COUNT, "Screen timeout options");
    unsigned index = settings.timeout_index < FEED_TIMEOUT_COUNT ? settings.timeout_index : 2;
    unsigned bright = settings.power_save && settings.brightness > 30 ? 30 : settings.brightness;
    return (feeding_display_policy_t){
        .brightness = bright,
        .dim_brightness = bright * 3 / 10,
        .dim_seconds = settings.power_save ? 5 : times[index].dim,
        .off_seconds = settings.power_save ? 15 : times[index].off,
    };
}

void feeding_defaults(feeding_data_t *data)
{
    memset(data, 0, sizeof(*data));
    data->version = FEEDING_VERSION;
    data->record_keys = FEED_KEY_DEFAULTS;
    data->record_volume = FEED_RECORD_VOLUME_DEFAULT;
    data->prefs = (feeding_preferences_t){
        .ml = {0, FEED_PREFILL_AGE, FEED_PREFILL_AGE},
        .milk_type = FEED_TYPE_NURSING, .mixed_type = FEED_TYPE_EXPRESSED,
    };
    data->display = (feeding_display_settings_t){.brightness = 85, .timeout_index = 2};
    data->settings.enabled = 1;
    data->settings.interval_min = 180;
    data->settings.volume = 55;
    data->settings.pattern = FEED_PATTERN_FORMULA;
    data->settings.formula_type = FEED_TYPE_POWDER;
    data->settings.birth_defaults_set = 1;
    data->next_id = 1;
}

void feeding_apply_birth_defaults(feeding_settings_t *settings, uint16_t birth_day)
{
    if (!birth_day || settings->birth_defaults_set) {
        return;
    }
    if (settings->pattern == FEED_PATTERN_UNKNOWN && settings->formula_type == FEED_TYPE_UNKNOWN) {
        settings->pattern = FEED_PATTERN_FORMULA;
    }
    if (settings->pattern == FEED_PATTERN_FORMULA && settings->formula_type == FEED_TYPE_UNKNOWN) {
        settings->formula_type = FEED_TYPE_POWDER;
    }
    settings->birth_defaults_set = 1;
}

bool feeding_record_valid(feeding_record_t record)
{
    return movement_stamp_valid(record.stamp) && record.ml <= FEEDING_MAX_ML &&
           record.type < FEED_TYPE_COUNT &&
           !(record.flags & ~(FEED_RECORD_DEFAULTS | FEED_RECORD_TYPE_CONFIRMED | FEED_RECORD_AMOUNT_CONFIRMED)) &&
           (record.type != FEED_TYPE_UNKNOWN || !(record.flags & FEED_RECORD_TYPE_CONFIRMED)) &&
           (record.ml || !(record.flags & FEED_RECORD_AMOUNT_CONFIRMED)) &&
           (!record.edited_at || movement_stamp_valid(record.edited_at - 1));
}

bool feeding_record_same_values(const feeding_record_t *a, const feeding_record_t *b)
{
    return a->stamp == b->stamp && a->type == b->type && a->ml == b->ml;
}

void feeding_record_confirm(feeding_record_t *record, uint8_t fields)
{
    record->flags |= fields & (FEED_RECORD_TYPE_CONFIRMED | FEED_RECORD_AMOUNT_CONFIRMED);
    if (record->type == FEED_TYPE_UNKNOWN) {
        record->flags &= ~FEED_RECORD_TYPE_CONFIRMED;
    }
    if (!record->ml) {
        record->flags &= ~FEED_RECORD_AMOUNT_CONFIRMED;
    }
}

static bool reference_valid(const char reference[FEEDING_SOURCE_CHARS + 1])
{
    for (unsigned i = 0; i <= FEEDING_SOURCE_CHARS; ++i) {
        unsigned char c = reference[i];
        if (!c) {
            return true;
        }
        if (c < 32 || c > 126) {
            return false;
        }
    }
    return false;
}

static bool has_reference(const char *reference)
{
    return reference[strspn(reference, " ")] != '\0';
}

static bool water_compatible(const feeding_plan_t *plan)
{
    // WHO household guidance and the Chinese national consumer guidance use >=70 C.
    // CDC routine guidance defers to the product label with safe water, from two months.
    switch (plan->basis) {
    case FEED_BASIS_WHO:
    case FEED_BASIS_CHINA:
        return plan->water_c >= 70;
    case FEED_BASIS_CDC:
        return plan->from_month >= CDC_ROUTINE_MIN_MONTH;
    default:
        return false;
    }
}

bool feeding_plan_valid(const feeding_plan_t *plan)
{
    if (plan->status >= FEED_PLAN_STATUS_COUNT || plan->type >= FEED_TYPE_COUNT ||
        plan->from_month > plan->through_month || plan->through_month > FEEDING_MAX_AGE ||
        plan->min_ml > plan->max_ml || plan->max_ml > FEEDING_MAX_ML ||
        (!!plan->min_ml != !!plan->max_ml) || plan->water_c > 99 ||
        plan->basis >= FEED_BASIS_COUNT || !movement_stamp_valid(plan->checked_on) ||
        plan->checked_on % MOVEMENT_DAY || !reference_valid(plan->reference)) {
        return false;
    }
    if (plan->status != FEED_PLAN_VERIFIED) {
        return true;
    }
    bool has_feeding_plan = plan->max_ml || plan->interval_units;
    return plan->type != FEED_TYPE_UNKNOWN && (has_feeding_plan || plan->water_c) &&
           (!has_feeding_plan || has_reference(plan->reference)) &&
           (!plan->water_c || (plan->type == FEED_TYPE_POWDER && water_compatible(plan)));
}

bool feeding_validate(const feeding_data_t *data)
{
    const feeding_settings_t *settings = &data->settings;
    if (data->version != FEEDING_VERSION || !movement_stamp_valid(data->clock_seed) ||
        !data->next_id || data->count > FEEDING_CAPACITY || data->head >= FEEDING_CAPACITY ||
        data->next_settled >= FEEDING_SETTLED_SLOTS || data->record_silent > 1 ||
        !data->record_volume || data->record_volume > 100 || data->record_volume % FEED_RECORD_VOLUME_STEP ||
        data->record_guard_disabled > 1 || data->birth_guide_done > 1 ||
        data->record_keys >= FEED_KEY_LIMIT ||
        data->display.brightness < FEED_BRIGHTNESS_MIN || data->display.brightness > 100 ||
        data->display.brightness % FEED_BRIGHTNESS_STEP || data->display.timeout_index >= FEED_TIMEOUT_COUNT ||
        data->display.power_save > 1 ||
        data->birth.interval_mode >= FEED_INTERVAL_MODE_COUNT ||
        data->birth.birth_minute > MOVEMENT_DAY / 60 ||
        (!data->birth.birth_day && data->birth.birth_minute) ||
        !movement_stamp_valid(feeding_birth_stamp(data->birth)) ||
        !movement_stamp_valid(settings->first_at) || settings->volume > 100 ||
        settings->enabled > 1 || settings->special > 1 || settings->dark > 1 ||
        settings->interval_min < FEEDING_MIN_INTERVAL || settings->interval_min > FEEDING_MAX_INTERVAL ||
        settings->use_fixed_fallback > 1 || settings->birth_defaults_set > 1 ||
        settings->default_ml != 0 ||
        data->preparation_configured > 1 ||
        (data->preparation_configured && data->plans[FEEDING_PREPARATION_SLOT].type != FEED_TYPE_POWDER) ||
        settings->pattern >= FEED_PATTERN_COUNT ||
        (settings->formula_type != FEED_TYPE_UNKNOWN && settings->formula_type != FEED_TYPE_POWDER &&
         settings->formula_type != FEED_TYPE_LIQUID)) {
        return false;
    }
    if ((data->prefs.milk_type != FEED_TYPE_NURSING && data->prefs.milk_type != FEED_TYPE_EXPRESSED) ||
        !data->prefs.mixed_type || data->prefs.mixed_type >= FEED_TYPE_COUNT) {
        return false;
    }
    for (unsigned i = 0; i < FEED_PREFILL_COUNT; ++i) {
        unsigned ml = data->prefs.ml[i];
        if (ml > FEEDING_MAX_ML && ml != FEED_PREFILL_RECENT && !(i && ml == FEED_PREFILL_AGE)) {
            return false;
        }
    }
    if (data->birth.interval_mode == FEED_INTERVAL_RECENT || data->prefs.recent_min) {
        if (data->prefs.recent_min < FEEDING_MIN_INTERVAL || data->prefs.recent_min > FEEDING_MAX_INTERVAL) {
            return false;
        }
    }
    for (unsigned i = 0; i < 2; ++i) {
        feeding_amount_range_t range = feeding_general_amount_per_feed(data->prefs.stage[i]);
        unsigned ml = data->prefs.stage_ml[i];
        if ((!ml && data->prefs.stage[i]) || ml < range.min_ml || ml > range.max_ml) {
            return false;
        }
    }
    const feeding_schedule_t *held = &data->retained;
    if (held->record_id || held->stamp || held->due) {
        const feeding_record_t *record = feeding_find_record(data, held->record_id, NULL);
        if (!record || !held->record_id || record->stamp != held->stamp || !movement_stamp_valid(held->due) ||
            (held->due && (held->due <= held->stamp || held->due - held->stamp > FEEDING_MAX_INTERVAL * 60u))) {
            return false;
        }
    }
    for (unsigned i = 0; i < data->count; ++i) {
        const feeding_record_t *record = feeding_record_at(data, i);
        if (!record->id || !feeding_record_valid(*record)) {
            return false;
        }
    }
    for (unsigned i = 0; i < FEEDING_PLAN_SLOTS; ++i) {
        if (!feeding_plan_valid(&data->plans[i])) {
            return false;
        }
    }
    for (unsigned i = 0; i < FEEDING_SETTLED_SLOTS; ++i) {
        if (!movement_stamp_valid(data->settled[i])) {
            return false;
        }
    }
    return true;
}

uint32_t feeding_birth_stamp(feeding_birth_settings_t birth)
{
    if (!birth.birth_day) {
        return 0;
    }
    unsigned minute = birth.birth_minute ? birth.birth_minute - 1u : 0;
    uint64_t stamp = (uint64_t)(birth.birth_day - 1u) * MOVEMENT_DAY + minute * 60u;
    return stamp > UINT32_MAX ? UINT32_MAX : (uint32_t)stamp;
}

feeding_age_t feeding_birth_age(feeding_birth_settings_t birth, bool clock_valid, uint32_t now)
{
    feeding_age_t age = {0};
    uint32_t born_at = feeding_birth_stamp(birth);
    if (!birth.birth_day || !clock_valid || !movement_stamp_valid(now) || now < born_at) {
        return age;
    }
    movement_date_t born = movement_date_decode(born_at);
    movement_date_t current = movement_date_decode(now);
    int months = (current.year - born.year) * 12 + current.month - born.month;
    // A shorter month uses its last day and the same birth time.
    movement_date_t month_end = {current.year, current.month, 1, 0, 0, 0};
    movement_date_adjust(&month_end, MOVEMENT_DATE, -1);
    int anniversary = born.day < month_end.day ? born.day : month_end.day;
    if (current.day < anniversary ||
        (current.day == anniversary && now % MOVEMENT_DAY < born_at % MOVEMENT_DAY)) {
        --months;
    }
    // Anchor each monthly anniversary to the original birthday, including short months.
    movement_date_t anchor = born;
    anchor.year += (born.month - 1 + months) / 12;
    anchor.month = (born.month - 1 + months) % 12 + 1;
    movement_date_adjust(&anchor, MOVEMENT_MONTH, 0);
    uint32_t month_start;
    if (!movement_date_encode(anchor, &month_start) || month_start > now) {
        return age;
    }
    age.days_in_current_month = (now - month_start) / MOVEMENT_DAY;
    age.months = months;
    age.days = (now - born_at) / MOVEMENT_DAY;
    age.minutes = (now - born_at) / 60;
    age.known = true;
    age.time_known = birth.birth_minute != 0;
    return age;
}

feeding_type_t feeding_record_type(const feeding_settings_t *settings)
{
    switch (settings->pattern) {
    case FEED_PATTERN_NURSING: return FEED_TYPE_NURSING;
    case FEED_PATTERN_EXPRESSED: return FEED_TYPE_EXPRESSED;
    case FEED_PATTERN_MIXED: return FEED_TYPE_MIXED;
    case FEED_PATTERN_FORMULA: return settings->formula_type;
    default: return FEED_TYPE_UNKNOWN;
    }
}

bool feeding_uses_powder(const feeding_settings_t *settings)
{
    return settings->formula_type == FEED_TYPE_POWDER &&
           (settings->pattern == FEED_PATTERN_FORMULA || settings->pattern == FEED_PATTERN_MIXED);
}

feeding_plan_t feeding_preparation_for_save(uint8_t water_c, uint8_t basis)
{
    // Presets cover powdered infant formula. The saved birth time determines current applicability.
    feeding_plan_t preparation = {
        .type = FEED_TYPE_POWDER, .status = FEED_PLAN_PENDING, .water_c = water_c, .basis = basis,
        .from_month = basis == FEED_BASIS_CDC ? CDC_ROUTINE_MIN_MONTH : 0,
        .through_month = INFANT_FORMULA_END_MONTH - 1,
    };
    if (water_c && water_compatible(&preparation)) {
        preparation.status = FEED_PLAN_VERIFIED;
    }
    return preparation;
}

bool feeding_preparation_applies(const feeding_plan_t *preparation,
                                 const feeding_settings_t *settings, feeding_age_t age)
{
    return !settings->special && feeding_uses_powder(settings) && age.known &&
           preparation->type == FEED_TYPE_POWDER && preparation->status == FEED_PLAN_VERIFIED &&
           preparation->water_c && age.months >= preparation->from_month &&
           age.months <= preparation->through_month && feeding_plan_valid(preparation);
}

feeding_guide_t feeding_guide(const feeding_settings_t *settings, feeding_age_t age)
{
    if (settings->special) {
        return FEED_GUIDE_SPECIAL;
    }
    unsigned month = age.months;
    if (!age.known || settings->pattern == FEED_PATTERN_UNKNOWN ||
        (settings->pattern == FEED_PATTERN_FORMULA && !settings->formula_type)) {
        return FEED_GUIDE_UNSET;
    }
    if (month > FEEDING_MAX_AGE) {
        return FEED_GUIDE_OUT_OF_RANGE;
    }
    if (settings->pattern == FEED_PATTERN_MIXED) {
        return FEED_GUIDE_MIXED;
    }
    if (settings->pattern == FEED_PATTERN_NURSING) {
        if (month == 0 && age.days < 21) {
            return FEED_GUIDE_NURSING_NEWBORN;
        }
        return month < 6 ? FEED_GUIDE_NURSING_EARLY : FEED_GUIDE_NURSING_LATER;
    }
    if (month < 6) {
        if (settings->pattern == FEED_PATTERN_EXPRESSED) {
            return FEED_GUIDE_BOTTLED;
        }
        if (month == 0) {
            static const feeding_guide_t first_days[] = {
                FEED_GUIDE_FORMULA_FIRST_DAY, FEED_GUIDE_FORMULA_SECOND_DAY, FEED_GUIDE_FORMULA_THIRD_DAY,
            };
            if (age.time_known && age.days < FORMULA_FIRST_WEEK) {
                return age.days < FORMULA_FIRST_DAYS ? first_days[age.days] : FEED_GUIDE_FORMULA_FIRST_WEEK;
            }
            return FEED_GUIDE_FORMULA_FIRST_MONTH;
        }
        if (month == 1) {
            return FEED_GUIDE_FORMULA_MONTH_ONE;
        }
        return month == 3 ? FEED_GUIDE_MILK_THREE : FEED_GUIDE_FORMULA_EARLY;
    }

    // The national assessment guide specifies checkpoints. Keep neighbouring months independent.
    switch (month) {
    case 6: return FEED_GUIDE_MILK_SIX;
    case 8: return FEED_GUIDE_MILK_EIGHT;
    case 12: return FEED_GUIDE_MILK_TWELVE;
    case 18:
    case 24: return FEED_GUIDE_MILK_EIGHTEEN_OR_TWENTY_FOUR;
    default: return month < 12 ? FEED_GUIDE_COMPLEMENTARY : FEED_GUIDE_TODDLER;
    }
}

feeding_daily_t feeding_daily_reference(const feeding_settings_t *settings, feeding_age_t age)
{
    if (!age.known || settings->special || !settings->pattern ||
        (settings->pattern == FEED_PATTERN_FORMULA && !settings->formula_type)) {
        return (feeding_daily_t){0};
    }
    // CDC newborn frequency and the discrete national assessment checkpoints.
    bool formula = settings->pattern == FEED_PATTERN_FORMULA;
    if (!age.months && ((formula && age.time_known && age.days < 3) ||
        (settings->pattern == FEED_PATTERN_NURSING && age.days < 21))) {
        return (feeding_daily_t){8, 12, 0, 0};
    }
    if (formula || settings->pattern == FEED_PATTERN_MIXED) {
        if (age.months == 1) return (feeding_daily_t){0, 0, 600, 700};
        if (age.months == 3) return (feeding_daily_t){0, 0, 800, 900};
    }
    switch (age.months) {
    case 6: return (feeding_daily_t){5, 6, 800, 1000};
    case 8: return (feeding_daily_t){4, 5, 700, 800};
    case 12: return (feeding_daily_t){2, 3, 600, 700};
    case 18:
    case 24: return (feeding_daily_t){2, 3, 400, 600};
    default: return (feeding_daily_t){0};
    }
}

feeding_amount_range_t feeding_general_amount_per_feed(feeding_guide_t guide)
{
    switch (guide) {
    // Westmead Hospital's infant formula and bottle feeding fact sheet, page 2.
    case FEED_GUIDE_FORMULA_FIRST_DAY: return (feeding_amount_range_t){5, 10};
    case FEED_GUIDE_FORMULA_SECOND_DAY: return (feeding_amount_range_t){10, 20};
    case FEED_GUIDE_FORMULA_THIRD_DAY: return (feeding_amount_range_t){20, 30};
    case FEED_GUIDE_FORMULA_FIRST_WEEK: return (feeding_amount_range_t){40, 70};
    case FEED_GUIDE_FORMULA_MONTH_ONE: return (feeding_amount_range_t){90, 120}; // AAP around one month.
    default: return (feeding_amount_range_t){0};
    }
}

feeding_type_t feeding_resolve_type(const feeding_settings_t *settings, const feeding_preferences_t *prefs,
                                    feeding_type_t selected)
{
    if (selected != FEED_TYPE_UNKNOWN) {
        return selected;
    }
    return settings->pattern == FEED_PATTERN_MIXED ? prefs->mixed_type : feeding_record_type(settings);
}

uint8_t feeding_recommended_keys(const feeding_settings_t *settings)
{
    feeding_type_t down = settings->pattern == FEED_PATTERN_FORMULA ? FEED_TYPE_LIQUID
                        : settings->pattern == FEED_PATTERN_MIXED ? FEED_TYPE_POWDER : FEED_TYPE_EXPRESSED;
    return feeding_key_set(FEED_KEY_DEFAULTS, FEED_DOWN, down);
}

unsigned feeding_prefill_ml(const feeding_settings_t *settings, const feeding_preferences_t *prefs,
                            feeding_type_t type, feeding_age_t age, const feeding_recent_t *recent)
{
    if (type < FEED_TYPE_EXPRESSED || type > FEED_TYPE_LIQUID) {
        return 0;
    }
    unsigned ml = prefs->ml[type - FEED_TYPE_EXPRESSED];
    if (ml == FEED_PREFILL_RECENT) {
        return recent ? recent->ml[type - FEED_TYPE_EXPRESSED] : 0;
    }
    if (ml != FEED_PREFILL_AGE) {
        return ml;
    }
    if (type == FEED_TYPE_EXPRESSED || settings->pattern != FEED_PATTERN_FORMULA ||
        settings->formula_type == FEED_TYPE_UNKNOWN) {
        return 0;
    }
    feeding_guide_t stage = feeding_guide(settings, age);
    unsigned i = type - FEED_TYPE_POWDER;
    if (prefs->stage_ml[i] && prefs->stage[i] == stage) {
        return prefs->stage_ml[i];
    }
    return feeding_general_amount_per_feed(stage).min_ml;
}

unsigned feeding_interval_minutes(const feeding_settings_t *settings, feeding_birth_settings_t birth,
                                  bool clock_valid, uint32_t now)
{
    if (birth.interval_mode == FEED_INTERVAL_MANUAL) {
        return settings->interval_min;
    }
    if (birth.interval_mode != FEED_INTERVAL_AUTO_FORMULA || settings->special ||
        settings->pattern != FEED_PATTERN_FORMULA || settings->formula_type == FEED_TYPE_UNKNOWN) {
        return 0;
    }
    feeding_age_t age = feeding_birth_age(birth, clock_valid, now);
    if (!age.known) {
        return 0;
    }
    if (age.time_known && age.days < FORMULA_FIRST_DAYS) {
        return 120;
    }
    return age.months >= 1 && age.months < 6 ? 180 : 0;
}

unsigned feeding_reminder_minutes(const feeding_settings_t *settings, const feeding_preferences_t *prefs,
                                  feeding_birth_settings_t birth, feeding_type_t type, bool clock_valid, uint32_t now)
{
    if (birth.interval_mode == FEED_INTERVAL_RECENT) {
        return prefs->recent_min;
    }
    if (birth.interval_mode == FEED_INTERVAL_AUTO_FORMULA && type != FEED_TYPE_POWDER && type != FEED_TYPE_LIQUID) {
        return settings->use_fixed_fallback ? settings->interval_min : 0;
    }
    unsigned minutes = feeding_interval_minutes(settings, birth, clock_valid, now);
    if (!minutes && birth.interval_mode == FEED_INTERVAL_AUTO_FORMULA && settings->use_fixed_fallback) {
        return settings->interval_min;
    }
    return minutes;
}

static unsigned record_slot(const feeding_data_t *data, unsigned index)
{
    return (data->head + FEEDING_CAPACITY - 1 - index) % FEEDING_CAPACITY;
}

const feeding_record_t *feeding_record_at(const feeding_data_t *data, unsigned index)
{
    return index < data->count ? &data->records[record_slot(data, index)] : NULL;
}

const feeding_record_t *feeding_find_record(const feeding_data_t *data, uint64_t id, unsigned *index)
{
    for (unsigned i = 0; id && i < data->count; ++i) {
        const feeding_record_t *record = feeding_record_at(data, i);
        if (record->id == id) {
            if (index) {
                *index = i;
            }
            return record;
        }
    }
    return NULL;
}

static const feeding_record_t *latest_through(const feeding_data_t *data, uint32_t now, uint32_t *next_record)
{
    const feeding_record_t *latest = NULL;
    for (unsigned i = 0; i < data->count; ++i) {
        const feeding_record_t *record = feeding_record_at(data, i);
        if (record->stamp <= now && (!latest || record->stamp > latest->stamp)) {
            latest = record;
        } else if (next_record && record->stamp > now && (!*next_record || record->stamp < *next_record)) {
            *next_record = record->stamp;
        }
    }
    return latest;
}

const feeding_record_t *feeding_latest_through(const feeding_data_t *data, uint32_t now)
{
    return latest_through(data, now, NULL);
}

const feeding_record_t *feeding_latest(const feeding_data_t *data)
{
    return feeding_latest_through(data, UINT32_MAX);
}

unsigned feeding_record_wait(const feeding_data_t *data, uint32_t stamp)
{
    if (data->record_guard_disabled) {
        return 0;
    }
    const feeding_record_t *last = feeding_latest_through(data, stamp);
    if (!last || stamp - last->stamp >= FEEDING_RECORD_COOLDOWN) {
        return 0;
    }
    return FEEDING_RECORD_COOLDOWN - (stamp - last->stamp);
}

bool feeding_append(feeding_data_t *data, feeding_record_t record)
{
    if (data->count >= FEEDING_CAPACITY || !feeding_record_valid(record)) {
        return false;
    }
    if (record.id) {
        if (feeding_find_record(data, record.id, NULL)) {
            return false;
        }
    } else {
        do {
            record.id = data->next_id++;
            if (!data->next_id) {
                data->next_id = 1;
            }
        } while (feeding_find_record(data, record.id, NULL));
    }
    if (data->retained.record_id && record.stamp >= data->retained.stamp) {
        data->retained = (feeding_schedule_t){0};
    }
    data->records[data->head] = record;
    data->head = (data->head + 1) % FEEDING_CAPACITY;
    ++data->count;
    return true;
}

bool feeding_update(feeding_data_t *data, unsigned index, feeding_record_t record, uint32_t now)
{
    if (index >= data->count || !movement_stamp_valid(now) || !feeding_record_valid(record)) {
        return false;
    }
    feeding_record_t *existing = &data->records[record_slot(data, index)];
    bool changed = !feeding_record_same_values(existing, &record);
    if (changed || record.flags != existing->flags) {
        if (record.type != existing->type && data->retained.record_id == existing->id &&
            data->birth.interval_mode == FEED_INTERVAL_AUTO_FORMULA) {
            data->retained = (feeding_schedule_t){0};
        }
        if (record.stamp != existing->stamp && data->retained.record_id &&
            (existing->id == data->retained.record_id || record.stamp > data->retained.stamp)) {
            data->retained = (feeding_schedule_t){0};
        }
        record.id = existing->id;
        record.edited_at = changed ? now + 1 : existing->edited_at;
        *existing = record;
    }
    return true;
}

bool feeding_undo(feeding_data_t *data)
{
    if (!data->count) {
        return false;
    }
    return feeding_delete(data, 0);
}

bool feeding_delete(feeding_data_t *data, unsigned index)
{
    if (index >= data->count) {
        return false;
    }
    if (feeding_record_at(data, index)->id == data->retained.record_id) {
        data->retained = (feeding_schedule_t){0};
    }
    // Shift only the newer records toward the gap, then retire the old head.
    for (unsigned i = index; i > 0; --i) {
        data->records[record_slot(data, i)] = data->records[record_slot(data, i - 1)];
    }
    data->head = record_slot(data, 0);
    data->records[data->head] = (feeding_record_t){0};
    --data->count;
    return true;
}

void feeding_clear_records(feeding_data_t *data)
{
    data->retained = (feeding_schedule_t){0};
    memset(data->records, 0, sizeof(data->records));
    data->head = 0;
    data->count = 0;
    memset(data->settled, 0, sizeof(data->settled));
    data->next_settled = 0;
    data->settings.first_at = 0;
}

void feeding_week(const feeding_data_t *data, int end_day, feeding_day_t days[7])
{
    feeding_week_filtered(data, end_day, FEED_TYPE_COUNT, days);
}

void feeding_week_filtered(const feeding_data_t *data, int end_day, unsigned type, feeding_day_t days[7])
{
    memset(days, 0, 7 * sizeof(*days));
    for (unsigned i = 0; i < data->count; ++i) {
        const feeding_record_t *record = feeding_record_at(data, i);
        int age = end_day - (int)(record->stamp / MOVEMENT_DAY);
        if (age >= 0 && age < 7 && (type == FEED_TYPE_COUNT || type == record->type)) {
            feeding_day_t *day = &days[6 - age];
            ++day->count;
            if (record->flags & FEED_RECORD_AMOUNT_CONFIRMED) {
                day->confirmed_ml += record->ml;
            } else {
                day->pending_ml += record->ml;
            }
        }
    }
}

feeding_hours_t feeding_hours(const feeding_data_t *data, int day)
{
    return feeding_hours_filtered(data, day, FEED_TYPE_COUNT);
}

feeding_hours_t feeding_hours_filtered(const feeding_data_t *data, int day, unsigned type)
{
    feeding_hours_t stats = {0};
    for (unsigned i = 0; i < data->count; ++i) {
        const feeding_record_t *record = feeding_record_at(data, i);
        uint32_t stamp = record->stamp;
        if ((type != FEED_TYPE_COUNT && type != record->type) || (int)(stamp / MOVEMENT_DAY) != day) {
            continue;
        }
        if (!stats.total || stamp < stats.first) {
            stats.first = stamp;
        }
        if (!stats.total || stamp > stats.last) {
            stats.last = stamp;
        }
        ++stats.total;
        ++stats.counts[stamp % MOVEMENT_DAY / MOVEMENT_HOUR];
    }
    for (unsigned hour = 0; hour < MOVEMENT_HOURS_PER_DAY; ++hour) {
        if (stats.counts[hour] > stats.peak) {
            stats.peak = stats.counts[hour];
            stats.peak_hour = hour;
            stats.peak_slots = 1;
        } else if (stats.counts[hour] && stats.counts[hour] == stats.peak) {
            ++stats.peak_slots;
        }
    }
    return stats;
}

bool feeding_adjacent_day(const feeding_data_t *data, int day, int direction, int *result)
{
    return feeding_adjacent_filtered(data, day, direction, FEED_TYPE_COUNT, result);
}

bool feeding_adjacent_filtered(const feeding_data_t *data, int day, int direction, unsigned type, int *result)
{
    int nearest = direction < 0 ? -1 : INT32_MAX;
    for (unsigned i = 0; i < data->count; ++i) {
        const feeding_record_t *record = feeding_record_at(data, i);
        if (type != FEED_TYPE_COUNT && type != record->type) {
            continue;
        }
        int candidate = (int)(record->stamp / MOVEMENT_DAY);
        if (direction < 0 ? candidate < day && candidate > nearest
                          : candidate > day && candidate < nearest) {
            nearest = candidate;
        }
    }
    if (nearest < 0 || nearest == INT32_MAX) {
        return false;
    }
    *result = nearest;
    return true;
}

static bool bottle_type(unsigned type)
{
    return type >= FEED_TYPE_EXPRESSED && type <= FEED_TYPE_LIQUID;
}

static void add_observation(feeding_series_t *series, const feeding_record_t *r,
                            unsigned sample, bool volume)
{
    bool confirmed = r->flags & FEED_RECORD_AMOUNT_CONFIRMED;
    ++series->count;
    if (confirmed) {
        ++series->measured;
        series->ml += r->ml;
    } else if (r->ml) {
        series->pending_ml += r->ml;
    } else {
        ++series->missing;
    }
    unsigned value = volume ? (confirmed ? r->ml : 0) : 1;
    series->increments[sample] += value;
    series->total += value;
}

// Interpolate at the quartiles of the observed remainders. Round the
// lower endpoint down and the upper one up, including for whole feeds.
static unsigned quartile(const unsigned *sorted, unsigned count, unsigned q)
{
    unsigned pos = (count - 1) * q;
    unsigned i = pos / 4, part = pos % 4;
    return part ? sorted[i] + ((sorted[i + 1] - sorted[i]) * part + (q == 3 ? 3 : 0)) / 4 : sorted[i];
}

void feeding_trend(const feeding_data_t *data, int end_day, bool week, unsigned type, bool volume,
                   bool clock_ready, uint32_t now, feeding_trend_t *out)
{
    memset(out, 0, sizeof(*out));
    int span = week ? 7 : 1;
    int first = end_day - span + 1;
    int today = now / MOVEMENT_DAY;
    unsigned cutoff = now % MOVEMENT_DAY;
    out->bins = week ? 7 : 24;
    out->samples = week ? 7 : FEED_TREND_SAMPLES;
    out->duration = span * MOVEMENT_DAY;
    out->current = clock_ready && end_day == today;
    out->elapsed = out->current ? out->duration - MOVEMENT_DAY + cutoff : out->duration;
    out->volume = volume;
    struct { bool seen, invalid; unsigned remaining; } history[7] = {0};
    bool logged[14] = {0}, measured[7] = {0}, pending = false;
    bool unsupported = volume && type != FEED_TYPE_COUNT && !bottle_type(type);
    for (unsigned i = 0; i < data->count; ++i) {
        const feeding_record_t *r = feeding_record_at(data, i);
        int day = r->stamp / MOVEMENT_DAY;
        unsigned time = r->stamp % MOVEMENT_DAY;
        int offset = day - first;
        bool current = offset >= 0;
        if (offset >= -span && offset < span && (!clock_ready || r->stamp <= now)) {
            logged[offset + span] = true;
        }
        if ((type != FEED_TYPE_COUNT && type != r->type) || (clock_ready && r->stamp > now)) {
            continue;
        }
        bool unverified = type != FEED_TYPE_COUNT && !(r->flags & FEED_RECORD_TYPE_CONFIRMED);
        bool unmeasured = volume && (!(r->flags & FEED_RECORD_AMOUNT_CONFIRMED) || !bottle_type(r->type));
        int age = today - day;
        if (out->current && age >= 1 && age <= 7) {
            history[age - 1].seen = true;
            history[age - 1].invalid |= unverified || unmeasured;
            if (time > cutoff) {
                history[age - 1].remaining += volume ? r->ml : 1;
            }
        }
        if (offset < -span || offset >= span) {
            continue;
        }
        unsigned elapsed = (current ? offset : offset + span) * MOVEMENT_DAY + time;
        if (elapsed > out->elapsed) {
            continue;
        }
        unsigned sample = elapsed / (out->duration / out->samples);
        add_observation(current ? &out->actual : &out->previous, r, sample, volume);
        unsigned bin = elapsed / (out->duration / out->bins);
        if (current) {
            ++out->bars[bin];
            if (week && (!out->current || day < today) && (r->flags & FEED_RECORD_AMOUNT_CONFIRMED)) {
                out->daily_ml += r->ml;
                if (!measured[offset]) {
                    ++out->volume_days;
                    measured[offset] = true;
                }
            }
            pending |= unverified || unmeasured;
            unsupported |= volume && !bottle_type(r->type);
        } else {
            ++out->previous_bars[bin];
        }
    }
    for (int i = 0; i < span; ++i) {
        out->actual.days += logged[i + span];
        out->previous.days += logged[i];
    }
    if (out->volume_days) {
        out->daily_ml = (out->daily_ml + out->volume_days / 2) / out->volume_days;
    }
    // The open date need not have a feed yet. Require logs for each
    // completed date before comparing or projecting an entire week.
    unsigned complete = out->actual.days - (out->current && logged[2 * span - 1]);
    bool gaps = week && complete < (unsigned)span - out->current;
    // Feed counts remain comparable even without confirmed amounts.
    out->counts_comparable = clock_ready && end_day <= today && out->previous.count &&
                             !gaps && (!week || out->previous.days == 7);
    out->comparable = out->counts_comparable && out->previous.total;
    if (!out->current) {
        return;
    }
    unsigned remaining[7];
    for (unsigned i = 0; i < 7; ++i) {
        if (!history[i].seen || history[i].invalid) {
            continue;
        }
        unsigned j = out->usable_days++;
        while (j && remaining[j - 1] > history[i].remaining) {
            remaining[j] = remaining[j - 1];
            --j;
        }
        remaining[j] = history[i].remaining;
    }
    if (gaps) {
        out->estimate = FEED_EST_GAPS;
    } else if (unsupported) {
        out->estimate = FEED_EST_COUNTS_ONLY;
    } else if (pending) {
        out->estimate = FEED_EST_CHECK;
    } else if (out->usable_days < FEED_TREND_MIN_DAYS) {
        out->estimate = FEED_EST_SPARSE;
    } else {
        out->estimate = FEED_EST_READY;
        out->lower = out->actual.total + quartile(remaining, out->usable_days, 1);
        out->upper = out->actual.total + quartile(remaining, out->usable_days, 3);
    }
}

static int compare_record_order(const void *a, const void *b)
{
    const feeding_record_order_t *left = a, *right = b;
    if (left->stamp != right->stamp) {
        return left->stamp > right->stamp ? -1 : 1;
    }
    // Logical indices are newest-first even after ring wrap or import.
    return (left->index > right->index) - (left->index < right->index);
}

unsigned feeding_filtered_records(const feeding_data_t *data, uint32_t day, unsigned type,
                                  feeding_record_order_t order[FEEDING_CAPACITY])
{
    unsigned count = 0;
    for (unsigned i = 0; i < data->count; ++i) {
        const feeding_record_t *record = feeding_record_at(data, i);
        if ((day == UINT32_MAX || record->stamp / MOVEMENT_DAY == day) &&
            (type == FEED_TYPE_COUNT || record->type == type)) {
            order[count++] = (feeding_record_order_t){.stamp = record->stamp, .index = i};
        }
    }
    qsort(order, count, sizeof(*order), compare_record_order);
    return count;
}

// Reuse the caller's ordering buffer. A full log does not fit on the device task stack.
feeding_recent_t feeding_recent(const feeding_data_t *data, uint32_t now,
                                feeding_record_order_t scratch[FEEDING_CAPACITY])
{
    feeding_recent_t result = {0};
    uint16_t values[FEED_PREFILL_COUNT][FEED_RECENT_MAX];
    unsigned count = feeding_filtered_records(data, UINT32_MAX, FEED_TYPE_COUNT, scratch);
    uint32_t newer = 0;
    for (unsigned i = 0; i < count; ++i) {
        const feeding_record_t *r = feeding_record_at(data, scratch[i].index);
        if (r->stamp > now) {
            continue;
        }
        if (now - r->stamp >= 7u * MOVEMENT_DAY) {
            break;
        }
        // Timestamps are observations even when the volume is still pending.
        // Coalesce simultaneous saves for timing only. Write behind the read cursor.
        if (newer > r->stamp) {
            scratch[result.gaps++] = (feeding_record_order_t){.stamp = newer - r->stamp};
        }
        newer = r->stamp;
        unsigned both = FEED_RECORD_TYPE_CONFIRMED | FEED_RECORD_AMOUNT_CONFIRMED;
        if (r->type < FEED_TYPE_EXPRESSED || r->type > FEED_TYPE_LIQUID || !r->ml || (r->flags & both) != both) {
            continue;
        }
        unsigned k = r->type - FEED_TYPE_EXPRESSED;
        if (result.count[k] < FEED_RECENT_MAX) {
            unsigned pos = result.count[k]++;
            while (pos && values[k][pos - 1] > r->ml) {
                values[k][pos] = values[k][pos - 1];
                --pos;
            }
            values[k][pos] = r->ml;
        }
    }
    for (unsigned k = 0; k < FEED_PREFILL_COUNT; ++k) {
        unsigned n = result.count[k];
        if (n >= FEED_RECENT_MIN) {
            result.lower[k] = values[k][(n - 1) / 4];
            result.upper[k] = values[k][(3 * (n - 1) + 3) / 4];
            result.ml[k] = (values[k][(n - 1) / 2] + values[k][n / 2] + 1u) / 2;
        }
    }
    if (result.gaps >= FEED_RECENT_MIN - 1) {
        qsort(scratch, result.gaps, sizeof(*scratch), compare_record_order);
        unsigned seconds = scratch[(result.gaps - 1) / 2].stamp + scratch[result.gaps / 2].stamp;
        unsigned minutes = (seconds + 60) / 120;
        if (minutes >= FEEDING_MIN_INTERVAL && minutes <= FEEDING_MAX_INTERVAL) {
            result.minutes = minutes;
        }
    }
    // Exclude today and missing days. Never treat an unknown amount as a measured zero.
    feeding_day_t days[7];
    feeding_week(data, (int)(now / MOVEMENT_DAY) - 1, days);
    unsigned entries = 0, volume = 0;
    for (unsigned i = 0; i < 7; ++i) {
        if (days[i].count) {
            ++result.days;
            entries += days[i].count;
        }
        if (days[i].confirmed_ml) {
            ++result.volume_days;
            volume += days[i].confirmed_ml;
        }
    }
    if (result.days) {
        result.average_count = (entries + result.days / 2) / result.days;
    }
    if (result.volume_days) {
        result.average_ml = (volume + result.volume_days / 2) / result.volume_days;
    }
    return result;
}

unsigned feeding_day_records(const feeding_data_t *data, int day, feeding_record_order_t order[FEEDING_CAPACITY])
{
    return day < 0 ? 0 : feeding_filtered_records(data, (uint32_t)day, FEED_TYPE_COUNT, order);
}

static unsigned same_type_ordinal(const feeding_data_t *data, const feeding_record_t *record,
                                  unsigned index)
{
    uint32_t day = record->stamp / MOVEMENT_DAY;
    unsigned ordinal = 1;
    for (unsigned i = 0; i < data->count; ++i) {
        const feeding_record_t *other = feeding_record_at(data, i);
        if (other->type == record->type && other->stamp / MOVEMENT_DAY == day &&
            (other->stamp < record->stamp || (other->stamp == record->stamp && i > index))) {
            ++ordinal;
        }
    }
    return ordinal;
}

feeding_record_page_t feeding_record_page(const feeding_data_t *data, uint32_t day,
                                         unsigned type, unsigned page,
                                         feeding_record_order_t order[FEEDING_CAPACITY])
{
    feeding_record_page_t result = {.total = feeding_filtered_records(data, day, type, order)};
    if (!result.total) {
        return result;
    }
    unsigned last_page = (result.total - 1) / FEEDING_WEB_PAGE_SIZE;
    result.page = page > last_page ? last_page : page;
    for (unsigned i = result.page * FEEDING_WEB_PAGE_SIZE;
         i < result.total && result.count < FEEDING_WEB_PAGE_SIZE; ++i) {
        unsigned index = order[i].index;
        const feeding_record_t *record = feeding_record_at(data, index);
        result.rows[result.count++] = (feeding_record_row_t){
            .record = *record, .ordinal = same_type_ordinal(data, record, index),
        };
    }
    return result;
}

static uint32_t due_at(const feeding_data_t *data, uint32_t now, uint32_t *next_record)
{
    if (!data->settings.enabled) {
        return 0;
    }
    // Ignore entries shifted into the future by a backward clock correction.
    const feeding_record_t *latest = latest_through(data, now, next_record);
    if (latest && latest->id == data->retained.record_id && latest->stamp == data->retained.stamp) {
        return data->retained.due;
    }
    // The interval belongs to this feeding. An age transition affects the next entry.
    unsigned minutes = latest ? feeding_reminder_minutes(&data->settings, &data->prefs, data->birth,
                                                         latest->type, true, latest->stamp) : 0;
    uint32_t due = latest ? (minutes ? latest->stamp + minutes * 60u : 0) : data->settings.first_at;
    return movement_stamp_valid(due) ? due : 0;
}

// A profile edit affects future feeds only. Bind the existing deadline (including a
// pause) to its feed, so a restart never retroactively schedules an older record.
void feeding_retain_schedule(feeding_data_t *draft, const feeding_data_t *saved, uint32_t now)
{
    if (!saved->settings.enabled || !draft->settings.enabled) {
        return;
    }
    const feeding_record_t *latest = feeding_latest_through(saved, now);
    if (latest) {
        uint32_t due = due_at(saved, now, NULL);
        if (due != due_at(draft, now, NULL)) {
            draft->retained = (feeding_schedule_t){latest->id, latest->stamp, due};
        }
    }
}

static bool already_settled(const feeding_data_t *data, uint32_t due)
{
    for (unsigned i = 0; i < FEEDING_SETTLED_SLOTS; ++i) {
        if (data->settled[i] == due) {
            return true;
        }
    }
    return false;
}

void feeding_alarm_rebase(feeding_alarm_t *alarm, const feeding_data_t *data,
                          bool clock_valid, uint32_t now)
{
    alarm->next_record = 0;
    alarm->due = clock_valid ? due_at(data, now, &alarm->next_record) : 0;
    alarm->armed = alarm->due > now && !already_settled(data, alarm->due);
}

feeding_alarm_state_t feeding_alarm_check(const feeding_alarm_t *alarm, uint32_t now)
{
    if (!alarm->due) {
        return FEED_ALARM_NONE;
    }
    if (now < alarm->due) {
        return alarm->armed ? FEED_ALARM_WAITING : FEED_ALARM_SETTLED;
    }
    return alarm->armed ? FEED_ALARM_FIRE : FEED_ALARM_DUE;
}

bool feeding_settle(feeding_data_t *data, uint32_t due)
{
    if (!due || !movement_stamp_valid(due) || already_settled(data, due)) {
        return false;
    }
    data->settled[data->next_settled] = due;
    data->next_settled = (data->next_settled + 1) % FEEDING_SETTLED_SLOTS;
    return true;
}
