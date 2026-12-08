#include <assert.h>

#include "../main/feeding_app.c"

static feeding_data_t flash;
static bool fail_save;
static unsigned tone_count, stop_requests, confirmations, rejections;
static unsigned tone_volume;
static feeding_view_t view;
static char view_subtitle[64];
static char view_subtitle_detail[48];
static char view_row_names[FEED_UI_MAX_ROWS][48];

const char feeding_transfer_page[] __asm__("_binary_feeding_transfer_html_start") = "test";
static bool portal_open, clock_sample_pending;
static movement_transfer_event_t portal_event;
static movement_clock_sample_t clock_sample;
static void *portal_upload;
static unsigned portal_records;
static int64_t fake_now;

int64_t esp_timer_get_time(void)
{
    return fake_now;
}

esp_err_t passport_transfer_start(const passport_transfer_options_t *options, bool needs_clock,
                                 char ssid[MOVEMENT_TRANSFER_SSID_SIZE],
                                 char password[PASSPORT_TRANSFER_PASSWORD_SIZE])
{
    assert(!portal_open && options->page == feeding_transfer_page);
    if (!options->backup) {
        assert(needs_clock && !strcmp(options->ssid_prefix, "Passport-WN"));
    } else {
        assert(options->backup_size >= FEED_BACKUP_HEADER);
        assert(options->decode_upload == feeding_backup_read);
        assert(!strcmp(options->ssid_prefix, "WN-Backup"));
    }
    snprintf(ssid, MOVEMENT_TRANSFER_SSID_SIZE, "%s-000000", options->ssid_prefix);
    snprintf(password, PASSPORT_TRANSFER_PASSWORD_SIZE, "%s", options->backup ? "00000000" : "");
    portal_open = true;
    portal_event = MOVEMENT_TRANSFER_ACTIVE;
    return ESP_OK;
}

esp_err_t passport_transfer_stop(void **upload, unsigned *count)
{
    assert(portal_open);
    if (upload) {
        *upload = portal_upload;
        *count = portal_records;
    } else {
        free(portal_upload);
    }
    portal_upload = NULL;
    clock_sample_pending = false;
    portal_open = false;
    return ESP_OK;
}

movement_transfer_event_t movement_transfer_poll(int64_t now, unsigned *seconds)
{
    (void)now;
    assert(portal_open);
    *seconds = 12;
    return portal_event;
}

bool movement_transfer_take_clock(movement_clock_sample_t *sample)
{
    if (!clock_sample_pending) {
        return false;
    }
    clock_sample_pending = false;
    *sample = clock_sample;
    return true;
}

esp_err_t feeding_store_save(const feeding_data_t *data)
{
    assert(feeding_validate(data));
    if (fail_save) {
        return ESP_FAIL;
    }
    flash = *data;
    return ESP_OK;
}

void feeding_sound_saved(void) { ++confirmations; }
void feeding_sound_blocked(void) { ++rejections; }

void feeding_sound_start(uint8_t volume)
{
    if (volume) {
        ++tone_count;
        tone_volume = volume;
    }
}

void feeding_sound_stop(void) { ++stop_requests; }
bool feeding_sound_failed(void) { return false; }

void feeding_ui_draw(const feeding_view_t *page)
{
    view = *page;
    if (page->subtitle) {
        snprintf(view_subtitle, sizeof(view_subtitle), "%s", page->subtitle);
        view.subtitle = view_subtitle;
    }
    if (page->subtitle_detail) {
        snprintf(view_subtitle_detail, sizeof(view_subtitle_detail), "%s", page->subtitle_detail);
        view.subtitle_detail = view_subtitle_detail;
    }
    for (unsigned i = 0; i < page->row_count; ++i) {
        if (page->rows[i].name) {
            snprintf(view_row_names[i], sizeof(view_row_names[i]), "%s", page->rows[i].name);
            view.rows[i].name = view_row_names[i];
        }
    }
}

const char *feeding_ui_type(unsigned type)
{
    assert(type < FEED_TYPE_COUNT);
    return "type";
}

const char *feeding_ui_basis(unsigned basis)
{
    assert(basis < FEED_BASIS_COUNT);
    return "basis";
}

void feeding_ui_time(char *buffer, size_t size, uint32_t time, bool with_date)
{
    movement_date_t date = movement_date_decode(time);
    if (with_date) {
        snprintf(buffer, size, "%02d/%02d %02d:%02d", date.month, date.day, date.hour, date.minute);
    } else {
        snprintf(buffer, size, "%02d:%02d", date.hour, date.minute);
    }
}

static void press(bsp_btn_t button, bool held, int64_t at)
{
    fake_now = at;
    apply_action((input_t){.button = button, .at = at}, held, at);
}

static bool send_key(input_state_t *keys, movement_idle_t *idle, movement_key_event_t event, int64_t at)
{
    fake_now = at;
    return handle_input_event(keys, idle, (input_t){.button = BSP_BTN_OK, .event = event, .at = at}, at);
}

static void enter_settings_group(settings_group_t group, int64_t at)
{
    go(PAGE_MENU, MENU_SETTINGS);
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_SETTINGS);
    for (unsigned i = 0; i < (unsigned)group; ++i) {
        press(BSP_BTN_DOWN, false, at);
    }
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_SETTINGS_GROUP && s_settings_group == group);
}

static void save_settings_from_page(int64_t at)
{
    assert(s_page == PAGE_SETTINGS_GROUP && settings_changed());
    press(BSP_BTN_OK, true, at);
    assert(s_page == PAGE_SETTINGS_EXIT && s_focus == SET_EXIT_SAVE);
    press(BSP_BTN_OK, false, at);
}

static void confirm_birth_time(int64_t at)
{
    assert(s_page == PAGE_BIRTH_CONFIRM && s_focus == BIRTH_CONFIRM_EDIT);
    press(BSP_BTN_DOWN, false, at);
    assert(s_focus == BIRTH_CONFIRM_SAVE);
    press(BSP_BTN_OK, false, at);
}

static const feeding_ui_row_t *setting_row(unsigned field)
{
    unsigned fields[SET_ITEMS];
    unsigned count = settings_fields(fields);
    for (unsigned i = 0; i < count; ++i) {
        if (fields[i] == field) {
            return &view.rows[i];
        }
    }
    return NULL;
}

static void stage_backup(const feeding_data_t *incoming)
{
    assert(portal_open);
    size_t size = feeding_backup_size(incoming);
    portal_upload = malloc(size);
    assert(portal_upload && feeding_backup_write(incoming, portal_upload, size));
    assert(feeding_backup_read(portal_upload, size, &portal_records));
    portal_event = MOVEMENT_TRANSFER_UPLOADED;
}

static void first_phone_sync_opens_birth_guide(void)
{
    int64_t at = fake_now + 1000000;
    uint32_t now;
    assert(movement_date_encode((movement_date_t){2026, 12, 8, 9, 0, 0}, &now));
    feeding_defaults(&s_data);
    s_clock_ready = false;
    open_transfer(true, PAGE_HOME, at);
    fake_now = at;
    clock_sample = (movement_clock_sample_t){now, at};
    clock_sample_pending = true;
    portal_event = MOVEMENT_TRANSFER_CLOCK_RECEIVED;
    assert(poll_transfer(at) && !portal_open && s_clock_ready);
    assert(s_page == PAGE_BIRTH_GUIDE && s_focus == BIRTH_GUIDE_EDIT);
    assert(!flash.birth_guide_done && !flash.birth.birth_day && !s_alarm.due);

    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_BIRTH && s_birth_from_guide && rows_on_page() == DATE_ITEMS);
    press(BSP_BTN_OK, true, at);
    assert(s_page == PAGE_BIRTH_GUIDE && !flash.birth_guide_done);
    press(BSP_BTN_OK, false, at);
    s_focus = DATE_SAVE;
    press(BSP_BTN_OK, false, at);
    render();
    assert(s_page == PAGE_BIRTH_CONFIRM && s_focus == BIRTH_CONFIRM_EDIT);
    assert(!strcmp(view.subtitle, "2026/12/08 09:00") && !flash.birth.birth_day);
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_BIRTH && s_focus == DATE_SAVE && !flash.birth_guide_done && !flash.birth.birth_day);
    s_date = (movement_date_t){2026, 11, 8, 9, 0, 0};
    press(BSP_BTN_OK, false, at);
    fail_save = true;
    confirm_birth_time(at);
    assert(s_page == PAGE_BIRTH_CONFIRM && s_focus == BIRTH_CONFIRM_SAVE && !flash.birth.birth_day);
    fail_save = false;
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_HOME && flash.birth_guide_done && flash.birth.birth_day);
    assert(flash.settings.enabled && !s_alarm.due && feeding_uses_powder(&flash.settings));

    s_data = flash;
    s_clock_ready = false;
    open_clock(PAGE_HOME);
    s_focus = DATE_SAVE;
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_HOME && flash.birth_guide_done);
}

static void newborn_transition(void)
{
    const int64_t second = 1000000;
    int64_t at = fake_now + second;
    uint32_t birth;
    assert(movement_date_encode((movement_date_t){2026, 12, 10, 23, 15, 0}, &birth));
    feeding_defaults(&s_data);
    assert(apply_clock((movement_clock_sample_t){birth + 30 * 60, at}, at));
    enter_settings_group(SETTINGS_FEEDING, at);
    press(BSP_BTN_OK, false, at);
    render();
    assert(s_page == PAGE_BIRTH && view.page_count == 2 && view.row_count == 7);
    assert(strcmp(view.rows[MOVEMENT_HOURS].name, "小时") == 0);
    assert(strcmp(view.rows[MOVEMENT_MINUTES].name, "分钟") == 0);
    s_date.minute = 46;
    s_focus = DATE_SAVE;
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_BIRTH && !s_birth.birth_day);
    s_date.minute = 14;
    s_focus = MOVEMENT_MINUTES;
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_UP, false, at);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_DOWN, false, at);
    press(BSP_BTN_OK, false, at);
    confirm_birth_time(at);
    assert(s_page == PAGE_SETTINGS_GROUP && feeding_birth_stamp(s_birth) == birth);
    assert(feeding_birth_stamp(flash.birth) == birth);
    render();
    assert(strcmp(setting_row(SET_BIRTH)->value, "12/10 23:15") == 0);
    assert(strcmp(setting_row(SET_AMOUNT_MODE)->value, "按龄 · 5 mL") == 0);
    assert(!settings_changed());

    int64_t midnight_at = at + 15 * 60 * second;
    assert(poll_alarm(midnight_at));
    go(PAGE_HOME, 0);
    render();
    assert(view.birth_age.time_known && view.birth_age.days == 0 && view.birth_age.minutes == 45);
    go(PAGE_REFERENCE, FEED_REF_OVERVIEW);
    render();
    assert(strcmp(view.subtitle, "0小时 45分钟") == 0 && view.guide == FEED_GUIDE_FORMULA_FIRST_DAY);

    int64_t day_one = at + (MOVEMENT_DAY - 30 * 60) * second;
    poll_alarm(day_one - second);
    go(PAGE_HOME, 0);
    press(BSP_BTN_OK, false, day_one - second);
    assert(feeding_latest(&flash)->ml == 5 && !feeding_latest(&flash)->edited_at);
    press(BSP_BTN_DOWN, false, day_one - second);
    assert(s_page == PAGE_RECORD && s_record.ml == 5);

    poll_alarm(day_one);
    go(PAGE_HOME, 0);
    render();
    assert(view.birth_age.days == 1 && view.birth_age.minutes == MOVEMENT_DAY / 60);
    go(PAGE_REFERENCE, FEED_REF_OVERVIEW);
    render();
    assert(strcmp(view.subtitle, "1日龄") == 0 && view.guide == FEED_GUIDE_FORMULA_SECOND_DAY);
    enter_settings_group(SETTINGS_FEEDING, day_one);
    render();
    assert(strcmp(setting_row(SET_AMOUNT_MODE)->value, "按龄 · 10 mL") == 0);
    go(PAGE_HOME, 0);
    poll_alarm(day_one + 60 * second);
    press(BSP_BTN_OK, false, day_one + 60 * second);
    assert(flash.count == 2 && feeding_latest(&flash)->ml == 10 && !feeding_latest(&flash)->edited_at);

    s_data.birth.interval_mode = FEED_INTERVAL_AUTO_FORMULA;
    s_data.settings.enabled = 1;
    int64_t day_three = day_one + 2 * MOVEMENT_DAY * second;
    poll_alarm(day_three - second);
    rebase_alarm(day_three - second);
    assert(s_alarm_interval == 120);
    assert(next_wait(MOVEMENT_SCREEN_OFF, day_three - second) == 1001);
    press(BSP_BTN_OK, false, day_three - second);
    assert(s_alarm.armed);
    uint32_t scheduled_due = s_alarm.due;
    assert(poll_alarm(day_three) && s_alarm_interval == 0);
    assert(s_alarm.due == scheduled_due && s_alarm.armed);
    unsigned tones = tone_count;
    int64_t due = day_three + ((int64_t)scheduled_due - s_now) * second;
    assert(poll_alarm(due) && s_attention && tone_count == tones + 1);
    acknowledge();
    press(BSP_BTN_OK, false, due);
    assert(!s_alarm.due && !s_alarm.armed);
    enter_settings_group(SETTINGS_REMINDER, due);
    s_focus = SET_FALLBACK;
    press(BSP_BTN_OK, false, due);
    press(BSP_BTN_DOWN, false, due);
    assert(s_focus == SET_INTERVAL);
    press(BSP_BTN_OK, false, due);
    press(BSP_BTN_DOWN, true, due);
    press(BSP_BTN_OK, false, due);
    render();
    assert(strcmp(setting_row(SET_ACTIVE_INTERVAL)->value, "备用 · 170 分钟") == 0);
    save_settings_from_page(due);
    assert(flash.settings.use_fixed_fallback && s_alarm.due == s_now + 170 * 60 && s_alarm.armed);
}

static void record_confirmation(void)
{
    int64_t at = fake_now + 1000000;
    uint32_t stamp;
    assert(movement_date_encode((movement_date_t){2026, 12, 12, 9, 0, 0}, &stamp));
    feeding_defaults(&s_data);
    s_data.settings.pattern = FEED_PATTERN_MIXED;
    s_data.settings.default_ml = 120;
    assert(apply_clock((movement_clock_sample_t){stamp, at}, at));
    go(PAGE_HOME, 0);
    press(BSP_BTN_OK, false, at);
    open_history(true);
    render();
    assert(view.row_count == 1 && !strcmp(view.rows[0].name, "09:00"));
    assert(view.rows[0].needs_review && view.rows[0].status == FEED_ROW_UNEDITED);
    press(BSP_BTN_OK, false, at);
    render();
    assert(!strcmp(view.rows[RECORD_TYPE].value, "type") && !strcmp(view.rows[RECORD_AMOUNT].value, "120 mL"));
    assert(!strcmp(view.rows[RECORD_SAVE].name, "确认并保存"));
    s_focus = RECORD_SAVE;
    press(BSP_BTN_OK, false, at);
    const unsigned confirmed = FEED_RECORD_DEFAULTS | FEED_RECORD_TYPE_CONFIRMED | FEED_RECORD_AMOUNT_CONFIRMED;
    assert(feeding_latest(&flash)->flags == confirmed && !feeding_latest(&flash)->edited_at);
    render();
    assert(!view.rows[0].needs_review && view.rows[0].status == FEED_ROW_UNEDITED);

    press(BSP_BTN_OK, false, at);
    s_focus = RECORD_TIME;
    press(BSP_BTN_OK, false, at);
    s_date = movement_date_decode(stamp - 60);
    s_focus = DATE_SAVE;
    press(BSP_BTN_OK, false, at);
    s_focus = RECORD_SAVE;
    press(BSP_BTN_OK, false, at);
    assert(feeding_latest(&flash)->stamp == stamp - 60 && feeding_latest(&flash)->edited_at == stamp + 1);
    assert(feeding_latest(&flash)->flags == confirmed);
    render();
    assert(!view.rows[0].needs_review && view.rows[0].status == FEED_ROW_EDITED);
}

static void edit_after_clock_setup(void)
{
    const int64_t second = 1000000;
    int64_t at = fake_now + second;
    uint32_t stamp;
    assert(movement_date_encode((movement_date_t){2026, 12, 12, 9, 0, 0}, &stamp));
    feeding_defaults(&s_data);
    s_data.birth_guide_done = 1;
    s_data.settings.pattern = FEED_PATTERN_MIXED;
    s_data.settings.default_ml = 120;
    assert(apply_clock((movement_clock_sample_t){stamp, at}, at));
    go(PAGE_HOME, 0);
    press(BSP_BTN_OK, false, at);
    assert(flash.count == 1 && feeding_latest(&flash)->type == FEED_TYPE_MIXED);
    assert(feeding_latest(&flash)->ml == 120 && !feeding_latest(&flash)->edited_at);
    open_history(true);
    render();
    assert(view.row_count == 1 && view.rows[0].status == FEED_ROW_UNEDITED);
    open_record(feeding_latest(&s_data), true);
    s_focus = RECORD_AMOUNT;
    press(BSP_BTN_OK, false, at);
    for (unsigned i = 0; i < 5; ++i) {
        press(BSP_BTN_DOWN, false, at);
    }
    press(BSP_BTN_OK, false, at);
    s_focus = RECORD_SAVE;
    s_clock_ready = false;
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_CLOCK && feeding_latest(&flash)->ml == 120);
    s_date = movement_date_decode(stamp + 60);
    s_focus = DATE_SAVE;
    press(BSP_BTN_OK, false, at + 60 * second);
    assert(s_page == PAGE_RECORD && s_focus == RECORD_SAVE && s_record.ml == 115);
    press(BSP_BTN_OK, false, at + 60 * second);
    assert(s_page == PAGE_HOME && feeding_latest(&flash)->ml == 115);
    assert(feeding_latest(&flash)->edited_at == stamp + 61);
    assert(feeding_latest(&flash)->flags ==
           (FEED_RECORD_DEFAULTS | FEED_RECORD_TYPE_CONFIRMED | FEED_RECORD_AMOUNT_CONFIRMED));
    open_history(true);
    render();
    assert(view.row_count == 1 && view.rows[0].status == FEED_ROW_EDITED);
}

static void unified_feeding_settings(void)
{
    int64_t at = fake_now + 1000000;
    uint32_t born, now;
    assert(movement_date_encode((movement_date_t){2026, 11, 12, 8, 0, 0}, &born));
    assert(movement_date_encode((movement_date_t){2026, 12, 12, 9, 0, 0}, &now));
    feeding_defaults(&s_data);
    s_data.birth = (feeding_birth_settings_t){
        .birth_day = born / MOVEMENT_DAY + 1, .birth_minute = 8 * 60 + 1,
        .interval_mode = FEED_INTERVAL_LEGACY_PLAN,
    };
    s_data.settings.enabled = 1;
    s_data.settings.pattern = FEED_PATTERN_FORMULA;
    s_data.settings.formula_type = FEED_TYPE_POWDER;
    s_data.plans[0] = (feeding_plan_t){
        .from_month = 1, .through_month = 3, .type = FEED_TYPE_POWDER, .status = FEED_PLAN_VERIFIED,
        .min_ml = 95, .max_ml = 120, .interval_units = 42, .reference = "OLD-PLAN",
    };
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = now - 300, .ml = 110}));
    assert(apply_clock((movement_clock_sample_t){now, at}, at));
    go(PAGE_HOME, 0);
    render();
    assert(s_page == PAGE_HOME && !s_alarm.due && strcmp(view.interval_hint, "请重选提醒间隔") == 0);
    go(PAGE_MENU, MENU_REFERENCE);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_DOWN, false, at);
    render();
    assert(view.reference_page == FEED_REF_PREPARATION && view.page_count == 3 && !view.preparation);

    enter_settings_group(SETTINGS_REMINDER, at);
    s_focus = SET_INTERVAL_MODE;
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_UP, false, at);
    press(BSP_BTN_OK, false, at);
    render();
    assert(strcmp(setting_row(SET_ACTIVE_INTERVAL)->value, "按龄 · 180 分钟") == 0);
    assert(!setting_row(SET_FIRST));
    save_settings_from_page(at);
    enter_settings_group(SETTINGS_FEEDING, at);
    render();
    assert(strcmp(setting_row(SET_AMOUNT_MODE)->value, "按龄 · 90 mL") == 0);
    s_focus = SET_PREPARATION;
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_PREPARATION && s_focus == PREP_WATER);
    press(BSP_BTN_OK, false, at);
    for (unsigned i = 0; i < 7; ++i) {
        press(BSP_BTN_UP, true, at);
    }
    press(BSP_BTN_OK, false, at);
    assert(s_focus == PREP_SAVE);
    press(BSP_BTN_UP, false, at);
    assert(s_focus == PREP_BASIS);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_UP, false, at);
    press(BSP_BTN_OK, false, at);
    assert(s_focus == PREP_SAVE && !flash.preparation_configured);
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_SETTINGS_GROUP && flash.preparation_configured);
    assert(saved_preparation()->status == FEED_PLAN_VERIFIED && !saved_preparation()->reference[0]);
    return_home(at);
    assert(s_page == PAGE_HOME);
    assert(flash.count == 1 && flash.plans[0].min_ml == 95);
    assert(s_alarm.due == now - 300 + 180 * 60);
    press(BSP_BTN_OK, false, at);
    assert(flash.count == 2 && feeding_latest(&flash)->ml == 90);
    go(PAGE_MENU, MENU_REFERENCE);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_DOWN, false, at);
    render();
    assert(view.reference_page == FEED_REF_PREPARATION && view.preparation->water_c == 70);
}

static void preparation_saves_without_clock_or_parent_save(void)
{
    int64_t at = fake_now + 1000000;
    feeding_defaults(&s_data);
    s_clock_ready = false;
    s_data.settings.pattern = FEED_PATTERN_FORMULA;
    s_data.settings.formula_type = FEED_TYPE_POWDER;
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = 300, .ml = 55}));
    flash = s_data;

    enter_settings_group(SETTINGS_FEEDING, at);
    s_focus = SET_AMOUNT_MODE;
    press(BSP_BTN_OK, false, at);
    assert(s_use_fixed_ml && !s_settings.default_ml && settings_changed());
    s_focus = SET_PREPARATION;
    press(BSP_BTN_OK, false, at);
    render();
    assert(view.row_count == 3 && !strcmp(view.rows[PREP_BASIS].value, "仅保存温度"));
    press(BSP_BTN_DOWN, false, at);
    press(BSP_BTN_DOWN, false, at);
    press(BSP_BTN_OK, false, at);
    assert(s_focus == PREP_WATER && !flash.preparation_configured);

    press(BSP_BTN_OK, false, at);
    for (unsigned i = 0; i < 4; ++i) {
        press(BSP_BTN_UP, true, at);
    }
    press(BSP_BTN_OK, false, at);
    fail_save = true;
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_PREPARATION && s_focus == PREP_SAVE && s_preparation_water_c == 40);
    assert(!saved_preparation() && !flash.preparation_configured);
    fail_save = false;
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_SETTINGS_GROUP && s_focus == SET_PREPARATION);
    assert(!strcmp(s_notice, "温度已保存") && settings_changed());
    assert(flash.count == 1 && flash.preparation_configured && !flash.settings.default_ml);
    assert(saved_preparation()->water_c == 40 && saved_preparation()->status == FEED_PLAN_PENDING);
    render();
    assert(!strcmp(setting_row(SET_PREPARATION)->value, "40 °C · 已保存"));

    return_home(at);
    s_focus = SET_EXIT_DISCARD;
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_HOME && flash.preparation_configured);
    go(PAGE_REFERENCE, FEED_REF_PREPARATION);
    render();
    assert(view.preparation_saved && !view.preparation);

    s_data = flash;
    enter_settings_group(SETTINGS_FEEDING, at);
    s_focus = SET_PREPARATION;
    press(BSP_BTN_OK, false, at);
    assert(s_preparation_water_c == 40 && rows_on_page() == 4);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_UP, false, at);
    press(BSP_BTN_OK, true, at);
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_PREPARATION && s_preparation_water_c == 40);

    press(BSP_BTN_DOWN, false, at);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_UP, false, at);
    press(BSP_BTN_UP, false, at);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_OK, false, at);
    assert(saved_preparation()->basis == FEED_BASIS_CDC && !s_clock_ready);

    uint32_t born, threshold;
    assert(movement_date_encode((movement_date_t){2026, 10, 8, 9, 0, 0}, &born));
    assert(movement_date_encode((movement_date_t){2026, 12, 8, 9, 0, 0}, &threshold));
    s_data.birth.birth_day = born / MOVEMENT_DAY + 1;
    s_data.birth.birth_minute = 9 * 60 + 1;
    assert(apply_clock((movement_clock_sample_t){threshold - 1, at}, at));
    go(PAGE_REFERENCE, FEED_REF_PREPARATION);
    render();
    assert(view.preparation_saved && !view.preparation);
    at += 1000000;
    assert(apply_clock((movement_clock_sample_t){threshold, at}, at));
    render();
    assert(view.preparation && view.preparation->water_c == 40);
    assert(flash.count == 1 && feeding_latest(&flash)->ml == 55);

    enter_settings_group(SETTINGS_FEEDING, at);
    s_focus = SET_PREPARATION;
    press(BSP_BTN_OK, false, at);
    s_focus = PREP_CLEAR;
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_SETTINGS_GROUP && !flash.preparation_configured && flash.count == 1);
}

static void alarm_key_flow_at_home(void)
{
    const int64_t second = 1000000;
    int64_t at = fake_now + second;
    uint32_t stamp;
    assert(movement_date_encode((movement_date_t){2026, 12, 13, 9, 0, 0}, &stamp));
    feeding_defaults(&s_data);
    s_data.settings.enabled = 1;
    s_data.settings.first_at = stamp + 300;
    assert(apply_clock((movement_clock_sample_t){stamp, at}, at));
    go(PAGE_HOME, 0);

    input_state_t keys = {0};
    movement_idle_t idle = {.last_input_us = at};
    int64_t due = at + 300 * second;
    movement_idle_update(&idle, due);
    assert(idle.screen == MOVEMENT_SCREEN_OFF);
    unsigned tones = tone_count, stops = stop_requests, records = confirmations;
    assert(poll_alarm(due) && s_attention && tone_count == tones + 1);
    assert(send_key(&keys, &idle, MOVEMENT_KEY_PRESS, due));
    assert(!s_attention && idle.screen == MOVEMENT_SCREEN_BRIGHT && stop_requests == stops + 1);
    assert(!flash.count && confirmations == records);
    assert(!send_key(&keys, &idle, MOVEMENT_KEY_LONG, due + 500000));
    assert(!send_key(&keys, &idle, MOVEMENT_KEY_RELEASE, due + 2 * second));
    assert(!flash.count && confirmations == records);

    assert(!send_key(&keys, &idle, MOVEMENT_KEY_PRESS, due + 2 * second + 100000));
    assert(send_key(&keys, &idle, MOVEMENT_KEY_RELEASE, due + 2 * second + 200000));
    assert(flash.count == 1 && confirmations == records + 1 && s_page == PAGE_HOME);
    assert(feeding_latest(&flash)->stamp == stamp + 302 && flash.settings.enabled);
    assert(s_alarm.armed && s_alarm.due == stamp + 302 + 180 * 60 && s_quick_fill_id);
}

static void alarm_key_flow_while_editing(bool retry)
{
    const int64_t second = 1000000;
    int64_t at = fake_now + second;
    uint32_t stamp;
    assert(movement_date_encode((movement_date_t){2026, 12, 13, 12, 0, 0}, &stamp));
    feeding_defaults(&s_data);
    s_data.settings.enabled = 1;
    s_data.settings.interval_min = 5;
    s_data.settings.default_ml = 120;
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = stamp, .ml = 100}));
    assert(apply_clock((movement_clock_sample_t){stamp, at}, at));
    const feeding_record_t *original = feeding_latest(&flash);
    uint64_t original_id = original->id;
    open_record(original, true);
    s_focus = RECORD_AMOUNT;
    s_editing = true;
    s_record.ml = 95;

    int64_t due = at + 300 * second;
    input_state_t keys = {0};
    movement_idle_t idle = {.last_input_us = due - 100000};
    // The alarm may become due after the first button is already down.
    assert(!send_key(&keys, &idle, MOVEMENT_KEY_PRESS, due - 100000));
    assert(poll_alarm(due) && s_attention);
    unsigned stops = stop_requests, records = confirmations;
    assert(send_key(&keys, &idle, MOVEMENT_KEY_RELEASE, due + 100000));
    assert(!s_attention && stop_requests == stops + 1 && flash.count == 1);
    render();
    assert(view.alarm_prompt == FEED_ALARM_PROMPT_RECORD);
    assert(s_page == PAGE_RECORD && s_editing && s_record.ml == 95);

    fail_save = retry;
    assert(!send_key(&keys, &idle, MOVEMENT_KEY_PRESS, due + second));
    assert(send_key(&keys, &idle, MOVEMENT_KEY_RELEASE, due + second + 100000));
    if (retry) {
        assert(flash.count == 1 && confirmations == records);
        assert(s_alarm_prompt == FEED_ALARM_PROMPT_RETRY && s_alarm_record.stamp == stamp + 301);
        fail_save = false;
        assert(!send_key(&keys, &idle, MOVEMENT_KEY_PRESS, due + 3 * second));
        assert(send_key(&keys, &idle, MOVEMENT_KEY_RELEASE, due + 3 * second + 100000));
    }
    assert(flash.count == 2 && confirmations == records + 1 && s_alarm_prompt == FEED_ALARM_PROMPT_NONE);
    assert(feeding_latest(&flash)->stamp == stamp + 301 && feeding_latest(&flash)->ml == 120);
    assert(s_page == PAGE_RECORD && s_focus == RECORD_AMOUNT && s_editing);
    assert(s_record.id == original_id && s_record.ml == 95);
    assert(feeding_find_record(&flash, original_id, NULL)->ml == 100);
}

int main(void)
{
    const int64_t second = 1000000;
    const int64_t start = 15 * second;
    uint32_t initial;
    assert(movement_date_encode((movement_date_t){2026, 12, 6, 23, 58, 0}, &initial));
    feeding_defaults(&s_data);
    press(BSP_BTN_OK, false, start);
    render();
    assert(s_page == PAGE_HOME && !view.storage_ready && !s_data.count);
    s_storage = true;
    press(BSP_BTN_OK, false, start);
    assert(s_page == PAGE_CLOCK && !s_data.count);
    s_date = movement_date_decode(initial);
    s_focus = DATE_SAVE;
    press(BSP_BTN_OK, false, start);
    assert(s_clock_ready && s_page == PAGE_BIRTH_GUIDE && !s_data.count);
    assert(s_data.settings.enabled && !s_alarm.armed && !s_alarm.due);
    render();
    assert(strstr(view.subtitle, "月龄") && strstr(view.subtitle_detail, "默认奶量"));
    press(BSP_BTN_DOWN, false, start);
    assert(s_focus == BIRTH_GUIDE_LATER);
    fail_save = true;
    press(BSP_BTN_OK, false, start);
    assert(s_page == PAGE_BIRTH_GUIDE && !flash.birth_guide_done);
    fail_save = false;
    press(BSP_BTN_OK, false, start);
    assert(s_page == PAGE_HOME && flash.birth_guide_done && !flash.birth.birth_day);
    render();
    assert(!view.birth_age.known);
    s_data.settings.interval_min = 5;

    // A short press writes immediately. A failed write retains its original time for retry.
    fail_save = true;
    press(BSP_BTN_OK, false, start);
    assert(s_page == PAGE_RETRY && s_focus == 0 && !s_data.count && !confirmations);
    assert(s_new_record.stamp == initial);
    fail_save = false;
    press(BSP_BTN_OK, false, start + second);
    assert(s_page == PAGE_HOME && s_data.count == 1 && confirmations == 1 && !rejections);
    const feeding_record_t *record = feeding_record_at(&s_data, 0);
    assert(record->stamp == initial && !record->ml && record->type == FEED_TYPE_POWDER);
    assert(s_alarm.armed && s_alarm.due == initial + 5 * 60);
    poll_alarm(start + second);
    render();
    assert(view.kind == FEED_UI_HOME && view.latest == initial && view.alarm == FEED_ALARM_WAITING);
    assert(view.storage_ready && !view.latest_ml && view.quick_fill && strcmp(view.notice, "已记一笔") == 0);
    assert(view.today_count == 1 && view.record_wait == 59);

    int64_t fill_deadline = s_quick_fill_until;
    press(BSP_BTN_OK, false, start + second);
    assert(s_data.count == 1 && flash.count == 1 && confirmations == 1 && rejections == 1);
    assert(s_alarm.due == initial + 5 * 60 && strcmp(s_notice, "本次未记") == 0);
    render();
    assert(view.today_count == 1 && view.record_wait == 59 && view.quick_fill);
    assert(s_quick_fill_until == fill_deadline && s_notice_until < fill_deadline);

    // The rejection message expires before the original quick-fill shortcut.
    int64_t edit_at = start + 5 * second;
    assert(expire_feedback(edit_at) && !s_notice && s_quick_fill_id);
    press(BSP_BTN_DOWN, false, edit_at);
    assert(s_page == PAGE_RECORD && s_record_from_home && s_record.id == record->id);
    press(BSP_BTN_OK, false, edit_at);
    press(BSP_BTN_UP, false, edit_at);
    press(BSP_BTN_OK, false, edit_at);
    press(BSP_BTN_DOWN, false, edit_at);
    press(BSP_BTN_OK, false, edit_at);
    press(BSP_BTN_UP, true, edit_at);
    press(BSP_BTN_OK, false, edit_at);
    press(BSP_BTN_DOWN, false, edit_at);
    press(BSP_BTN_DOWN, false, edit_at);
    press(BSP_BTN_OK, false, edit_at);
    assert(s_page == PAGE_HOME);
    press(BSP_BTN_DOWN, false, edit_at);
    assert(s_page == PAGE_HISTORY && s_data.count == 1 && confirmations == 1);
    assert(feeding_record_at(&s_data, 0)->ml == 10 && feeding_record_at(&s_data, 0)->type == FEED_TYPE_LIQUID);
    assert(feeding_record_at(&s_data, 0)->edited_at == initial + 6);
    render();
    assert(view.row_count == 1 && strstr(view.rows[0].value, "10 mL"));

    return_home(start + 59 * second);
    poll_alarm(start + 59 * second);
    render();
    assert(view.record_wait == 1 && view.today_count == 1);
    poll_alarm(start + 60 * second);
    render();
    assert(view.record_wait == 0 && view.today_count == 1);

    // The app selects a deadline wait even after the screen goes off.
    int64_t deadline = start + 300 * second;
    assert(next_wait(MOVEMENT_SCREEN_OFF, deadline - 2 * second) == 2001);
    assert(poll_alarm(deadline - second) && tone_count == 0); // Day rolled over.
    fail_save = true;
    assert(poll_alarm(deadline) && tone_count == 0 && s_alarm.armed);
    assert(!poll_alarm(deadline + 1) && s_alarm.armed);
    fail_save = false;
    assert(poll_alarm(deadline + second) && tone_count == 1 && tone_volume == s_data.settings.volume);
    assert(!poll_alarm(deadline + 2 * second) && tone_count == 1 && s_attention);
    acknowledge();
    assert(!s_attention);

    // Startup keeps stored data and requires the clock to be confirmed again.
    s_data = flash;
    s_clock_ready = false;
    rebase_alarm(deadline + second);
    assert(!s_alarm.due && !s_alarm.armed &&
           next_wait(MOVEMENT_SCREEN_OFF, deadline + second) == portMAX_DELAY);
    s_clock_ready = true;
    rebase_alarm(start + second);
    assert(s_alarm.due == initial + 300 && !s_alarm.armed);
    assert(!poll_alarm(deadline + 10 * second) && tone_count == 1);
    go(PAGE_HOME, 0);
    render();
    assert(view.alarm == FEED_ALARM_DUE && view.has_latest && view.latest_ml == 10);

    // Save one more feed with a muted reminder, then undo it.
    s_data.settings.volume = 0;
    press(BSP_BTN_OK, false, deadline + 10 * second);
    assert(s_data.count == 2 && s_alarm.armed && confirmations == 2);
    assert(poll_alarm(deadline + 310 * second) && s_attention && tone_count == 1);
    acknowledge();
    press(BSP_BTN_OK, true, deadline + 310 * second);
    assert(s_page == PAGE_MENU && s_focus == MENU_UNDO);
    press(BSP_BTN_OK, false, deadline + 310 * second);
    assert(s_page == PAGE_UNDO && s_data.count == 2);
    press(BSP_BTN_OK, false, deadline + 310 * second);
    assert(s_page == PAGE_HOME && s_data.count == 1 && s_alarm.due == initial + 300);
    // Wi-Fi boot sync applies the browser clock, then returns to the app.
    fake_now = deadline + 311 * second;
    s_clock_ready = false;
    open_transfer(true, PAGE_HOME, fake_now);
    assert(s_page == PAGE_TRANSFER && portal_open && !s_wifi_password[0]);
    clock_sample = (movement_clock_sample_t){initial + 900, fake_now};
    clock_sample_pending = true;
    portal_event = MOVEMENT_TRANSFER_CLOCK_RECEIVED;
    assert(poll_transfer(fake_now) && !portal_open && s_page == PAGE_HOME && s_clock_ready);
    assert(s_now == initial + 900 && flash.clock_seed == s_now && s_data.count == 1);

    // The menu wraps from Undo to Settings. Leaving an unsaved draft asks what to do.
    press(BSP_BTN_OK, true, fake_now);
    press(BSP_BTN_UP, false, fake_now);
    assert(s_focus == MENU_SETTINGS);
    press(BSP_BTN_OK, false, fake_now);
    assert(s_page == PAGE_SETTINGS && s_focus == SETTINGS_FEEDING);
    press(BSP_BTN_UP, false, fake_now);
    assert(s_focus == SETTINGS_DEVICE);
    press(BSP_BTN_OK, false, fake_now);
    s_focus = SET_THEME;
    press(BSP_BTN_OK, false, fake_now);
    render();
    assert(view.dark && !s_data.settings.dark);
    assert(setting_row(SET_THEME)->status == FEED_ROW_NO_STATUS);
    return_home(fake_now);
    assert(s_page == PAGE_SETTINGS_EXIT && s_focus == SET_EXIT_SAVE);
    press(BSP_BTN_DOWN, false, fake_now);
    press(BSP_BTN_OK, false, fake_now);
    assert(s_page == PAGE_SETTINGS_GROUP && s_focus == SET_THEME && s_settings.dark);
    return_home(fake_now);
    press(BSP_BTN_DOWN, false, fake_now);
    press(BSP_BTN_DOWN, false, fake_now);
    press(BSP_BTN_OK, false, fake_now);
    render();
    assert(s_page == PAGE_HOME && !view.dark);

    // Backups are password-protected. Upload is staged until physically confirmed.
    enter_settings_group(SETTINGS_DEVICE, fake_now);
    s_focus = SET_BACKUP;
    press(BSP_BTN_OK, false, fake_now);
    assert(portal_open && s_wifi_password[0]);
    feeding_data_t incoming;
    feeding_defaults(&incoming);
    incoming.next_id = 100;
    assert(feeding_append(&incoming, *feeding_record_at(&s_data, 0)));
    assert(feeding_append(&incoming, (feeding_record_t){.stamp = initial + 60, .ml = 80, .type = FEED_TYPE_POWDER}));
    stage_backup(&incoming);
    assert(poll_transfer(fake_now) && !portal_open && s_page == PAGE_IMPORT);
    assert(s_data.count == 1 && s_import_report.additions == 1 && s_import_report.retained == 1);
    press(BSP_BTN_OK, false, fake_now);
    assert(s_page == PAGE_SETTINGS_GROUP && s_focus == SET_BACKUP && flash.count == 2);
    assert(feeding_record_at(&s_data, 0)->ml == 80);
    // The week opens hourly counts. Today's shortcut preserves the direct editing entry.
    return_home(fake_now);
    press(BSP_BTN_UP, false, fake_now);
    assert(s_page == PAGE_WEEK);
    press(BSP_BTN_UP, false, fake_now);
    int selected = s_week_day;
    press(BSP_BTN_OK, false, fake_now);
    render();
    assert(s_page == PAGE_HOURS && s_hours_day == selected && view.kind == FEED_UI_HOURS);
    assert(view.hours.total == 2 && view.hours.peak_hour == 23);
    press(BSP_BTN_OK, false, fake_now);
    assert(s_page == PAGE_HISTORY && s_history_day == selected && !s_history_follow_today);
    press(BSP_BTN_OK, true, fake_now);
    assert(s_page == PAGE_HOURS && s_hours_day == selected);
    press(BSP_BTN_OK, true, fake_now);
    assert(s_page == PAGE_WEEK && s_week_day == selected);

    return_home(fake_now);
    press(BSP_BTN_DOWN, false, fake_now);
    assert(s_page == PAGE_HISTORY && s_history_follow_today);
    press(BSP_BTN_UP, true, fake_now);
    render();
    assert(s_page == PAGE_HISTORY && s_history_day == selected && !s_history_follow_today && view.row_count == 2);
    assert(strstr(view.subtitle, "已确认 10 mL") && strstr(view.subtitle_detail, "待确认 80 mL"));
    press(BSP_BTN_DOWN, true, fake_now);
    render();
    assert(s_page == PAGE_HISTORY && s_history_follow_today && s_history_day == today_day() && !view.row_count);
    enter_settings_group(SETTINGS_DEVICE, fake_now);
    s_focus = SET_RECORD_SOUND;
    press(BSP_BTN_OK, false, fake_now);
    save_settings_from_page(fake_now);
    assert(flash.record_silent && s_data.record_silent);
    return_home(fake_now);
    press(BSP_BTN_OK, false, fake_now);
    assert(s_data.count == 3 && confirmations == 2);
    press(BSP_BTN_OK, false, fake_now);
    render();
    assert(s_data.count == 3 && confirmations == 2 && rejections == 1 && view.record_wait == 60);
    enter_settings_group(SETTINGS_DEVICE, fake_now);
    s_focus = SET_RECORD_GUARD;
    press(BSP_BTN_OK, false, fake_now);
    save_settings_from_page(fake_now);
    assert(flash.record_guard_disabled && s_data.record_guard_disabled);
    return_home(fake_now);
    press(BSP_BTN_OK, false, fake_now);
    assert(s_data.count == 4 && confirmations == 2 && rejections == 1);
    render();
    assert(view.record_wait == 0 && view.today_count == 2);
    go(PAGE_MENU, MENU_REFERENCE);
    press(BSP_BTN_OK, false, fake_now);
    render();
    assert(view.kind == FEED_UI_REFERENCE && view.reference_page == FEED_REF_OVERVIEW);
    assert(view.page_number == 1 && view.page_count == 3 && view.powdered);
    press(BSP_BTN_DOWN, false, fake_now);
    render();
    assert(view.reference_page == FEED_REF_PREPARATION && view.page_number == 2);
    press(BSP_BTN_DOWN, false, fake_now);
    render();
    assert(view.reference_page == FEED_REF_NOTES && view.page_number == 3);
    press(BSP_BTN_OK, false, fake_now);
    render();
    assert(view.reference_page == FEED_REF_OVERVIEW && view.page_number == 1 && view.page_count == 3);

    // Only multi-page lists show a page marker.
    go(PAGE_MENU, MENU_UNDO);
    render();
    assert(view.row_count == 3 && !view.page_count);
    press(BSP_BTN_UP, false, fake_now);
    render();
    assert(s_focus == MENU_SETTINGS && !view.page_count);
    enter_settings_group(SETTINGS_DEVICE, fake_now);
    s_focus = SET_RECORD_GUARD;
    render();
    assert(view.page_number == 2 && view.page_count == 2);
    s_focus = SET_CLEAR_RECORDS;
    render();
    assert(view.page_number == 2 && view.page_count == 2 && view.row_count == 7);
    enter_settings_group(SETTINGS_REMINDER, fake_now);
    s_focus = SET_VOLUME;
    press(BSP_BTN_OK, false, fake_now);
    press(BSP_BTN_UP, false, fake_now);
    press(BSP_BTN_OK, false, fake_now);
    render();
    assert(view.row_count == 4 && !view.page_count);
    assert(!strcmp(view.footer, "长按中键 保存或返回") && !flash.settings.volume);
    press(BSP_BTN_OK, true, fake_now);
    assert(s_page == PAGE_SETTINGS_EXIT && s_focus == SET_EXIT_SAVE);
    press(BSP_BTN_DOWN, false, fake_now);
    press(BSP_BTN_DOWN, false, fake_now);
    press(BSP_BTN_OK, false, fake_now);
    assert(s_page == PAGE_SETTINGS && !flash.settings.volume);

    // A partial final history page still counts its earlier rows.
    for (unsigned i = 0; i < 3; ++i) {
        assert(feeding_append(&s_data, (feeding_record_t){.stamp = s_now - i}));
    }
    open_history(true);
    render();
    assert(view.row_count == 4 && view.page_number == 1 && view.page_count == 2);
    for (unsigned i = 0; i < 4; ++i) {
        press(BSP_BTN_DOWN, false, fake_now);
    }
    render();
    assert(view.row_count == 1 && view.focus == 0 && view.page_number == 2 && view.page_count == 2);
    press(BSP_BTN_UP, false, fake_now);
    render();
    assert(view.row_count == 4 && view.focus == 3 && view.page_number == 1);

    // Seven-day browsing includes a short last page and future-dated records.
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = s_now - 7 * MOVEMENT_DAY}));
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = s_now + 8 * MOVEMENT_DAY}));
    return_home(fake_now);
    press(BSP_BTN_UP, false, fake_now);
    render();
    assert(view.page_number == 3 && view.page_count == 4);
    press(BSP_BTN_UP, true, fake_now);
    render();
    assert(view.page_number == 4 && view.page_count == 4);
    press(BSP_BTN_DOWN, true, fake_now);
    press(BSP_BTN_DOWN, true, fake_now);
    render();
    assert(view.page_number == 2 && view.page_count == 4);
    press(BSP_BTN_DOWN, false, fake_now);
    render();
    assert(view.page_number == 1 && view.page_count == 4);

    // Age is unavailable before a birth date is saved.
    go(PAGE_REFERENCE, FEED_REF_OVERVIEW);
    render();
    assert(!view.reference_age_known && !view.preparation);

    uint32_t before_month_one;
    assert(movement_date_encode((movement_date_t){2026, 12, 7, 23, 30, 0}, &before_month_one));
    assert(apply_clock((movement_clock_sample_t){before_month_one, fake_now}, fake_now));
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = before_month_one}));
    enter_settings_group(SETTINGS_FEEDING, fake_now);
    press(BSP_BTN_OK, false, fake_now);
    assert(s_page == PAGE_BIRTH);
    s_date = (movement_date_t){2026, 12, 8, 0, 0, 0};
    s_focus = DATE_SAVE;
    press(BSP_BTN_OK, false, fake_now);
    assert(s_page == PAGE_BIRTH && !s_birth.birth_day);
    s_date = (movement_date_t){2026, 11, 8, 0, 0, 0};
    press(BSP_BTN_OK, false, fake_now);
    confirm_birth_time(fake_now);
    assert(s_page == PAGE_SETTINGS_GROUP && s_birth.birth_day && flash.birth.birth_day);
    render();
    assert(strcmp(setting_row(SET_PATTERN)->name, "常用喂养方式") == 0);
    assert(strcmp(setting_row(SET_BIRTH)->value, "11/08 00:00") == 0);
    assert(strcmp(setting_row(SET_PATTERN)->value, "纯配方") == 0);
    assert(s_settings.formula_type == FEED_TYPE_POWDER);
    assert(strcmp(setting_row(SET_AMOUNT_MODE)->value, "按龄 · 暂留空") == 0);
    assert(!setting_row(SET_DEFAULT_ML));
    enter_settings_group(SETTINGS_REMINDER, fake_now);
    s_focus = SET_INTERVAL_MODE;
    press(BSP_BTN_OK, false, fake_now);
    press(BSP_BTN_UP, false, fake_now);
    press(BSP_BTN_OK, false, fake_now);
    render();
    assert(!strcmp(view.subtitle, "修改待保存") && !strcmp(view.subtitle_detail, "当前年龄无自动间隔"));
    assert(!strcmp(view.footer, "长按中键 保存或返回"));
    assert(!strcmp(setting_row(SET_INTERVAL_MODE)->value, "按龄"));
    return_home(fake_now);
    assert(s_page == PAGE_SETTINGS_EXIT && s_focus == SET_EXIT_SAVE);
    fail_save = true;
    press(BSP_BTN_OK, false, fake_now);
    assert(s_page == PAGE_SETTINGS_EXIT && flash.birth.interval_mode == FEED_INTERVAL_MANUAL);
    fail_save = false;
    press(BSP_BTN_OK, false, fake_now);
    assert(s_page == PAGE_HOME);
    assert(flash.birth.birth_minute == 1);
    assert(flash.settings.birth_defaults_set && flash.settings.formula_type == FEED_TYPE_POWDER);
    assert(flash.birth.interval_mode == FEED_INTERVAL_AUTO_FORMULA);
    assert(!s_alarm.armed && !s_alarm.due);
    render();
    assert(view.interval_hint);
    assert(view.birth_age.known && view.birth_age.months == 0 && view.birth_age.days == 29);
    go(PAGE_REFERENCE, FEED_REF_OVERVIEW);
    render();
    assert(view.reference_age_known && view.reference_month == 0);
    go(PAGE_HOME, 0);
    s_clock_ready = false;
    render();
    assert(!view.birth_age.known);
    s_clock_ready = true;

    int64_t midnight_at = fake_now + 1800 * second;
    assert(next_wait(MOVEMENT_SCREEN_OFF, midnight_at - second) == 1001);
    assert(poll_alarm(midnight_at));
    assert(s_alarm_interval == 180 && !s_alarm.armed && !s_alarm.due);
    render();
    assert(view.birth_age.known && view.birth_age.months == 1 && view.birth_age.days == 30);
    press(BSP_BTN_OK, false, midnight_at);
    assert(s_alarm.armed && s_alarm.due == s_now + 3 * MOVEMENT_HOUR);
    go(PAGE_REFERENCE, FEED_REF_OVERVIEW);
    render();
    assert(view.reference_age_known && view.reference_month == 1 && view.guide == FEED_GUIDE_FORMULA_MONTH_ONE);
    enter_settings_group(SETTINGS_REMINDER, midnight_at);
    render();
    assert(strcmp(setting_row(SET_ACTIVE_INTERVAL)->value, "按龄 · 180 分钟") == 0);
    enter_settings_group(SETTINGS_FEEDING, midnight_at);
    render();
    assert(strcmp(setting_row(SET_BIRTH)->value, "11/08 00:00") == 0);
    assert(strcmp(setting_row(SET_AMOUNT_MODE)->value, "按龄 · 90 mL") == 0);
    s_focus = SET_AMOUNT_MODE;
    press(BSP_BTN_OK, false, midnight_at);
    press(BSP_BTN_DOWN, false, midnight_at);
    assert(s_focus == SET_DEFAULT_ML);
    press(BSP_BTN_OK, false, midnight_at);
    press(BSP_BTN_UP, false, midnight_at);
    assert(s_settings.default_ml == 91 && !flash.settings.default_ml);
    press(BSP_BTN_OK, false, midnight_at);
    save_settings_from_page(midnight_at);
    assert(flash.settings.default_ml == 91);
    uint16_t saved_default_ml = flash.settings.default_ml;
    press(BSP_BTN_OK, false, midnight_at);
    feeding_birth_settings_t saved_birth = flash.birth;
    s_focus = SET_AMOUNT_MODE;
    press(BSP_BTN_OK, false, midnight_at);
    render();
    assert(!s_settings.default_ml && !setting_row(SET_DEFAULT_ML));
    press(BSP_BTN_OK, false, midnight_at);
    assert(s_settings.default_ml == saved_default_ml && !settings_changed());
    s_focus = SET_BIRTH;
    press(BSP_BTN_OK, false, midnight_at);
    s_focus = DATE_CLEAR;
    press(BSP_BTN_OK, false, midnight_at);
    assert(s_page == PAGE_SETTINGS_GROUP && !s_birth.birth_day);
    assert(!flash.birth.birth_day && !flash.birth.birth_minute);
    return_home(midnight_at);
    render();
    assert(!view.birth_age.known);

    // A manually scheduled first reminder at midnight still fires when auto timing changes.
    feeding_defaults(&s_data);
    s_data.settings.enabled = 0;
    s_data.birth = saved_birth;
    s_data.settings.default_ml = saved_default_ml;
    s_data.settings.pattern = FEED_PATTERN_FORMULA;
    s_data.settings.formula_type = FEED_TYPE_POWDER;
    assert(apply_clock((movement_clock_sample_t){before_month_one, midnight_at}, midnight_at));
    enter_settings_group(SETTINGS_REMINDER, midnight_at);
    assert(!setting_visible(SET_FIRST));
    press(BSP_BTN_OK, false, midnight_at);
    assert(setting_visible(SET_FIRST) && !flash.settings.enabled);
    s_focus = SET_FIRST;
    press(BSP_BTN_OK, false, midnight_at);
    assert(s_page == PAGE_FIRST);
    s_date = movement_date_decode(before_month_one + 1800);
    s_focus = DATE_SAVE;
    press(BSP_BTN_OK, false, midnight_at);
    assert(s_page == PAGE_SETTINGS_GROUP && !flash.settings.first_at);
    save_settings_from_page(midnight_at);
    assert(flash.settings.enabled && flash.settings.first_at == before_month_one + 1800);
    assert(s_alarm.armed && s_alarm_interval == 0);
    unsigned prior_tones = tone_count;
    assert(poll_alarm(midnight_at + 1800 * second));
    assert(s_alarm_interval == 180 && s_attention && tone_count == prior_tones + 1);

    // Clearing is a separate Settings action. Cancel is selected by default.
    acknowledge();
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = s_now - 10, .ml = 100}));
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = s_now}));
    s_data.plans[0] = (feeding_plan_t){
        .through_month = 5, .type = FEED_TYPE_POWDER, .status = FEED_PLAN_VERIFIED,
        .min_ml = 90, .max_ml = 120, .reference = "TEST-PLAN",
    };
    s_write = s_data;
    assert(persist());
    int64_t clear_at = midnight_at + 1800 * second;
    rebase_alarm(clear_at);
    uint32_t previous_due = s_alarm.due;
    assert(previous_due > s_now && s_alarm.armed);
    enter_settings_group(SETTINGS_DEVICE, clear_at);
    press(BSP_BTN_UP, false, clear_at);
    assert(s_focus == SET_CLEAR_RECORDS);
    render();
    assert(view.page_number == 2 && view.page_count == 2);
    press(BSP_BTN_OK, false, clear_at);
    render();
    assert(s_page == PAGE_CLEAR_RECORDS && view.focus == CLEAR_CANCEL && view.row_count == CLEAR_ITEMS);
    press(BSP_BTN_OK, false, clear_at);
    assert(s_page == PAGE_SETTINGS_GROUP && s_data.count == 2 && flash.count == 2);
    assert(s_alarm.due == previous_due && s_alarm.armed);

    // A failed snapshot write leaves both the records and the active deadline intact.
    s_settings.dark = 1;
    press(BSP_BTN_OK, false, clear_at);
    press(BSP_BTN_DOWN, false, clear_at);
    fail_save = true;
    press(BSP_BTN_OK, false, clear_at);
    assert(s_page == PAGE_CLEAR_RECORDS && s_data.count == 2 && flash.count == 2);
    assert(s_alarm.due == previous_due && s_alarm.armed && strstr(s_notice, "清空失败"));
    fail_save = false;
    press(BSP_BTN_OK, false, clear_at);
    assert(s_page == PAGE_SETTINGS_GROUP && !s_data.count && !flash.count && !s_alarm.armed && !s_alarm.due);
    assert(flash.birth.birth_day == saved_birth.birth_day);
    assert(flash.settings.default_ml == saved_default_ml);
    assert(flash.plans[0].min_ml == 90 && flash.settings.enabled && !flash.settings.dark);
    assert(!flash.settings.first_at && !flash.next_settled && !flash.settled[0] && flash.clock_seed);
    press(BSP_BTN_OK, false, clear_at);
    assert(s_page == PAGE_SETTINGS_GROUP && strstr(s_notice, "暂无记录"));
    save_settings_from_page(clear_at);
    assert(flash.settings.dark && !flash.settings.first_at && !s_alarm.due);
    return_home(clear_at);
    render();
    assert(!view.has_latest);
    press(BSP_BTN_OK, false, clear_at);
    assert(flash.count == 1 && s_alarm.armed && s_alarm.due == s_now + 3 * MOVEMENT_HOUR);

    // The shortcut follows the newly saved record even when the calendar day changes.
    int64_t record_at = clear_at + 2 * second;
    uint32_t last_second = s_now + MOVEMENT_DAY - 1;
    feeding_clear_records(&s_data);
    s_data.record_guard_disabled = 0;
    assert(apply_clock((movement_clock_sample_t){last_second, record_at}, record_at));
    press(BSP_BTN_OK, false, record_at);
    uint64_t recent_id = feeding_latest(&flash)->id;
    assert(feeding_latest(&flash)->ml == saved_default_ml && feeding_latest(&flash)->type == FEED_TYPE_POWDER);
    assert(!feeding_latest(&flash)->edited_at);
    assert(poll_alarm(record_at + second));
    render();
    assert(view.quick_fill && view.now / MOVEMENT_DAY > view.latest / MOVEMENT_DAY);
    assert(view.today_count == 0 && view.record_wait == 59);
    press(BSP_BTN_DOWN, false, record_at + second);
    assert(s_page == PAGE_RECORD && s_record_from_home && s_record.id == recent_id && s_record.stamp == last_second);
    assert(s_record.type == FEED_TYPE_POWDER && s_record.ml == saved_default_ml);
    render();
    assert(!view.subtitle);
    // Confirming the same minute keeps the time and does not mark a manual edit.
    s_focus = RECORD_TIME;
    press(BSP_BTN_OK, false, record_at + second);
    s_focus = DATE_SAVE;
    press(BSP_BTN_OK, false, record_at + second);
    assert(s_page == PAGE_RECORD && s_record.stamp == last_second);
    s_focus = RECORD_SAVE;
    press(BSP_BTN_OK, false, record_at + second);
    assert(s_page == PAGE_HOME && !feeding_latest(&flash)->edited_at);
    open_record(feeding_latest(&s_data), true);
    step_field(1, false);
    assert(s_record.type == FEED_TYPE_LIQUID && s_record.ml == saved_default_ml);
    open_record(feeding_latest(&s_data), true);
    s_record.ml = 75;
    s_focus = RECORD_SAVE;
    fail_save = true;
    press(BSP_BTN_OK, false, record_at + second);
    assert(s_page == PAGE_RECORD && feeding_latest(&flash)->ml == saved_default_ml);
    assert(!feeding_latest(&flash)->edited_at);
    fail_save = false;
    press(BSP_BTN_OK, false, record_at + second);
    assert(s_page == PAGE_HOME && feeding_latest(&flash)->ml == 75 && feeding_latest(&flash)->id == recent_id);
    assert(feeding_latest(&flash)->edited_at == last_second + 2);
    open_record(feeding_latest(&s_data), true);
    render();
    assert(strstr(view.subtitle, "修改于"));
    return_from_record();
    press(BSP_BTN_DOWN, false, record_at + second);
    render();
    assert(s_page == PAGE_HISTORY && !view.row_count);

    // Review ambiguous entries and import only confidently new records.
    feeding_defaults(&incoming);
    incoming.next_id = recent_id + 1024;
    assert(feeding_append(&incoming, (feeding_record_t){.stamp = last_second, .ml = 80}));
    assert(feeding_append(&incoming, (feeding_record_t){.stamp = last_second + 1, .ml = 90}));
    enter_settings_group(SETTINGS_DEVICE, record_at + second);
    s_focus = SET_BACKUP;
    press(BSP_BTN_OK, false, record_at + second);
    stage_backup(&incoming);
    assert(poll_transfer(fake_now) && s_page == PAGE_IMPORT);
    assert(s_import_report.additions == 2 && s_import_report.uncertain == 1);
    s_focus = IMPORT_REVIEW;
    press(BSP_BTN_OK, false, fake_now);
    render();
    assert(s_page == PAGE_IMPORT_REVIEW && view.row_count == 1);
    assert(view.subtitle_detail && strstr(view.subtitle_detail, "23:59:59"));
    press(BSP_BTN_OK, true, fake_now);
    press(BSP_BTN_UP, false, fake_now);
    press(BSP_BTN_UP, false, fake_now);
    assert(s_page == PAGE_IMPORT && s_focus == IMPORT_SAFE);
    press(BSP_BTN_OK, false, fake_now);
    assert(s_page == PAGE_SETTINGS_GROUP && flash.count == 2 && feeding_find_record(&flash, recent_id, NULL)->ml == 75);
    press(BSP_BTN_OK, false, fake_now);
    stage_backup(&incoming);
    assert(poll_transfer(fake_now) && s_page == PAGE_IMPORT && s_focus == IMPORT_REVIEW);
    assert(s_import_report.additions == 1 && s_import_report.uncertain == 1);
    press(BSP_BTN_DOWN, false, fake_now);
    press(BSP_BTN_OK, false, fake_now);
    assert(s_page == PAGE_SETTINGS_GROUP && !s_import && flash.count == 2);
    newborn_transition();
    first_phone_sync_opens_birth_guide();
    record_confirmation();
    edit_after_clock_setup();
    unified_feeding_settings();
    preparation_saves_without_clock_or_parent_save();
    alarm_key_flow_at_home();
    alarm_key_flow_while_editing(false);
    alarm_key_flow_while_editing(true);
    puts("Feeding app flow tests passed");
}
