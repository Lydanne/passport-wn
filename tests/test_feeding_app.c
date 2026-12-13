#include <assert.h>

#include "../main/feeding_app.c"

static feeding_data_t flash;
static bool fail_save;
static unsigned saves;
static unsigned tone_count, stop_requests, confirmations, rejections;
static unsigned tone_volume;
static feeding_view_t view;
static char view_title[48];
static char view_subtitle[64];
static char view_subtitle_detail[48];
static char view_row_names[FEED_UI_MAX_ROWS][48];

const char feeding_transfer_page[] __asm__("_binary_feeding_transfer_html_start") = "test";
static bool portal_open, portal_managed, portal_accepting, clock_sample_pending;
static movement_transfer_event_t portal_event;
static movement_clock_sample_t clock_sample;
static feeding_web_request_t *pending_request;
static int64_t fake_now;

int64_t esp_timer_get_time(void)
{
    return fake_now;
}

esp_err_t passport_transfer_start(const passport_transfer_options_t *options, bool needs_clock,
                                  char ssid[MOVEMENT_TRANSFER_SSID_SIZE])
{
    assert(!portal_open && options->page == feeding_transfer_page);
    assert(needs_clock && !options->route_count && !strcmp(options->ssid_prefix, "Passport-WN"));
    snprintf(ssid, MOVEMENT_TRANSFER_SSID_SIZE, "%s-000000", options->ssid_prefix);
    portal_open = true;
    portal_managed = false;
    portal_event = MOVEMENT_TRANSFER_ACTIVE;
    return ESP_OK;
}

esp_err_t feeding_transfer_start(bool needs_clock, char ssid[MOVEMENT_TRANSFER_SSID_SIZE])
{
    assert(!portal_open && needs_clock == !s_clock_ready);
    snprintf(ssid, MOVEMENT_TRANSFER_SSID_SIZE, "WN-Data-000000");
    portal_open = portal_managed = portal_accepting = true;
    portal_event = MOVEMENT_TRANSFER_ACTIVE;
    return ESP_OK;
}

void feeding_transfer_service(bool closing, feeding_web_handler_t handle, int64_t now)
{
    assert(portal_open && portal_managed);
    if (closing) {
        portal_accepting = false;
    }
    if (pending_request) {
        handle(pending_request, now);
        pending_request = NULL;
    }
}

void esp_fill_random(void *buffer, size_t size)
{
    static uint32_t token = 4000;
    assert(size == sizeof(token));
    token += 1000;
    memcpy(buffer, &token, size);
}

esp_err_t passport_transfer_stop(void **upload, unsigned *count)
{
    assert(portal_open && !pending_request && (!portal_managed || !portal_accepting));
    assert(!upload && !count);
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
    ++saves;
    flash = *data;
    return ESP_OK;
}

static uint8_t confirmation_volume, rejection_volume;
void feeding_sound_saved(uint8_t volume) { confirmation_volume = volume; ++confirmations; }
void feeding_sound_blocked(uint8_t volume) { rejection_volume = volume; ++rejections; }

void feeding_sound_start(uint8_t volume)
{
    if (volume) {
        ++tone_count;
        tone_volume = volume;
    }
}

void feeding_sound_stop(void) { ++stop_requests; }
static unsigned noise_level, noise_length;
static bool noise_error;
bool feeding_sound_noise(uint8_t volume, unsigned minutes)
{
    noise_level = volume;
    noise_length = minutes;
    return true;
}
void feeding_noise_set_volume(uint8_t volume) { noise_level = volume; }
bool feeding_noise_failed(void) { return noise_error; }
bool feeding_sound_failed(void) { return false; }

void feeding_ui_draw(const feeding_view_t *page)
{
    view = *page;
    if (page->title) {
        snprintf(view_title, sizeof(view_title), "%s", page->title);
        view.title = view_title;
    }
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
    if (group >= SETTINGS_PROFILE) {
        enter_settings_group(SETTINGS_FEEDING, at);
        for (unsigned i = SETTINGS_PROFILE; i <= (unsigned)group; ++i) {
            if (i == SETTINGS_KEYS) {
                press(BSP_BTN_DOWN, false, at);
            }
            press(BSP_BTN_DOWN, false, at);
        }
        press(BSP_BTN_OK, false, at);
        assert(s_page == PAGE_SETTINGS_GROUP && s_settings_group == group);
        return;
    }
    go(PAGE_MENU, MENU_SETTINGS);
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_SETTINGS);
    for (unsigned i = 0; i < (unsigned)group; ++i) {
        press(BSP_BTN_DOWN, false, at);
    }
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_SETTINGS_GROUP && s_settings_group == group);
}

static void save_on_exit(int64_t at)
{
    assert(is_settings_editor(s_page));
    press(BSP_BTN_OK, true, at);
    assert(s_page == PAGE_EDIT_EXIT && s_focus == EDIT_EXIT_CONTINUE);
    press(BSP_BTN_DOWN, false, at);
    assert(s_focus == EDIT_EXIT_SAVE);
    press(BSP_BTN_OK, false, at);
}

static void save_settings_from_page(int64_t at)
{
    assert(s_page == PAGE_SETTINGS_GROUP && settings_changed());
    save_on_exit(at);
}

static void select_editor_exit(unsigned action, int64_t at)
{
    assert(s_page == PAGE_EDIT_EXIT);
    s_focus = action;
    press(BSP_BTN_OK, false, at);
}

static void option_navigation(void)
{
    int64_t at = fake_now + 1000000;
    feeding_defaults(&s_data);
    s_storage = true;
    s_birth_from_guide = false;
    unsigned writes = saves;
    const page_t lists[] = {
        PAGE_MENU, PAGE_SETTINGS, PAGE_NOISE, PAGE_BIRTH_GUIDE,
        PAGE_CLOCK, PAGE_FIRST, PAGE_BIRTH, PAGE_PREPARATION, PAGE_EDIT_EXIT,
        PAGE_CLEAR_RECORDS, PAGE_RECORD, PAGE_RECORD_TIME,
    };
    for (unsigned i = 0; i < sizeof(lists) / sizeof(*lists); ++i) {
        go(lists[i], 0);
        unsigned count = rows_on_page();
        assert(count >= 2 && count <= 7);
        press(BSP_BTN_UP, false, at);
        assert(s_page == lists[i] && s_focus == count - 1 && !s_editing);
        press(BSP_BTN_DOWN, false, at);
        assert(s_page == lists[i] && !s_focus && !s_editing);
    }
    open_clock(PAGE_HOME);
    press(BSP_BTN_UP, false, at);
    render();
    assert(s_focus == CLOCK_ITEMS - 1 && view.focus == 5 && view.row_count == 6);
    assert(view.hints_below && view.subtitle && !view.page_count);

    // Page positions follow visible options, including the save action.
    enter_settings_group(SETTINGS_FEEDING, at);
    press(BSP_BTN_UP, false, at);
    render();
    assert(s_focus == SET_PREPARATION && view.row_count == 6 && !view.page_count);
    press(BSP_BTN_DOWN, false, at);
    assert(s_focus == SET_BIRTH);
    enter_settings_group(SETTINGS_PREFILL, at);
    for (unsigned field = SET_EXPRESSED; field <= SET_LIQUID; ++field) {
        s_focus = field;
        press(BSP_BTN_OK, false, at);
        if (field == SET_EXPRESSED) {
            press(BSP_BTN_OK, false, at);
        }
    }
    press(BSP_BTN_DOWN, false, at);
    assert(s_focus == SET_LIQUID_ML);
    render();
    assert(s_focus == SET_LIQUID_ML && view.focus == 5 && view.row_count == 6 && !view.page_count);
    press(BSP_BTN_DOWN, false, at);
    assert(s_focus == SET_EXPRESSED);
    press(BSP_BTN_UP, false, at);
    assert(s_focus == SET_LIQUID_ML);

    enter_settings_group(SETTINGS_REMINDER, at);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_UP, false, at);
    render();
    assert(!s_settings.enabled && s_focus == SET_ENABLED && view.row_count == 1 && !view.page_count);
    press(BSP_BTN_DOWN, false, at);
    assert(s_focus == SET_ENABLED && saves == writes);
}

static void settings_exit_and_phone_clock(void)
{
    const int64_t second = 1000000;
    int64_t at = fake_now + second;
    const uint32_t initial = 75 * MOVEMENT_DAY + 10 * MOVEMENT_HOUR;
    feeding_defaults(&s_data);
    s_data.birth_guide_done = 1;
    s_storage = true;
    s_attention = false;
    s_alarm_prompt = FEED_ALARM_PROMPT_NONE;
    assert(apply_clock((movement_clock_sample_t){initial, at}, at));

    unsigned writes = saves;
    for (unsigned group = SETTINGS_FEEDING; group <= SETTINGS_PREFILL; ++group) {
        enter_settings_group(group, at);
        unsigned fields[SET_ITEMS];
        unsigned count = settings_fields(fields);
        render();
        assert(view.settings_list && !view.dirty && count == view.row_count && count <= 9);
        for (unsigned i = 0; i < count; ++i) {
            assert(strcmp(view.rows[i].name, "保存设置"));
        }
        press(BSP_BTN_OK, true, at);
        if (group >= SETTINGS_PROFILE) {
            assert(s_page == PAGE_SETTINGS_GROUP && s_focus == SET_PROFILE + group - SETTINGS_PROFILE);
            press(BSP_BTN_OK, true, at);
            assert(s_page == PAGE_SETTINGS && s_focus == SETTINGS_FEEDING);
        } else {
            assert(s_page == PAGE_SETTINGS && s_focus == group);
        }
        assert(saves == writes);
    }

    enter_settings_group(SETTINGS_REMINDER, at);
    press(BSP_BTN_OK, false, at);
    render();
    assert(view.dirty && view.row_count == 1 && !strcmp(view.subtitle, "开启后可设置提醒"));
    press(BSP_BTN_OK, false, at);
    render();
    assert(!view.dirty && view.row_count > 1);
    press(BSP_BTN_OK, true, at);
    assert(s_page == PAGE_SETTINGS && saves == writes);

    // Suggested dates and merely entering edit mode do not create an unsaved change.
    enter_settings_group(SETTINGS_REMINDER, at);
    s_focus = SET_FIRST;
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_FIRST);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_OK, false, at);
    render();
    assert(!view.dirty && view.row_count == DATE_FIELDS);
    press(BSP_BTN_OK, true, at);
    assert(s_page == PAGE_SETTINGS_GROUP && s_focus == SET_FIRST);
    enter_settings_group(SETTINGS_FEEDING, at);
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_BIRTH);
    press(BSP_BTN_OK, true, at);
    assert(s_page == PAGE_SETTINGS_GROUP && s_focus == SET_BIRTH);
    s_focus = SET_PREPARATION;
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_PREPARATION);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_OK, true, at);
    assert(s_page == PAGE_SETTINGS_GROUP && s_focus == SET_PREPARATION);

    // Returning to the original value counts as clean, even across a minute boundary.
    enter_settings_group(SETTINGS_DEVICE, at);
    s_focus = SET_THEME;
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_OK, false, at);
    s_focus = SET_CLOCK;
    press(BSP_BTN_OK, false, at);
    s_focus = CLOCK_YEAR + MOVEMENT_MINUTES;
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_UP, false, at);
    render();
    assert(date_changed() && view.dirty && view.editing);
    press(BSP_BTN_DOWN, false, at);
    render();
    assert(!view.dirty);
    at += 70 * second;
    poll_alarm(at);
    press(BSP_BTN_OK, true, at);
    assert(s_page == PAGE_SETTINGS_GROUP && s_focus == SET_CLOCK);
    return_home(at);
    assert(s_page == PAGE_HOME && saves == writes);

    enter_settings_group(SETTINGS_DEVICE, at);
    s_focus = SET_THEME;
    press(BSP_BTN_OK, false, at);
    s_focus = SET_CLOCK;
    press(BSP_BTN_OK, false, at);
    render();
    assert(s_page == PAGE_CLOCK && s_focus == CLOCK_AUTO && view.dark);
    assert(!strcmp(view.rows[CLOCK_AUTO].name, "自动校时"));
    assert(!view.dirty && view.row_count == 6 && !strcmp(view.rows[5].name, "分钟"));
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_TRANSFER && portal_open && !portal_managed);
    clock_sample = (movement_clock_sample_t){initial + 1800, at};
    clock_sample_pending = true;
    assert(poll_transfer(at) && portal_open && s_transfer_synced);
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_TRANSFER && portal_open && saves == writes + 1);
    portal_event = MOVEMENT_TRANSFER_CLOCK_RECEIVED;
    assert(poll_transfer(at) && !portal_open);
    assert(s_page == PAGE_SETTINGS_GROUP && s_focus == SET_CLOCK);
    assert(flash.clock_seed == initial + 1800 && s_now == flash.clock_seed && saves == writes + 1);
    assert(s_settings.dark && !flash.settings.dark && !strcmp(s_notice, "手机时间已同步"));

    // An unsuccessful write must leave the old clock active and allow a retry.
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_OK, false, at);
    clock_sample = (movement_clock_sample_t){initial + 3600, at};
    clock_sample_pending = true;
    portal_event = MOVEMENT_TRANSFER_CLOCK_RECEIVED;
    fail_save = true;
    assert(poll_transfer(at) && s_page == PAGE_CLOCK && s_focus == CLOCK_AUTO && !portal_open);
    fail_save = false;
    assert(saves == writes + 1 && s_now == initial + 1800 && flash.clock_seed == s_now);
    assert(!strcmp(s_notice, "自动校时失败，可重试"));
    return_home(at);
    assert(s_page == PAGE_EDIT_EXIT && s_editor_exit.editor.page == PAGE_SETTINGS_GROUP);
    assert(s_settings.dark && !flash.settings.dark);
    select_editor_exit(EDIT_EXIT_DISCARD, at);
    assert(s_page == PAGE_HOME && !flash.settings.dark);

    enter_settings_group(SETTINGS_DEVICE, at);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_OK, false, at);
    portal_event = MOVEMENT_TRANSFER_EXPIRED;
    at += 61 * second;
    assert(poll_transfer(at) && s_page == PAGE_CLOCK && s_focus == CLOCK_AUTO && !portal_open);
    assert(saves == writes + 1 && flash.clock_seed == initial + 1800);
    s_focus = CLOCK_YEAR + MOVEMENT_MINUTES;
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_UP, false, at);
    press(BSP_BTN_OK, false, at);
    save_on_exit(at);
    assert(s_page == PAGE_SETTINGS_GROUP && s_focus == SET_CLOCK && s_clock_ready && saves == writes + 2);

    // Home during the browser response grace period only asks about pending parent edits.
    for (unsigned changed = 0; changed < 2; ++changed) {
        enter_settings_group(SETTINGS_DEVICE, at);
        if (changed) {
            s_focus = SET_THEME;
            press(BSP_BTN_OK, false, at);
        }
        s_focus = SET_CLOCK;
        press(BSP_BTN_OK, false, at);
        press(BSP_BTN_OK, false, at);
        clock_sample = (movement_clock_sample_t){initial + 5400 + changed, at};
        clock_sample_pending = true;
        assert(take_phone_clock() && s_transfer_synced);
        return_home(at);
        if (changed) {
            assert(s_page == PAGE_EDIT_EXIT && s_editor_exit.editor.page == PAGE_SETTINGS_GROUP);
            select_editor_exit(EDIT_EXIT_DISCARD, at);
        }
        assert(s_page == PAGE_HOME && !portal_open && flash.clock_seed == clock_sample.stamp);
    }
}

static void home_feed_summary(void)
{
    const uint32_t midnight = 50 * MOVEMENT_DAY;
    feeding_record_t record = {.stamp = midnight - 22 * 60, .type = FEED_TYPE_NURSING};
    feeding_view_t summary = {.clock_ready = true, .now = midnight + MOVEMENT_HOUR};
    view_last_feed(&summary, &record);
    assert(summary.latest_type == FEED_TYPE_NURSING && !summary.show_amount && !summary.latest_amount_source);
    assert(summary.elapsed.major == 1 && summary.elapsed.minor == 22 && !strcmp(summary.elapsed.unit, "小时"));

    record.ml = 90;
    summary = (feeding_view_t){0};
    view_last_feed(&summary, &record);
    assert(summary.show_amount && !summary.elapsed.unit && !strcmp(summary.latest_amount_source, "待确认"));
    record.type = FEED_TYPE_POWDER;
    record.flags = FEED_RECORD_DEFAULTS | FEED_RECORD_TYPE_CONFIRMED;
    summary = (feeding_view_t){.clock_ready = true, .now = record.stamp};
    view_last_feed(&summary, &record);
    assert(summary.show_amount && summary.amount_prefilled && !strcmp(summary.latest_amount_source, "预填"));
    assert(summary.latest_ml == 90 && !strcmp(summary.elapsed.unit, "刚刚"));
    record.flags |= FEED_RECORD_AMOUNT_CONFIRMED;
    summary = (feeding_view_t){0};
    view_last_feed(&summary, &record);
    assert(!summary.amount_prefilled && !strcmp(summary.latest_amount_source, "已确认"));

    record = (feeding_record_t){.type = FEED_TYPE_MIXED};
    summary = (feeding_view_t){0};
    view_last_feed(&summary, &record);
    assert(summary.show_amount && !summary.latest_ml && !summary.latest_amount_source);
    assert(!strcmp(home_elapsed(59).unit, "刚刚"));
    assert(home_elapsed(60).major == 1 && !strcmp(home_elapsed(60).unit, "分钟前"));
    assert(!strcmp(home_elapsed(MOVEMENT_HOUR).unit, "小时前"));
    assert(home_elapsed(MOVEMENT_DAY - 1).major == 23 && home_elapsed(MOVEMENT_DAY - 1).minor == 59);
    assert(home_elapsed(MOVEMENT_DAY).major == 1 && !strcmp(home_elapsed(MOVEMENT_DAY).unit, "天前"));
}

static void reminder_settings_home(void)
{
    int64_t at = fake_now + 1000000;
    const uint32_t now = 40 * MOVEMENT_DAY + 60;
    feeding_defaults(&s_data);
    s_data.settings.volume = 0;
    assert(feeding_append(&s_data, (feeding_record_t){
        .stamp = now - 120, .type = FEED_TYPE_POWDER, .ml = 110,
        .flags = FEED_RECORD_TYPE_CONFIRMED | FEED_RECORD_AMOUNT_CONFIRMED,
    }));
    assert(apply_clock((movement_clock_sample_t){now, at}, at));
    go(PAGE_HOME, 0);
    render();
    assert(!view.reminders_off && view.alarm == FEED_ALARM_WAITING);
    assert(view.alarm_muted && view.latest_type == FEED_TYPE_POWDER && view.show_amount && !view.amount_prefilled);
    assert(view.elapsed.major == 2 && !strcmp(view.elapsed.unit, "分钟前"));

    go(PAGE_SETTINGS, SETTINGS_REMINDER);
    render();
    assert(!strcmp(view.rows[SETTINGS_REMINDER].name, "喂奶提醒"));
    press(BSP_BTN_OK, false, at);
    render();
    assert(!strcmp(view.title, "喂奶提醒") && !strcmp(view.rows[0].name, "提醒开关"));
    press(BSP_BTN_OK, false, at);
    return_home(at);
    assert(s_page == PAGE_EDIT_EXIT && s_focus == EDIT_EXIT_CONTINUE);
    select_editor_exit(EDIT_EXIT_SAVE, at);
    render();
    assert(view.kind == FEED_UI_HOME && view.reminders_off && view.alarm == FEED_ALARM_NONE);
    assert(view.has_latest && view.latest == now - 120 && view.latest_ml == 110 && !view.today_count);
    assert(!strcmp(view.latest_amount_source, "已确认"));

    press(BSP_BTN_OK, false, at);
    render();
    assert(view.reminders_off && view.alarm == FEED_ALARM_NONE && view.today_count == 1);
    assert(view.notice && strstr(view.notice, "已记录"));
    assert(flash.count == 2 && !flash.settings.enabled);
    enter_settings_group(SETTINGS_REMINDER, at);
    press(BSP_BTN_OK, false, at);
    return_home(at);
    select_editor_exit(EDIT_EXIT_SAVE, at);
    render();
    assert(!view.reminders_off && view.alarm == FEED_ALARM_WAITING && view.today_count == 1);
}

static void home_record_shortcuts(void)
{
    const int64_t second = 1000000;
    int64_t at = fake_now + second;
    uint32_t stamp = 130 * MOVEMENT_DAY + 12 * MOVEMENT_HOUR;
    feeding_defaults(&s_data);
    s_storage = true;
    s_data.settings.enabled = 0;
    s_data.prefs.ml[1] = 100;
    s_data.record_guard_disabled = 1;
    assert(apply_clock((movement_clock_sample_t){stamp, at}, at));
    go(PAGE_HOME, 0);
    render();
    assert(view.record_types[FEED_UP] == FEED_TYPE_NURSING);
    assert(view.record_types[FEED_CENTER] == FEED_TYPE_POWDER);
    assert(view.record_types[FEED_DOWN] == FEED_TYPE_POWDER);

    enter_settings_group(SETTINGS_FEEDING, at);
    press(BSP_BTN_DOWN, false, at);
    press(BSP_BTN_DOWN, false, at);
    assert(s_focus == SET_AGE);
    press(BSP_BTN_DOWN, false, at);
    assert(s_focus == SET_KEYS);
    press(BSP_BTN_OK, false, at);
    assert(s_focus == SET_UP_RECORD);
    press(BSP_BTN_DOWN, false, at);
    render();
    assert(s_focus == SET_CENTER_RECORD && !strcmp(view.rows[view.focus].name, "OK键"));
    assert(!strcmp(view.rows[view.focus].value, "随默认"));
    assert(view.subtitle_detail && !strcmp(view.subtitle_detail, "与下键方式相同"));
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_UP, false, at);
    press(BSP_BTN_UP, false, at);
    assert(feeding_key_type(s_record_keys, FEED_CENTER) == FEED_TYPE_EXPRESSED && settings_changed());
    press(BSP_BTN_OK, true, at);
    select_editor_exit(EDIT_EXIT_DISCARD, at);
    assert(flash.record_keys == FEED_KEY_DEFAULTS);

    enter_settings_group(SETTINGS_KEYS, at);
    for (unsigned field = SET_UP_RECORD; field <= SET_DOWN_RECORD; ++field) {
        s_focus = field;
        press(BSP_BTN_OK, false, at);
        press(BSP_BTN_UP, false, at);
        if (field != SET_DOWN_RECORD) {
            press(BSP_BTN_UP, false, at);
        }
        press(BSP_BTN_OK, false, at);
    }
    press(BSP_BTN_OK, true, at);
    select_editor_exit(EDIT_EXIT_SAVE, at);
    assert(flash.settings.pattern == FEED_PATTERN_FORMULA);
    return_home(at);
    render();
    assert(view.record_types[FEED_CENTER] == FEED_TYPE_EXPRESSED);

    const bsp_btn_t buttons[] = {BSP_BTN_UP, BSP_BTN_DOWN, BSP_BTN_OK};
    const feeding_type_t types[] = {FEED_TYPE_POWDER, FEED_TYPE_LIQUID, FEED_TYPE_EXPRESSED};
    const unsigned amounts[] = {100, 0, 0};
    input_state_t keys = {0};
    movement_idle_t idle = {.last_input_us = at};
    for (unsigned i = 0; i < sizeof(buttons) / sizeof(*buttons); ++i) {
        at += second;
        input_t key = {.button = buttons[i], .event = MOVEMENT_KEY_PRESS, .at = at};
        assert(!handle_input_event(&keys, &idle, key, at));
        assert(flash.count == i);
        key.event = MOVEMENT_KEY_RELEASE;
        key.at += 100000;
        assert(handle_input_event(&keys, &idle, key, key.at));
        assert(flash.count == i + 1 && s_page == PAGE_HOME);
        const feeding_record_t *record = feeding_record_at(&flash, 0);
        assert(!!(record->flags & FEED_RECORD_DEFAULTS) == (amounts[i] != 0));
        assert(record->type == types[i] && record->ml == amounts[i] && record->stamp == stamp + i + 1);
        assert((record->flags & FEED_RECORD_TYPE_CONFIRMED) && !(record->flags & FEED_RECORD_AMOUNT_CONFIRMED));
    }
    s_data.record_guard_disabled = 0;
    press(BSP_BTN_DOWN, false, at + second);
    assert(s_page == PAGE_HOME && flash.count == 3 && !strcmp(s_notice, "本次未记"));
    s_data.record_guard_disabled = 1;
    s_data.settings.pattern = FEED_PATTERN_NURSING;
    s_data.record_keys = feeding_key_set(s_data.record_keys, FEED_UP, FEED_TYPE_NURSING);
    s_data.record_keys = feeding_key_set(s_data.record_keys, FEED_CENTER, FEED_TYPE_UNKNOWN);
    press(BSP_BTN_UP, false, at + 2 * second);
    assert(!feeding_latest(&flash)->ml && feeding_latest(&flash)->flags == FEED_RECORD_TYPE_CONFIRMED);
    press(BSP_BTN_OK, false, at + 3 * second);
    assert(feeding_latest(&flash)->type == FEED_TYPE_NURSING && !feeding_latest(&flash)->ml);
    assert(feeding_latest(&flash)->flags == FEED_RECORD_DEFAULTS);
}

static void profile_and_prefill(void)
{
    int64_t at = fake_now + 1000000;
    feeding_defaults(&s_data);
    s_data.settings.enabled = 0;
    s_data.record_guard_disabled = 1;
    s_data.prefs.ml[0] = 65;
    s_data.prefs.ml[1] = 100;
    s_data.prefs.ml[2] = 85;
    assert(apply_clock((movement_clock_sample_t){140 * MOVEMENT_DAY, at}, at));
    unsigned writes = saves;
    enter_settings_group(SETTINGS_PROFILE, at);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_DOWN, false, at);
    assert(s_settings.pattern == FEED_PATTERN_NURSING && !setting_visible(SET_FORMULA));
    press(BSP_BTN_UP, false, at);
    press(BSP_BTN_OK, true, at);
    assert(s_settings_group == SETTINGS_FEEDING && s_focus == SET_PROFILE && saves == writes);
    press(BSP_BTN_OK, false, at);
    s_focus = SET_FORMULA;
    adjust_settings(1, 1);
    save_settings_from_page(at);
    assert(s_settings_group == SETTINGS_FEEDING && !setting_visible(SET_PREPARATION));
    return_home(at);
    render();
    assert(view.record_types[FEED_CENTER] == FEED_TYPE_LIQUID && view.record_types[FEED_DOWN] == FEED_TYPE_POWDER);
    press(BSP_BTN_OK, false, at);
    assert(feeding_latest(&flash)->ml == 85 && feeding_latest(&flash)->flags == FEED_RECORD_DEFAULTS);
    press(BSP_BTN_DOWN, false, at);
    assert(feeding_latest(&flash)->ml == 100 && feeding_latest(&flash)->type == FEED_TYPE_POWDER);
    enter_settings_group(SETTINGS_PROFILE, at);
    adjust_settings(-1, -1);
    s_focus = SET_DEFAULT_TYPE;
    adjust_settings(1, 1);
    save_settings_from_page(at);
    assert(flash.settings.pattern == FEED_PATTERN_EXPRESSED && flash.settings.formula_type == FEED_TYPE_LIQUID);
    assert(flash.record_keys == FEED_KEY_DEFAULTS);
    return_home(at);
    press(BSP_BTN_OK, false, at);
    assert(feeding_latest(&flash)->type == FEED_TYPE_EXPRESSED && feeding_latest(&flash)->ml == 65);
    enter_settings_group(SETTINGS_KEYS, at);
    s_focus = SET_RECOMMEND;
    press(BSP_BTN_OK, false, at);
    assert(feeding_key_type(s_record_keys, FEED_DOWN) == FEED_TYPE_EXPRESSED && flash.record_keys == FEED_KEY_DEFAULTS);
    press(BSP_BTN_OK, true, at);
    select_editor_exit(EDIT_EXIT_DISCARD, at);
    assert(s_settings_group == SETTINGS_FEEDING && s_record_keys == FEED_KEY_DEFAULTS);
    enter_settings_group(SETTINGS_PROFILE, at);
    adjust_settings(-1, -1);
    assert(s_settings.pattern == FEED_PATTERN_MIXED);
    s_focus = SET_DEFAULT_TYPE;
    adjust_settings(-1, -1);
    adjust_settings(-1, -1);
    assert(s_prefs.mixed_type == FEED_TYPE_MIXED);
    save_settings_from_page(at);
    return_home(at);
    press(BSP_BTN_OK, false, at);
    assert(flash.count == 4 && feeding_latest(&flash)->type == FEED_TYPE_MIXED && !feeding_latest(&flash)->ml);
    assert(feeding_record_at(&flash, 3)->ml == 85 && feeding_record_at(&flash, 3)->type == FEED_TYPE_LIQUID);
}

static void profile_schedule(void)
{
    const int64_t second = 1000000;
    int64_t at = fake_now + second;
    uint32_t stamp;
    assert(movement_date_encode((movement_date_t){2026, 12, 10, 8, 18, 0}, &stamp));
    for (unsigned scenario = 0; scenario < 3; ++scenario) {
        feeding_defaults(&s_data);
        s_data.birth.birth_day = stamp / MOVEMENT_DAY - 35;
        s_data.birth.birth_minute = 1;
        s_data.birth.interval_mode = FEED_INTERVAL_AUTO_FORMULA;
        s_data.settings.interval_min = 150;
        assert(feeding_append(&s_data, (feeding_record_t){.stamp = stamp, .type = FEED_TYPE_POWDER, .ml = 100}));
        assert(apply_clock((movement_clock_sample_t){stamp + 3600, at}, at));
        uint32_t due = stamp + 180 * 60;
        assert(s_alarm.armed && s_alarm.due == due);
        enter_settings_group(SETTINGS_PROFILE, at);
        adjust_settings(1, 1);
        save_settings_from_page(at);
        render();
        assert(s_page == PAGE_SCHEDULE && s_focus == SCHEDULE_BACK && !strcmp(view.rows[0].value, "保留 11:18"));
        assert(!strcmp(view.rows[1].value, "暂停提醒"));
        press(BSP_BTN_OK, false, at);
        assert(s_page == PAGE_SETTINGS_GROUP && settings_changed() && flash.settings.pattern == FEED_PATTERN_FORMULA);
        return_home(at);
        select_editor_exit(EDIT_EXIT_SAVE, at);
        assert(s_page == PAGE_SCHEDULE && s_focus == SCHEDULE_BACK);
        if (scenario == 1) {
            press(BSP_BTN_UP, false, at);
            press(BSP_BTN_OK, false, at);
            assert(s_schedule.fallback && !s_settings.use_fixed_fallback);
        } else if (scenario == 2) {
            // A feed logged during the preview must survive the subsequent profile save.
            at += 7200 * second;
            assert(poll_alarm(at) && s_attention);
            acknowledge();
            s_alarm_prompt = FEED_ALARM_PROMPT_RECORD;
            record_now(FEED_CENTER, at, at);
            assert(s_page == PAGE_SCHEDULE && flash.count == 2);
            due += 180 * 60;
        }
        s_focus = SCHEDULE_SAVE;
        fail_save = true;
        press(BSP_BTN_OK, false, at);
        assert(s_page == PAGE_SCHEDULE && s_alarm.due == due && flash.settings.pattern == FEED_PATTERN_FORMULA);
        fail_save = false;
        press(BSP_BTN_OK, false, at);
        assert(s_page == PAGE_HOME && flash.settings.pattern == FEED_PATTERN_MIXED);
        assert(flash.retained.due == due && s_alarm.armed && s_alarm.due == due);
        assert(flash.count == (scenario == 2 ? 2 : 1));
        s_alarm = (feeding_alarm_t){0};
        s_data = flash;
        rebase_alarm(at);
        assert(s_alarm.armed && s_alarm.due == due);
        enter_settings_group(SETTINGS_REMINDER, at);
        s_focus = SET_VOLUME;
        adjust_settings(1, 1);
        save_settings_from_page(at);
        assert(s_alarm.due == due);
        return_home(at);
        at += 90 * second;
        poll_alarm(at);
        press(BSP_BTN_OK, false, at);
        assert(!flash.retained.record_id && feeding_latest(&flash)->type == FEED_TYPE_EXPRESSED);
        assert(s_alarm.due == (scenario == 1 ? s_now + 150 * 60 : 0));
        if (scenario == 0) {
            enter_settings_group(SETTINGS_PROFILE, at);
            adjust_settings(-1, -1);
            save_settings_from_page(at);
            assert(s_page == PAGE_SCHEDULE);
            s_focus = SCHEDULE_SAVE;
            press(BSP_BTN_OK, false, at);
            // Expressed milk no longer qualifies for a formula interval under either profile.
            assert(!s_alarm.due && !flash.retained.due);
            return_home(at);
            at += 90 * second;
            poll_alarm(at);
            press(BSP_BTN_OK, false, at);
            assert(s_alarm.due == s_now + 180 * 60);
        }
    }
}

static void home_trend_shortcuts(void)
{
    const int64_t second = 1000000;
    const int64_t start = fake_now + second;
    uint32_t midnight;
    assert(movement_date_encode((movement_date_t){2026, 12, 12, 0, 0, 0}, &midnight));
    feeding_defaults(&s_data);
    s_storage = true;
    s_data.settings.enabled = 0;
    s_data.birth_guide_done = 1;
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = midnight - 2 * MOVEMENT_HOUR}));
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = midnight - 600, .ml = 90}));
    assert(apply_clock((movement_clock_sample_t){midnight - 10, start}, start));

    const bsp_btn_t buttons[] = {BSP_BTN_UP, BSP_BTN_OK, BSP_BTN_DOWN};
    const page_t pages[] = {PAGE_WEEK, PAGE_MENU, PAGE_TODAY};
    input_state_t keys = {0};
    movement_idle_t idle = {0};
    int64_t at = start;
    for (unsigned i = 0; i < sizeof(buttons) / sizeof(*buttons); ++i) {
        go(PAGE_HOME, 0);
        input_t key = {.button = buttons[i], .event = MOVEMENT_KEY_PRESS, .at = at};
        assert(!handle_input_event(&keys, &idle, key, key.at));
        key.event = MOVEMENT_KEY_LONG;
        key.at += BSP_BTN_LONG_PRESS_MS * 1000;
        assert(handle_input_event(&keys, &idle, key, key.at));
        assert(s_page == pages[i] && !portal_open);
        key.event = MOVEMENT_KEY_RELEASE;
        key.at += 100000;
        assert(!handle_input_event(&keys, &idle, key, key.at) && s_page == pages[i]);
        assert(flash.count == 2);
        at = key.at + 100000;
    }

    render();
    assert(view.kind == FEED_UI_HOURS && !strcmp(view.title, "今日趋势"));
    assert(view.hours.total == 2 && view.hours.counts[22] == 1 && view.hours.counts[23] == 1);
    press(BSP_BTN_OK, false, at);
    render();
    assert(s_page == PAGE_HISTORY && s_history_follow_today && view.row_count == 2);
    assert(!strcmp(view.rows[0].name, "23:50"));
    press(BSP_BTN_OK, true, at);
    assert(s_page == PAGE_TODAY);
    press(BSP_BTN_OK, true, at);
    assert(s_page == PAGE_HOME);

    // Holding Down opens Today's chart even during duplicate protection.
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_DOWN, true, at);
    render();
    assert(s_page == PAGE_TODAY && view.hours.total == 3 && view.hours.counts[23] == 2);
    at = start + 10 * second;
    assert(poll_alarm(at));
    render();
    assert(view.hours.total == 0 && strstr(view.subtitle, "12/12"));
    press(BSP_BTN_OK, false, at);
    render();
    assert(s_page == PAGE_HISTORY && !view.row_count);
    press(BSP_BTN_OK, true, at);

    s_clock_ready = false;
    render();
    assert(s_page == PAGE_TODAY && view.kind == FEED_UI_LIST && strstr(view.footer, "校时"));
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_CLOCK && s_clock_back == PAGE_TODAY && s_focus == CLOCK_AUTO);
}

static void week_navigation(void)
{
    int64_t at = fake_now + 1000000;
    uint32_t now;
    assert(movement_date_encode((movement_date_t){2027, 1, 4, 10, 0, 0}, &now));
    int today = now / MOVEMENT_DAY;
    uint32_t older = (today - 9) * MOVEMENT_DAY + 8 * MOVEMENT_HOUR;
    feeding_defaults(&s_data);
    s_storage = true;
    s_data.settings.enabled = 0;
    s_data.birth_guide_done = 1;
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = older, .ml = 80}));
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = older + 900, .ml = 90}));
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = now - 2 * MOVEMENT_DAY, .ml = 100}));
    assert(apply_clock((movement_clock_sample_t){now, at}, at));

    go(PAGE_HOME, 0);
    press(BSP_BTN_UP, true, at);
    render();
    assert(s_page == PAGE_WEEK && view.week_end == today && view.focus == 6);
    assert(view.page_number == 1 && view.page_count == 2);
    assert(!strcmp(view.subtitle, "2026/12/29 - 2027/01/04"));
    press(BSP_BTN_UP, false, at);
    press(BSP_BTN_UP, false, at);
    assert(s_week_day == today - 2);

    press(BSP_BTN_UP, true, at);
    render();
    assert(s_week_day == today - 9 && view.week_end == today - 7 && view.focus == 4);
    assert(view.page_number == 2 && view.week[4].count == 2);
    assert(!strcmp(view.subtitle, "2026/12/22 - 12/28"));
    press(BSP_BTN_UP, true, at);
    assert(s_week_day == today - 9);
    press(BSP_BTN_DOWN, true, at);
    assert(s_week_day == today - 2);
    press(BSP_BTN_UP, true, at);

    press(BSP_BTN_OK, false, at);
    render();
    assert(s_page == PAGE_HOURS && s_hours_day == today - 9 && view.kind == FEED_UI_HOURS);
    assert(!strcmp(view.title, "当日趋势") && strstr(view.subtitle, "2026/12/26"));
    assert(view.hours.total == 2 && view.hours.counts[8] == 2);
    press(BSP_BTN_OK, false, at);
    render();
    assert(s_page == PAGE_HISTORY && s_history_day == today - 9 && !s_history_follow_today);
    assert(!strcmp(view.title, "12/26 记录") && view.row_count == 2);
    assert(!strcmp(view.rows[0].name, "08:15") && !strcmp(view.rows[1].name, "08:00"));
    press(BSP_BTN_OK, true, at);
    assert(s_page == PAGE_HOURS && s_hours_day == today - 9);
    press(BSP_BTN_OK, true, at);
    assert(s_page == PAGE_WEEK && s_week_day == today - 9);

    // Short presses can select empty dates in this week, including its boundaries.
    for (unsigned i = 0; i < MOVEMENT_WEEK_DAYS; ++i) {
        press(BSP_BTN_UP, false, at);
    }
    assert(s_week_day == today - 13);
    press(BSP_BTN_OK, false, at);
    render();
    assert(s_page == PAGE_HOURS && !view.hours.total);
    press(BSP_BTN_OK, false, at);
    render();
    assert(s_page == PAGE_HISTORY && s_history_day == today - 13 && !view.row_count);
    press(BSP_BTN_OK, true, at);
    press(BSP_BTN_OK, true, at);
    for (unsigned i = 0; i < MOVEMENT_WEEK_DAYS; ++i) {
        press(BSP_BTN_DOWN, false, at);
    }
    assert(s_week_day == today - 7);
    press(BSP_BTN_DOWN, true, at);
    press(BSP_BTN_OK, false, at);
    render();
    assert(s_page == PAGE_HOURS && s_hours_day == today && !strcmp(view.title, "今日趋势"));
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_HISTORY && s_history_day == today && !s_history_follow_today);

    // A later-dated record after a clock correction gets its own partial week.
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = now + 2 * MOVEMENT_DAY}));
    go(PAGE_HOME, 0);
    press(BSP_BTN_UP, true, at);
    press(BSP_BTN_DOWN, true, at);
    render();
    assert(view.page_number == 1 && view.page_count == 3);
    assert(view.week_end == today + 7 && view.week_last_day == today + 2);
    assert(s_week_day == today + 2 && view.focus == 1 && view.week[1].count == 1);
    press(BSP_BTN_UP, false, at);
    press(BSP_BTN_UP, false, at);
    assert(s_week_day == today + 1);
    press(BSP_BTN_UP, true, at);
    render();
    assert(view.page_number == 2 && view.week_end == today && view.week_last_day == today);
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

static void display_settings(void)
{
    const int64_t second = 1000000;
    int64_t at = fake_now + second;
    feeding_defaults(&s_data);
    s_storage = true;
    s_attention = false;
    s_alarm_prompt = FEED_ALARM_PROMPT_NONE;
    movement_idle_t idle = {.last_input_us = at};
    enter_settings_group(SETTINGS_DEVICE, at);
    assert(update_screen(&idle, at + 20 * second - 1) == 85);
    assert(update_screen(&idle, at + 20 * second) == 25);
    assert(update_screen(&idle, at + 45 * second) == 0);

    // Brightness previews survive the exit prompt, then revert when discarded.
    s_focus = SET_BRIGHTNESS;
    press(BSP_BTN_OK, false, at);
    assert(repeat_field());
    press(BSP_BTN_DOWN, false, at);
    press(BSP_BTN_OK, false, at);
    assert(update_screen(&idle, at) == 80 && s_data.display.brightness == 85);
    press(BSP_BTN_OK, true, at);
    assert(update_screen(&idle, at) == 80);
    select_editor_exit(EDIT_EXIT_DISCARD, at);
    assert(update_screen(&idle, at) == 85 && s_page == PAGE_SETTINGS);

    enter_settings_group(SETTINGS_DEVICE, at);
    s_focus = SET_BRIGHTNESS;
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_UP, false, at);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_DOWN, false, at);
    assert(s_focus == SET_SCREEN_TIMEOUT);
    press(BSP_BTN_OK, false, at);
    const unsigned durations[] = {60, 120, 300, 15, 30, 45, 60};
    for (unsigned i = 0; i < sizeof(durations) / sizeof(*durations); ++i) {
        press(BSP_BTN_UP, false, at);
        assert(update_screen(&idle, at + durations[i] * second - 1) == 27);
        assert(update_screen(&idle, at + durations[i] * second) == 0);
    }
    press(BSP_BTN_OK, false, at);
    render();
    assert(!strcmp(setting_row(SET_SCREEN_TIMEOUT)->value, "1 分钟"));
    fail_save = true;
    save_settings_from_page(at);
    assert(s_page == PAGE_EDIT_EXIT && s_data.display.brightness == 85 && settings_changed());
    fail_save = false;
    press(BSP_BTN_OK, false, at);
    assert(flash.display.brightness == 90 && flash.display.timeout_index == 3);

    enter_settings_group(SETTINGS_DEVICE, at);
    s_focus = SET_POWER_SAVE;
    press(BSP_BTN_OK, false, at);
    render();
    assert(!strcmp(setting_row(SET_BRIGHTNESS)->value, "30%"));
    assert(!strcmp(setting_row(SET_SCREEN_TIMEOUT)->value, "15 秒"));
    assert(view.subtitle && view.hints_below);
    for (int i = 0; i < 2; ++i) {
        press(BSP_BTN_DOWN, false, at);
        press(BSP_BTN_OK, false, at);
        assert(!s_editing && s_notice);
    }
    press(BSP_BTN_UP, false, at);
    assert(!s_notice);
    save_settings_from_page(at);
    assert(flash.display.power_save && flash.display.brightness == 90 && flash.display.timeout_index == 3);
    assert(update_screen(&idle, at + 5 * second - 1) == 30);
    assert(update_screen(&idle, at + 5 * second) == 9);
    assert(update_screen(&idle, at + 15 * second) == 0);
    at += 16 * second;
    assert(movement_idle_key(&idle, BSP_BTN_OK, MOVEMENT_KEY_PRESS, at, false) == MOVEMENT_KEY_NONE);
    assert(update_screen(&idle, at) == 30);
    assert(movement_idle_key(&idle, BSP_BTN_OK, MOVEMENT_KEY_RELEASE, at, false) == MOVEMENT_KEY_NONE);
    go(PAGE_TRANSFER, 0);
    assert(update_screen(&idle, at + 15 * second) == 9 && idle.screen == MOVEMENT_SCREEN_DIM);

    enter_settings_group(SETTINGS_DEVICE, at);
    s_focus = SET_POWER_SAVE;
    press(BSP_BTN_OK, false, at);
    assert(update_screen(&idle, at) == 90 && update_screen(&idle, at + 60 * second) == 0);
    s_focus = SET_BRIGHTNESS;
    press(BSP_BTN_OK, false, at);
    for (int i = 0; i < 3; ++i) {
        press(BSP_BTN_UP, false, at);
    }
    assert(update_screen(&idle, at) == 100);
    for (int i = 0; i < 20; ++i) {
        press(BSP_BTN_DOWN, false, at);
    }
    press(BSP_BTN_OK, false, at);
    assert(update_screen(&idle, at) == FEED_BRIGHTNESS_MIN);
    s_focus = SET_POWER_SAVE;
    press(BSP_BTN_OK, false, at);
    assert(update_screen(&idle, at) == FEED_BRIGHTNESS_MIN);
    press(BSP_BTN_OK, true, at);
    select_editor_exit(EDIT_EXIT_DISCARD, at);
    assert(update_screen(&idle, at) == 30);
}

static void web_request(feeding_web_request_t *request)
{
    assert(portal_open && portal_managed && portal_accepting && !pending_request);
    pending_request = request;
    poll_transfer(fake_now);
    assert(!pending_request && portal_open);
}

static feeding_web_request_t stage_backup(const feeding_data_t *incoming, bool previous_format)
{
    size_t size = feeding_backup_size(incoming);
    feeding_web_request_t request = {.action = FEED_WEB_CHECK_BACKUP, .file = malloc(size)};
    assert(request.file && feeding_backup_write(incoming, request.file, size));
    if (previous_format) {
        request.file[6] = 3;
    }
    assert(feeding_backup_read(request.file, size, &request.file_count));
    web_request(&request);
    free(request.file);
    request.file = NULL;
    return request;
}

static feeding_web_request_t list_web_records(uint32_t day, unsigned type, unsigned page)
{
    feeding_web_request_t request = {.action = FEED_WEB_LIST, .input.list = {day, type, page}};
    web_request(&request);
    assert(request.result == FEED_WEB_OK);
    return request;
}

static void data_management_session(void)
{
    feeding_defaults(&s_data);
    s_storage = true;
    s_clock_ready = false;
    s_attention = false;
    s_alarm_prompt = FEED_ALARM_PROMPT_NONE;
    uint32_t old_day = MOVEMENT_DAY * 20;
    for (unsigned i = 0; i < 10; ++i) {
        assert(feeding_append(&s_data, (feeding_record_t){
            .stamp = old_day + (i ? i - 1 : 0), .id = 200 - i,
            .type = FEED_TYPE_POWDER, .ml = 100,
            .flags = FEED_RECORD_TYPE_CONFIRMED | FEED_RECORD_AMOUNT_CONFIRMED,
        }));
    }
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = old_day + 1, .type = FEED_TYPE_NURSING}));
    uint32_t new_day = old_day + MOVEMENT_DAY;
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = new_day, .type = FEED_TYPE_NURSING}));

    go(PAGE_MENU, MENU_DATA);
    press(BSP_BTN_OK, false, fake_now);
    feeding_web_request_t request = {.action = FEED_WEB_CLOCK, .input.clock = {new_day + 60, fake_now}};
    web_request(&request);
    assert(s_clock_ready && portal_open && flash.clock_seed == new_day + 60);

    request = list_web_records(UINT32_MAX, FEED_TYPE_COUNT, 0);
    assert(request.output.list.records.total == 12 && request.output.list.records.count == 8);
    assert(request.output.list.records.rows[0].record.stamp == new_day);
    request = list_web_records(old_day / MOVEMENT_DAY, FEED_TYPE_NURSING, 0);
    assert(request.output.list.records.total == 1 && request.output.list.records.rows[0].ordinal == 1);
    request = list_web_records(old_day / MOVEMENT_DAY, FEED_TYPE_POWDER, 1);
    feeding_record_page_t result = request.output.list.records;
    assert(result.total == 10 && result.count == 2 && result.page == 1);
    // Imported IDs need not follow the save order at a shared timestamp.
    assert(result.rows[0].record.id == 199 && result.rows[0].ordinal == 2);
    assert(result.rows[1].record.id == 200 && result.rows[1].ordinal == 1);
    unsigned day_records = feeding_day_records(&s_data, old_day / MOVEMENT_DAY, s_record_order);
    assert(feeding_record_at(&s_data, s_record_order[day_records - 2].index)->id == 199);
    assert(feeding_record_at(&s_data, s_record_order[day_records - 1].index)->id == 200);

    request = (feeding_web_request_t){.action = FEED_WEB_EDIT,
        .input.change = {.id = 199, .revision = request.output.list.revision, .stamp = new_day + 37,
                         .fields = FEED_WEB_FIELD_TIME}};
    web_request(&request);
    const feeding_record_t *edited = feeding_find_record(&flash, 199, NULL);
    assert(request.result == FEED_WEB_OK && edited && edited->stamp == new_day + 37);
    assert(edited->flags == (FEED_RECORD_TYPE_CONFIRMED | FEED_RECORD_AMOUNT_CONFIRMED));
    assert(edited->edited_at == new_day + 61 && edited->ml == 100);
    request.action = FEED_WEB_DELETE;
    request.input.change.id = 200;
    web_request(&request);
    assert(request.result == FEED_WEB_STALE && flash.count == 12);

    feeding_web_request_t list = list_web_records(old_day / MOVEMENT_DAY, FEED_TYPE_POWDER, 1);
    assert(list.output.list.records.count == 1 && list.output.list.records.rows[0].record.id == 200);
    request.input.change.revision = list.output.list.revision;
    web_request(&request);
    assert(request.result == FEED_WEB_OK && flash.count == 11 && !feeding_find_record(&flash, 200, NULL));
    list = list_web_records(old_day / MOVEMENT_DAY, FEED_TYPE_POWDER, 1);
    assert(list.output.list.records.page == 0 && list.output.list.records.total == 8);

    request = (feeding_web_request_t){.action = FEED_WEB_DOWNLOAD};
    web_request(&request);
    unsigned count;
    assert(request.result == FEED_WEB_OK && feeding_backup_read(request.file, request.size, &count) && count == 11);
    free(request.file);

    feeding_data_t incoming;
    feeding_defaults(&incoming);
    assert(feeding_append(&incoming, (feeding_record_t){.id = 501, .stamp = new_day + 2,
        .type = FEED_TYPE_POWDER, .ml = 110, .flags = FEED_RECORD_TYPE_CONFIRMED | FEED_RECORD_AMOUNT_CONFIRMED}));
    request = stage_backup(&incoming, false);
    assert(request.output.restore.report.additions == 1 && request.output.restore.report.type_confirmed == 1 &&
           request.output.restore.report.amount_confirmed == 1);
    uint32_t cancelled_ticket = request.output.restore.ticket;
    press(BSP_BTN_OK, true, fake_now);
    assert(!portal_open && s_page == PAGE_BIRTH_GUIDE && !s_data.birth_guide_done);
    s_focus = BIRTH_GUIDE_LATER;
    press(BSP_BTN_OK, false, fake_now);
    assert(!portal_open && s_page == PAGE_MENU && s_focus == MENU_DATA && !s_import && flash.count == 11);

    press(BSP_BTN_OK, false, fake_now);
    request = stage_backup(&incoming, false);
    uint32_t ticket = request.output.restore.ticket;
    request = (feeding_web_request_t){.action = FEED_WEB_CONFIRM,
        .input.restore = {.ticket = cancelled_ticket, .include_uncertain = true}};
    web_request(&request);
    assert(request.result == FEED_WEB_STALE && s_import);
    request.input.restore.ticket = ticket;
    fail_save = true;
    web_request(&request);
    assert(request.result == FEED_WEB_STORAGE && s_import && flash.count == 11 && s_data.count == 11);
    fail_save = false;

    // The OK-release that closes the hotspot races with a web confirmation.
    // The app drains the accepted request before shutting down the HTTP worker.
    movement_idle_t idle = {.last_input_us = fake_now};
    input_state_t keys = {0};
    s_attention = true;
    assert(send_key(&keys, &idle, MOVEMENT_KEY_PRESS, fake_now));
    assert(!s_attention);
    assert(!send_key(&keys, &idle, MOVEMENT_KEY_LONG, fake_now + 500000));
    pending_request = &request;
    assert(send_key(&keys, &idle, MOVEMENT_KEY_RELEASE, fake_now + 100000));
    assert(!portal_open && !s_import && request.result == FEED_WEB_OK && s_page == PAGE_MENU);
    assert(flash.count == 12 && feeding_find_record(&flash, 501, NULL)->flags ==
           (FEED_RECORD_TYPE_CONFIRMED | FEED_RECORD_AMOUNT_CONFIRMED));

    press(BSP_BTN_OK, false, fake_now);
    request = stage_backup(&incoming, false);
    assert(request.output.restore.state == FEED_IMPORT_UNCHANGED && flash.count == 12);
    return_home(fake_now);
    assert(!portal_open && s_page == PAGE_HOME);
}

static void web_record_add_and_edit(void)
{
    feeding_defaults(&s_data);
    s_storage = true;
    s_clock_ready = false;
    const uint32_t now = 50 * MOVEMENT_DAY + MOVEMENT_HOUR;
    go(PAGE_MENU, MENU_DATA);
    press(BSP_BTN_OK, false, fake_now);
    feeding_web_request_t list = list_web_records(UINT32_MAX, FEED_TYPE_COUNT, 0);
    assert(!list.output.list.clock_ready && list.output.list.records.total == 0);
    const uint32_t initial_revision = list.output.list.revision;

    feeding_web_request_t request = {.action = FEED_WEB_ADD, .input.change.revision = initial_revision};
    web_request(&request);
    assert(request.result == FEED_WEB_CLOCK_REQUIRED && !s_data.count);
    request = (feeding_web_request_t){.action = FEED_WEB_CLOCK, .input.clock = {now, fake_now}};
    web_request(&request);
    list = list_web_records(UINT32_MAX, FEED_TYPE_COUNT, 0);
    assert(list.output.list.clock_ready && list.output.list.now == now);

    request = (feeding_web_request_t){.action = FEED_WEB_ADD,
        .input.change = {.revision = initial_revision, .ml = 120, .type = FEED_TYPE_POWDER,
                         .fields = FEED_WEB_FIELD_TYPE | FEED_WEB_FIELD_ML}};
    web_request(&request);
    assert(request.result == FEED_WEB_OK && request.output.change.revision != initial_revision);
    const uint64_t first = request.output.change.id;
    const uint32_t saved_revision = request.output.change.revision;
    const feeding_record_t *record = feeding_find_record(&flash, first, NULL);
    assert(record && record->stamp == now && record->ml == 120 && !record->edited_at);
    assert(record->flags == (FEED_RECORD_TYPE_CONFIRMED | FEED_RECORD_AMOUNT_CONFIRMED));
    assert(s_alarm.armed && s_alarm.due == now + 3 * MOVEMENT_HOUR);
    web_request(&request);
    assert(request.result == FEED_WEB_STALE && flash.count == 1);

    request = (feeding_web_request_t){.action = FEED_WEB_ADD,
        .input.change = {.revision = saved_revision, .stamp = now + 1, .fields = FEED_WEB_FIELD_TIME}};
    web_request(&request);
    assert(request.result == FEED_WEB_FUTURE && flash.count == 1);
    request.input.change.stamp = now - 133;
    web_request(&request);
    uint64_t backfilled = request.output.change.id;
    assert(request.result == FEED_WEB_OK && backfilled != first && flash.count == 2);
    record = feeding_find_record(&flash, backfilled, NULL);
    assert(record && record->stamp == now - 133 && !record->ml && !record->flags);

    uint32_t revision = request.output.change.revision;
    request = (feeding_web_request_t){.action = FEED_WEB_EDIT,
        .input.change = {.id = first, .revision = revision, .type = FEED_TYPE_NURSING,
                         .fields = FEED_WEB_FIELD_TYPE | FEED_WEB_FIELD_ML}};
    fail_save = true;
    web_request(&request);
    assert(request.result == FEED_WEB_STORAGE && feeding_find_record(&flash, first, NULL)->ml == 120);
    fail_save = false;
    web_request(&request);
    record = feeding_find_record(&flash, first, NULL);
    assert(request.result == FEED_WEB_OK && record && record->id == first && record->stamp == now);
    assert(record->type == FEED_TYPE_NURSING && !record->ml && record->flags == FEED_RECORD_TYPE_CONFIRMED);
    assert(record->edited_at == now + 1 && s_alarm.armed && s_alarm.due == now + 3 * MOVEMENT_HOUR);

    list = list_web_records(now / MOVEMENT_DAY, FEED_TYPE_NURSING, 0);
    assert(list.output.list.records.total == 1 && list.output.list.records.rows[0].record.id == first);
    request = (feeding_web_request_t){.action = FEED_WEB_DELETE,
        .input.change = {.id = first, .revision = list.output.list.revision}};
    web_request(&request);
    assert(request.result == FEED_WEB_OK && flash.count == 1 && !feeding_find_record(&flash, first, NULL));
    assert(s_alarm.due == now - 133 + 3 * MOVEMENT_HOUR);

    while (s_data.count < FEEDING_CAPACITY) {
        assert(feeding_append(&s_data, (feeding_record_t){.stamp = now - 120}));
    }
    request = (feeding_web_request_t){.action = FEED_WEB_ADD, .input.change.revision = s_record_revision};
    web_request(&request);
    assert(request.result == FEED_WEB_FULL && s_data.count == FEEDING_CAPACITY);
    assert(feeding_find_record(&s_data, backfilled, NULL));
    return_home(fake_now);
    assert(s_page == PAGE_BIRTH_GUIDE);
    s_focus = BIRTH_GUIDE_LATER;
    press(BSP_BTN_OK, false, fake_now);
    unsigned writes = saves;
    assert(s_page == PAGE_HOME);
    press(BSP_BTN_OK, false, fake_now);
    assert(s_page == PAGE_HOME && s_data.count == FEEDING_CAPACITY && saves == writes);
    assert(feeding_find_record(&s_data, backfilled, NULL) && strstr(s_notice, "记录已满"));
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
    assert(s_page == PAGE_BIRTH && s_birth_from_guide && rows_on_page() == DATE_FIELDS);
    press(BSP_BTN_OK, true, at);
    assert(s_page == PAGE_BIRTH_GUIDE && !flash.birth_guide_done);
    press(BSP_BTN_OK, false, at);
    s_focus = MOVEMENT_MINUTES;
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_OK, true, at);
    render();
    assert(s_page == PAGE_EDIT_EXIT && s_focus == EDIT_EXIT_CONTINUE);
    assert(!strcmp(view.subtitle, "2026/12/08 09:00") && !flash.birth.birth_day);
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_BIRTH && s_focus == MOVEMENT_MINUTES && !flash.birth_guide_done && !flash.birth.birth_day);
    s_date = (movement_date_t){2026, 11, 8, 9, 0, 0};
    fail_save = true;
    save_on_exit(at);
    assert(s_page == PAGE_EDIT_EXIT && s_focus == EDIT_EXIT_SAVE && !flash.birth.birth_day);
    fail_save = false;
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_HOME && flash.birth_guide_done && flash.birth.birth_day);
    assert(flash.settings.enabled && !s_alarm.due && feeding_uses_powder(&flash.settings));

    s_data = flash;
    s_clock_ready = false;
    open_clock(PAGE_HOME);
    s_focus = CLOCK_YEAR + MOVEMENT_MINUTES;
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_OK, false, at);
    save_on_exit(at);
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
    assert(s_page == PAGE_BIRTH && !view.page_count && view.row_count == 5 && view.hints_below);
    assert(strcmp(view.rows[MOVEMENT_HOURS].name, "小时") == 0);
    assert(strcmp(view.rows[MOVEMENT_MINUTES].name, "分钟") == 0);
    s_date.minute = 46;
    save_on_exit(at);
    assert(s_page == PAGE_BIRTH && !s_birth.birth_day);
    s_date.minute = 14;
    s_focus = MOVEMENT_MINUTES;
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_UP, false, at);
    press(BSP_BTN_OK, false, at);
    save_on_exit(at);
    assert(s_page == PAGE_SETTINGS_GROUP && feeding_birth_stamp(s_birth) == birth);
    assert(feeding_birth_stamp(flash.birth) == birth);
    render();
    assert(strcmp(setting_row(SET_BIRTH)->value, "12/10 23:15") == 0);
    enter_settings_group(SETTINGS_PREFILL, at);
    render();
    assert(strcmp(setting_row(SET_POWDER)->value, "按龄 5–10") == 0);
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
    press(BSP_BTN_DOWN, true, day_one - second);
    press(BSP_BTN_OK, false, day_one - second);
    press(BSP_BTN_OK, false, day_one - second);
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
    enter_settings_group(SETTINGS_PREFILL, day_one);
    render();
    assert(strcmp(setting_row(SET_POWDER)->value, "按龄 10–20") == 0);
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
    assert(next_wait(MOVEMENT_SCREEN_OFF, day_three - second, 0) == 1001);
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
    s_data.record_keys = feeding_key_set(s_data.record_keys, FEED_CENTER, FEED_TYPE_UNKNOWN);
    s_data.settings.pattern = FEED_PATTERN_MIXED;
    s_data.prefs.ml[0] = 120;
    assert(apply_clock((movement_clock_sample_t){stamp, at}, at));
    go(PAGE_HOME, 0);
    press(BSP_BTN_OK, false, at);
    open_history(PAGE_TODAY);
    render();
    assert(view.row_count == 1 && !strcmp(view.rows[0].name, "09:00"));
    assert(view.rows[0].needs_review && view.rows[0].status == FEED_ROW_UNEDITED);
    press(BSP_BTN_OK, false, at);
    render();
    assert(!strcmp(view.rows[RECORD_TYPE].value, "type") && !strcmp(view.rows[RECORD_AMOUNT].value, "120 mL"));
    assert(!strcmp(view.rows[RECORD_SAVE].name, "保存记录"));
    s_focus = RECORD_TIME;
    press(BSP_BTN_OK, false, at);
    s_date = movement_date_decode(stamp - 60);
    s_focus = RECORD_TIME_CONFIRM;
    press(BSP_BTN_OK, false, at);
    s_focus = RECORD_SAVE;
    press(BSP_BTN_OK, false, at);
    assert(feeding_latest(&flash)->stamp == stamp - 60 && feeding_latest(&flash)->edited_at == stamp + 1);
    assert(feeding_latest(&flash)->flags == FEED_RECORD_DEFAULTS);
    render();
    assert(view.rows[0].needs_review && view.rows[0].status == FEED_ROW_EDITED);

    press(BSP_BTN_OK, false, at);
    s_focus = RECORD_CONFIRM;
    press(BSP_BTN_OK, false, at);
    s_focus = RECORD_SAVE;
    press(BSP_BTN_OK, false, at);
    const unsigned confirmed = FEED_RECORD_DEFAULTS | FEED_RECORD_TYPE_CONFIRMED | FEED_RECORD_AMOUNT_CONFIRMED;
    assert(feeding_latest(&flash)->flags == confirmed && feeding_latest(&flash)->edited_at == stamp + 1);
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
    s_data.record_keys = feeding_key_set(s_data.record_keys, FEED_CENTER, FEED_TYPE_UNKNOWN);
    s_data.birth_guide_done = 1;
    s_data.settings.pattern = FEED_PATTERN_MIXED;
    s_data.prefs.ml[0] = 120;
    assert(apply_clock((movement_clock_sample_t){stamp, at}, at));
    go(PAGE_HOME, 0);
    press(BSP_BTN_OK, false, at);
    assert(flash.count == 1 && feeding_latest(&flash)->type == FEED_TYPE_EXPRESSED);
    assert(feeding_latest(&flash)->ml == 120 && !feeding_latest(&flash)->edited_at);
    open_history(PAGE_TODAY);
    render();
    assert(view.row_count == 1 && view.rows[0].status == FEED_ROW_UNEDITED);
    press(BSP_BTN_OK, false, at);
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
    save_on_exit(at + 60 * second);
    assert(s_page == PAGE_RECORD && s_focus == RECORD_SAVE && s_record.ml == 115);
    press(BSP_BTN_OK, false, at + 60 * second);
    assert(s_page == PAGE_HISTORY && feeding_latest(&flash)->ml == 115);
    assert(feeding_latest(&flash)->edited_at == stamp + 61);
    assert(feeding_latest(&flash)->flags == (FEED_RECORD_DEFAULTS | FEED_RECORD_AMOUNT_CONFIRMED));
    open_history(PAGE_TODAY);
    render();
    assert(view.row_count == 1 && view.rows[0].status == FEED_ROW_EDITED);
}

static void record_exit_confirmation(void)
{
    int64_t at = fake_now + 1000000;
    uint32_t now = 100 * MOVEMENT_DAY + 3 * MOVEMENT_HOUR;
    feeding_defaults(&s_data);
    s_data.birth_guide_done = 1;
    assert(feeding_append(&s_data, (feeding_record_t){
        .stamp = now - 120, .type = FEED_TYPE_POWDER, .ml = 85, .flags = FEED_RECORD_DEFAULTS,
    }));
    assert(apply_clock((movement_clock_sample_t){now, at}, at));

    open_history(PAGE_TODAY);
    press(BSP_BTN_OK, false, at);
    s_focus = RECORD_AMOUNT;
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_UP, false, at);
    press(BSP_BTN_OK, true, at);
    assert(s_page == PAGE_EDIT_EXIT && s_focus == EDIT_EXIT_CONTINUE);
    select_editor_exit(EDIT_EXIT_CONTINUE, at);
    assert(s_page == PAGE_RECORD && s_focus == RECORD_AMOUNT && s_editing && s_record.ml == 86);
    press(BSP_BTN_OK, true, at);
    select_editor_exit(EDIT_EXIT_DISCARD, at);
    assert(s_page == PAGE_HISTORY && feeding_latest(&flash)->ml == 85);

    press(BSP_BTN_OK, false, at);
    s_focus = RECORD_TIME;
    press(BSP_BTN_OK, false, at);
    s_date = movement_date_decode(now - 180);
    press(BSP_BTN_OK, true, at);
    assert(s_editor_exit.destination.page == PAGE_RECORD);
    select_editor_exit(EDIT_EXIT_SAVE, at);
    assert(s_page == PAGE_RECORD && s_record.stamp == now - 180 && feeding_latest(&flash)->stamp == now - 120);
    return_home(at);
    fail_save = true;
    select_editor_exit(EDIT_EXIT_SAVE, at);
    assert(s_page == PAGE_EDIT_EXIT && feeding_latest(&flash)->stamp == now - 120);
    fail_save = false;
    select_editor_exit(EDIT_EXIT_SAVE, at);
    assert(s_page == PAGE_HOME && feeding_latest(&flash)->stamp == now - 180);
    assert(feeding_latest(&flash)->flags == FEED_RECORD_DEFAULTS);

    open_history(PAGE_TODAY);
    press(BSP_BTN_OK, false, at);
    s_focus = RECORD_TIME;
    press(BSP_BTN_OK, false, at);
    s_date = movement_date_decode(now - 240);
    return_home(at);
    select_editor_exit(EDIT_EXIT_SAVE, at);
    assert(s_page == PAGE_HOME && feeding_latest(&flash)->stamp == now - 240);
    assert(feeding_latest(&flash)->flags == FEED_RECORD_DEFAULTS);
}

static void reminder_after_clock_moves_back(void)
{
    const int64_t second = 1000000;
    int64_t at = fake_now + second;
    uint32_t day = 90 * MOVEMENT_DAY;
    feeding_defaults(&s_data);
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = day + 8 * MOVEMENT_HOUR}));
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = day + 10 * MOVEMENT_HOUR}));
    assert(apply_clock((movement_clock_sample_t){day + 14 * MOVEMENT_HOUR, at}, at));
    at += second;
    assert(apply_clock((movement_clock_sample_t){day + 9 * MOVEMENT_HOUR, at}, at));
    assert(s_alarm.due == day + 11 * MOVEMENT_HOUR && s_alarm.next_record == day + 10 * MOVEMENT_HOUR);
    at += MOVEMENT_HOUR * second;
    assert(next_wait(MOVEMENT_SCREEN_OFF, at - 2 * second, 0) == 2001);
    const unsigned tones = tone_count;
    assert(poll_alarm(at) && !s_alarm.next_record && s_alarm.due == day + 13 * MOVEMENT_HOUR);
    assert(!poll_alarm(at + MOVEMENT_HOUR * second) && tone_count == tones);
    assert(poll_alarm(at + 3 * MOVEMENT_HOUR * second) && s_attention && tone_count == tones + 1);
    acknowledge();
    fake_now = at + 3 * MOVEMENT_HOUR * second;
}

static void import_selection_at_capacity(void)
{
    static feeding_data_t incoming;
    feeding_defaults(&s_data);
    s_data.birth_guide_done = 1;
    assert(apply_clock((movement_clock_sample_t){2 * MOVEMENT_DAY, fake_now}, fake_now));
    for (unsigned i = 0; i < FEEDING_CAPACITY - 1; ++i) {
        assert(feeding_append(&s_data, (feeding_record_t){.stamp = 60 + i}));
    }
    feeding_defaults(&incoming);
    assert(feeding_append(&incoming, (feeding_record_t){.id = 8000, .stamp = 60, .ml = 95,
        .flags = FEED_RECORD_AMOUNT_CONFIRMED}));
    assert(feeding_append(&incoming, (feeding_record_t){.id = 8001, .stamp = MOVEMENT_DAY}));
    open_transfer(false, PAGE_MENU, fake_now);
    feeding_web_request_t preview = stage_backup(&incoming, false);
    assert(preview.result == FEED_WEB_OK && preview.output.restore.state == FEED_IMPORT_READY);
    const feeding_import_t *report = &preview.output.restore.report;
    assert(report->available == 1 && report->additions == 2 && report->uncertain == 1);
    assert(report->amount_confirmed == 1 && report->review_amount_confirmed == 1);

    feeding_web_request_t request = {.action = FEED_WEB_CONFIRM,
        .input.restore = {.ticket = preview.output.restore.ticket, .include_uncertain = true}};
    web_request(&request);
    assert(request.result == FEED_WEB_FULL && s_data.count == FEEDING_CAPACITY - 1);
    request.input.restore.include_uncertain = false;
    web_request(&request);
    assert(request.result == FEED_WEB_OK && request.output.restore.added == 1 && flash.count == FEEDING_CAPACITY);
    assert(feeding_find_record(&flash, 8001, NULL) && !feeding_find_record(&flash, 8000, NULL));

    preview = stage_backup(&incoming, false);
    assert(preview.result == FEED_WEB_OK && preview.output.restore.report.additions == 1);
    assert(preview.output.restore.report.uncertain == 1 && !preview.output.restore.report.available);
    request = (feeding_web_request_t){.action = FEED_WEB_CANCEL, .input.restore.ticket = preview.output.restore.ticket};
    web_request(&request);
    assert(request.result == FEED_WEB_OK && flash.count == FEEDING_CAPACITY);
    close_transfer(TRANSFER_CANCEL, fake_now);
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
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = now - 300, .ml = 110, .type = FEED_TYPE_POWDER}));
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
    enter_settings_group(SETTINGS_PREFILL, at);
    render();
    assert(strcmp(setting_row(SET_POWDER)->value, "按龄 90–120") == 0);
    press(BSP_BTN_OK, true, at);
    s_focus = SET_PREPARATION;
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_PREPARATION && s_focus == PREP_WATER);
    press(BSP_BTN_OK, false, at);
    for (unsigned i = 0; i < 7; ++i) {
        press(BSP_BTN_UP, true, at);
    }
    press(BSP_BTN_OK, false, at);
    assert(s_focus == PREP_WATER);
    press(BSP_BTN_DOWN, false, at);
    assert(s_focus == PREP_BASIS);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_UP, false, at);
    press(BSP_BTN_OK, false, at);
    assert(s_focus == PREP_BASIS && !flash.preparation_configured);
    save_on_exit(at);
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
    enter_settings_group(SETTINGS_PREFILL, at);
    s_focus = SET_POWDER;
    press(BSP_BTN_OK, false, at);
    assert(s_prefs.ml[1] == FIXED_UNSET && settings_changed());
    save_settings_from_page(at);
    assert(s_focus == SET_POWDER_ML && !strcmp(s_notice, "请填写固定奶量"));
    press(BSP_BTN_OK, true, at);
    select_editor_exit(EDIT_EXIT_DISCARD, at);
    assert(s_settings_group == SETTINGS_FEEDING && !settings_changed());
    s_focus = SET_PREPARATION;
    press(BSP_BTN_OK, false, at);
    render();
    assert(view.row_count == 2 && !strcmp(view.rows[PREP_BASIS].value, "仅保存温度"));
    press(BSP_BTN_OK, true, at);
    assert(s_page == PAGE_SETTINGS_GROUP && !flash.preparation_configured);
    press(BSP_BTN_OK, false, at);

    press(BSP_BTN_OK, false, at);
    for (unsigned i = 0; i < 4; ++i) {
        press(BSP_BTN_UP, true, at);
    }
    press(BSP_BTN_OK, false, at);
    fail_save = true;
    save_on_exit(at);
    assert(s_page == PAGE_EDIT_EXIT && s_focus == EDIT_EXIT_SAVE && s_preparation_water_c == 40);
    assert(!saved_preparation() && !flash.preparation_configured);
    fail_save = false;
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_SETTINGS_GROUP && s_focus == SET_PREPARATION);
    assert(!strcmp(s_notice, "设置已保存") && !settings_changed());
    assert(flash.count == 1 && flash.preparation_configured && flash.prefs.ml[1] == FEED_PREFILL_AGE);
    assert(saved_preparation()->water_c == 40 && saved_preparation()->status == FEED_PLAN_PENDING);
    render();
    assert(!strcmp(setting_row(SET_PREPARATION)->value, "40 °C · 已保存"));

    return_home(at);
    assert(s_page == PAGE_HOME && flash.preparation_configured);
    go(PAGE_REFERENCE, FEED_REF_PREPARATION);
    render();
    assert(view.preparation_saved && !view.preparation);

    s_data = flash;
    enter_settings_group(SETTINGS_FEEDING, at);
    s_focus = SET_PREPARATION;
    press(BSP_BTN_OK, false, at);
    assert(s_preparation_water_c == 40 && rows_on_page() == 3);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_UP, false, at);
    press(BSP_BTN_OK, true, at);
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_PREPARATION && s_editing && s_preparation_water_c == 41);
    press(BSP_BTN_DOWN, false, at);
    press(BSP_BTN_OK, false, at);

    press(BSP_BTN_DOWN, false, at);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_UP, false, at);
    press(BSP_BTN_UP, false, at);
    press(BSP_BTN_OK, false, at);
    save_on_exit(at);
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
    assert(s_page == PAGE_PREPARATION && s_preparation_clear && flash.preparation_configured);
    save_on_exit(at);
    assert(s_page == PAGE_SETTINGS_GROUP && !flash.preparation_configured && flash.count == 1);
}

static void white_noise_flow(void)
{
    const int64_t second = 1000000;
    int64_t at = fake_now + second;
    feeding_defaults(&s_data);
    s_storage = true;
    s_data.settings.first_at = 100 * MOVEMENT_DAY + 300;
    assert(apply_clock((movement_clock_sample_t){100 * MOVEMENT_DAY, at}, at));
    go(PAGE_MENU, MENU_NOISE);
    render();
    assert(!strcmp(view.rows[MENU_NOISE].name, "白噪音"));
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_NOISE && !s_noise_until);
    render();
    assert(!view.noise_playing && view.row_count == NOISE_ITEMS);
    press(BSP_BTN_OK, false, at);
    assert(noise_level == 15 && noise_length == 15);
    render();
    assert(view.noise_playing && !strcmp(view.rows[NOISE_PLAY].value, "15:00"));
    assert(!poll_noise(at + second / 2));
    assert(poll_noise(at + second) && s_noise_seconds == 899);
    render();
    assert(view.noise_playing && view.row_count == 2 && !strcmp(view.rows[NOISE_PLAY].value, "14:59"));
    unsigned stops = stop_requests;
    press(BSP_BTN_DOWN, false, at + second);
    press(BSP_BTN_OK, false, at + second);
    assert(s_focus == NOISE_VOLUME && s_editing);
    press(BSP_BTN_UP, false, at + second);
    assert(noise_level == 20 && s_noise_until == at + 900 * second);
    render();
    assert(view.noise_playing && view.editing && !strcmp(view.rows[NOISE_VOLUME].value, "20%"));
    assert(!strcmp(view.rows[NOISE_PLAY].value, "14:59"));
    press(BSP_BTN_OK, false, at + second);
    press(BSP_BTN_UP, false, at + second);
    press(BSP_BTN_OK, false, at + second);
    assert(!s_noise_until && stop_requests == stops + 1);
    render();
    assert(!view.noise_playing && view.row_count == NOISE_ITEMS);
    ++stops;
    press(BSP_BTN_DOWN, false, at + second);
    press(BSP_BTN_DOWN, false, at + second);
    press(BSP_BTN_OK, false, at + second);
    assert(s_focus == NOISE_TIMER && s_editing);
    press(BSP_BTN_UP, false, at + second);
    press(BSP_BTN_OK, false, at + second);
    press(BSP_BTN_UP, false, at + second);
    press(BSP_BTN_UP, false, at + second);
    press(BSP_BTN_OK, false, at + second);
    assert(noise_level == 20 && noise_length == 30);
    input_state_t keys = {0};
    movement_idle_t idle = {.last_input_us = at};
    int64_t deadline = at + 1801 * second;
    assert(!send_key(&keys, &idle, MOVEMENT_KEY_PRESS, deadline - 50000));
    assert(poll_noise(deadline) && !s_noise_until && stop_requests == stops + 1);
    assert(!send_key(&keys, &idle, MOVEMENT_KEY_RELEASE, deadline + 50000));
    assert(!s_noise_until);
    ++stops;
    at += 1802 * second;
    press(BSP_BTN_OK, false, at);
    noise_error = true;
    assert(poll_noise(at) && !s_noise_until && stop_requests == stops + 1);
    ++stops;
    noise_error = false;
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_OK, true, at);
    assert(s_page == PAGE_MENU && s_focus == MENU_NOISE && !s_noise_until && stop_requests == stops + 1);
    ++stops;
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_OK, false, at);
    assert(noise_level == 15 && noise_length == 15);
    return_home(at);
    assert(s_page == PAGE_HOME && !s_noise_until && stop_requests == stops + 1);
    ++stops;
    go(PAGE_MENU, MENU_NOISE);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_OK, false, at);
    assert(poll_alarm(at) && s_attention && s_page == PAGE_HOME && !s_noise_until);
    render();
    assert(!view.noise_playing && view.attention && view.kind == FEED_UI_HOME);
    assert(stop_requests == stops + 1 && !s_data.count);
    acknowledge();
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
    render();
    assert(view.attention && !view.alarm_confirmed && !view.has_latest && !view.alarm_muted);
    assert(send_key(&keys, &idle, MOVEMENT_KEY_PRESS, due));
    assert(!s_attention && idle.screen == MOVEMENT_SCREEN_BRIGHT && stop_requests == stops + 1);
    render();
    assert(view.alarm_confirmed && !view.attention && view.alarm == FEED_ALARM_DUE);
    assert(!view.has_latest && !view.today_count);
    assert(!flash.count && confirmations == records);
    assert(!send_key(&keys, &idle, MOVEMENT_KEY_LONG, due + 500000));
    assert(!send_key(&keys, &idle, MOVEMENT_KEY_RELEASE, due + 2 * second));
    assert(!flash.count && confirmations == records);

    poll_alarm(due + 2 * second + 100000);
    assert(!send_key(&keys, &idle, MOVEMENT_KEY_PRESS, due + 2 * second + 100000));
    assert(send_key(&keys, &idle, MOVEMENT_KEY_RELEASE, due + 2 * second + 200000));
    assert(flash.count == 1 && confirmations == records + 1 && s_page == PAGE_HOME);
    assert(feeding_latest(&flash)->stamp == stamp + 302 && flash.settings.enabled);
    assert(s_alarm.armed && s_alarm.due == stamp + 302 + 180 * 60);
    render();
    assert(!view.alarm_confirmed && view.today_count == 1 && view.record_wait);
    // An already settled deadline restored from storage proves no user action.
    assert(feeding_settle(&s_data, s_alarm.due));
    assert(apply_clock((movement_clock_sample_t){s_alarm.due + 60, due + 3 * second}, due + 3 * second));
    render();
    assert(view.alarm == FEED_ALARM_DUE && !view.attention && !view.alarm_confirmed);
    assert(apply_clock((movement_clock_sample_t){stamp, due + 4 * second}, due + 4 * second));
    render();
    assert(view.future_only && !view.has_latest && !view.elapsed.unit);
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
    s_data.prefs.ml[1] = 120;
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = stamp, .ml = 100}));
    assert(apply_clock((movement_clock_sample_t){stamp, at}, at));
    const feeding_record_t *original = feeding_latest(&flash);
    uint64_t original_id = original->id;
    open_history(PAGE_TODAY);
    press(BSP_BTN_OK, false, at);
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

static void age_and_recent_settings(void)
{
    int64_t at = fake_now + 1000000;
    uint32_t now = 140 * MOVEMENT_DAY + 12 * MOVEMENT_HOUR;
    feeding_defaults(&s_data);
    s_data.birth.birth_day = now / MOVEMENT_DAY - 34;
    s_data.birth.birth_minute = 1;
    s_storage = true;
    for (unsigned i = 0; i < 5; ++i) {
        feeding_record_t r = {
            .type = FEED_TYPE_POWDER, .ml = 110 + i * 5, .stamp = now - (5 - i) * 7200,
            .flags = FEED_RECORD_TYPE_CONFIRMED | FEED_RECORD_AMOUNT_CONFIRMED,
        };
        assert(feeding_append(&s_data, r));
    }
    assert(apply_clock((movement_clock_sample_t){now, at}, at));
    uint32_t due = s_alarm.due;
    assert(due == now + MOVEMENT_HOUR);
    enter_settings_group(SETTINGS_FEEDING, at);
    press(BSP_BTN_DOWN, false, at);
    press(BSP_BTN_DOWN, false, at);
    assert(s_focus == SET_AGE);
    press(BSP_BTN_OK, false, at);
    render();
    assert(view.row_count == 7 && !strcmp(view.rows[4].value, "120 mL"));
    s_focus = 4;
    press(BSP_BTN_OK, false, at);
    render();
    assert(s_age_type == FEED_TYPE_LIQUID && !strcmp(view.rows[4].value, "样本不足"));
    s_focus = 6;
    press(BSP_BTN_OK, false, at);
    render();
    assert(s_page == PAGE_DAILY && view.row_count == 7 && !strcmp(view.rows[1].value, "600–700 mL"));
    press(BSP_BTN_OK, true, at);
    press(BSP_BTN_OK, true, at);
    assert(s_page == PAGE_SETTINGS_GROUP && s_focus == SET_AGE && !settings_changed());

    enter_settings_group(SETTINGS_PREFILL, at);
    s_focus = SET_POWDER_ML;
    adjust_settings(1, 10);
    assert(s_prefs.stage_ml[0] == 100);
    adjust_settings(-1, -10);
    assert(!settings_changed());
    adjust_settings(1, 10);
    save_settings_from_page(at);
    assert(flash.prefs.stage_ml[0] == 100 && !flash.prefs.stage_ml[1]);
    enter_settings_group(SETTINGS_PREFILL, at);
    s_focus = SET_POWDER;
    for (unsigned i = 0; i < 3; ++i) {
        press(BSP_BTN_OK, false, at);
    }
    assert(s_prefs.ml[1] == FEED_PREFILL_RECENT && !setting_visible(SET_POWDER_ML));
    save_settings_from_page(at);
    enter_settings_group(SETTINGS_REMINDER, at);
    s_focus = SET_INTERVAL_MODE;
    adjust_settings(-1, -1);
    assert(s_birth.interval_mode == FEED_INTERVAL_RECENT);
    save_settings_from_page(at);
    assert(s_focus == SET_RECENT_INTERVAL && flash.birth.interval_mode == FEED_INTERVAL_MANUAL);
    press(BSP_BTN_OK, false, at);
    assert(s_prefs.recent_min == 120 && !flash.prefs.recent_min);
    save_settings_from_page(at);
    assert(flash.prefs.recent_min == 120 && flash.settings.interval_min == 180);
    s_data = flash;
    rebase_alarm(at);
    assert(s_alarm.due == due && s_alarm.armed);
    return_home(at);
    press(BSP_BTN_OK, false, at);
    assert(feeding_latest(&flash)->ml == 120 && feeding_latest(&flash)->flags == FEED_RECORD_DEFAULTS);
    assert(s_alarm.due == now + 7200 && !flash.retained.record_id);
    feeding_recent_t recent = feeding_recent(&s_data, now, s_record_order);
    assert(recent.count[1] == 5);
    enter_settings_group(SETTINGS_REMINDER, at);
    s_focus = SET_INTERVAL_MODE;
    adjust_settings(1, 1);
    adjust_settings(-1, -1);
    assert(!settings_changed());
    return_home(at);
    assert(s_page == PAGE_HOME);
}

static void trend_filter_navigation(void)
{
    int64_t at = fake_now + 1000000;
    uint32_t now;
    assert(movement_date_encode((movement_date_t){2026, 12, 12, 17, 0, 0}, &now));
    feeding_defaults(&s_data);
    s_data.settings.enabled = 0;
    s_storage = true;
    s_data.birth_guide_done = 1;
    feeding_record_t r = {.type = FEED_TYPE_POWDER, .ml = 90,
                          .flags = FEED_RECORD_TYPE_CONFIRMED | FEED_RECORD_AMOUNT_CONFIRMED};
    for (int i = 0; i < 7; ++i) {
        r.stamp = now - i * MOVEMENT_HOUR;
        assert(feeding_append(&s_data, r));
    }
    r.stamp = now - 7 * MOVEMENT_DAY;
    assert(feeding_append(&s_data, r));
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = now, .type = FEED_TYPE_NURSING}));
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = now - MOVEMENT_DAY, .type = FEED_TYPE_NURSING}));
    assert(apply_clock((movement_clock_sample_t){now, at}, at));
    go(PAGE_HOME, 0);
    press(BSP_BTN_UP, true, at);
    render();
    assert(!strcmp(view.filter, "全部") && view.trend->actual.count == 9);
    press(BSP_BTN_DOWN, false, at);
    press(BSP_BTN_DOWN, false, at);
    render();
    assert(view.filter_focus && view.trend->actual.count == 2);
    press(BSP_BTN_OK, true, at);
    assert(!s_filter_focus && s_filter == FEED_TYPE_COUNT && s_page == PAGE_WEEK);
    for (int i = 0; i < 4; ++i) {
        press(BSP_BTN_DOWN, false, at);
    }
    press(BSP_BTN_OK, false, at);
    assert(s_filter == FEED_TYPE_POWDER && !s_filter_focus);
    press(BSP_BTN_DOWN, false, at);
    press(BSP_BTN_UP, true, at);
    assert(s_week_day == today_day() - 7 && !s_filter_focus && s_filter == FEED_TYPE_POWDER);
    press(BSP_BTN_DOWN, true, at);
    press(BSP_BTN_OK, false, at);
    render();
    assert(s_page == PAGE_HOURS && view.trend->actual.total == 630);
    press(BSP_BTN_UP, false, at);
    render();
    assert(s_filter == FEED_TYPE_EXPRESSED && !view.filter_focus && !view.trend->actual.count);
    press(BSP_BTN_UP, false, at);
    render();
    assert(s_filter == FEED_TYPE_NURSING && !view.trend->volume && s_trend_volume);
    assert(view.trend->actual.total == 1 && view.trend->comparable && view.trend->previous.total == 1);
    assert(view.trend->bars[17] == 1 && view.trend->previous_bars[17] == 1);
    press(BSP_BTN_DOWN, false, at);
    press(BSP_BTN_DOWN, false, at);
    render();
    assert(s_filter == FEED_TYPE_POWDER && !view.filter_focus && view.trend->volume);
    assert(view.trend->actual.total == 630 && !view.trend->counts_comparable);
    press(BSP_BTN_OK, false, at);
    render();
    assert(view.page_count == 2 && view.row_count == 6);
    for (int i = 0; i < 6; ++i) {
        press(BSP_BTN_DOWN, false, at);
    }
    render();
    assert(view.page_number == 2 && view.row_count == 1);
    press(BSP_BTN_DOWN, false, at);
    press(BSP_BTN_DOWN, false, at);
    render();
    assert(s_filter == FEED_TYPE_LIQUID && !view.row_count && view.filter_focus);
    press(BSP_BTN_OK, true, at);
    assert(s_filter == FEED_TYPE_POWDER && s_focus == 6);
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_RECORD && s_record.stamp == now - 6 * MOVEMENT_HOUR);
    s_record.type = FEED_TYPE_LIQUID;
    s_focus = RECORD_SAVE;
    press(BSP_BTN_OK, false, at);
    render();
    assert(s_page == PAGE_HISTORY && s_focus == 5 && view.row_count == 6 && !view.page_count);
    assert(view.notice && strstr(view.notice, "移出"));
    press(BSP_BTN_UP, true, at);
    assert(s_history_day == today_day() - 7);
    press(BSP_BTN_DOWN, true, at);
    assert(s_history_day == today_day());
    press(BSP_BTN_OK, true, at);
    press(BSP_BTN_OK, true, at);
    assert(s_page == PAGE_WEEK && s_filter == FEED_TYPE_POWDER);
    press(BSP_BTN_OK, true, at);
    assert(s_page == PAGE_HOME && s_filter == FEED_TYPE_COUNT && s_trend_volume);
    press(BSP_BTN_DOWN, true, at);
    press(BSP_BTN_UP, false, at);
    assert(s_page == PAGE_TODAY && s_filter == FEED_TYPE_UNKNOWN && !s_filter_focus);
    press(BSP_BTN_DOWN, false, at);
    render();
    assert(s_filter == FEED_TYPE_COUNT && view.trend->volume && view.trend->actual.count == 8);
    assert(view.trend->counts_comparable && !view.trend->comparable && view.trend->previous_bars[17] == 1);
    press(BSP_BTN_DOWN, false, at);
    press(BSP_BTN_OK, false, at);
    render();
    assert(s_page == PAGE_HISTORY && s_filter == FEED_TYPE_NURSING && view.row_count == 1);
    press(BSP_BTN_UP, false, at);
    press(BSP_BTN_UP, false, at);
    press(BSP_BTN_UP, false, at);
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_TREND_OPTIONS);
    press(BSP_BTN_DOWN, false, at);
    press(BSP_BTN_DOWN, false, at);
    press(BSP_BTN_OK, false, at);
    render();
    assert(s_page == PAGE_STATS && view.row_count == 7);
    press(BSP_BTN_OK, true, at);
    press(BSP_BTN_UP, false, at);
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_HISTORY && s_filter == FEED_TYPE_NURSING && !s_trend_volume);
    press(BSP_BTN_OK, true, at);
    assert(s_page == PAGE_TODAY);
    press(BSP_BTN_UP, true, at);
    assert(s_page == PAGE_HOURS && s_hours_day == today_day() - 1);
    render();
    assert(s_filter == FEED_TYPE_NURSING && view.trend->actual.count == 1);
    press(BSP_BTN_DOWN, true, at);
    press(BSP_BTN_UP, false, at);
    render();
    assert(s_page == PAGE_TODAY && !view.trend->volume && view.trend->actual.total == 8);
    assert(view.trend->comparable && view.trend->previous.total == 1);
    press(BSP_BTN_OK, true, at);
    assert(s_page == PAGE_HOME);

    r = (feeding_record_t){.stamp = now, .type = FEED_TYPE_EXPRESSED, .ml = 80,
                           .flags = FEED_RECORD_TYPE_CONFIRMED};
    assert(feeding_append(&s_data, r));
    press(BSP_BTN_DOWN, true, at);
    for (unsigned i = 1; i <= FILTER_OPTIONS; ++i) {
        press(BSP_BTN_DOWN, false, at);
        render();
        assert(s_filter == filters[i % FILTER_OPTIONS] && !view.filter_focus);
        if (s_filter == FEED_TYPE_EXPRESSED) {
            assert(!view.trend->volume && view.trend->actual.total == 1 && view.trend->actual.pending_ml == 80);
        } else if (s_filter == FEED_TYPE_POWDER) {
            assert(view.trend->volume && view.trend->actual.total == 540);
        }
    }
    press(BSP_BTN_OK, true, at);
}

static void review_during_duplicate_protection(void)
{
    const int64_t second = 1000000;
    const bsp_btn_t buttons[] = {BSP_BTN_UP, BSP_BTN_OK, BSP_BTN_DOWN};
    const char *const labels[] = {"上键", "OK键", "下键"};
    uint32_t stamp;
    assert(movement_date_encode((movement_date_t){2026, 12, 12, 23, 59, 59}, &stamp));
    for (unsigned i = 0; i < FEED_KEY_COUNT; ++i) {
        int64_t at = fake_now + second;
        feeding_defaults(&s_data);
        s_data.birth_guide_done = 1;
        s_data.settings.enabled = i != FEED_DOWN;
        s_data.prefs.ml[FEED_TYPE_POWDER - FEED_TYPE_EXPRESSED] = 90;
        // Two explicit keys and Follow Default all resolve to powdered formula.
        s_data.record_keys = feeding_key_set(FEED_KEY_DEFAULTS, FEED_UP, FEED_TYPE_POWDER);
        assert(apply_clock((movement_clock_sample_t){stamp, at}, at));
        go(PAGE_HOME, 0);
        press(buttons[i], false, at);
        feeding_record_t saved = *feeding_latest(&flash);
        assert(saved.ml == 90 && !(saved.flags & FEED_RECORD_AMOUNT_CONFIRMED));
        unsigned writes = saves, blocked = rejections, tones = confirmations;
        uint32_t due = s_alarm.due;
        at += second;
        poll_alarm(at);
        render();
        assert(view.today_count == 0 && view.record_wait == 59 && !strcmp(view.review_key, labels[i]));
        press(buttons[(i + 1) % FEED_KEY_COUNT], false, at);
        assert(s_page == PAGE_HOME && rejections == blocked + 1);
        press(buttons[i], false, at);
        render();
        assert(s_page == PAGE_RECORD && s_record.id == saved.id && view.focus == RECORD_CONFIRM);
        assert(view.row_count == 5 && !strcmp(view.rows[view.focus].name, "确认并保存"));
        assert(!strcmp(view.rows[4].name, "删除记录"));
        assert(saves == writes && rejections == blocked + 1 && confirmations == tones);
        press(BSP_BTN_OK, true, at);
        assert(s_page == PAGE_HOME && saves == writes && feeding_latest(&flash)->flags == saved.flags);

        // A failed confirmation must preserve the draft without inserting a second entry.
        press(buttons[i], false, at);
        fail_save = true;
        press(BSP_BTN_OK, false, at);
        assert(s_page == PAGE_RECORD && saves == writes && feeding_latest(&flash)->flags == saved.flags);
        fail_save = false;
        press(BSP_BTN_OK, false, at);
        render();
        const feeding_record_t *confirmed = feeding_latest(&flash);
        assert(s_page == PAGE_HOME && saves == writes + 1 && flash.count == 1);
        assert(confirmed->id == saved.id && confirmed->stamp == saved.stamp && !confirmed->edited_at);
        assert((confirmed->flags & FEED_RECORD_TYPE_CONFIRMED) && (confirmed->flags & FEED_RECORD_AMOUNT_CONFIRMED));
        assert(view.record_wait == 59 && s_alarm.due == due && confirmations == tones);

        // Reopening an already confirmed feed is harmless, including at the last protected second.
        at += 58 * second;
        press(buttons[i], false, at);
        assert(s_page == PAGE_RECORD);
        press(BSP_BTN_OK, false, at);
        assert(s_page == PAGE_HOME && saves == writes + 1);
        press(buttons[i], false, at + second);
        assert(s_page == PAGE_HOME && flash.count == 2 && feeding_latest(&flash)->id != saved.id);
    }

    int64_t at = fake_now + second;
    press(BSP_BTN_DOWN, false, at);
    assert(s_page == PAGE_RECORD);
    s_focus = RECORD_AMOUNT;
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_UP, false, at);
    press(BSP_BTN_OK, true, at);
    assert(s_page == PAGE_EDIT_EXIT && s_editor_exit.destination.page == PAGE_HOME);
    select_editor_exit(EDIT_EXIT_DISCARD, at);
    assert(s_page == PAGE_HOME && feeding_latest(&flash)->ml == 90);
    press(BSP_BTN_DOWN, false, at);
    s_focus = RECORD_AMOUNT;
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_UP, false, at);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_DOWN, false, at);
    press(BSP_BTN_DOWN, false, at);
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_HOME && flash.count == 2 && feeding_latest(&flash)->ml == 91);

    // A same-second replacement (such as a web entry) cannot inherit the shortcut.
    feeding_record_t replacement = {.type = FEED_TYPE_POWDER, .stamp = feeding_latest(&flash)->stamp};
    assert(feeding_append(&s_data, replacement));
    poll_alarm(at);
    render();
    assert(view.record_wait && !view.review_key);
    press(BSP_BTN_DOWN, false, at);
    assert(s_page == PAGE_HOME && s_data.count == 3 && !strcmp(s_notice, "本次未记"));
}

static void record_sound_settings(void)
{
    int64_t at = fake_now + 1000000;
    feeding_defaults(&s_data);
    s_data.birth_guide_done = 1;
    s_data.settings.volume = 70;
    assert(apply_clock((movement_clock_sample_t){75 * MOVEMENT_DAY, at}, at));
    enter_settings_group(SETTINGS_DEVICE, at);
    s_focus = SET_RECORD_SOUND;
    press(BSP_BTN_DOWN, false, at);
    render();
    assert(s_focus == SET_RECORD_VOLUME && !view.page_count && view.row_count == 9 && view.focus == 6);
    assert(!strcmp(setting_row(SET_RECORD_VOLUME)->value, "45%"));
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_DOWN, false, at);
    assert(s_editing && s_record_volume == 40 && s_data.record_volume == 45);
    press(BSP_BTN_UP, false, at);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_OK, true, at);
    assert(s_page == PAGE_SETTINGS);

    enter_settings_group(SETTINGS_DEVICE, at);
    s_focus = SET_RECORD_VOLUME;
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_DOWN, true, at);
    assert(s_record_volume == 5);
    press(BSP_BTN_UP, true, at);
    press(BSP_BTN_UP, true, at);
    assert(s_record_volume == 100);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_OK, true, at);
    select_editor_exit(EDIT_EXIT_DISCARD, at);
    assert(s_data.record_volume == 45);

    enter_settings_group(SETTINGS_DEVICE, at);
    s_focus = SET_RECORD_VOLUME;
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_DOWN, false, at);
    press(BSP_BTN_OK, false, at);
    save_settings_from_page(at);
    assert(flash.record_volume == 40 && flash.settings.volume == 70);
    return_home(at);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_DOWN, false, at);
    assert(s_data.count == 1 && confirmation_volume == 40 && rejection_volume == 40);
    uint32_t due = s_alarm.due;

    enter_settings_group(SETTINGS_DEVICE, at);
    s_focus = SET_RECORD_SOUND;
    press(BSP_BTN_OK, false, at);
    render();
    assert(!setting_row(SET_RECORD_VOLUME) && view.row_count == 8);
    save_settings_from_page(at);
    assert(flash.record_silent && flash.record_volume == 40 && s_alarm.due == due);
    enter_settings_group(SETTINGS_DEVICE, at);
    s_focus = SET_RECORD_SOUND;
    press(BSP_BTN_OK, false, at);
    render();
    assert(!strcmp(setting_row(SET_RECORD_VOLUME)->value, "40%"));
}

static void undo_and_delete_records(void)
{
    const int64_t second = 1000000;
    int64_t at = fake_now + second;
    uint32_t now = 80 * MOVEMENT_DAY + 12 * MOVEMENT_HOUR;
    s_storage = true;
    s_attention = false;
    s_alarm_prompt = FEED_ALARM_PROMPT_NONE;
    feeding_defaults(&s_data);
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = now - 601}));
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = now - 600}));
    assert(apply_clock((movement_clock_sample_t){now, at}, at));
    go(PAGE_MENU, MENU_UNDO);
    render();
    assert(!strcmp(view.rows[MENU_UNDO].name, "撤销最近"));
    press(BSP_BTN_OK, false, at);
    render();
    assert(s_page == PAGE_UNDO && !strcmp(view.title, "撤销最近"));
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_HOME && flash.count == 1 && feeding_latest(&flash)->stamp == now - 601);

    unsigned writes = saves;
    press(BSP_BTN_OK, true, at);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_OK, false, at);
    render();
    assert(s_page == PAGE_UNDO_CONFIRM && s_focus == REMOVE_CANCEL && strstr(view.notice, "10分钟"));
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_MENU && flash.count == 1 && writes == saves);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_DOWN, false, at);
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_HOME && !flash.count && !s_alarm.armed);

    // Recheck the age at confirmation, and never undo a feed added during the dialog.
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = now - 600}));
    go(PAGE_MENU, MENU_UNDO);
    press(BSP_BTN_OK, false, at);
    at += second;
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_UNDO_CONFIRM);
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = now}));
    press(BSP_BTN_DOWN, false, at);
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_MENU && s_data.count == 2);
    s_clock_ready = false;
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_UNDO_CONFIRM && s_focus == REMOVE_CANCEL);
    press(BSP_BTN_OK, true, at);
    assert(s_page == PAGE_MENU && s_data.count == 2);

    // Delete the last row on page two, with identical timestamps and a different type hidden.
    feeding_defaults(&s_data);
    for (unsigned i = 0; i < 7; ++i) {
        assert(feeding_append(&s_data, (feeding_record_t){.stamp = now, .type = FEED_TYPE_POWDER, .ml = 80 + i}));
    }
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = now, .type = FEED_TYPE_NURSING}));
    assert(apply_clock((movement_clock_sample_t){now, at}, at));
    s_filter = FEED_TYPE_POWDER;
    open_history(PAGE_TODAY);
    for (unsigned i = 0; i < 6; ++i) {
        press(BSP_BTN_DOWN, false, at);
    }
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_RECORD && s_record.ml == 80);
    uint64_t deleted_id = s_record.id;
    s_record.ml = 99;
    press(BSP_BTN_UP, false, at);
    render();
    assert(s_focus == RECORD_DELETE && !strcmp(view.rows[s_focus].name, "删除记录"));
    press(BSP_BTN_OK, false, at);
    render();
    assert(s_page == PAGE_RECORD_DELETE && s_focus == REMOVE_CANCEL && strstr(view.subtitle_detail, "80 mL"));
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_RECORD && s_record.ml == 99 && flash.count == 8);
    press(BSP_BTN_OK, false, at);
    return_home(at);
    assert(s_page == PAGE_EDIT_EXIT);
    select_editor_exit(EDIT_EXIT_CONTINUE, at);
    assert(s_page == PAGE_RECORD && s_focus == RECORD_DELETE);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_DOWN, false, at);
    fail_save = true;
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_RECORD_DELETE && flash.count == 8 && s_data.count == 8 && s_notice);
    fail_save = false;
    press(BSP_BTN_OK, false, at);
    render();
    assert(s_page == PAGE_HISTORY && s_filter == FEED_TYPE_POWDER && s_focus == 5 && view.row_count == 6);
    assert(!feeding_find_record(&flash, deleted_id, NULL) && flash.count == 7);
    assert(feeding_record_at(&flash, 0)->type == FEED_TYPE_NURSING);
    assert(feeding_record_at(&flash, 6)->ml == 81);

    open_record(feeding_record_at(&s_data, 0), true);
    press(BSP_BTN_DOWN, false, at);
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_RECORD_DELETE && s_focus == REMOVE_CANCEL);
    press(BSP_BTN_DOWN, false, at);
    press(BSP_BTN_OK, false, at);
    assert(s_page == PAGE_HOME && flash.count == 6 && feeding_record_at(&flash, 0)->ml == 86);
}

static void date_key_repeat(void)
{
    const page_t pages[] = {PAGE_CLOCK, PAGE_BIRTH, PAGE_FIRST, PAGE_RECORD_TIME};
    uint32_t stamp;
    assert(movement_date_encode((movement_date_t){2026, 12, 12, 23, 59, 0}, &stamp));
    int64_t at = fake_now;
    for (unsigned i = 0; i < sizeof(pages) / sizeof(*pages); ++i) {
        for (unsigned field = MOVEMENT_YEAR; field <= MOVEMENT_MINUTES; ++field) {
            open_date(pages[i], stamp);
            s_focus = field + (s_page == PAGE_CLOCK ? CLOCK_YEAR : 0);
            assert(!repeat_field());
            press(BSP_BTN_OK, false, at);
            assert(s_editing && repeat_field());
            movement_date_t expected = s_date;
            for (int dir = 1; dir >= -1; dir -= 2) {
                input_state_t keys = {0};
                movement_idle_t idle = {0};
                bsp_btn_t btn = dir == 1 ? BSP_BTN_UP : BSP_BTN_DOWN;
                input_t input = {.button = btn, .event = MOVEMENT_KEY_PRESS, .at = at};
                assert(!handle_input_event(&keys, &idle, input, at));
                at += 1000000;
                input = (input_t){.button = btn, .event = MOVEMENT_KEY_LONG, .at = at};
                assert(handle_input_event(&keys, &idle, input, at));
                for (int tick = 0; tick < 4; ++tick) {
                    if (tick) {
                        at = keys.repeat_at;
                        assert(!poll_key_repeat(&keys, &idle, at - 1));
                        assert(poll_key_repeat(&keys, &idle, at));
                    }
                    movement_date_adjust(&expected, field, dir);
                    uint32_t actual, wanted;
                    assert(movement_date_encode(s_date, &actual) && movement_date_encode(expected, &wanted));
                    assert(actual == wanted && keys.repeat_at > at);
                }
                input = (input_t){.button = btn, .event = MOVEMENT_KEY_RELEASE, .at = ++at};
                assert(!handle_input_event(&keys, &idle, input, at));
                assert(!keys.repeat_at && !poll_key_repeat(&keys, &idle, at + 1000000));
            }
            assert(!date_changed());
        }
    }
}

static void screen_off_home_timeout(void)
{
    const int64_t second = 1000000;
    int64_t at = fake_now + second;
    const uint32_t stamp = 100 * MOVEMENT_DAY;
    input_state_t keys = {0};
    movement_idle_t idle = {.last_input_us = at};
    feeding_defaults(&s_data);
    s_storage = true;
    s_attention = false;
    s_alarm_prompt = FEED_ALARM_PROMPT_NONE;
    assert(apply_clock((movement_clock_sample_t){stamp, at}, at));
    unsigned writes = saves;
    go(PAGE_WEEK, 0);
    s_filter = FEED_TYPE_POWDER;
    assert(update_screen(&idle, at + 20 * second) && idle.screen == MOVEMENT_SCREEN_DIM);
    assert(!keys.screen_home_at);
    at += 45 * second;
    assert(!update_screen(&idle, at) && idle.screen == MOVEMENT_SCREEN_OFF);
    screen_turned_off(&keys, at);
    assert(next_wait(idle.screen, at, keys.screen_home_at) == 60001);
    assert(!poll_screen_home(&keys, at + 60 * second - 1));
    assert(s_page == PAGE_WEEK && s_filter == FEED_TYPE_POWDER);
    // Waking just before expiry preserves the page and consumes the whole gesture.
    assert(!send_key(&keys, &idle, MOVEMENT_KEY_PRESS, at + 60 * second - 1));
    assert(!keys.screen_home_at && !poll_screen_home(&keys, at + 60 * second));
    assert(!send_key(&keys, &idle, MOVEMENT_KEY_RELEASE, at + 61 * second));
    assert(s_page == PAGE_WEEK && s_filter == FEED_TYPE_POWDER);

    // A fresh minute starts at the actual power-saving screen-off transition.
    s_data.display.power_save = true;
    at += 76 * second;
    assert(!update_screen(&idle, at));
    screen_turned_off(&keys, at);
    assert(!poll_screen_home(&keys, at + 59 * second));
    assert(poll_screen_home(&keys, at + 60 * second));
    assert(!keys.screen_home_at && s_page == PAGE_HOME && s_filter == FEED_TYPE_COUNT);
    assert(!update_screen(&idle, at + 60 * second) && idle.screen == MOVEMENT_SCREEN_OFF);
    assert(next_wait(idle.screen, at + 60 * second, keys.screen_home_at) == portMAX_DELAY);
    assert(!send_key(&keys, &idle, MOVEMENT_KEY_PRESS, at + 61 * second));
    assert(!send_key(&keys, &idle, MOVEMENT_KEY_RELEASE, at + 62 * second));
    assert(s_page == PAGE_HOME && !s_data.count && saves == writes);

    at += 80 * second;
    enter_settings_group(SETTINGS_DEVICE, at);
    s_focus = SET_THEME;
    press(BSP_BTN_OK, false, at);
    screen_turned_off(&keys, at);
    assert(poll_screen_home(&keys, keys.screen_home_at));
    assert(s_page == PAGE_EDIT_EXIT && s_focus == EDIT_EXIT_CONTINUE && settings_changed());
    assert(s_editor_exit.destination.page == PAGE_HOME && saves == writes);
    select_editor_exit(EDIT_EXIT_DISCARD, at);
    assert(s_page == PAGE_HOME && !s_data.settings.dark);

    // Neither an unfinished first-run guide nor a retry is a choice to discard data.
    s_clock_back = PAGE_HOME;
    go(PAGE_BIRTH_GUIDE, BIRTH_GUIDE_EDIT);
    screen_turned_off(&keys, at);
    assert(poll_screen_home(&keys, keys.screen_home_at) && s_page == PAGE_HOME);
    assert(!s_data.birth_guide_done && saves == writes);
    go(PAGE_RETRY, 0);
    screen_turned_off(&keys, at);
    assert(!poll_screen_home(&keys, keys.screen_home_at) && s_page == PAGE_RETRY && !keys.screen_home_at);

    assert(feeding_append(&s_data, (feeding_record_t){.stamp = stamp, .ml = 85}));
    open_record(feeding_record_at(&s_data, 0), false);
    s_record.ml = 90;
    go(PAGE_RECORD_DELETE, REMOVE_CONFIRM);
    screen_turned_off(&keys, at);
    assert(poll_screen_home(&keys, keys.screen_home_at));
    assert(s_page == PAGE_EDIT_EXIT && s_focus == EDIT_EXIT_CONTINUE && s_data.count == 1);
    select_editor_exit(EDIT_EXIT_CONTINUE, at);
    assert(s_page == PAGE_RECORD && s_record.ml == 90 && feeding_latest(&s_data)->ml == 85);
    assert(saves == writes);
}

static void screen_off_background_noise(void)
{
    const int64_t second = 1000000;
    int64_t at = fake_now + second;
    const uint32_t stamp = 110 * MOVEMENT_DAY;
    input_state_t keys = {0};
    feeding_defaults(&s_data);
    s_data.settings.first_at = stamp + 90;
    assert(apply_clock((movement_clock_sample_t){stamp, at}, at));
    go(PAGE_MENU, MENU_NOISE);
    press(BSP_BTN_OK, false, at);
    s_noise_volume = 1;
    press(BSP_BTN_OK, false, at);
    int64_t until = s_noise_until;
    unsigned stops = stop_requests;
    screen_turned_off(&keys, at + 15 * second);
    assert(next_wait(MOVEMENT_SCREEN_OFF, at + 15 * second, keys.screen_home_at) == 60001);
    assert(poll_screen_home(&keys, at + 75 * second));
    assert(s_page == PAGE_HOME && until && s_noise_until == until && stop_requests == stops);
    assert(next_wait(MOVEMENT_SCREEN_OFF, at + 75 * second, keys.screen_home_at) == 15001);
    assert(!poll_noise(at + 76 * second));
    go(PAGE_MENU, MENU_NOISE);
    render();
    assert(!strcmp(view.rows[MENU_NOISE].value, "播放中"));
    press(BSP_BTN_OK, false, at + 76 * second);
    assert(s_page == PAGE_NOISE && s_noise_volume == 1 && s_noise_until == until);
    screen_turned_off(&keys, at + 80 * second);
    assert(next_wait(MOVEMENT_SCREEN_OFF, at + 80 * second, keys.screen_home_at) == 10001);
    assert(poll_alarm(at + 90 * second) && s_attention && !s_noise_until && stop_requests == stops + 1);
    acknowledge();

    // An alarm must also interrupt playback after automatic navigation.
    at += 100 * second;
    s_data.settings.first_at = stamp + MOVEMENT_DAY + 90;
    assert(apply_clock((movement_clock_sample_t){stamp + MOVEMENT_DAY, at}, at));
    go(PAGE_MENU, MENU_NOISE);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_OK, false, at);
    screen_turned_off(&keys, at + 15 * second);
    assert(poll_screen_home(&keys, at + 75 * second) && s_page == PAGE_HOME && s_noise_until);
    assert(poll_alarm(at + 90 * second) && s_attention && !s_noise_until);
    acknowledge();

    at += 100 * second;
    go(PAGE_MENU, MENU_NOISE);
    press(BSP_BTN_OK, false, at);
    press(BSP_BTN_OK, false, at);
    unsigned cues = confirmations;
    until = s_noise_until;
    screen_turned_off(&keys, at + 15 * second);
    assert(poll_screen_home(&keys, at + 75 * second));
    press(BSP_BTN_OK, false, at + 76 * second);
    assert(flash.count == 1 && confirmations == cues && s_noise_until == until);
    assert(poll_noise(until) && !s_noise_until && s_page == PAGE_HOME);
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
    save_on_exit(start);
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
    assert(view.storage_ready && !view.latest_ml && strstr(view.notice, "已记录"));
    assert(view.today_count == 1 && view.record_wait == 59);

    assert(view.review_key && !strcmp(view.review_key, "OK键"));
    press(BSP_BTN_OK, false, start + second);
    assert(s_page == PAGE_RECORD && s_record.id == record->id && !rejections);
    press(BSP_BTN_OK, true, start + second);
    assert(s_page == PAGE_HOME);
    press(BSP_BTN_DOWN, false, start + second);
    assert(s_data.count == 1 && flash.count == 1 && confirmations == 1 && rejections == 1);
    assert(s_alarm.due == initial + 5 * 60 && strcmp(s_notice, "本次未记") == 0);
    render();
    assert(view.today_count == 1 && view.record_wait == 59);

    // Today's log opens the saved record even during duplicate protection.
    int64_t edit_at = start + 5 * second;
    assert(expire_feedback(edit_at) && !s_notice);
    press(BSP_BTN_DOWN, true, edit_at);
    press(BSP_BTN_OK, false, edit_at);
    press(BSP_BTN_OK, false, edit_at);
    assert(s_page == PAGE_RECORD && s_record.id == record->id);
    press(BSP_BTN_OK, false, edit_at);
    press(BSP_BTN_UP, false, edit_at);
    press(BSP_BTN_OK, false, edit_at);
    press(BSP_BTN_DOWN, false, edit_at);
    press(BSP_BTN_OK, false, edit_at);
    press(BSP_BTN_UP, true, edit_at);
    press(BSP_BTN_OK, false, edit_at);
    press(BSP_BTN_DOWN, false, edit_at);
    press(BSP_BTN_DOWN, false, edit_at);
    press(BSP_BTN_DOWN, false, edit_at);
    press(BSP_BTN_OK, false, edit_at);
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
    assert(next_wait(MOVEMENT_SCREEN_OFF, deadline - 2 * second, 0) == 2001);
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
           next_wait(MOVEMENT_SCREEN_OFF, deadline + second, 0) == portMAX_DELAY);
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
    assert(s_page == PAGE_TRANSFER && portal_open && !portal_managed);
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
    assert(s_page == PAGE_EDIT_EXIT && s_focus == EDIT_EXIT_CONTINUE);
    press(BSP_BTN_OK, false, fake_now);
    assert(s_page == PAGE_SETTINGS_GROUP && s_focus == SET_THEME && s_settings.dark);
    return_home(fake_now);
    press(BSP_BTN_DOWN, false, fake_now);
    press(BSP_BTN_DOWN, false, fake_now);
    press(BSP_BTN_OK, false, fake_now);
    render();
    assert(s_page == PAGE_HOME && !view.dark);

    // Data management is now in the main menu. Inspection alone does not write.
    press(BSP_BTN_OK, true, fake_now);
    render();
    assert(s_page == PAGE_MENU && !strcmp(view.rows[MENU_DATA].name, "数据管理"));
    press(BSP_BTN_UP, false, fake_now);
    press(BSP_BTN_UP, false, fake_now);
    assert(s_focus == MENU_DATA);
    press(BSP_BTN_OK, false, fake_now);
    assert(portal_open && portal_managed && s_page == PAGE_TRANSFER);
    feeding_data_t incoming;
    feeding_defaults(&incoming);
    incoming.next_id = 100;
    assert(feeding_append(&incoming, *feeding_record_at(&s_data, 0)));
    assert(feeding_append(&incoming, (feeding_record_t){.stamp = initial + 60, .ml = 80, .type = FEED_TYPE_POWDER}));
    feeding_web_request_t imported = stage_backup(&incoming, false);
    assert(imported.result == FEED_WEB_OK && imported.output.restore.state == FEED_IMPORT_READY);
    assert(s_data.count == 1 && s_import_report.additions == 1 && s_import_report.retained == 1);
    imported = (feeding_web_request_t){.action = FEED_WEB_CONFIRM,
        .input.restore = {.ticket = imported.output.restore.ticket, .include_uncertain = true}};
    web_request(&imported);
    assert(imported.result == FEED_WEB_OK && imported.output.restore.state == FEED_IMPORT_SAVED);
    assert(portal_open && s_page == PAGE_TRANSFER && flash.count == 2);
    imported = stage_backup(&incoming, false);
    assert(imported.output.restore.state == FEED_IMPORT_UNCHANGED && flash.count == 2);
    assert(feeding_record_at(&s_data, 0)->ml == 80);
    // Both trends link to the entries for the displayed date.
    return_home(fake_now);
    press(BSP_BTN_UP, true, fake_now);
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
    press(BSP_BTN_DOWN, true, fake_now);
    press(BSP_BTN_OK, false, fake_now);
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
    assert(s_page == PAGE_RECORD && s_data.count == 3 && confirmations == 2 && rejections == 1);
    press(BSP_BTN_OK, true, fake_now);
    render();
    assert(s_page == PAGE_HOME && view.record_wait == 60);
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
    assert(view.row_count == MENU_ITEMS && !view.page_count);
    press(BSP_BTN_UP, false, fake_now);
    render();
    assert(s_focus == MENU_SETTINGS && !view.page_count);
    enter_settings_group(SETTINGS_DEVICE, fake_now);
    s_focus = SET_RECORD_GUARD;
    render();
    assert(!view.page_count && view.row_count == 8 && view.focus == 6);
    s_focus = SET_CLEAR_RECORDS;
    render();
    assert(!view.page_count && view.focus == 7 && view.row_count == 8);
    assert(!strcmp(view.rows[view.row_count - 1].name, "清空记录"));
    enter_settings_group(SETTINGS_REMINDER, fake_now);
    s_focus = SET_VOLUME;
    press(BSP_BTN_OK, false, fake_now);
    press(BSP_BTN_UP, false, fake_now);
    press(BSP_BTN_OK, false, fake_now);
    render();
    assert(view.row_count == 4 && !view.page_count);
    assert(!strcmp(view.footer, "OK键 选择   长按 退出") && !flash.settings.volume);
    press(BSP_BTN_OK, true, fake_now);
    assert(s_page == PAGE_EDIT_EXIT && s_focus == EDIT_EXIT_CONTINUE);
    press(BSP_BTN_DOWN, false, fake_now);
    press(BSP_BTN_DOWN, false, fake_now);
    press(BSP_BTN_OK, false, fake_now);
    assert(s_page == PAGE_SETTINGS && !flash.settings.volume);

    // A partial final history page still counts its earlier rows.
    for (unsigned i = 0; i < 5; ++i) {
        assert(feeding_append(&s_data, (feeding_record_t){.stamp = s_now - i}));
    }
    open_history(PAGE_TODAY);
    render();
    assert(view.row_count == 6 && view.page_number == 1 && view.page_count == 2);
    for (unsigned i = 0; i < 6; ++i) {
        press(BSP_BTN_DOWN, false, fake_now);
    }
    render();
    assert(view.row_count == 1 && view.focus == 0 && view.page_number == 2 && view.page_count == 2);
    press(BSP_BTN_UP, false, fake_now);
    render();
    assert(view.row_count == 6 && view.focus == 5 && view.page_number == 1);

    // Seven-day browsing includes a short last page and future-dated records.
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = s_now - 7 * MOVEMENT_DAY}));
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = s_now + 8 * MOVEMENT_DAY}));
    return_home(fake_now);
    press(BSP_BTN_UP, true, fake_now);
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
    assert(view.page_number == 2);
    press(BSP_BTN_DOWN, true, fake_now);
    render();
    assert(view.page_number == 1 && view.page_count == 4);
    assert(view.week_last_day == today_day() + 8 && view.focus == 0);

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
    save_on_exit(fake_now);
    assert(s_page == PAGE_BIRTH && !s_birth.birth_day);
    s_date = (movement_date_t){2026, 11, 8, 0, 0, 0};
    save_on_exit(fake_now);
    assert(s_page == PAGE_SETTINGS_GROUP && s_birth.birth_day && flash.birth.birth_day);
    render();
    assert(strcmp(setting_row(SET_PROFILE)->name, "喂养方式") == 0);
    assert(strcmp(setting_row(SET_BIRTH)->value, "11/08 00:00") == 0);
    assert(strcmp(setting_row(SET_PROFILE)->value, "纯配方") == 0);
    assert(s_settings.formula_type == FEED_TYPE_POWDER);
    enter_settings_group(SETTINGS_PREFILL, fake_now);
    render();
    assert(strcmp(setting_row(SET_POWDER)->value, "按龄留空") == 0);
    assert(!setting_row(SET_POWDER_ML));
    enter_settings_group(SETTINGS_REMINDER, fake_now);
    s_focus = SET_INTERVAL_MODE;
    press(BSP_BTN_OK, false, fake_now);
    press(BSP_BTN_UP, false, fake_now);
    press(BSP_BTN_OK, false, fake_now);
    render();
    assert(view.dirty && !strcmp(view.subtitle, "当前年龄无自动间隔"));
    assert(!strcmp(view.footer, "OK键 选择   长按 退出"));
    assert(!strcmp(setting_row(SET_INTERVAL_MODE)->value, "按龄"));
    uint32_t active_due = s_alarm.due;
    assert(s_alarm.armed);
    return_home(fake_now);
    assert(s_page == PAGE_EDIT_EXIT && s_focus == EDIT_EXIT_CONTINUE);
    fail_save = true;
    select_editor_exit(EDIT_EXIT_SAVE, fake_now);
    assert(s_page == PAGE_EDIT_EXIT && flash.birth.interval_mode == FEED_INTERVAL_MANUAL);
    fail_save = false;
    press(BSP_BTN_OK, false, fake_now);
    assert(s_page == PAGE_HOME);
    assert(flash.birth.birth_minute == 1);
    assert(flash.settings.birth_defaults_set && flash.settings.formula_type == FEED_TYPE_POWDER);
    assert(flash.birth.interval_mode == FEED_INTERVAL_AUTO_FORMULA);
    assert(s_alarm.armed && s_alarm.due == active_due);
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
    assert(active_due > s_now && active_due < s_now + 1800);
    assert(poll_alarm(fake_now + (active_due - s_now) * second));
    assert(s_attention);
    acknowledge();
    assert(next_wait(MOVEMENT_SCREEN_OFF, midnight_at - second, 0) == 1001);
    assert(poll_alarm(midnight_at));
    assert(s_alarm_interval == 180 && !s_alarm.armed && s_alarm.due == active_due);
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
    enter_settings_group(SETTINGS_PREFILL, midnight_at);
    render();
    assert(strcmp(setting_row(SET_POWDER)->value, "按龄 90–120") == 0);
    s_focus = SET_POWDER;
    press(BSP_BTN_OK, false, midnight_at);
    press(BSP_BTN_DOWN, false, midnight_at);
    assert(s_focus == SET_POWDER_ML);
    press(BSP_BTN_OK, false, midnight_at);
    press(BSP_BTN_UP, false, midnight_at);
    assert(s_prefs.ml[1] == 91 && flash.prefs.ml[1] == FEED_PREFILL_AGE);
    press(BSP_BTN_OK, false, midnight_at);
    save_settings_from_page(midnight_at);
    assert(flash.prefs.ml[1] == 91);
    uint16_t saved_default_ml = flash.prefs.ml[1];
    press(BSP_BTN_OK, false, midnight_at);
    feeding_birth_settings_t saved_birth = flash.birth;
    s_focus = SET_POWDER;
    press(BSP_BTN_OK, false, midnight_at);
    render();
    assert(!s_prefs.ml[1] && !setting_row(SET_POWDER_ML));
    press(BSP_BTN_OK, false, midnight_at);
    press(BSP_BTN_OK, false, midnight_at);
    press(BSP_BTN_OK, false, midnight_at);
    assert(s_prefs.ml[1] == saved_default_ml && !settings_changed());
    press(BSP_BTN_OK, true, midnight_at);
    s_focus = SET_BIRTH;
    press(BSP_BTN_OK, false, midnight_at);
    s_focus = DATE_CLEAR;
    press(BSP_BTN_OK, false, midnight_at);
    render();
    assert(s_date_clear && view.dirty && flash.birth.birth_day);
    press(BSP_BTN_OK, false, midnight_at);
    render();
    assert(!view.dirty && !s_date_clear);
    press(BSP_BTN_OK, false, midnight_at);
    save_on_exit(midnight_at);
    assert(s_page == PAGE_SETTINGS_GROUP && !s_birth.birth_day);
    assert(!flash.birth.birth_day && !flash.birth.birth_minute);
    return_home(midnight_at);
    assert(s_page == PAGE_HOME);
    render();
    assert(!view.birth_age.known);

    // A manually scheduled first reminder at midnight still fires when auto timing changes.
    feeding_defaults(&s_data);
    s_data.settings.enabled = 0;
    s_data.birth = saved_birth;
    s_data.prefs.ml[1] = saved_default_ml;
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
    save_on_exit(midnight_at);
    assert(s_page == PAGE_SETTINGS_GROUP && flash.settings.first_at == before_month_one + 1800);
    assert(!flash.settings.enabled && !s_alarm.armed);
    save_settings_from_page(midnight_at);
    assert(flash.settings.enabled && flash.settings.first_at == before_month_one + 1800);
    assert(s_alarm.armed && s_alarm_interval == 0);
    unsigned prior_tones = tone_count;
    assert(poll_alarm(midnight_at + 1800 * second));
    assert(s_alarm_interval == 180 && s_attention && tone_count == prior_tones + 1);

    // Clearing is a separate Settings action. Cancel is selected by default.
    acknowledge();
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = s_now - 10, .ml = 100}));
    assert(feeding_append(&s_data, (feeding_record_t){.stamp = s_now, .type = FEED_TYPE_POWDER}));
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
    assert(!view.page_count && view.focus == 8 && view.row_count == 9);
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
    assert(flash.prefs.ml[1] == saved_default_ml);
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

    // After midnight, the record remains in the previous day's log.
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
    assert(view.now / MOVEMENT_DAY > view.latest / MOVEMENT_DAY);
    assert(view.today_count == 0 && view.record_wait == 59);
    press(BSP_BTN_DOWN, true, record_at + second);
    press(BSP_BTN_OK, false, record_at + second);
    press(BSP_BTN_UP, true, record_at + second);
    press(BSP_BTN_OK, false, record_at + second);
    assert(s_page == PAGE_RECORD && s_record.id == recent_id && s_record.stamp == last_second);
    assert(s_record.type == FEED_TYPE_POWDER && s_record.ml == saved_default_ml);
    render();
    assert(!view.subtitle);
    // Confirming the same minute keeps the time and does not mark a manual edit.
    s_focus = RECORD_TIME;
    press(BSP_BTN_OK, false, record_at + second);
    s_focus = RECORD_TIME_CONFIRM;
    press(BSP_BTN_OK, false, record_at + second);
    assert(s_page == PAGE_RECORD && s_record.stamp == last_second);
    s_focus = RECORD_SAVE;
    press(BSP_BTN_OK, false, record_at + second);
    assert(s_page == PAGE_HISTORY && !feeding_latest(&flash)->edited_at);
    press(BSP_BTN_OK, false, record_at + second);
    step_field(1, false);
    assert(s_record.type == FEED_TYPE_LIQUID && s_record.ml == saved_default_ml);
    press(BSP_BTN_OK, true, record_at + second);
    select_editor_exit(EDIT_EXIT_DISCARD, record_at + second);
    press(BSP_BTN_OK, false, record_at + second);
    s_record.ml = 75;
    s_focus = RECORD_SAVE;
    fail_save = true;
    press(BSP_BTN_OK, false, record_at + second);
    assert(s_page == PAGE_RECORD && feeding_latest(&flash)->ml == saved_default_ml);
    assert(!feeding_latest(&flash)->edited_at);
    fail_save = false;
    press(BSP_BTN_OK, false, record_at + second);
    assert(s_page == PAGE_HISTORY && feeding_latest(&flash)->ml == 75 && feeding_latest(&flash)->id == recent_id);
    assert(feeding_latest(&flash)->edited_at == last_second + 2);
    press(BSP_BTN_OK, false, record_at + second);
    render();
    assert(strstr(view.subtitle, "修改于"));
    return_from_record();
    press(BSP_BTN_DOWN, true, record_at + second);
    render();
    assert(s_page == PAGE_HISTORY && !view.row_count);

    // Read a previous-format backup, review same-second records, and skip them if requested.
    feeding_defaults(&incoming);
    incoming.next_id = recent_id + 1024;
    assert(feeding_append(&incoming, (feeding_record_t){.stamp = last_second, .ml = 80}));
    assert(feeding_append(&incoming, (feeding_record_t){.stamp = last_second + 1, .ml = 90}));
    go(PAGE_MENU, MENU_DATA);
    press(BSP_BTN_OK, false, record_at + second);
    imported = stage_backup(&incoming, true);
    assert(imported.result == FEED_WEB_OK && imported.output.restore.state == FEED_IMPORT_READY);
    assert(s_import_report.additions == 2 && s_import_report.uncertain == 1);
    assert(imported.output.restore.count == 1 && imported.output.restore.review[0].stamp == last_second);
    imported = (feeding_web_request_t){.action = FEED_WEB_CONFIRM,
        .input.restore.ticket = imported.output.restore.ticket};
    web_request(&imported);
    assert(imported.result == FEED_WEB_OK && imported.output.restore.added == 1);
    assert(portal_open && flash.count == 2 && feeding_find_record(&flash, recent_id, NULL)->ml == 75);
    imported = stage_backup(&incoming, true);
    assert(imported.result == FEED_WEB_OK && imported.output.restore.state == FEED_IMPORT_READY);
    assert(s_import_report.additions == 1 && s_import_report.uncertain == 1);
    imported = (feeding_web_request_t){.action = FEED_WEB_CANCEL,
        .input.restore.ticket = imported.output.restore.ticket};
    web_request(&imported);
    assert(imported.result == FEED_WEB_OK && imported.output.restore.state == FEED_IMPORT_CANCELLED);
    assert(!s_import && flash.count == 2);
    press(BSP_BTN_OK, true, fake_now);
    assert(s_page == PAGE_MENU && s_focus == MENU_DATA && !portal_open);
    newborn_transition();
    first_phone_sync_opens_birth_guide();
    record_confirmation();
    edit_after_clock_setup();
    unified_feeding_settings();
    preparation_saves_without_clock_or_parent_save();
    alarm_key_flow_at_home();
    alarm_key_flow_while_editing(false);
    alarm_key_flow_while_editing(true);
    data_management_session();
    web_record_add_and_edit();
    home_feed_summary();
    reminder_settings_home();
    option_navigation();
    display_settings();
    settings_exit_and_phone_clock();
    home_record_shortcuts();
    profile_and_prefill();
    profile_schedule();
    home_trend_shortcuts();
    week_navigation();
    record_exit_confirmation();
    reminder_after_clock_moves_back();
    import_selection_at_capacity();
    white_noise_flow();
    age_and_recent_settings();
    trend_filter_navigation();
    review_during_duplicate_protection();
    record_sound_settings();
    undo_and_delete_records();
    date_key_repeat();
    screen_off_home_timeout();
    screen_off_background_noise();
    puts("Feeding app flow tests passed");
}
