#include "feeding_model.h"
#include "feeding_trend_layout.h"
#include "movement_clock.h"
#include "movement_idle.h"

#include <assert.h>
#include <stdio.h>

static uint32_t stamp(int day, int hour, int minute)
{
    uint32_t t;
    assert(movement_date_encode((movement_date_t){2026, 12, day, hour, minute, 0}, &t));
    return t;
}

static void counts_and_details(void)
{
    feeding_data_t data;
    feeding_defaults(&data);
    assert(feeding_validate(&data));
    assert(feeding_append(&data, (feeding_record_t){.stamp = stamp(6, 23, 59)}));
    assert(feeding_append(&data, (feeding_record_t){.stamp = stamp(7, 0, 1)}));
    assert(feeding_append(&data, (feeding_record_t){.stamp = stamp(7, 1, 0)}));
    assert(!feeding_append(&data, (feeding_record_t){.stamp = stamp(7, 2, 0), .type = FEED_TYPE_COUNT}));
    feeding_day_t week[7];
    int day = stamp(7, 1, 0) / MOVEMENT_DAY;
    feeding_week(&data, day, week);
    assert(week[5].count == 1 && !week[5].confirmed_ml && !week[5].pending_ml);
    assert(week[6].count == 2 && !week[6].confirmed_ml && !week[6].pending_ml);
    feeding_record_order_t ordered[FEEDING_CAPACITY];
    assert(feeding_day_records(&data, day, ordered) == 2);
    assert(ordered[0].stamp == stamp(7, 1, 0) && ordered[1].stamp == stamp(7, 0, 1));
    feeding_record_t draft = *feeding_record_at(&data, 1);
    draft.ml = 120;
    draft.type = FEED_TYPE_EXPRESSED;
    uint32_t edited = stamp(7, 1, 30);
    assert(feeding_update(&data, 1, draft, edited));
    assert(feeding_record_at(&data, 1)->edited_at == edited + 1);
    assert(feeding_update(&data, 1, draft, edited + 60));
    assert(feeding_record_at(&data, 1)->edited_at == edited + 1);
    assert(feeding_latest(&data)->stamp == stamp(7, 1, 0));
    feeding_week(&data, day, week);
    assert(week[6].count == 2 && !week[6].confirmed_ml && week[6].pending_ml == 120);
    draft.flags = FEED_RECORD_AMOUNT_CONFIRMED;
    assert(feeding_update(&data, 1, draft, edited + 60));
    assert(feeding_record_at(&data, 1)->edited_at == edited + 1);
    feeding_week(&data, day, week);
    assert(week[6].count == 2 && week[6].confirmed_ml == 120 && !week[6].pending_ml);

    // A correction across midnight moves the count and the amount.
    draft.stamp = stamp(6, 23, 42);
    assert(feeding_update(&data, 1, draft, edited + 60));
    assert(feeding_record_at(&data, 1)->edited_at == edited + 61);
    feeding_week(&data, day, week);
    assert(week[5].count == 2 && week[5].confirmed_ml == 120 && week[6].count == 1);
    assert(feeding_undo(&data));
    assert(feeding_latest(&data)->stamp == stamp(6, 23, 59));
    assert(feeding_append(&data, (feeding_record_t){.stamp = stamp(6, 22, 0)}));
    assert(feeding_day_records(&data, day - 1, ordered) == 3);
    assert(ordered[0].stamp == stamp(6, 23, 59) && ordered[2].stamp == stamp(6, 22, 0));
    assert(feeding_validate(&data));

    feeding_clear_records(&data);
    for (unsigned i = 0; i < FEEDING_CAPACITY; ++i) {
        assert(feeding_append(&data, (feeding_record_t){.stamp = stamp(7, 4, 0) + i}));
    }
    assert(!feeding_append(&data, (feeding_record_t){.stamp = stamp(7, 5, 0)}));
    assert(data.count == FEEDING_CAPACITY);
    assert(feeding_record_at(&data, FEEDING_CAPACITY - 1)->stamp == stamp(7, 4, 0));
    assert(feeding_delete(&data, FEEDING_CAPACITY - 1));
    assert(feeding_append(&data, (feeding_record_t){.stamp = stamp(7, 5, 0)}));
    assert(data.count == FEEDING_CAPACITY);
    assert(feeding_record_at(&data, FEEDING_CAPACITY - 1)->stamp == stamp(7, 4, 0) + 1);
    assert(feeding_undo(&data) && data.count == FEEDING_CAPACITY - 1);
    assert(feeding_validate(&data));
}

static void duplicate_protection(void)
{
    feeding_data_t data;
    feeding_defaults(&data);
    uint32_t at = stamp(6, 23, 59) + 30;
    assert(!feeding_record_wait(&data, at));
    assert(feeding_append(&data, (feeding_record_t){.stamp = at}));
    assert(feeding_record_wait(&data, at) == 60);
    assert(feeding_record_wait(&data, at + 59) == 1);
    assert(!feeding_record_wait(&data, at + 60));
    assert(!feeding_record_wait(&data, at - 60)); // A future timestamp cannot block a corrected clock.

    feeding_data_t reloaded = data;
    assert(feeding_validate(&reloaded) && feeding_record_wait(&reloaded, at + 30) == 30);
    reloaded.record_guard_disabled = 1;
    assert(feeding_validate(&reloaded) && !feeding_record_wait(&reloaded, at + 30));
    reloaded.record_guard_disabled = 2;
    assert(!feeding_validate(&reloaded));
    assert(feeding_undo(&data) && !feeding_record_wait(&data, at + 30));
}

static void hourly_distribution(void)
{
    feeding_data_t data;
    feeding_defaults(&data);
    int day = stamp(7, 0, 0) / MOVEMENT_DAY;
    assert(!feeding_hours(&data, day).total);
    assert(feeding_append(&data, (feeding_record_t){.stamp = stamp(7, 18, 30)}));
    assert(feeding_append(&data, (feeding_record_t){.stamp = stamp(6, 23, 59)}));
    assert(feeding_append(&data, (feeding_record_t){.stamp = stamp(7, 0, 0)}));
    assert(feeding_append(&data, (feeding_record_t){.stamp = stamp(7, 18, 40), .ml = 120}));
    assert(feeding_append(&data, (feeding_record_t){.stamp = stamp(7, 0, 5)}));
    assert(feeding_append(&data, (feeding_record_t){.stamp = stamp(9, 8, 0)}));
    feeding_hours_t hours = feeding_hours(&data, day);
    assert(hours.total == 4 && hours.counts[0] == 2 && hours.counts[18] == 2);
    assert(hours.peak == 2 && hours.peak_slots == 2);
    assert(hours.first == stamp(7, 0, 0) && hours.last == stamp(7, 18, 40));
    assert(feeding_append(&data, (feeding_record_t){.stamp = stamp(7, 18, 45)}));
    hours = feeding_hours(&data, day);
    assert(hours.peak == 3 && hours.peak_slots == 1 && hours.peak_hour == 18);
    int adjacent;
    assert(feeding_adjacent_day(&data, day, -1, &adjacent) && adjacent == day - 1);
    assert(feeding_adjacent_day(&data, day, 1, &adjacent) && adjacent == day + 2);
    assert(!feeding_adjacent_day(&data, adjacent, 1, &adjacent));
}

static void reminders(void)
{
    feeding_data_t data;
    feeding_defaults(&data);
    feeding_alarm_t alarm = {0};
    uint32_t before = stamp(6, 23, 58);
    uint32_t due = stamp(7, 0, 3);
    feeding_alarm_rebase(&alarm, &data, true, before);
    assert(feeding_alarm_check(&alarm, before) == FEED_ALARM_NONE); // Waiting for the first feed.
    assert(feeding_append(&data, (feeding_record_t){.stamp = before}));
    data.settings.interval_min = 5;
    data.settings.enabled = 0;
    feeding_alarm_rebase(&alarm, &data, true, before);
    assert(feeding_alarm_check(&alarm, before) == FEED_ALARM_NONE);
    data.settings.enabled = 1;
    feeding_alarm_rebase(&alarm, &data, false, 0);
    assert(feeding_alarm_check(&alarm, due) == FEED_ALARM_NONE); // Time needs confirmation.
    feeding_alarm_rebase(&alarm, &data, true, before);
    assert(alarm.due == due);
    assert(feeding_alarm_check(&alarm, due - 1) == FEED_ALARM_WAITING);

    movement_idle_t idle = {0};
    movement_idle_update(&idle, MOVEMENT_SLEEP_AFTER_US);
    assert(idle.screen == MOVEMENT_SCREEN_OFF);
    movement_clock_sample_t clock = {.stamp = before, .started_at_us = 0};
    uint32_t simulated_now;
    assert(movement_clock_at(clock, 300000000, &simulated_now) && simulated_now == due);
    assert(feeding_alarm_check(&alarm, simulated_now) == FEED_ALARM_FIRE);
    assert(feeding_settle(&data, alarm.due));
    alarm.armed = false;
    assert(feeding_alarm_check(&alarm, due) == FEED_ALARM_DUE);
    assert(!feeding_settle(&data, due));

    // Restore the snapshot and confirm time on either side of the same deadline.
    feeding_data_t restored = data;
    assert(feeding_validate(&restored));
    feeding_alarm_rebase(&alarm, &restored, false, 0);
    assert(!alarm.due && !alarm.armed);
    feeding_alarm_rebase(&alarm, &restored, true, due + 1);
    assert(feeding_alarm_check(&alarm, due + 1) == FEED_ALARM_DUE);
    feeding_alarm_rebase(&alarm, &restored, true, due - 1);
    assert(feeding_alarm_check(&alarm, due - 1) == FEED_ALARM_SETTLED);
    assert(feeding_alarm_check(&alarm, due) == FEED_ALARM_DUE);

    assert(feeding_append(&restored, (feeding_record_t){.stamp = due + 60}));
    feeding_alarm_rebase(&alarm, &restored, true, due + 60);
    assert(feeding_alarm_check(&alarm, due + 360) == FEED_ALARM_FIRE);
    feeding_alarm_rebase(&alarm, &restored, true, before);
    assert(feeding_latest(&restored)->stamp == due + 60);
    assert(alarm.due == due && !alarm.armed);

    // Undo restores the preceding deadline without replaying an already handled event.
    assert(feeding_undo(&restored));
    feeding_alarm_rebase(&alarm, &restored, true, due + 60);
    assert(alarm.due == due && feeding_alarm_check(&alarm, due + 60) == FEED_ALARM_DUE);
    restored.settings.interval_min = 10;
    feeding_alarm_rebase(&alarm, &restored, true, due + 60);
    assert(alarm.due == due + 300 && feeding_alarm_check(&alarm, due + 60) == FEED_ALARM_WAITING);

    assert(feeding_undo(&restored));
    restored.settings.first_at = due + 1800;
    feeding_alarm_rebase(&alarm, &restored, true, due);
    assert(alarm.due == restored.settings.first_at && alarm.armed);
    feeding_alarm_rebase(&alarm, &restored, true, restored.settings.first_at + 1);
    assert(!alarm.armed && feeding_alarm_check(&alarm, restored.settings.first_at + 1) == FEED_ALARM_DUE);
}

static uint32_t midnight(int year, int month, int day)
{
    uint32_t value;
    assert(movement_date_encode((movement_date_t){year, month, day, 0, 0, 0}, &value));
    return value;
}

static feeding_age_t age_in_month(unsigned month)
{
    feeding_birth_settings_t birth = {.birth_day = midnight(2024, 1, 1) / MOVEMENT_DAY + 1};
    return feeding_birth_age(birth, true, midnight(2024 + month / 12, month % 12 + 1, 4));
}

static void preparation_rules(void)
{
    feeding_data_t data;
    feeding_defaults(&data);
    feeding_plan_t *preparation = &data.plans[FEEDING_PREPARATION_SLOT];
    *preparation = (feeding_plan_t){
        .from_month = 2, .through_month = 5, .type = FEED_TYPE_POWDER, .status = FEED_PLAN_VERIFIED,
        .water_c = 70, .basis = FEED_BASIS_WHO, .reference = "TEST-PRODUCT",
        .checked_on = 100 * MOVEMENT_DAY,
    };
    data.settings.pattern = FEED_PATTERN_FORMULA;
    data.settings.formula_type = FEED_TYPE_POWDER;
    assert(feeding_validate(&data));
    data.preparation_configured = 1;
    assert(feeding_validate(&data));
    assert(!feeding_preparation_applies(preparation, &data.settings, (feeding_age_t){0}));
    assert(!feeding_preparation_applies(preparation, &data.settings, age_in_month(1)));
    assert(feeding_preparation_applies(preparation, &data.settings, age_in_month(2)));
    assert(feeding_preparation_applies(preparation, &data.settings, age_in_month(5)));
    assert(!feeding_preparation_applies(preparation, &data.settings, age_in_month(6)));
    data.settings.special = 1;
    assert(!feeding_preparation_applies(preparation, &data.settings, age_in_month(2)));
    data.settings.special = 0;
    data.settings.pattern = FEED_PATTERN_MIXED;
    assert(feeding_preparation_applies(preparation, &data.settings, age_in_month(2)));
    data.settings.pattern = FEED_PATTERN_NURSING;
    assert(!feeding_preparation_applies(preparation, &data.settings, age_in_month(2)));
    data.settings.pattern = FEED_PATTERN_FORMULA;
    data.settings.formula_type = FEED_TYPE_LIQUID;
    assert(!feeding_preparation_applies(preparation, &data.settings, age_in_month(2)));
    data.settings.formula_type = FEED_TYPE_POWDER;
    preparation->water_c = 69;
    assert(!feeding_preparation_applies(preparation, &data.settings, age_in_month(2)));
    preparation->status = FEED_PLAN_PENDING;
    assert(feeding_validate(&data));
    assert(!feeding_preparation_applies(preparation, &data.settings, age_in_month(2)));
    preparation->water_c = 70;
    preparation->basis = FEED_BASIS_CDC;
    preparation->status = FEED_PLAN_VERIFIED;
    preparation->from_month = 0;
    assert(!feeding_plan_valid(preparation));
    preparation->from_month = 2;
    preparation->reference[0] = '\0';
    assert(feeding_plan_valid(preparation));
    preparation->min_ml = 60;
    preparation->max_ml = 90;
    assert(!feeding_plan_valid(preparation));

    *preparation = feeding_preparation_for_save(45, FEED_BASIS_NONE);
    assert(feeding_validate(&data) && preparation->water_c == 45);
    assert(!feeding_preparation_applies(preparation, &data.settings, age_in_month(2)));
    *preparation = feeding_preparation_for_save(69, FEED_BASIS_CHINA);
    assert(feeding_validate(&data) && preparation->status == FEED_PLAN_PENDING);
    *preparation = feeding_preparation_for_save(45, FEED_BASIS_CDC);
    assert(feeding_validate(&data) && preparation->status == FEED_PLAN_VERIFIED);
    assert(!feeding_preparation_applies(preparation, &data.settings, (feeding_age_t){0}));
    assert(!feeding_preparation_applies(preparation, &data.settings, age_in_month(1)));
    assert(feeding_preparation_applies(preparation, &data.settings, age_in_month(2)));
    assert(feeding_preparation_applies(preparation, &data.settings, age_in_month(11)));
    assert(!feeding_preparation_applies(preparation, &data.settings, age_in_month(12)));
    *preparation = feeding_preparation_for_save(70, FEED_BASIS_WHO);
    assert(feeding_preparation_applies(preparation, &data.settings, age_in_month(0)));
    assert(!feeding_preparation_applies(preparation, &data.settings, age_in_month(12)));
}

static void educational_guide(void)
{
    feeding_data_t data;
    feeding_defaults(&data);
    feeding_settings_t *settings = &data.settings;
    settings->pattern = FEED_PATTERN_UNKNOWN;
    assert(!data.record_silent && data.record_volume == 45);
    data.record_volume = 0;
    assert(!feeding_validate(&data));
    data.record_volume = 46;
    assert(!feeding_validate(&data));
    data.record_volume = 105;
    assert(!feeding_validate(&data));
    data.record_volume = 100;
    data.record_silent = 1;
    assert(feeding_validate(&data));
    data.record_silent = 2;
    assert(!feeding_validate(&data));

    assert(feeding_guide(settings, (feeding_age_t){0}) == FEED_GUIDE_UNSET);
    assert(feeding_guide(settings, age_in_month(0)) == FEED_GUIDE_UNSET);
    settings->pattern = FEED_PATTERN_FORMULA;
    settings->formula_type = FEED_TYPE_POWDER;
    assert(feeding_guide(settings, age_in_month(0)) == FEED_GUIDE_FORMULA_FIRST_MONTH);
    assert(feeding_guide(settings, age_in_month(1)) == FEED_GUIDE_FORMULA_MONTH_ONE);
    assert(feeding_guide(settings, age_in_month(2)) == FEED_GUIDE_FORMULA_EARLY);
    assert(feeding_guide(settings, age_in_month(3)) == FEED_GUIDE_MILK_THREE);
    assert(feeding_guide(settings, age_in_month(6)) == FEED_GUIDE_MILK_SIX);
    assert(feeding_guide(settings, age_in_month(7)) == FEED_GUIDE_COMPLEMENTARY);
    assert(feeding_guide(settings, age_in_month(8)) == FEED_GUIDE_MILK_EIGHT);
    assert(feeding_guide(settings, age_in_month(24)) == FEED_GUIDE_MILK_EIGHTEEN_OR_TWENTY_FOUR);
    assert(feeding_guide(settings, age_in_month(25)) == FEED_GUIDE_TODDLER);
    settings->pattern = FEED_PATTERN_EXPRESSED;
    assert(feeding_guide(settings, age_in_month(3)) == FEED_GUIDE_BOTTLED);
    settings->pattern = FEED_PATTERN_NURSING;
    assert(feeding_guide(settings, age_in_month(3)) == FEED_GUIDE_NURSING_EARLY);
    settings->special = 1;
    assert(feeding_guide(settings, age_in_month(3)) == FEED_GUIDE_SPECIAL);
}

static void automatic_age_and_interval(void)
{
    feeding_data_t data;
    feeding_defaults(&data);
    uint32_t birth = midnight(2024, 1, 31);
    uint32_t month_one = midnight(2024, 2, 29);
    uint32_t month_six = midnight(2024, 7, 31);
    data.birth = (feeding_birth_settings_t){.birth_day = birth / MOVEMENT_DAY + 1,
                                           .interval_mode = FEED_INTERVAL_AUTO_FORMULA};
    data.settings.pattern = FEED_PATTERN_FORMULA;
    data.settings.formula_type = FEED_TYPE_POWDER;
    feeding_age_t age = feeding_birth_age(data.birth, true, birth);
    assert(age.known && !age.time_known && age.months == 0 && age.days == 0);
    assert(feeding_guide(&data.settings, age) == FEED_GUIDE_FORMULA_FIRST_MONTH);
    age = feeding_birth_age(data.birth, true, birth + 3 * MOVEMENT_DAY);
    assert(age.months == 0 && age.days == 3);
    assert(feeding_guide(&data.settings, age) == FEED_GUIDE_FORMULA_FIRST_MONTH);
    assert(!feeding_birth_age((feeding_birth_settings_t){0}, true, birth).known);
    assert(!feeding_birth_age(data.birth, true, birth - 1).known);
    assert(!feeding_birth_age(data.birth, false, month_one).known);
    assert(feeding_birth_age(data.birth, true, month_one - 1).months == 0);
    age = feeding_birth_age(data.birth, true, month_one);
    assert(age.months == 1 && age.days == 29 && age.days_in_current_month == 0);
    assert(feeding_birth_age(data.birth, true, midnight(2024, 3, 2)).days_in_current_month == 2);
    assert(feeding_birth_age(data.birth, true, midnight(2024, 3, 31)).days_in_current_month == 0);
    feeding_birth_settings_t non_leap_birth = {.birth_day = midnight(2025, 1, 31) / MOVEMENT_DAY + 1};
    assert(feeding_birth_age(non_leap_birth, true, midnight(2025, 2, 28)).months == 1);
    age = feeding_birth_age(data.birth, true, midnight(2028, 1, 31));
    assert(feeding_guide(&data.settings, age) == FEED_GUIDE_OUT_OF_RANGE);

    assert(feeding_interval_minutes(&data.settings, data.birth, false, birth) == 0);
    assert(!feeding_interval_minutes(&data.settings, data.birth, true, birth));
    data.birth.birth_minute = 1;
    assert(feeding_interval_minutes(&data.settings, data.birth, true, birth) == 120);
    assert(feeding_interval_minutes(&data.settings, data.birth, true, birth + 3 * MOVEMENT_DAY) == 0);
    assert(feeding_interval_minutes(&data.settings, data.birth, true, month_one) == 180);
    assert(feeding_interval_minutes(&data.settings, data.birth, true, month_six) == 0);
    data.settings.enabled = 1;
    uint32_t boundary = birth + 3 * MOVEMENT_DAY;
    assert(feeding_append(&data, (feeding_record_t){.stamp = boundary - 60, .type = FEED_TYPE_POWDER}));
    feeding_alarm_t reminder;
    feeding_alarm_rebase(&reminder, &data, true, boundary - 60);
    assert(reminder.armed && reminder.due == boundary + 119 * 60);
    feeding_alarm_rebase(&reminder, &data, true, boundary);
    assert(reminder.armed && reminder.due == boundary + 119 * 60);
    assert(feeding_append(&data, (feeding_record_t){.stamp = boundary, .type = FEED_TYPE_POWDER}));
    feeding_alarm_rebase(&reminder, &data, true, boundary);
    assert(!reminder.due && !reminder.armed);
    data.settings.use_fixed_fallback = 1;
    data.settings.interval_min = 75;
    feeding_alarm_rebase(&reminder, &data, true, boundary);
    assert(reminder.armed && reminder.due == boundary + 75 * 60);
    assert(feeding_reminder_minutes(&data.settings, &data.prefs, data.birth, FEED_TYPE_POWDER, true, month_one) == 180);
    data.settings.use_fixed_fallback = 0;
    data.settings.special = 1;
    assert(feeding_interval_minutes(&data.settings, data.birth, true, month_one) == 0);
    data.settings.special = 0;
    data.settings.pattern = FEED_PATTERN_NURSING;
    assert(feeding_interval_minutes(&data.settings, data.birth, true, month_one) == 0);
    data.settings.pattern = FEED_PATTERN_FORMULA;
    data.settings.formula_type = FEED_TYPE_POWDER;

    data.plans[0] = (feeding_plan_t){
        .from_month = 1, .through_month = 2, .interval_units = 42, .type = FEED_TYPE_POWDER,
        .status = FEED_PLAN_VERIFIED, .reference = "TEST-INTERVAL",
    };
    assert(feeding_validate(&data));
    assert(feeding_interval_minutes(&data.settings, data.birth, true, month_one) == 180);
    data.birth.interval_mode = FEED_INTERVAL_LEGACY_PLAN;
    assert(feeding_interval_minutes(&data.settings, data.birth, true, month_one) == 0);
    data.birth.interval_mode = FEED_INTERVAL_MANUAL;
    data.settings.interval_min = 150;
    assert(feeding_interval_minutes(&data.settings, data.birth, true, month_one) == 150);

    data.birth = non_leap_birth;
    data.birth.birth_minute = 18 * 60 + 31;
    uint32_t anniversary = midnight(2025, 2, 28) + 18 * MOVEMENT_HOUR + 30 * 60;
    assert(feeding_birth_age(data.birth, true, anniversary - 1).months == 0);
    assert(feeding_birth_age(data.birth, true, anniversary).months == 1);
}

static void record_defaults(void)
{
    feeding_data_t data;
    feeding_defaults(&data);
    assert(data.settings.enabled && !data.settings.first_at && !data.birth_guide_done);
    assert(data.settings.birth_defaults_set && data.settings.pattern == FEED_PATTERN_FORMULA);
    assert(feeding_record_type(&data.settings) == FEED_TYPE_POWDER && feeding_uses_powder(&data.settings));
    assert(!feeding_prefill_ml(&data.settings, &data.prefs, FEED_TYPE_POWDER, (feeding_age_t){0}, NULL));
    uint32_t first_date = midnight(2024, 1, 1);
    uint16_t birth_day = first_date / MOVEMENT_DAY + 1;
    feeding_settings_t legacy = {0};
    feeding_apply_birth_defaults(&legacy, 0);
    assert(!legacy.birth_defaults_set && legacy.pattern == FEED_PATTERN_UNKNOWN);
    feeding_apply_birth_defaults(&legacy, birth_day);
    assert(legacy.birth_defaults_set && legacy.pattern == FEED_PATTERN_FORMULA);
    assert(legacy.formula_type == FEED_TYPE_POWDER);

    feeding_birth_settings_t date_only = {.birth_day = birth_day};
    feeding_age_t date_only_age = feeding_birth_age(date_only, true, first_date);
    assert(feeding_prefill_ml(&data.settings, &data.prefs, FEED_TYPE_POWDER, date_only_age, NULL) == 0);
    data.birth = (feeding_birth_settings_t){
        .birth_day = birth_day, .birth_minute = 23 * 60 + 16, .interval_mode = FEED_INTERVAL_AUTO_FORMULA,
    };
    uint32_t born = first_date + 23 * MOVEMENT_HOUR + 15 * 60;
    assert(feeding_validate(&data) && feeding_birth_stamp(data.birth) == born);
    assert(!feeding_birth_age(data.birth, true, born - 1).known);
    feeding_age_t first_day = feeding_birth_age(data.birth, true, first_date + MOVEMENT_DAY);
    assert(first_day.known && first_day.time_known && first_day.days == 0 && first_day.minutes == 45);
    const unsigned expected[][2] = {{5, 10}, {10, 20}, {20, 30}, {40, 70},
                                    {40, 70}, {40, 70}, {40, 70}, {0, 0}};
    for (unsigned day = 0; day < sizeof(expected) / sizeof(expected[0]); ++day) {
        uint32_t boundary = born + day * MOVEMENT_DAY;
        feeding_age_t age = feeding_birth_age(data.birth, true, boundary);
        assert(age.days == day && age.minutes == day * (MOVEMENT_DAY / 60));
        feeding_amount_range_t range = feeding_general_amount_per_feed(feeding_guide(&data.settings, age));
        assert(range.min_ml == expected[day][0] && range.max_ml == expected[day][1]);
        assert(feeding_prefill_ml(&data.settings, &data.prefs, FEED_TYPE_POWDER, age, NULL) == range.min_ml);
        if (day) {
            age = feeding_birth_age(data.birth, true, boundary - 1);
            assert(age.days == day - 1);
            assert(feeding_prefill_ml(&data.settings, &data.prefs, FEED_TYPE_POWDER, age, NULL) == expected[day - 1][0]);
        }
    }
    assert(feeding_interval_minutes(&data.settings, data.birth, true, born + 3 * MOVEMENT_DAY - 1) == 120);
    assert(feeding_interval_minutes(&data.settings, data.birth, true, born + 3 * MOVEMENT_DAY) == 0);
    data.settings.pattern = FEED_PATTERN_NURSING;
    assert(!feeding_general_amount_per_feed(feeding_guide(&data.settings, first_day)).max_ml);
    data.settings.pattern = FEED_PATTERN_FORMULA;
    assert(feeding_prefill_ml(&data.settings, &data.prefs, FEED_TYPE_POWDER, age_in_month(0), NULL) == 0);
    assert(feeding_prefill_ml(&data.settings, &data.prefs, FEED_TYPE_POWDER, age_in_month(1), NULL) == 90);
    assert(feeding_prefill_ml(&data.settings, &data.prefs, FEED_TYPE_POWDER, age_in_month(6), NULL) == 0);

    data.plans[0] = (feeding_plan_t){
        .from_month = 1, .through_month = 3, .type = FEED_TYPE_POWDER, .status = FEED_PLAN_VERIFIED,
        .min_ml = 95, .max_ml = 120, .reference = "TEST-PLAN",
    };
    assert(feeding_validate(&data));
    assert(feeding_prefill_ml(&data.settings, &data.prefs, FEED_TYPE_POWDER, age_in_month(1), NULL) == 90);
    data.settings.special = 1;
    assert(feeding_prefill_ml(&data.settings, &data.prefs, FEED_TYPE_POWDER, first_day, NULL) == 0);
    data.prefs.ml[1] = 105;
    assert(feeding_prefill_ml(&data.settings, &data.prefs, FEED_TYPE_POWDER, age_in_month(1), NULL) == 105);
    data.settings.pattern = FEED_PATTERN_NURSING;
    feeding_apply_birth_defaults(&data.settings, birth_day + 1);
    assert(data.settings.pattern == FEED_PATTERN_NURSING);
    assert(feeding_prefill_ml(&data.settings, &data.prefs, FEED_TYPE_POWDER, (feeding_age_t){0}, NULL) == 105);
    assert(!feeding_prefill_ml(&data.settings, &data.prefs, FEED_TYPE_NURSING, first_day, NULL));
    assert(!feeding_prefill_ml(&data.settings, &data.prefs, FEED_TYPE_MIXED, first_day, NULL));
    assert(!feeding_prefill_ml(&data.settings, &data.prefs, FEED_TYPE_UNKNOWN, first_day, NULL));
    data.prefs.ml[1] = 0;
    assert(feeding_prefill_ml(&data.settings, &data.prefs, FEED_TYPE_POWDER, age_in_month(1), NULL) == 0);

    feeding_defaults(&data);
    data.settings.pattern = FEED_PATTERN_MIXED;
    data.settings.formula_type = FEED_TYPE_LIQUID;
    feeding_apply_birth_defaults(&data.settings, birth_day);
    assert(data.settings.pattern == FEED_PATTERN_MIXED && data.settings.formula_type == FEED_TYPE_LIQUID);
    data.birth.birth_minute = 1;
    assert(!feeding_validate(&data));
    data.birth.birth_day = UINT16_MAX;
    assert(!feeding_validate(&data));
}

static void recent_statistics(void)
{
    feeding_data_t data;
    feeding_defaults(&data);
    feeding_record_order_t scratch[FEEDING_CAPACITY];
    uint32_t now = stamp(10, 12, 0);
    const unsigned flags = FEED_RECORD_TYPE_CONFIRMED | FEED_RECORD_AMOUNT_CONFIRMED;
    feeding_record_t r = {.type = FEED_TYPE_POWDER, .flags = flags};
    const unsigned values[] = {110, 120, 160, 130, 120};
    for (unsigned i = 0; i < 5; ++i) {
        r.stamp = now - (4 - i) * 7200;
        r.ml = values[i];
        assert(feeding_append(&data, r));
        if (i < 4) {
            assert(!feeding_recent(&data, now, scratch).ml[1]);
        }
    }
    r.ml = 999;
    r.stamp = now + 1;
    assert(feeding_append(&data, r));
    r.stamp = now - 7 * MOVEMENT_DAY;
    assert(feeding_append(&data, r));
    r.stamp = now;
    r.type = FEED_TYPE_EXPRESSED;
    assert(feeding_append(&data, r));
    r.type = FEED_TYPE_POWDER;
    r.flags = FEED_RECORD_AMOUNT_CONFIRMED;
    assert(feeding_append(&data, r));
    r.flags = FEED_RECORD_DEFAULTS | FEED_RECORD_TYPE_CONFIRMED;
    assert(feeding_append(&data, r));
    feeding_recent_t recent = feeding_recent(&data, now, scratch);
    assert(recent.count[1] == 5 && recent.ml[1] == 120 && recent.count[0] == 1 && !recent.ml[0]);
    assert(recent.gaps == 4 && recent.minutes == 120);
    data.prefs.ml[1] = FEED_PREFILL_RECENT;
    assert(feeding_prefill_ml(&data.settings, &data.prefs, r.type, (feeding_age_t){0}, &recent) == 120);
    // Backfills are ordered by time and equal timestamps by newest save.
    r.flags = flags;
    for (unsigned i = 0; i < 25; ++i) {
        r.ml = 100 + i;
        r.stamp = now - i * 60;
        assert(feeding_append(&data, r));
    }
    recent = feeding_recent(&data, now, scratch);
    assert(recent.count[1] == 20 && recent.ml[1] == 110);
    assert(!recent.minutes);
    feeding_clear_records(&data);
    assert(!feeding_recent(&data, now, scratch).count[1]);
    r.stamp = now - MOVEMENT_DAY;
    r.ml = 90;
    assert(feeding_append(&data, r));
    r.flags = FEED_RECORD_DEFAULTS;
    assert(feeding_append(&data, r));
    r.stamp = now - 2 * MOVEMENT_DAY;
    assert(feeding_append(&data, r));
    recent = feeding_recent(&data, now, scratch);
    assert(recent.days == 2 && recent.average_count == 2 && recent.volume_days == 1 && recent.average_ml == 90);

    data.birth.interval_mode = FEED_INTERVAL_AUTO_FORMULA;
    data.birth.birth_day = now / MOVEMENT_DAY - 35;
    assert(!feeding_reminder_minutes(&data.settings, &data.prefs, data.birth, FEED_TYPE_NURSING, true, now));
    assert(!feeding_reminder_minutes(&data.settings, &data.prefs, data.birth, FEED_TYPE_UNKNOWN, true, now));
    data.settings.use_fixed_fallback = 1;
    data.settings.interval_min = 155;
    assert(feeding_reminder_minutes(&data.settings, &data.prefs, data.birth, FEED_TYPE_MIXED, true, now) == 155);
    assert(feeding_reminder_minutes(&data.settings, &data.prefs, data.birth, FEED_TYPE_LIQUID, true, now) == 180);
    assert(feeding_daily_reference(&data.settings, age_in_month(1)).max_ml);
    assert(!feeding_daily_reference(&data.settings, age_in_month(2)).max_ml);
    assert(feeding_daily_reference(&data.settings, age_in_month(6)).max_times);
    data.settings.special = 1;
    assert(!feeding_daily_reference(&data.settings, age_in_month(6)).max_ml);
}

static void hourly_count_bars(void)
{
    feeding_bar_t empty = feeding_bar(0, 0, FEED_HOURLY_MIN_SCALE);
    assert(!empty.fill && !empty.mark);
    feeding_bar_t single = feeding_bar(1, 0, FEED_HOURLY_MIN_SCALE);
    assert(single.fill == FEED_BAR_HEIGHT / 2 && !single.mark);
    feeding_bar_t prior = feeding_bar(0, 1, FEED_HOURLY_MIN_SCALE);
    assert(!prior.fill && prior.mark == single.fill);

    // A mark at the top means equal counts, even in a dense import
    // where the unrounded height difference is less than a pixel.
    const unsigned peaks[] = {2, 3, 12, 24, 100, FEEDING_CAPACITY};
    for (unsigned i = 0; i < sizeof(peaks) / sizeof(peaks[0]); ++i) {
        unsigned peak = peaks[i];
        for (unsigned n = 1; n <= peak; ++n) {
            feeding_bar_t equal = feeding_bar(n, n, peak);
            assert(equal.fill == equal.mark && equal.fill > 0 && equal.fill <= FEED_BAR_HEIGHT);
            feeding_bar_t more = feeding_bar(n, n - 1, peak);
            feeding_bar_t less = feeding_bar(n - 1, n, peak);
            assert(more.fill > more.mark && more.fill <= FEED_BAR_HEIGHT);
            assert(less.fill == more.mark && less.mark == more.fill);
        }
    }
}

static void trend_statistics(void)
{
    feeding_data_t data;
    feeding_defaults(&data);
    uint32_t now = stamp(20, 12, 0);
    int today = now / MOVEMENT_DAY;
    feeding_record_t r = {.type = FEED_TYPE_POWDER, .ml = 80,
                          .flags = FEED_RECORD_TYPE_CONFIRMED | FEED_RECORD_AMOUNT_CONFIRMED};
    feeding_trend_t t;
    for (int i = 1; i <= 13; ++i) {
        r.stamp = now - i * MOVEMENT_DAY;
        assert(feeding_append(&data, r));
        // Exact cutoff counts in the comparison. One second later counts
        // only in the historical remainder, even in the same chart bucket.
        ++r.stamp;
        assert(feeding_append(&data, r));
    }
    r.stamp = now;
    r.ml = 90;
    assert(feeding_append(&data, r));
    assert(feeding_append(&data, r));
    ++r.stamp;
    assert(feeding_append(&data, r));
    feeding_trend(&data, today, false, FEED_TYPE_POWDER, true, true, now, &t);
    assert(t.comparable && t.previous.total == 80 && t.actual.total == 180);
    assert(t.counts_comparable && t.previous.count == 1 && t.previous_bars[12] == 1);
    assert(t.actual.measured == 2 && t.actual.increments[48] == 180 && t.bars[12] == 2);
    assert(t.usable_days == 7 && t.estimate == FEED_EST_READY && t.lower == 260 && t.upper == 260);
    feeding_trend(&data, today, true, FEED_TYPE_POWDER, true, true, now, &t);
    assert(t.comparable && t.previous.total == 1040 && t.actual.total == 1140);
    assert(t.volume_days == 6 && t.daily_ml == 160);
    assert(t.bins == 7 && t.actual.increments[6] == 180 && t.bars[6] == 2);
    assert(t.estimate == FEED_EST_READY && t.lower == 1220 && t.upper == 1220);
    feeding_trend(&data, today - 1, false, FEED_TYPE_POWDER, false, true, now, &t);
    assert(t.estimate == FEED_EST_HISTORY && t.previous.total == 2 && t.actual.total == 2);
    r.stamp = now - 1;
    r.flags = FEED_RECORD_TYPE_CONFIRMED;
    assert(feeding_append(&data, r));
    feeding_trend(&data, today, false, FEED_TYPE_POWDER, true, true, now, &t);
    assert(t.actual.pending_ml == 90 && t.actual.total == 180 && t.estimate == FEED_EST_CHECK);
    assert(t.bars[11] == 1 && t.bars[12] == 2);
    feeding_trend(&data, today, false, FEED_TYPE_POWDER, false, true, now, &t);
    assert(t.actual.total == 3 && t.lower == 4 && t.upper == 4);
    r.type = FEED_TYPE_NURSING;
    r.ml = 0;
    assert(feeding_append(&data, r));
    feeding_trend(&data, today, false, FEED_TYPE_COUNT, true, true, now, &t);
    assert(t.actual.count == 4 && t.actual.missing == 1 && t.estimate == FEED_EST_COUNTS_ONLY);
    feeding_trend(&data, today, false, FEED_TYPE_NURSING, false, true, now, &t);
    assert(t.actual.total == 1 && !t.comparable && t.estimate == FEED_EST_SPARSE);
    feeding_trend(&data, today, false, FEED_TYPE_COUNT, false, false, now, &t);
    assert(!t.comparable && !t.counts_comparable && t.estimate == FEED_EST_HISTORY);
    r.stamp = now - MOVEMENT_DAY;
    assert(feeding_append(&data, r));
    feeding_trend(&data, today, false, FEED_TYPE_NURSING, true, true, now, &t);
    assert(t.counts_comparable && !t.comparable && t.previous_bars[12] == 1 && t.bars[11] == 1);

    feeding_defaults(&data);
    r.type = FEED_TYPE_POWDER;
    r.flags |= FEED_RECORD_AMOUNT_CONFIRMED;
    for (int i = 1; i <= 5; ++i) {
        r.stamp = now - i * MOVEMENT_DAY + 20;
        r.ml = 10 * i;
        assert(feeding_append(&data, r));
        feeding_trend(&data, today, false, FEED_TYPE_POWDER, true, true, now, &t);
        assert(t.estimate == (i < 5 ? FEED_EST_SPARSE : FEED_EST_READY));
    }
    assert(t.lower == 20 && t.upper == 40 && !t.actual.count);
    feeding_trend(&data, today, true, FEED_TYPE_POWDER, true, true, now, &t);
    assert(t.estimate == FEED_EST_GAPS && !t.comparable);
    feeding_defaults(&data);
    r.stamp = stamp(20, 23, 59) + 59;
    r.ml = FEEDING_MAX_ML;
    for (unsigned i = 0; i < FEEDING_CAPACITY; ++i) {
        assert(feeding_append(&data, r));
    }
    feeding_trend(&data, today, false, FEED_TYPE_COUNT, true, true, r.stamp, &t);
    assert(t.bars[23] == FEEDING_CAPACITY && t.actual.total == FEEDING_CAPACITY * FEEDING_MAX_ML);
    assert(t.actual.increments[FEED_TREND_SAMPLES - 1] == t.actual.total);
}

int main(void)
{
    counts_and_details();
    duplicate_protection();
    hourly_distribution();
    reminders();
    preparation_rules();
    educational_guide();
    automatic_age_and_interval();
    record_defaults();
    recent_statistics();
    hourly_count_bars();
    trend_statistics();
    puts("Feeding model tests passed");
}
