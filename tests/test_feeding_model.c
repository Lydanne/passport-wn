#include "feeding_model.h"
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
    assert(week[5].count == 1 && week[5].total_ml == 0 && week[5].known_count == 0);
    assert(week[6].count == 2 && week[6].total_ml == 0 && week[6].known_count == 0);
    const feeding_record_t *ordered[FEEDING_CAPACITY];
    assert(feeding_day_records(&data, day, ordered) == 2);
    assert(ordered[0]->stamp == stamp(7, 1, 0) && ordered[1]->stamp == stamp(7, 0, 1));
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
    assert(week[6].count == 2 && week[6].total_ml == 120 && week[6].known_count == 1);

    // A correction across midnight moves the count and the amount.
    draft.stamp = stamp(6, 23, 42);
    assert(feeding_update(&data, 1, draft, edited + 60));
    assert(feeding_record_at(&data, 1)->edited_at == edited + 61);
    feeding_week(&data, day, week);
    assert(week[5].count == 2 && week[5].total_ml == 120 && week[6].count == 1);
    assert(feeding_undo(&data));
    assert(feeding_latest(&data)->stamp == stamp(6, 23, 59));
    assert(feeding_append(&data, (feeding_record_t){.stamp = stamp(6, 22, 0)}));
    assert(feeding_day_records(&data, day - 1, ordered) == 3);
    assert(ordered[0]->stamp == stamp(6, 23, 59) && ordered[2]->stamp == stamp(6, 22, 0));
    assert(feeding_validate(&data));

    for (unsigned i = 0; i <= FEEDING_CAPACITY; ++i) {
        assert(feeding_append(&data, (feeding_record_t){.stamp = stamp(7, 4, 0) + i}));
    }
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
    assert(feeding_append(&data, (feeding_record_t){.stamp = before}));
    data.settings.interval_min = 5;
    feeding_alarm_rebase(&alarm, &data, true, before);
    assert(feeding_alarm_check(&alarm, before) == FEED_ALARM_NONE); // Off by default.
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

static feeding_reference_t reference_for_month(const feeding_data_t *data, unsigned month)
{
    return feeding_reference(data->plans, &data->settings, age_in_month(month));
}

static void references(void)
{
    feeding_data_t data;
    feeding_defaults(&data);
    feeding_plan_t age_0 = {
        .from_month = 0, .through_month = 5, .type = FEED_TYPE_POWDER, .status = FEED_PLAN_VERIFIED,
        .min_ml = 90, .max_ml = 120, .water_c = 70, .basis = FEED_BASIS_WHO, .reference = "TEST-A",
        .checked_on = 100 * MOVEMENT_DAY,
    };
    feeding_plan_t age_6 = {
        .from_month = 6, .through_month = 11, .type = FEED_TYPE_POWDER, .status = FEED_PLAN_VERIFIED,
        .min_ml = 120, .max_ml = 150, .water_c = 70, .basis = FEED_BASIS_CHINA, .reference = "TEST-B",
        .checked_on = 100 * MOVEMENT_DAY,
    };
    data.settings.pattern = FEED_PATTERN_FORMULA;
    data.settings.formula_type = FEED_TYPE_POWDER;
    data.plans[0] = age_0;
    data.plans[1] = age_6;
    assert(feeding_validate(&data));
    assert(!feeding_reference(data.plans, &data.settings, (feeding_age_t){0}).plan);
    feeding_reference_t ref = reference_for_month(&data, 5);
    assert(ref.show_amount && ref.preparation && ref.plan->min_ml == 90);
    ref = reference_for_month(&data, 6);
    assert(ref.show_amount && ref.preparation && ref.plan->min_ml == 120);
    data.settings.special = 1;
    assert(!reference_for_month(&data, 6).plan);
    data.settings.special = 0;
    data.plans[1].reference[0] = '\0';
    assert(!reference_for_month(&data, 6).plan && !feeding_validate(&data));
    data.plans[1] = age_6;
    data.plans[1].water_c = 69; // Product label conflicts with the selected guideline.
    assert(!reference_for_month(&data, 6).plan);
    data.plans[1].status = FEED_PLAN_CONFLICT;
    assert(!reference_for_month(&data, 6).plan && feeding_validate(&data));
    data.plans[1] = age_6;
    data.plans[0].through_month = 6; // Ambiguous overlap.
    assert(!reference_for_month(&data, 6).plan);
    data.plans[0] = age_0;
    data.plans[0].basis = FEED_BASIS_CDC;
    assert(!feeding_plan_valid(&data.plans[0]));
    data.plans[0] = age_0;
    data.plans[1].water_c = 0;
    ref = reference_for_month(&data, 6);
    assert(ref.show_amount && !ref.preparation);
    data.settings.pattern = FEED_PATTERN_EXPRESSED;
    data.settings.formula_type = FEED_TYPE_UNKNOWN;
    assert(!reference_for_month(&data, 6).plan);
    data.plans[1].type = FEED_TYPE_EXPRESSED;
    ref = reference_for_month(&data, 6);
    assert(ref.show_amount && !ref.preparation);
    assert(!reference_for_month(&data, 12).plan);
}

static void educational_guide(void)
{
    feeding_data_t data;
    feeding_defaults(&data);
    feeding_settings_t *settings = &data.settings;
    assert(!data.record_silent);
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
    assert(age.months == 1 && age.days == 29);
    feeding_birth_settings_t non_leap_birth = {.birth_day = midnight(2025, 1, 31) / MOVEMENT_DAY + 1};
    assert(feeding_birth_age(non_leap_birth, true, midnight(2025, 2, 28)).months == 1);
    age = feeding_birth_age(data.birth, true, midnight(2028, 1, 31));
    assert(feeding_guide(&data.settings, age) == FEED_GUIDE_OUT_OF_RANGE);

    assert(feeding_interval_minutes(data.plans, &data.settings, data.birth, false, birth) == 0);
    assert(feeding_interval_minutes(data.plans, &data.settings, data.birth, true, birth) == 120);
    assert(feeding_interval_minutes(data.plans, &data.settings, data.birth, true, birth + 3 * MOVEMENT_DAY) == 0);
    assert(feeding_interval_minutes(data.plans, &data.settings, data.birth, true, month_one) == 180);
    assert(feeding_interval_minutes(data.plans, &data.settings, data.birth, true, month_six) == 0);
    data.settings.special = 1;
    assert(feeding_interval_minutes(data.plans, &data.settings, data.birth, true, month_one) == 0);
    data.settings.special = 0;
    data.settings.pattern = FEED_PATTERN_NURSING;
    assert(feeding_interval_minutes(data.plans, &data.settings, data.birth, true, month_one) == 0);
    data.settings.pattern = FEED_PATTERN_FORMULA;
    data.settings.formula_type = FEED_TYPE_POWDER;

    data.plans[0] = (feeding_plan_t){
        .from_month = 1, .through_month = 2, .interval_units = 42, .type = FEED_TYPE_POWDER,
        .status = FEED_PLAN_VERIFIED, .reference = "TEST-INTERVAL",
    };
    assert(feeding_validate(&data));
    assert(feeding_interval_minutes(data.plans, &data.settings, data.birth, true, month_one) == 210);
    data.birth.interval_mode = FEED_INTERVAL_AUTO_PLAN;
    assert(feeding_interval_minutes(data.plans, &data.settings, data.birth, true, month_one) == 210);
    data.birth.interval_mode = FEED_INTERVAL_AUTO_FORMULA;
    data.plans[0].status = FEED_PLAN_PENDING;
    assert(feeding_interval_minutes(data.plans, &data.settings, data.birth, true, month_one) == 0);
    data.birth.interval_mode = FEED_INTERVAL_MANUAL;
    data.settings.interval_min = 150;
    assert(feeding_interval_minutes(data.plans, &data.settings, data.birth, true, month_one) == 150);

    data.birth = non_leap_birth;
    data.birth.birth_minute = 18 * 60 + 31;
    uint32_t anniversary = midnight(2025, 2, 28) + 18 * MOVEMENT_HOUR + 30 * 60;
    assert(feeding_birth_age(data.birth, true, anniversary - 1).months == 0);
    assert(feeding_birth_age(data.birth, true, anniversary).months == 1);
}

static void mixed_feeding_reference(void)
{
    feeding_data_t data;
    feeding_defaults(&data);
    uint32_t birth = midnight(2024, 1, 1);
    uint32_t now = midnight(2024, 3, 1);
    data.birth = (feeding_birth_settings_t){.birth_day = birth / MOVEMENT_DAY + 1,
                                           .interval_mode = FEED_INTERVAL_AUTO_FORMULA};
    feeding_age_t age = feeding_birth_age(data.birth, true, now);
    data.settings.formula_type = FEED_TYPE_POWDER;
    data.plans[0] = (feeding_plan_t){
        .from_month = 2, .through_month = 5, .type = FEED_TYPE_POWDER, .status = FEED_PLAN_VERIFIED,
        .min_ml = 90, .max_ml = 120, .water_c = 70, .basis = FEED_BASIS_WHO, .reference = "POWDER-A",
    };
    assert(feeding_guide(&data.settings, age) == FEED_GUIDE_UNSET);
    feeding_reference_t ref = feeding_reference(data.plans, &data.settings, age);
    assert(!ref.plan && !ref.show_amount && ref.preparation == &data.plans[0]);
    data.settings.pattern = FEED_PATTERN_MIXED;
    data.plans[1] = (feeding_plan_t){
        .from_month = 2, .through_month = 5, .type = FEED_TYPE_MIXED, .status = FEED_PLAN_VERIFIED,
        .interval_units = 42, .reference = "MIXED-A",
    };
    assert(feeding_guide(&data.settings, age) == FEED_GUIDE_MIXED);
    ref = feeding_reference(data.plans, &data.settings, age);
    assert(ref.plan == &data.plans[1] && !ref.show_amount && ref.preparation == &data.plans[0]);
    assert(feeding_validate(&data));
    assert(!feeding_interval_minutes(data.plans, &data.settings, data.birth, true, now));
    data.birth.interval_mode = FEED_INTERVAL_AUTO_PLAN;
    assert(feeding_interval_minutes(data.plans, &data.settings, data.birth, true, now) == 210);
    data.plans[0].status = FEED_PLAN_CONFLICT;
    ref = feeding_reference(data.plans, &data.settings, age);
    assert(ref.plan == &data.plans[1] && !ref.preparation);
}

static void record_defaults(void)
{
    feeding_data_t data;
    feeding_defaults(&data);
    uint32_t first_date = midnight(2024, 1, 1);
    uint16_t birth_day = first_date / MOVEMENT_DAY + 1;
    feeding_apply_birth_defaults(&data.settings, 0);
    assert(!data.settings.birth_defaults_set && data.settings.pattern == FEED_PATTERN_UNKNOWN);
    feeding_apply_birth_defaults(&data.settings, birth_day);
    assert(data.settings.birth_defaults_set && data.settings.pattern == FEED_PATTERN_FORMULA);
    assert(data.settings.formula_type == FEED_TYPE_POWDER);

    feeding_birth_settings_t date_only = {.birth_day = birth_day};
    feeding_age_t date_only_age = feeding_birth_age(date_only, true, first_date);
    assert(feeding_record_default_ml(data.plans, &data.settings, date_only_age) == 0);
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
        assert(feeding_record_default_ml(data.plans, &data.settings, age) == range.min_ml);
        if (day) {
            age = feeding_birth_age(data.birth, true, boundary - 1);
            assert(age.days == day - 1);
            assert(feeding_record_default_ml(data.plans, &data.settings, age) == expected[day - 1][0]);
        }
    }
    assert(feeding_interval_minutes(data.plans, &data.settings, data.birth, true, born + 3 * MOVEMENT_DAY - 1) == 120);
    assert(feeding_interval_minutes(data.plans, &data.settings, data.birth, true, born + 3 * MOVEMENT_DAY) == 0);
    data.settings.pattern = FEED_PATTERN_NURSING;
    assert(!feeding_general_amount_per_feed(feeding_guide(&data.settings, first_day)).max_ml);
    data.settings.pattern = FEED_PATTERN_FORMULA;
    assert(feeding_record_default_ml(data.plans, &data.settings, age_in_month(0)) == 0);
    assert(feeding_record_default_ml(data.plans, &data.settings, age_in_month(1)) == 90);
    assert(feeding_record_default_ml(data.plans, &data.settings, age_in_month(6)) == 0);

    data.plans[0] = (feeding_plan_t){
        .from_month = 1, .through_month = 3, .type = FEED_TYPE_POWDER, .status = FEED_PLAN_VERIFIED,
        .min_ml = 95, .max_ml = 120, .reference = "TEST-PLAN",
    };
    assert(feeding_record_default_ml(data.plans, &data.settings, age_in_month(1)) == 95);
    data.plans[0].status = FEED_PLAN_PENDING;
    assert(feeding_record_default_ml(data.plans, &data.settings, age_in_month(1)) == 0);
    data.settings.special = 1;
    assert(feeding_record_default_ml(data.plans, &data.settings, first_day) == 0);
    data.settings.default_ml = 105;
    assert(feeding_record_default_ml(data.plans, &data.settings, age_in_month(1)) == 105);
    data.settings.pattern = FEED_PATTERN_NURSING;
    feeding_apply_birth_defaults(&data.settings, birth_day + 1);
    assert(data.settings.pattern == FEED_PATTERN_NURSING);
    assert(feeding_record_default_ml(data.plans, &data.settings, (feeding_age_t){0}) == 105);
    data.settings.default_ml = 0;
    assert(feeding_record_default_ml(data.plans, &data.settings, age_in_month(1)) == 0);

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

int main(void)
{
    counts_and_details();
    duplicate_protection();
    hourly_distribution();
    reminders();
    references();
    educational_guide();
    automatic_age_and_interval();
    mixed_feeding_reference();
    record_defaults();
    puts("Feeding model tests passed");
}
