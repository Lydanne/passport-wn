#include "feeding_backup.h"
#include "feeding_sound.h"
#include "feeding_store.h"
#include "feeding_transfer.h"
#include "feeding_ui.h"
#include "movement_clock.h"
#include "movement_idle.h"
#include "movement_transfer.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bsp_battery.h"
#include "bsp_button.h"
#include "bsp_display.h"
#include "bsp_pins.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "lvgl.h"

#ifndef FEEDING_BUILD_DATE
#define FEEDING_BUILD_DATE "2020-01-01"
#endif

typedef enum {
    PAGE_HOME, PAGE_MENU, PAGE_NOISE, PAGE_WEEK, PAGE_TODAY, PAGE_HISTORY, PAGE_RECORD, PAGE_RETRY,
    PAGE_SETTINGS, PAGE_SETTINGS_GROUP, PAGE_CLOCK, PAGE_FIRST, PAGE_RECORD_TIME,
    PAGE_UNDO, PAGE_UNDO_CONFIRM, PAGE_RECORD_DELETE,
    PAGE_REFERENCE, PAGE_PREPARATION, PAGE_TRANSFER, PAGE_HOURS, PAGE_TREND_OPTIONS, PAGE_STATS,
    PAGE_BIRTH, PAGE_BIRTH_GUIDE, PAGE_CLEAR_RECORDS, PAGE_EDIT_EXIT, PAGE_SCHEDULE, PAGE_AGE, PAGE_DAILY,
} page_t;

enum {
    MENU_UNDO, MENU_REFERENCE, MENU_NOISE, MENU_DATA, MENU_SETTINGS, MENU_ITEMS,
};
typedef enum {
    SETTINGS_FEEDING, SETTINGS_REMINDER, SETTINGS_DEVICE, SETTINGS_GROUP_COUNT,
    SETTINGS_PROFILE = SETTINGS_GROUP_COUNT, SETTINGS_KEYS, SETTINGS_PREFILL,
} settings_group_t;

enum {
    SET_BIRTH, SET_PROFILE, SET_KEYS, SET_PREFILL, SET_AGE, SET_PREPARATION,
    SET_PATTERN, SET_FORMULA, SET_DEFAULT_TYPE, SET_SPECIAL,
    SET_UP_RECORD, SET_CENTER_RECORD, SET_DOWN_RECORD, SET_RECOMMEND,
    SET_EXPRESSED, SET_POWDER, SET_LIQUID, SET_EXPRESSED_ML, SET_POWDER_ML, SET_LIQUID_ML,
    SET_ENABLED, SET_FIRST, SET_INTERVAL_MODE, SET_ACTIVE_INTERVAL, SET_RECENT_INTERVAL, SET_FALLBACK, SET_INTERVAL, SET_VOLUME,
    SET_CLOCK, SET_THEME, SET_POWER_SAVE, SET_BRIGHTNESS, SET_SCREEN_TIMEOUT,
    SET_RECORD_SOUND, SET_RECORD_VOLUME, SET_RECORD_GUARD, SET_CLEAR_RECORDS,
    SET_ITEMS,
};
enum { PREP_WATER, PREP_BASIS, PREP_CLEAR, PREP_ITEMS };
enum { RECORD_TYPE, RECORD_AMOUNT, RECORD_TIME, RECORD_CONFIRM, RECORD_SAVE, RECORD_DELETE };
enum { REMOVE_CANCEL, REMOVE_CONFIRM, REMOVE_ITEMS };
enum { DATE_FIELDS = MOVEMENT_CONFIRM_TIME, DATE_CLEAR = DATE_FIELDS, RECORD_TIME_CONFIRM = DATE_FIELDS };
enum { CLOCK_AUTO, CLOCK_YEAR, CLOCK_ITEMS = CLOCK_YEAR + DATE_FIELDS };
enum { BIRTH_GUIDE_EDIT, BIRTH_GUIDE_LATER, BIRTH_GUIDE_ITEMS };
enum { CLEAR_CANCEL, CLEAR_CONFIRM, CLEAR_ITEMS };
enum { SCHEDULE_CURRENT, SCHEDULE_NEXT, SCHEDULE_BACK, SCHEDULE_SAVE, SCHEDULE_ITEMS };
enum { EDIT_EXIT_CONTINUE, EDIT_EXIT_SAVE, EDIT_EXIT_DISCARD, EDIT_EXIT_ITEMS };

typedef struct {
    page_t page;
    unsigned focus;
} page_position_t;

typedef struct {
    bsp_btn_t button;
    movement_key_event_t event;
    int64_t at;
} input_t;

typedef struct {
    page_t press_page[BSP_BTN_COUNT];
    bool noise_playing_on_press;
    int64_t repeat_at, screen_home_at;
    bsp_btn_t repeat_button;
} input_state_t;

static const char *const TAG = "feeding";
extern const char feeding_transfer_page[] __asm__("_binary_feeding_transfer_html_start");
static feeding_data_t s_data, s_write;
static feeding_settings_t s_settings;
static feeding_birth_settings_t s_birth;
static uint8_t s_record_volume;
static bool s_record_silent, s_record_guard_disabled;
static feeding_display_settings_t s_display_settings;
static uint8_t s_record_keys;
static uint8_t s_preparation_water_c, s_preparation_basis;
static feeding_record_t s_record, s_new_record, s_alarm_record;
// Key bindings can overlap. Only a successful local save owns the shortcut.
static feeding_key_t s_new_key;
static struct {
    uint64_t id;
    uint32_t stamp;
    feeding_key_t key;
} s_review;
static bool s_record_from_home;
static feeding_alarm_t s_alarm;
static feeding_alarm_prompt_t s_alarm_prompt;
// A settled event prevents replay after reboot. Only an OK press confirms it.
static bool s_alarm_confirmed;
enum { NOISE_PLAY, NOISE_VOLUME, NOISE_TIMER, NOISE_ITEMS };
static const unsigned noise_minutes[] = {15, 30, 45, 60};
static const uint8_t noise_volumes[] = {15, 20, 25};
static unsigned s_noise_timer, s_noise_volume, s_noise_seconds;
static int64_t s_noise_until;
static movement_clock_sample_t s_clock;
static movement_date_t s_date;
static QueueHandle_t s_queue;
static atomic_bool s_input_lost, s_refresh_pending;

static bool s_storage, s_clock_ready, s_attention, s_editing, s_history_follow_today;
static bool s_record_confirm_values, s_birth_from_guide;
static uint32_t s_initial_minute;
static bool s_date_clear, s_date_adopted, s_preparation_clear;
static unsigned s_focus, s_history_focus, s_clock_back_focus;
static feeding_preferences_t s_prefs;
static feeding_type_t s_age_type;
static uint16_t s_fixed_draft[FEED_PREFILL_COUNT];
enum { FIXED_UNSET = FEEDING_MAX_ML + 1 }; // Draft only. Never written to flash.
static struct {
    page_position_t destination;
    unsigned focus;
    bool fallback;
} s_schedule;
static settings_group_t s_settings_group;
// View preferences live only until the user returns to the home screen.
static unsigned s_filter = FEED_TYPE_COUNT;
static bool s_trend_volume = true, s_filter_focus, s_day_from_home;
static page_position_t s_options_back;
static unsigned s_filter_before, s_filter_index;
enum { FILTER_OPTIONS = FEED_TYPE_COUNT + 1 };
static feeding_trend_t s_trend;
static const unsigned filters[] = {FEED_TYPE_COUNT, FEED_TYPE_NURSING, FEED_TYPE_EXPRESSED,
                                   FEED_TYPE_POWDER, FEED_TYPE_LIQUID, FEED_TYPE_MIXED, FEED_TYPE_UNKNOWN};
static int s_history_day, s_week_day, s_hours_day;
static page_t s_page, s_clock_back, s_history_back;
static struct {
    page_position_t editor, destination;
    bool editing;
} s_editor_exit;
static feeding_record_order_t s_record_order[FEEDING_CAPACITY];
static uint32_t s_now, s_clock_seed;
static unsigned s_alarm_interval;
static int64_t s_notice_until, s_alarm_retry_at;
static const char *s_notice;
static char s_record_notice[48];
static int s_battery = -1;

typedef enum {
    TRANSFER_CANCEL, TRANSFER_SYNCED, TRANSFER_EXPIRED, TRANSFER_FAILED,
} transfer_result_t;

static bool s_phone_only, s_closing, s_transfer_synced, s_transfer_go_home;
static page_t s_transfer_back;
static transfer_result_t s_close_result;
static int64_t s_close_retry;
static unsigned s_transfer_seconds;
static uint8_t *s_import;
static feeding_import_t s_import_report;
static feeding_import_state_t s_import_state;
static unsigned s_import_added;
static uint32_t s_import_ticket, s_import_revision, s_record_revision;
static char s_ssid[MOVEMENT_TRANSFER_SSID_SIZE];

static void request_editor_exit(page_position_t destination);
static void finish_editor(page_t editor, page_position_t destination);

static int wrap(int value, int step, int min, int max)
{
    int size = max - min + 1;
    return min + ((value - min + step) % size + size) % size;
}

static int adjust(int value, int step, int min, int max)
{
    int next = value + step;
    return next < min ? min : next > max ? max : next;
}

static void stop_noise(void)
{
    if (s_noise_until) {
        feeding_sound_stop();
        s_noise_until = 0;
    }
}

static void go(page_t page, unsigned focus)
{
    if (page == PAGE_HOME) {
        s_filter = FEED_TYPE_COUNT;
        s_trend_volume = true;
        s_day_from_home = false;
    }
    s_filter_focus = false;
    s_page = page;
    s_focus = focus;
    s_editing = false;
    s_notice = NULL;
}

static void notify(const char *message, int64_t at)
{
    s_notice = message;
    s_notice_until = at + 3500000;
}

static bool poll_noise(int64_t now)
{
    if (!s_noise_until) {
        return false;
    }
    bool failed = feeding_noise_failed();
    if (failed || now >= s_noise_until) {
        stop_noise();
        notify(failed ? "播放失败，请重试" : "播放结束", now);
        return true;
    }
    unsigned seconds = (s_noise_until - now + 999999) / 1000000;
    bool changed = s_page == PAGE_NOISE && seconds != s_noise_seconds;
    s_noise_seconds = seconds;
    return changed;
}

static bool expire_feedback(int64_t now)
{
    if (!s_notice || now < s_notice_until) {
        return false;
    }
    s_notice = NULL;
    return true;
}

static bool persist(void)
{
    esp_err_t error = feeding_store_save(&s_write);
    if (error == ESP_OK) {
        if (s_data.count != s_write.count || s_data.head != s_write.head ||
            memcmp(s_data.records, s_write.records, sizeof(s_data.records))) {
            ++s_record_revision;
        }
        s_data = s_write;
        return true;
    }
    ESP_LOGW(TAG, "Storage write failed: %s", esp_err_to_name(error));
    return false;
}

static bool clock_at(int64_t at, uint32_t *stamp)
{
    return s_clock_ready && movement_clock_at(s_clock, at, stamp);
}

static void stop_alarm(void)
{
    s_attention = false;
    if (!s_noise_until) {
        feeding_sound_stop();
    }
}

static void acknowledge(void)
{
    s_alarm_confirmed = true;
    stop_alarm();
}

static unsigned next_interval(bool valid, uint32_t now)
{
    return feeding_reminder_minutes(&s_data.settings, &s_data.prefs, s_data.birth,
                                    feeding_record_type(&s_data.settings), valid, now);
}

static void rebase_alarm(int64_t at)
{
    uint32_t stamp = 0;
    bool valid = clock_at(at, &stamp);
    uint32_t previous_due = s_alarm.due;
    s_alarm_interval = next_interval(valid, stamp);
    feeding_alarm_rebase(&s_alarm, &s_data, valid, stamp);
    if (previous_due != s_alarm.due) {
        stop_alarm();
        s_alarm_confirmed = false;
    }
    s_alarm_retry_at = 0;
}

static uint32_t next_birth_day(uint32_t stamp)
{
    unsigned time_of_day = feeding_birth_stamp(s_data.birth) % MOVEMENT_DAY;
    unsigned elapsed = (stamp % MOVEMENT_DAY + MOVEMENT_DAY - time_of_day) % MOVEMENT_DAY;
    return stamp + MOVEMENT_DAY - elapsed;
}

static bool poll_alarm(int64_t at)
{
    uint32_t previous = s_now;
    if (!clock_at(at, &s_now)) {
        if (s_clock_ready) {
            s_clock_ready = false;
            rebase_alarm(at);
            return true;
        }
        return false;
    }
    bool interval_changed = false;
    if (s_alarm.next_record && s_now >= s_alarm.next_record) {
        rebase_alarm(at);
        interval_changed = true;
    } else if (s_data.birth.interval_mode == FEED_INTERVAL_AUTO_FORMULA && s_now >= next_birth_day(previous)) {
        unsigned minutes = next_interval(true, s_now);
        interval_changed = s_alarm_interval != minutes;
        s_alarm_interval = minutes;
    }
    if (feeding_alarm_check(&s_alarm, s_now) != FEED_ALARM_FIRE || at < s_alarm_retry_at) {
        return interval_changed || s_now / MOVEMENT_DAY != previous / MOVEMENT_DAY;
    }
    s_write = s_data;
    if (!feeding_settle(&s_write, s_alarm.due) || !persist()) {
        s_alarm_retry_at = at + 1000000;
        notify("提醒状态保存失败", at);
        return true;
    }
    // Persist the due event before starting audio, so reboot cannot replay it.
    s_alarm.armed = false;
    stop_noise();
    if (s_page == PAGE_NOISE) {
        go(PAGE_HOME, 0);
    }
    s_attention = true;
    s_alarm_confirmed = false;
    s_alarm_prompt = FEED_ALARM_PROMPT_NONE;
    feeding_sound_start(s_data.settings.volume);
    return true;
}

static bool apply_clock(movement_clock_sample_t sample, int64_t now)
{
    uint32_t stamp;
    if (!movement_clock_at(sample, now, &stamp)) {
        return false;
    }
    s_write = s_data;
    s_write.clock_seed = stamp;
    if (!persist()) {
        return false;
    }
    s_clock_ready = true;
    s_clock_seed = stamp;
    s_clock = sample;
    s_now = stamp;
    rebase_alarm(now);
    return true;
}

static void finish_clock(page_t destination, unsigned focus, const char *message, int64_t now)
{
    if (!s_data.birth_guide_done && !s_data.birth.birth_day) {
        s_clock_back = destination;
        s_clock_back_focus = focus;
        go(PAGE_BIRTH_GUIDE, BIRTH_GUIDE_EDIT);
    } else {
        go(destination, focus);
    }
    notify(message, now);
}

static void skip_birth_guide(bool home, int64_t now)
{
    s_write = s_data;
    s_write.birth_guide_done = 1;
    if (!persist()) {
        notify("保存失败，可重试", now);
        return;
    }
    if (home) {
        finish_editor(PAGE_BIRTH_GUIDE, (page_position_t){PAGE_HOME, 0});
    } else {
        go(s_clock_back, s_clock_back_focus);
    }
}

static void release_import(feeding_import_state_t state)
{
    free(s_import);
    s_import = NULL;
    s_import_state = state;
}

static feeding_import_preview_t import_preview(unsigned page)
{
    feeding_import_preview_t preview = {
        .state = s_import_state, .report = s_import_report, .ticket = s_import_ticket, .added = s_import_added,
    };
    if (!s_import || !s_import_report.uncertain) {
        return preview;
    }
    unsigned last_page = (s_import_report.uncertain - 1) / FEEDING_WEB_PAGE_SIZE;
    preview.page = page > last_page ? last_page : page;
    unsigned skip = preview.page * FEEDING_WEB_PAGE_SIZE;
    for (unsigned i = 0; i < s_import_report.additions && preview.count < FEEDING_WEB_PAGE_SIZE; ++i) {
        if (feeding_import_uncertain(&s_import_report, i)) {
            if (skip) {
                --skip;
            } else {
                preview.review[preview.count++] = feeding_backup_record(s_import, i);
            }
        }
    }
    return preview;
}

static feeding_web_result_t check_import(feeding_web_request_t *request)
{
    if (s_import) {
        return FEED_WEB_PENDING;
    }
    s_import_state = FEED_IMPORT_IDLE;
    s_import_added = 0;
    if (!feeding_backup_prepare(&s_data, request->file, request->file_count, &s_import_report)) {
        return FEED_WEB_FULL;
    }
    ++s_import_ticket;
    if (!s_import_report.additions) {
        s_import_state = FEED_IMPORT_UNCHANGED;
        return FEED_WEB_OK;
    }
    s_import = request->file;
    request->file = NULL;
    s_import_revision = s_record_revision;
    s_import_state = FEED_IMPORT_READY;
    return FEED_WEB_OK;
}

static feeding_web_result_t act_on_import(const feeding_web_request_t *request, int64_t now)
{
    if (request->input.restore.ticket != s_import_ticket || !s_import) {
        return FEED_WEB_STALE;
    }
    if (request->action == FEED_WEB_CANCEL) {
        release_import(FEED_IMPORT_CANCELLED);
        return FEED_WEB_OK;
    }
    if (s_import_revision != s_record_revision) {
        release_import(FEED_IMPORT_IDLE);
        return FEED_WEB_STALE;
    }
    unsigned added = s_import_report.additions;
    if (!request->input.restore.include_uncertain) {
        added -= s_import_report.uncertain;
    }
    unsigned available = FEEDING_CAPACITY - s_data.count;
    if (added > available) {
        return FEED_WEB_FULL;
    }
    if (!added) {
        return FEED_WEB_INVALID;
    }
    s_write = s_data;
    for (unsigned i = 0; i < s_import_report.additions; ++i) {
        if (!request->input.restore.include_uncertain && feeding_import_uncertain(&s_import_report, i)) {
            continue;
        }
        if (!feeding_append(&s_write, feeding_backup_record(s_import, i))) {
            return FEED_WEB_INVALID;
        }
    }
    if (!persist()) {
        return FEED_WEB_STORAGE;
    }
    s_import_added = added;
    release_import(FEED_IMPORT_SAVED);
    rebase_alarm(now);
    return FEED_WEB_OK;
}

static feeding_web_result_t change_web_record(feeding_web_request_t *request, int64_t now)
{
    if (request->input.change.revision != s_record_revision) {
        return FEED_WEB_STALE;
    }
    bool adding = request->action == FEED_WEB_ADD;
    uint64_t id = request->input.change.id;
    unsigned index = 0;
    const feeding_record_t *current = adding ? NULL : feeding_find_record(&s_data, id, &index);
    if (!adding && !current) {
        return FEED_WEB_STALE;
    }
    bool change_schedule = true;
    bool changed;
    s_write = s_data;
    if (request->action == FEED_WEB_DELETE) {
        changed = feeding_delete(&s_write, index);
    } else {
        if (adding && s_data.count == FEEDING_CAPACITY) {
            return FEED_WEB_FULL;
        }
        feeding_record_t record = current ? *current : (feeding_record_t){0};
        uint8_t fields = request->input.change.fields;
        uint8_t confirmed = 0;
        if (fields & FEED_WEB_FIELD_TIME) {
            record.stamp = request->input.change.stamp;
        }
        if (fields & FEED_WEB_FIELD_TYPE) {
            record.type = request->input.change.type;
            confirmed |= FEED_RECORD_TYPE_CONFIRMED;
        }
        if (fields & FEED_WEB_FIELD_ML) {
            record.ml = request->input.change.ml;
            confirmed |= FEED_RECORD_AMOUNT_CONFIRMED;
        }
        feeding_record_confirm(&record, confirmed);
        if (current && feeding_record_same_values(current, &record) && current->flags == record.flags) {
            request->output.change.id = id;
            request->output.change.revision = s_record_revision;
            return FEED_WEB_OK;
        }
        uint32_t stamp;
        if (!clock_at(now, &stamp)) {
            return FEED_WEB_CLOCK_REQUIRED;
        }
        if (adding && !(fields & FEED_WEB_FIELD_TIME)) {
            record.stamp = stamp;
        }
        change_schedule = adding || record.stamp != current->stamp || record.type != current->type;
        if (change_schedule && record.stamp > stamp) {
            return FEED_WEB_FUTURE;
        }
        s_write.clock_seed = stamp;
        changed = adding ? feeding_append(&s_write, record) : feeding_update(&s_write, index, record, stamp);
    }
    if (!changed) {
        return FEED_WEB_INVALID;
    }
    if (!persist()) {
        return FEED_WEB_STORAGE;
    }
    if (adding) {
        id = feeding_record_at(&s_data, 0)->id;
    }
    if (change_schedule) {
        rebase_alarm(now);
    }
    request->output.change.id = id;
    request->output.change.revision = s_record_revision;
    return FEED_WEB_OK;
}

static void handle_web_request(feeding_web_request_t *request, int64_t now)
{
    request->result = FEED_WEB_OK;
    switch (request->action) {
    case FEED_WEB_LIST:
        request->output.list.records = feeding_record_page(&s_data, request->input.list.day,
            request->input.list.type, request->input.list.page, s_record_order);
        request->output.list.revision = s_record_revision;
        request->output.list.now = 0;
        request->output.list.clock_ready = clock_at(now, &request->output.list.now);
        return;
    case FEED_WEB_ADD:
    case FEED_WEB_EDIT:
    case FEED_WEB_DELETE:
        request->result = change_web_record(request, now);
        return;
    case FEED_WEB_DOWNLOAD:
        request->size = feeding_backup_size(&s_data);
        request->file = malloc(request->size);
        if (!request->file) {
            request->result = FEED_WEB_MEMORY;
        } else if (!feeding_backup_write(&s_data, request->file, request->size)) {
            free(request->file);
            request->file = NULL;
            request->result = FEED_WEB_STORAGE;
        }
        return;
    case FEED_WEB_CLOCK:
        if (!apply_clock(request->input.clock, now)) {
            request->result = FEED_WEB_STORAGE;
        } else {
            s_transfer_synced = true;
        }
        return;
    case FEED_WEB_CHECK_BACKUP:
        request->result = check_import(request);
        break;
    case FEED_WEB_CONFIRM:
    case FEED_WEB_CANCEL:
        request->result = act_on_import(request, now);
        break;
    case FEED_WEB_IMPORT_STATUS:
        break;
    }
    if (request->result == FEED_WEB_OK) {
        request->output.restore = import_preview(request->input.restore.page);
    }
}

static void close_transfer(transfer_result_t result, int64_t now)
{
    if (!s_phone_only) {
        feeding_transfer_service(true, handle_web_request, now);
        release_import(FEED_IMPORT_IDLE);
    }
    esp_err_t error = passport_transfer_stop(NULL, NULL);
    if (error != ESP_OK) {
        ESP_LOGW(TAG, "Portal cleanup: %s", esp_err_to_name(error));
        s_closing = true;
        s_close_result = result;
        s_close_retry = esp_timer_get_time() + 1000000;
        return;
    }

    s_closing = false;
    if (s_transfer_back == PAGE_CLOCK) {
        if (s_transfer_synced) {
            const feeding_record_t *latest = feeding_latest(&s_data);
            const char *message = latest && latest->stamp > s_now ? "请核对历史记录时间" : "手机时间已同步";
            if (s_transfer_go_home) {
                finish_editor(PAGE_CLOCK, (page_position_t){PAGE_HOME, 0});
                notify(message, now);
            } else {
                finish_clock(s_clock_back, s_clock_back_focus, message, now);
            }
            return;
        }
        go(PAGE_CLOCK, CLOCK_AUTO);
        if (s_transfer_go_home) {
            request_editor_exit((page_position_t){PAGE_HOME, 0});
        } else if (result == TRANSFER_EXPIRED) {
            notify("自动校时已超时", now);
        } else if (result == TRANSFER_FAILED) {
            notify("自动校时失败，可重试", now);
        }
        return;
    }
    page_t destination = s_transfer_go_home ? PAGE_HOME : s_transfer_back;
    unsigned focus = destination == PAGE_MENU ? MENU_DATA : 0;
    if (s_transfer_synced) {
        finish_clock(destination, focus, "手机时间已同步", now);
        return;
    }
    go(destination, focus);
    if (result == TRANSFER_FAILED) {
        notify("热点启动或保存失败", now);
    } else if (result == TRANSFER_EXPIRED) {
        notify("OK键手动校时", now);
    }
}

static void open_transfer(bool phone_only, page_t back, int64_t now)
{
    if (!s_storage) {
        notify("本机存储不可用", now);
        return;
    }
    s_phone_only = phone_only;
    s_transfer_synced = false;
    s_transfer_go_home = false;
    s_transfer_back = back;
    s_transfer_seconds = phone_only ? 60 : 0;
    go(PAGE_TRANSFER, 0);
    esp_err_t error;
    if (phone_only) {
        const passport_transfer_options_t options = {.page = feeding_transfer_page, .ssid_prefix = "Passport-WN"};
        error = passport_transfer_start(&options, true, s_ssid);
    } else {
        esp_fill_random(&s_record_revision, sizeof(s_record_revision));
        s_import_ticket = s_record_revision;
        s_import_report = (feeding_import_t){0};
        s_import_added = 0;
        error = feeding_transfer_start(!s_clock_ready, s_ssid);
    }
    if (error != ESP_OK) {
        ESP_LOGW(TAG, "Portal startup: %s", esp_err_to_name(error));
        close_transfer(TRANSFER_FAILED, esp_timer_get_time());
    }
}

static bool take_phone_clock(void)
{
    movement_clock_sample_t sample;
    if (!movement_transfer_take_clock(&sample)) {
        return false;
    }
    if (apply_clock(sample, esp_timer_get_time())) {
        s_transfer_synced = true;
        ESP_LOGI(TAG, "Clock synchronized from phone");
    }
    return true;
}

static bool poll_transfer(int64_t now)
{
    if (s_page != PAGE_TRANSFER) {
        return false;
    }
    if (s_closing) {
        if (now < s_close_retry) {
            return false;
        }
        close_transfer(s_close_result, now);
        return true;
    }
    unsigned seconds;
    movement_transfer_event_t event = movement_transfer_poll(now, &seconds);
    if (!s_phone_only) {
        bool attention = s_attention;
        feeding_transfer_service(false, handle_web_request, now);
        return attention != s_attention;
    }
    bool received_sample = take_phone_clock();
    if (event == MOVEMENT_TRANSFER_CLOCK_RECEIVED || event == MOVEMENT_TRANSFER_EXPIRED) {
        close_transfer(s_transfer_synced ? TRANSFER_SYNCED :
                       event == MOVEMENT_TRANSFER_EXPIRED ? TRANSFER_EXPIRED : TRANSFER_FAILED, now);
        return true;
    }
    bool changed = received_sample || s_transfer_seconds != seconds;
    s_transfer_seconds = seconds;
    return changed;
}

static void leave_transfer(bool home, int64_t now)
{
    s_transfer_go_home |= home;
    close_transfer(TRANSFER_CANCEL, now);
}

static void on_button(bsp_btn_t button, bsp_btn_ev_t event, void *context)
{
    (void)context;
    input_t input = {.button = button, .at = esp_timer_get_time()};
    switch (event) {
    case BSP_BTN_PRESS: input.event = MOVEMENT_KEY_PRESS; break;
    case BSP_BTN_LONG: input.event = MOVEMENT_KEY_LONG; break;
    case BSP_BTN_RELEASE: input.event = MOVEMENT_KEY_RELEASE; break;
    default: return;
    }
    if (xQueueSend(s_queue, &input, 0) != pdTRUE) {
        atomic_store(&s_input_lost, true);
    }
}

static void open_date(page_t page, uint32_t stamp)
{
    go(page, page == PAGE_CLOCK ? CLOCK_AUTO : MOVEMENT_YEAR);
    s_initial_minute = stamp / 60;
    s_date_adopted = false;
    s_date = movement_date_decode(stamp);
    s_date.second = 0;
    s_date_clear = false;
}

static void open_clock(page_t back)
{
    s_clock_back = back;
    s_clock_back_focus = back == PAGE_RECORD || back == PAGE_SETTINGS_GROUP ? s_focus : 0;
    open_date(PAGE_CLOCK, s_clock_ready ? s_now : s_clock_seed);
}

static int today_day(void)
{
    return s_clock_ready ? (int)(s_now / MOVEMENT_DAY) : -1;
}

static int history_end(void)
{
    const feeding_record_t *latest = feeding_latest(&s_data);
    int latest_day = latest ? (int)(latest->stamp / MOVEMENT_DAY) : -1;
    int today = today_day();
    return today > latest_day ? today : latest_day;
}

typedef struct {
    int end, first, last, selected;
    unsigned page, pages;
} week_selection_t;

static int oldest_week_day(int anchor)
{
    int oldest = anchor < MOVEMENT_WEEK_DAYS - 1 ? 0 : anchor - (MOVEMENT_WEEK_DAYS - 1);
    for (unsigned i = 0; i < s_data.count; ++i) {
        int day = feeding_record_at(&s_data, i)->stamp / MOVEMENT_DAY;
        if (day < oldest) {
            oldest = day;
        }
    }
    return oldest;
}

static int week_end_for(int anchor, int day)
{
    int elapsed = anchor - day;
    // Round down even when a clock correction leaves a record after today.
    int weeks = (elapsed < 0 ? elapsed - (MOVEMENT_WEEK_DAYS - 1) : elapsed) / MOVEMENT_WEEK_DAYS;
    return anchor - weeks * MOVEMENT_WEEK_DAYS;
}

static week_selection_t week_selection(int step)
{
    int latest = history_end();
    if (latest < 0) {
        return (week_selection_t){.end = -1};
    }
    int anchor = s_clock_ready ? today_day() : latest;
    int first_end = week_end_for(anchor, oldest_week_day(anchor));
    int last_end = week_end_for(anchor, latest);
    int first_day = first_end < MOVEMENT_WEEK_DAYS - 1 ? 0 : first_end - (MOVEMENT_WEEK_DAYS - 1);
    int selected = adjust(s_week_day, 0, first_day, latest);
    int current_end = week_end_for(anchor, selected);
    int end = adjust(current_end, step * MOVEMENT_WEEK_DAYS, first_end, last_end);
    int first = end < MOVEMENT_WEEK_DAYS - 1 ? 0 : end - (MOVEMENT_WEEK_DAYS - 1);
    int last = end < latest ? end : latest;
    return (week_selection_t){
        .end = end,
        .first = first,
        .last = last,
        .selected = adjust(selected, end - current_end, first, last),
        .page = (last_end - end) / MOVEMENT_WEEK_DAYS + 1,
        .pages = (last_end - first_end) / MOVEMENT_WEEK_DAYS + 1,
    };
}

static void open_history(page_t source)
{
    go(PAGE_HISTORY, 0);
    s_history_back = source;
    s_history_follow_today = source == PAGE_TODAY;
    s_history_day = s_history_follow_today ? today_day() : s_hours_day;
    s_history_focus = 0;
}

static void open_hours(int day)
{
    s_hours_day = day;
    go(PAGE_HOURS, 0);
}

static bool review_matches(const feeding_record_t *record)
{
    return record && record->id == s_review.id && record->stamp == s_review.stamp;
}

static void open_record(const feeding_record_t *record, bool from_home)
{
    s_record = *record;
    s_record_from_home = from_home;
    s_record_confirm_values = false;
    go(PAGE_RECORD, from_home ? RECORD_CONFIRM : RECORD_TYPE);
}

static feeding_record_t record_for_save(const feeding_record_t *saved, bool confirm_values)
{
    feeding_record_t record = s_record;
    uint8_t confirmed = 0;
    if (confirm_values || record.type != saved->type) {
        confirmed |= FEED_RECORD_TYPE_CONFIRMED;
    }
    if (confirm_values || record.ml != saved->ml) {
        confirmed |= FEED_RECORD_AMOUNT_CONFIRMED;
    }
    feeding_record_confirm(&record, confirmed);
    return record;
}

static bool record_has_pending_values(const feeding_record_t *record)
{
    return (record->type != FEED_TYPE_UNKNOWN && !(record->flags & FEED_RECORD_TYPE_CONFIRMED)) ||
           (record->ml && !(record->flags & FEED_RECORD_AMOUNT_CONFIRMED));
}

static bool record_changed(void)
{
    const feeding_record_t *saved = feeding_find_record(&s_data, s_record.id, NULL);
    if (!saved) {
        return false;
    }
    feeding_record_t draft = record_for_save(saved, s_record_confirm_values);
    return !feeding_record_same_values(saved, &draft) || saved->flags != draft.flags;
}

static void return_from_record(void)
{
    if (s_history_follow_today) {
        int day = today_day();
        if (day != s_history_day) {
            s_history_day = day;
            s_history_focus = 0;
        }
    }
    unsigned count = feeding_filtered_records(&s_data, s_history_day, s_filter, s_record_order);
    if (s_history_focus >= count) {
        s_history_focus = count ? count - 1 : 0;
    }
    for (unsigned i = 0; i < count; ++i) {
        if (feeding_record_at(&s_data, s_record_order[i].index)->id == s_record.id) {
            s_history_focus = i;
            break;
        }
    }
    go(PAGE_HISTORY, s_history_focus);
}

static void save_record_edit(page_position_t destination, uint32_t stamp, int64_t at)
{
    unsigned index;
    const feeding_record_t *saved = feeding_find_record(&s_data, s_record.id, &index);
    if (!saved) {
        notify("无法找到原记录", at);
        return;
    }
    feeding_record_t record = record_for_save(saved, s_record_confirm_values);
    record.stamp = stamp;
    if (feeding_record_same_values(saved, &record) && saved->flags == record.flags) {
        finish_editor(PAGE_RECORD, destination);
        if (s_record_from_home && s_record_confirm_values) {
            notify("记录已确认", at);
        }
        return;
    }
    uint32_t current;
    if (!clock_at(at, &current)) {
        go(PAGE_RECORD, s_record_from_home ? RECORD_CONFIRM : RECORD_SAVE);
        open_clock(PAGE_RECORD);
        notify("校时后返回保存", at);
        return;
    }
    bool changes_schedule = saved->stamp != record.stamp || saved->type != record.type;
    if (saved->stamp != record.stamp && record.stamp > current) {
        notify("核对设备和记录时间", at);
        return;
    }
    s_write = s_data;
    s_write.clock_seed = current;
    if (!feeding_update(&s_write, index, record, current) || !persist()) {
        notify("保存失败，可重试", at);
        return;
    }
    if (changes_schedule) {
        rebase_alarm(at);
    }
    finish_editor(PAGE_RECORD, destination);
    bool moved = s_page == PAGE_HISTORY && ((s_filter != FEED_TYPE_COUNT && record.type != s_filter) ||
                                            (int)(record.stamp / MOVEMENT_DAY) != s_history_day);
    notify(moved ? "已移出当前列表" :
           s_record_from_home && s_record_confirm_values ? "记录已确认" : "已更新记录", at);
}

static void save_new_record(int64_t at)
{
    bool from_alarm = s_alarm_prompt != FEED_ALARM_PROMPT_NONE;
    const feeding_record_t *record = from_alarm ? &s_alarm_record : &s_new_record;
    if (s_data.count == FEEDING_CAPACITY) {
        s_alarm_prompt = FEED_ALARM_PROMPT_NONE;
        notify("记录已满，请先删除", at);
        return;
    }
    uint32_t current;
    if (!clock_at(at, &current)) {
        if (from_alarm) {
            notify("请先校时", at);
        } else {
            open_clock(s_page);
            notify("校时后返回保存", at);
        }
        return;
    }
    if (record->stamp > current) {
        notify("核对设备和记录时间", at);
        return;
    }
    unsigned wait = feeding_record_wait(&s_data, record->stamp);
    if (wait) {
        if (s_page == PAGE_HOME && !from_alarm) {
            notify("本次未记", at);
        } else {
            snprintf(s_record_notice, sizeof(s_record_notice), "本次未记 · 请等 %u 秒", wait);
            notify(s_record_notice, at);
        }
        if (!s_data.record_silent && !s_noise_until) {
            feeding_sound_blocked(s_data.record_volume);
        }
        return;
    }
    s_write = s_data;
    s_write.clock_seed = current;
    if (!feeding_append(&s_write, *record) || !persist()) {
        if (from_alarm) {
            s_alarm_prompt = FEED_ALARM_PROMPT_RETRY;
        } else if (s_page == PAGE_HOME) {
            go(PAGE_RETRY, 0);
        }
        notify("保存失败，可重试", at);
        return;
    }
    s_review.id = feeding_record_at(&s_data, 0)->id;
    s_review.stamp = record->stamp;
    s_review.key = from_alarm ? FEED_CENTER : s_new_key;
    rebase_alarm(at);
    if (from_alarm) {
        s_alarm_prompt = FEED_ALARM_PROMPT_NONE;
    } else {
        go(PAGE_HOME, 0);
    }
    if (record->type == FEED_TYPE_UNKNOWN) {
        notify("已记录", at);
    } else {
        snprintf(s_record_notice, sizeof(s_record_notice), "已记录 · %s", feeding_ui_type(record->type));
        notify(s_record_notice, at);
    }
    // Record cues share the audio channel and would cancel background white noise.
    if (!s_data.record_silent && !s_noise_until) {
        feeding_sound_saved(s_data.record_volume);
    }
}

static void record_now(feeding_key_t key, int64_t input_at, int64_t now)
{
    if (!s_storage) {
        notify("本机存储不可用", now);
        return;
    }
    uint32_t stamp;
    if (!clock_at(input_at, &stamp)) {
        if (s_alarm_prompt != FEED_ALARM_PROMPT_NONE) {
            notify("请先校时", now);
        } else {
            open_clock(PAGE_HOME);
        }
        return;
    }
    if (s_alarm_prompt == FEED_ALARM_PROMPT_NONE) {
        if (s_page == PAGE_HOME && key == s_review.key && feeding_record_wait(&s_data, stamp)) {
            const feeding_record_t *latest = feeding_latest_through(&s_data, stamp);
            if (review_matches(latest)) {
                open_record(latest, true);
                return;
            }
        }
        s_new_key = key;
    }
    feeding_type_t selected = feeding_key_type(s_data.record_keys, key);
    feeding_age_t age = feeding_birth_age(s_data.birth, true, stamp);
    feeding_type_t type = feeding_resolve_type(&s_data.settings, &s_data.prefs, selected);
    if (type == FEED_TYPE_UNKNOWN) {
        s_alarm_prompt = FEED_ALARM_PROMPT_NONE;
        notify("请先设置喂养方式", now);
        return;
    }
    feeding_recent_t recent = {0};
    if (type >= FEED_TYPE_EXPRESSED && type <= FEED_TYPE_LIQUID &&
        s_data.prefs.ml[type - FEED_TYPE_EXPRESSED] == FEED_PREFILL_RECENT) {
        recent = feeding_recent(&s_data, stamp, s_record_order);
    }
    unsigned ml = feeding_prefill_ml(&s_data.settings, &s_data.prefs, type, age, &recent);
    bool default_type = selected == FEED_TYPE_UNKNOWN;
    feeding_record_t *draft = s_alarm_prompt == FEED_ALARM_PROMPT_NONE ? &s_new_record : &s_alarm_record;
    *draft = (feeding_record_t){
        .stamp = stamp,
        .type = type,
        .ml = ml,
        .flags = default_type || ml ? FEED_RECORD_DEFAULTS : 0,
    };
    if (selected != FEED_TYPE_UNKNOWN) {
        feeding_record_confirm(draft, FEED_RECORD_TYPE_CONFIRMED);
    }
    save_new_record(now);
}

static void home_action(bsp_btn_t button, bool held, int64_t input_at, int64_t now)
{
    if (!held) {
        feeding_key_t key = button == BSP_BTN_UP ? FEED_UP : button == BSP_BTN_DOWN ? FEED_DOWN : FEED_CENTER;
        record_now(key, input_at, now);
    } else if (button == BSP_BTN_UP) {
        s_week_day = s_clock_ready ? today_day() : history_end();
        go(PAGE_WEEK, 0);
    } else if (button == BSP_BTN_DOWN) {
        s_day_from_home = true;
        go(PAGE_TODAY, 0);
    } else {
        go(PAGE_MENU, 0);
    }
}

static void menu_action(int64_t now)
{
    switch (s_focus) {
    case MENU_REFERENCE:
        go(PAGE_REFERENCE, 0);
        break;
    case MENU_UNDO:
        if (s_data.count) {
            // An alarm can append another entry while this dialog is open.
            s_record = *feeding_record_at(&s_data, 0);
            go(PAGE_UNDO, 0);
        } else {
            notify("暂无记录", now);
        }
        break;
    case MENU_NOISE:
        if (!s_noise_until) {
            s_noise_timer = s_noise_volume = 0;
        }
        go(PAGE_NOISE, NOISE_PLAY);
        break;
    case MENU_DATA:
        open_transfer(false, PAGE_MENU, now);
        break;
    case MENU_SETTINGS:
        go(PAGE_SETTINGS, SETTINGS_FEEDING);
        break;
    }
}

static void open_settings_group(settings_group_t group)
{
    static const unsigned first[] = {SET_BIRTH, SET_ENABLED, SET_CLOCK, SET_PATTERN, SET_UP_RECORD, SET_EXPRESSED};
    s_settings_group = group;
    s_settings = s_data.settings;
    s_display_settings = s_data.display;
    s_record_keys = s_data.record_keys;
    s_birth = s_data.birth;
    s_prefs = s_data.prefs;
    for (unsigned i = 0; i < FEED_PREFILL_COUNT; ++i) {
        s_fixed_draft[i] = s_prefs.ml[i] > FEEDING_MAX_ML ? 0 : s_prefs.ml[i];
    }
    s_record_silent = s_data.record_silent;
    s_record_volume = s_data.record_volume;
    s_record_guard_disabled = s_data.record_guard_disabled;
    go(PAGE_SETTINGS_GROUP, first[group]);
}

static feeding_guide_t draft_guide(void)
{
    return feeding_guide(&s_settings, feeding_birth_age(s_birth, s_clock_ready, s_now));
}

static bool setting_visible(unsigned field)
{
    bool automatic = s_birth.interval_mode == FEED_INTERVAL_AUTO_FORMULA;
    switch (field) {
    case SET_FORMULA: return s_settings.pattern == FEED_PATTERN_FORMULA || s_settings.pattern == FEED_PATTERN_MIXED;
    case SET_EXPRESSED_ML:
    case SET_POWDER_ML:
    case SET_LIQUID_ML: {
        unsigned ml = s_prefs.ml[field - SET_EXPRESSED_ML];
        return (ml && ml <= FIXED_UNSET) ||
               (ml == FEED_PREFILL_AGE && feeding_general_amount_per_feed(draft_guide()).max_ml);
    }
    case SET_PREPARATION: return feeding_uses_powder(&s_settings) && !s_settings.special;
    case SET_FIRST: return s_settings.enabled && !s_data.count;
    case SET_INTERVAL_MODE:
    case SET_VOLUME: return s_settings.enabled;
    case SET_RECORD_VOLUME: return !s_record_silent;
    case SET_RECENT_INTERVAL: return s_settings.enabled && s_birth.interval_mode == FEED_INTERVAL_RECENT;
    case SET_ACTIVE_INTERVAL:
        return s_settings.enabled && (automatic || s_birth.interval_mode == FEED_INTERVAL_RECENT);
    case SET_FALLBACK: return s_settings.enabled && automatic;
    case SET_INTERVAL: return s_settings.enabled &&
                              (s_birth.interval_mode == FEED_INTERVAL_MANUAL ||
                               (automatic && s_settings.use_fixed_fallback));
    default: return true;
    }
}

static unsigned settings_fields(unsigned fields[SET_ITEMS])
{
    static const unsigned feeding[] = {SET_BIRTH, SET_PROFILE, SET_AGE, SET_KEYS, SET_PREFILL, SET_PREPARATION};
    static const unsigned profile[] = {SET_PATTERN, SET_FORMULA, SET_DEFAULT_TYPE, SET_SPECIAL};
    static const unsigned keys[] = {SET_UP_RECORD, SET_CENTER_RECORD, SET_DOWN_RECORD, SET_RECOMMEND};
    static const unsigned prefill[] = {
        SET_EXPRESSED, SET_EXPRESSED_ML, SET_POWDER, SET_POWDER_ML, SET_LIQUID, SET_LIQUID_ML,
    };
    static const unsigned reminder[] = {
        SET_ENABLED, SET_INTERVAL_MODE, SET_ACTIVE_INTERVAL, SET_RECENT_INTERVAL, SET_FALLBACK, SET_INTERVAL, SET_FIRST, SET_VOLUME,
    };
    static const unsigned device[] = {
        SET_CLOCK, SET_THEME, SET_POWER_SAVE, SET_BRIGHTNESS, SET_SCREEN_TIMEOUT,
        SET_RECORD_SOUND, SET_RECORD_VOLUME, SET_RECORD_GUARD, SET_CLEAR_RECORDS,
    };
    static const struct {
        const unsigned *fields;
        unsigned count;
    } groups[] = {
        {feeding, sizeof(feeding) / sizeof(*feeding)},
        {reminder, sizeof(reminder) / sizeof(*reminder)},
        {device, sizeof(device) / sizeof(*device)},
        {profile, sizeof(profile) / sizeof(*profile)},
        {keys, sizeof(keys) / sizeof(*keys)},
        {prefill, sizeof(prefill) / sizeof(*prefill)},
    };
    unsigned count = 0;
    for (unsigned i = 0; i < groups[s_settings_group].count; ++i) {
        unsigned field = groups[s_settings_group].fields[i];
        if (setting_visible(field)) {
            fields[count++] = field;
        }
    }
    return count;
}

static unsigned settings_focus(const unsigned fields[], unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        if (fields[i] == s_focus) {
            return i;
        }
    }
    return 0;
}

static bool settings_changed(void)
{
    return memcmp(&s_settings, &s_data.settings, sizeof(s_settings)) != 0 ||
           memcmp(&s_display_settings, &s_data.display, sizeof(s_display_settings)) != 0 ||
           s_record_keys != s_data.record_keys ||
           memcmp(&s_prefs, &s_data.prefs, sizeof(s_prefs)) != 0 ||
           memcmp(&s_birth, &s_data.birth, sizeof(s_birth)) != 0 ||
           s_record_silent != !!s_data.record_silent ||
           s_record_volume != s_data.record_volume ||
           s_record_guard_disabled != !!s_data.record_guard_disabled;
}

static bool is_settings_editor(page_t page)
{
    return page == PAGE_SETTINGS_GROUP || page == PAGE_BIRTH || page == PAGE_FIRST ||
           page == PAGE_PREPARATION || page == PAGE_CLOCK;
}

static unsigned settings_parent_field(page_t editor)
{
    switch (editor) {
    case PAGE_BIRTH:
        if (!s_birth_from_guide) {
            return SET_BIRTH;
        }
        // The guide can also be reached after the first calibration from Settings.
        return s_clock_back == PAGE_SETTINGS_GROUP ? s_clock_back_focus : SET_ITEMS;
    case PAGE_BIRTH_GUIDE:
    case PAGE_CLOCK:
        return s_clock_back == PAGE_SETTINGS_GROUP ? s_clock_back_focus : SET_ITEMS;
    case PAGE_FIRST: return s_data.count ? SET_ENABLED : SET_FIRST;
    case PAGE_PREPARATION: return SET_PREPARATION;
    case PAGE_CLEAR_RECORDS: return SET_CLEAR_RECORDS;
    default: return SET_ITEMS;
    }
}

static page_position_t editor_parent(page_t editor)
{
    if (editor == PAGE_SETTINGS_GROUP) {
        if (s_settings_group >= SETTINGS_PROFILE) {
            return (page_position_t){PAGE_SETTINGS_GROUP, SET_PROFILE + s_settings_group - SETTINGS_PROFILE};
        }
        return (page_position_t){PAGE_SETTINGS, s_settings_group};
    }
    if (editor == PAGE_BIRTH && s_birth_from_guide) {
        return (page_position_t){PAGE_BIRTH_GUIDE, BIRTH_GUIDE_EDIT};
    }
    if (editor == PAGE_CLOCK) {
        return (page_position_t){s_clock_back, s_clock_back_focus};
    }
    return (page_position_t){PAGE_SETTINGS_GROUP, settings_parent_field(editor)};
}

static const feeding_plan_t *saved_preparation(void)
{
    const feeding_plan_t *preparation = &s_data.plans[FEEDING_PREPARATION_SLOT];
    return s_data.preparation_configured && preparation->water_c ? preparation : NULL;
}

static bool preparation_changed(void)
{
    const feeding_plan_t *saved = saved_preparation();
    if (s_preparation_clear) {
        return saved != NULL;
    }
    return s_preparation_water_c != (saved ? saved->water_c : 0) ||
           s_preparation_basis != (saved ? saved->basis : FEED_BASIS_NONE);
}

static bool suggested_minute_selected(void)
{
    switch (s_page) {
    case PAGE_CLOCK: return s_focus == CLOCK_YEAR + MOVEMENT_MINUTES && !s_clock_ready;
    case PAGE_BIRTH: return s_focus == MOVEMENT_MINUTES && !s_data.birth.birth_minute;
    case PAGE_FIRST: return s_focus == MOVEMENT_MINUTES &&
                            (!s_data.settings.first_at || s_data.settings.first_at / 60 != s_initial_minute);
    default: return false;
    }
}

static bool date_changed(void)
{
    // Compare against the displayed minute at entry, even while the clock advances.
    uint32_t stamp;
    return s_date_adopted || !movement_date_encode(s_date, &stamp) || stamp / 60 != s_initial_minute;
}

static bool settings_editor_changed(page_t page)
{
    switch (page) {
    case PAGE_SETTINGS_GROUP: return settings_changed();
    case PAGE_PREPARATION: return preparation_changed();
    case PAGE_CLOCK: return date_changed();
    case PAGE_BIRTH: return s_date_clear ? s_data.birth.birth_day != 0 : date_changed();
    case PAGE_FIRST: return s_date_clear ? s_data.settings.first_at != 0 : date_changed();
    default: return false;
    }
}

static void request_editor_exit(page_position_t destination)
{
    if (is_settings_editor(s_page) && !settings_editor_changed(s_page)) {
        finish_editor(s_page, destination);
        return;
    }
    s_editor_exit.editor = (page_position_t){s_page, s_focus};
    s_editor_exit.destination = destination;
    s_editor_exit.editing = s_editing;
    go(PAGE_EDIT_EXIT, EDIT_EXIT_CONTINUE);
}

static void resume_editor(void)
{
    go(s_editor_exit.editor.page, s_editor_exit.editor.focus);
    s_editing = s_editor_exit.editing;
}

static bool confirm_parent_exit(page_t editor)
{
    unsigned parent = settings_parent_field(editor);
    if (parent != SET_ITEMS && settings_changed()) {
        // A subpage saves its own value. A pending parent draft needs its own decision.
        go(PAGE_SETTINGS_GROUP, parent);
    } else if ((editor == PAGE_CLOCK || editor == PAGE_BIRTH_GUIDE ||
                (editor == PAGE_BIRTH && s_birth_from_guide)) && s_clock_back == PAGE_RECORD && record_changed()) {
        go(PAGE_RECORD, s_clock_back_focus);
    } else {
        return false;
    }
    request_editor_exit((page_position_t){PAGE_HOME, 0});
    return true;
}

static void finish_editor(page_t editor, page_position_t destination)
{
    if (editor == PAGE_SETTINGS_GROUP && destination.page == PAGE_SETTINGS_GROUP) {
        open_settings_group(SETTINGS_FEEDING);
    }
    if (destination.page == PAGE_HOME && confirm_parent_exit(editor)) {
        return;
    }
    if (destination.page == PAGE_HISTORY && (editor == PAGE_RECORD || editor == PAGE_RECORD_TIME)) {
        return_from_record();
        return;
    }
    go(destination.page, destination.focus);
}

static bool reminder_rule_changed(void)
{
    return s_settings.enabled != s_data.settings.enabled ||
           s_birth.interval_mode != s_data.birth.interval_mode ||
           s_settings.interval_min != s_data.settings.interval_min ||
           s_prefs.recent_min != s_data.prefs.recent_min ||
           s_settings.use_fixed_fallback != s_data.settings.use_fixed_fallback;
}

static bool schedule_changes(uint32_t now)
{
    if (!s_settings.enabled || s_birth.interval_mode != FEED_INTERVAL_AUTO_FORMULA) {
        return false;
    }
    return feeding_interval_minutes(&s_settings, s_birth, true, now) !=
           feeding_interval_minutes(&s_data.settings, s_data.birth, true, now);
}

static void save_settings(page_position_t destination, int64_t at)
{
    if (!settings_changed()) {
        finish_editor(PAGE_SETTINGS_GROUP, destination);
        return;
    }
    for (unsigned i = 0; i < FEED_PREFILL_COUNT; ++i) {
        if (s_prefs.ml[i] == FIXED_UNSET) {
            go(PAGE_SETTINGS_GROUP, SET_EXPRESSED_ML + i);
            notify("请填写固定奶量", at);
            return;
        }
    }
    uint32_t now = 0;
    bool valid = clock_at(at, &now);
    if (s_birth.interval_mode == FEED_INTERVAL_RECENT && !s_prefs.recent_min) {
        go(PAGE_SETTINGS_GROUP, SET_RECENT_INTERVAL);
        notify("请先确认近期间隔", at);
        return;
    }
    if (s_settings_group == SETTINGS_KEYS && !feeding_resolve_type(&s_settings, &s_prefs, FEED_TYPE_UNKNOWN)) {
        for (unsigned i = 0; i < FEED_KEY_COUNT; ++i) {
            if (feeding_key_type(s_record_keys, i) == FEED_TYPE_UNKNOWN) {
                go(PAGE_SETTINGS_GROUP, SET_UP_RECORD + i);
                notify("请先设置喂养方式", at);
                return;
            }
        }
    }
    if (s_settings_group == SETTINGS_PROFILE) {
        if (!s_settings.pattern || (setting_visible(SET_FORMULA) && !s_settings.formula_type)) {
            go(PAGE_SETTINGS_GROUP, !s_settings.pattern ? SET_PATTERN : SET_FORMULA);
            notify("请选择喂养方式和产品", at);
            return;
        }
        if (valid && schedule_changes(now) && s_page != PAGE_SCHEDULE) {
            s_schedule.destination = destination;
            s_schedule.focus = s_page == PAGE_EDIT_EXIT ? s_editor_exit.editor.focus : s_focus;
            s_schedule.fallback = s_settings.use_fixed_fallback;
            go(PAGE_SCHEDULE, SCHEDULE_BACK);
            return;
        }
    }
    if (s_settings.enabled && !s_data.count && s_settings.first_at &&
        (s_settings.first_at != s_data.settings.first_at || !s_data.settings.enabled) &&
        (!valid || s_settings.first_at <= now)) {
        go(PAGE_SETTINGS_GROUP, SET_FIRST);
        notify("提醒时间须晚于现在", at);
        return;
    }
    s_write = s_data;
    s_write.settings = s_settings;
    s_write.prefs = s_prefs;
    s_write.birth = s_birth;
    if (s_settings_group == SETTINGS_PROFILE) {
        if (s_page == PAGE_SCHEDULE && !feeding_interval_minutes(&s_settings, s_birth, true, now)) {
            s_write.settings.use_fixed_fallback = s_schedule.fallback;
        }
        feeding_retain_schedule(&s_write, &s_data, valid ? now : UINT32_MAX);
    } else if (s_settings_group == SETTINGS_REMINDER && reminder_rule_changed()) {
        if (s_settings.enabled && (s_alarm.armed || s_birth.interval_mode == FEED_INTERVAL_RECENT)) {
            feeding_retain_schedule(&s_write, &s_data, valid ? now : UINT32_MAX);
        } else {
            s_write.retained = (feeding_schedule_t){0};
        }
    }
    s_write.display = s_display_settings;
    s_write.record_keys = s_record_keys;
    s_write.record_silent = s_record_silent;
    s_write.record_volume = s_record_volume;
    s_write.record_guard_disabled = s_record_guard_disabled;
    if (!persist()) {
        notify("保存失败，可重试", at);
        return;
    }
    rebase_alarm(at);
    finish_editor(PAGE_SETTINGS_GROUP, destination);
    notify("设置已保存", at);
}

static void clear_records(int64_t at)
{
    s_write = s_data;
    feeding_clear_records(&s_write);
    if (!persist()) {
        notify("清空失败，可重试", at);
        return;
    }
    s_settings.first_at = s_data.settings.first_at;
    rebase_alarm(at);
    go(PAGE_SETTINGS_GROUP, SET_CLEAR_RECORDS);
    notify("记录已清空", at);
}

static void adjust_settings(int direction, int step)
{
    switch (s_focus) {
    case SET_ENABLED:
        s_settings.enabled ^= 1;
        if (!s_settings.enabled && s_birth.interval_mode == FEED_INTERVAL_RECENT && !s_prefs.recent_min) {
            s_birth.interval_mode = s_data.birth.interval_mode;
            s_prefs.recent_min = s_data.prefs.recent_min;
        }
        break;
    case SET_FALLBACK: s_settings.use_fixed_fallback ^= 1; break;
    case SET_INTERVAL_MODE: {
        static const uint8_t modes[] = {FEED_INTERVAL_MANUAL, FEED_INTERVAL_AUTO_FORMULA, FEED_INTERVAL_RECENT};
        int index = s_birth.interval_mode == FEED_INTERVAL_AUTO_FORMULA ? 1 :
                    s_birth.interval_mode == FEED_INTERVAL_RECENT ? 2 : 0;
        s_birth.interval_mode = s_birth.interval_mode == FEED_INTERVAL_LEGACY_PLAN && direction < 0
                              ? FEED_INTERVAL_MANUAL : modes[wrap(index, direction, 0, 2)];
        if (s_birth.interval_mode != FEED_INTERVAL_RECENT || s_data.birth.interval_mode == FEED_INTERVAL_RECENT) {
            s_prefs.recent_min = s_data.prefs.recent_min;
        } else {
            s_prefs.recent_min = 0;
        }
        break;
    }
    case SET_INTERVAL:
        s_settings.interval_min = adjust(s_settings.interval_min, step, FEEDING_MIN_INTERVAL, FEEDING_MAX_INTERVAL);
        break;
    case SET_VOLUME:
        s_settings.volume = adjust(s_settings.volume, 5 * step, 0, 100);
        break;
    case SET_PATTERN: {
        unsigned milk = s_prefs.milk_type == FEED_TYPE_EXPRESSED ? FEED_PATTERN_EXPRESSED : FEED_PATTERN_NURSING;
        unsigned patterns[] = {milk, FEED_PATTERN_FORMULA, FEED_PATTERN_MIXED};
        int index = s_settings.pattern == FEED_PATTERN_FORMULA ? 1 : s_settings.pattern == FEED_PATTERN_MIXED ? 2 : 0;
        s_settings.pattern = patterns[s_settings.pattern ? wrap(index, direction, 0, 2) : 0];
        if (setting_visible(SET_FORMULA) && !s_settings.formula_type) {
            s_settings.formula_type = FEED_TYPE_POWDER;
        }
        break;
    }
    case SET_DEFAULT_TYPE:
        if (s_settings.pattern == FEED_PATTERN_MIXED) {
            s_prefs.mixed_type = wrap(s_prefs.mixed_type, direction, FEED_TYPE_NURSING, FEED_TYPE_MIXED);
        } else if (s_settings.pattern == FEED_PATTERN_NURSING || s_settings.pattern == FEED_PATTERN_EXPRESSED) {
            s_settings.pattern = s_settings.pattern == FEED_PATTERN_NURSING ? FEED_PATTERN_EXPRESSED : FEED_PATTERN_NURSING;
            s_prefs.milk_type = feeding_record_type(&s_settings);
        }
        break;
    case SET_UP_RECORD:
    case SET_CENTER_RECORD:
    case SET_DOWN_RECORD: {
        feeding_key_t key = s_focus - SET_UP_RECORD;
        int type = feeding_key_type(s_record_keys, key);
        s_record_keys = feeding_key_set(s_record_keys, key, wrap(type, direction, FEED_TYPE_UNKNOWN, FEED_TYPE_COUNT - 1));
        break;
    }
    case SET_FORMULA:
        s_settings.formula_type = s_settings.formula_type == FEED_TYPE_POWDER ? FEED_TYPE_LIQUID : FEED_TYPE_POWDER;
        break;
    case SET_EXPRESSED_ML:
    case SET_POWDER_ML:
    case SET_LIQUID_ML: {
        unsigned i = s_focus - SET_EXPRESSED_ML;
        if (s_prefs.ml[i] == FEED_PREFILL_AGE && i) {
            feeding_guide_t stage = draft_guide();
            feeding_amount_range_t range = feeding_general_amount_per_feed(stage);
            if (range.max_ml) {
                unsigned k = i - 1;
                unsigned old = s_prefs.stage[k] == stage ? s_prefs.stage_ml[k] : range.min_ml;
                unsigned ml = adjust(old, step, range.min_ml, range.max_ml);
                s_prefs.stage[k] = ml == range.min_ml ? 0 : stage;
                s_prefs.stage_ml[k] = ml == range.min_ml ? 0 : ml;
                if (s_data.prefs.stage[k] != stage && ml == range.min_ml) {
                    s_prefs.stage[k] = s_data.prefs.stage[k];
                    s_prefs.stage_ml[k] = s_data.prefs.stage_ml[k];
                }
            }
            break;
        }
        s_fixed_draft[i] = adjust(s_fixed_draft[i], step, 1, FEEDING_MAX_ML);
        s_prefs.ml[i] = s_fixed_draft[i];
        break;
    }
    case SET_EXPRESSED:
    case SET_POWDER:
    case SET_LIQUID: {
        unsigned i = s_focus - SET_EXPRESSED;
        uint16_t ml = s_prefs.ml[i];
        if (!ml) {
            s_prefs.ml[i] = FEED_PREFILL_RECENT;
        } else if (ml == FEED_PREFILL_RECENT && i) {
            s_prefs.ml[i] = FEED_PREFILL_AGE;
        } else if (ml <= FIXED_UNSET) {
            s_prefs.ml[i] = 0;
        } else {
            if (!s_fixed_draft[i]) {
                feeding_recent_t recent = s_clock_ready ? feeding_recent(&s_data, s_now, s_record_order) : (feeding_recent_t){0};
                s_fixed_draft[i] = feeding_prefill_ml(&s_settings, &s_prefs, FEED_TYPE_EXPRESSED + i,
                                                       feeding_birth_age(s_birth, s_clock_ready, s_now), &recent);
            }
            s_prefs.ml[i] = s_fixed_draft[i] ? s_fixed_draft[i] : FIXED_UNSET;
        }
        break;
    }
    case SET_SPECIAL: s_settings.special ^= 1; break;
    case SET_THEME: s_settings.dark ^= 1; break;
    case SET_POWER_SAVE: s_display_settings.power_save ^= 1; break;
    case SET_BRIGHTNESS:
        s_display_settings.brightness = adjust(s_display_settings.brightness, direction * FEED_BRIGHTNESS_STEP,
                                               FEED_BRIGHTNESS_MIN, 100);
        break;
    case SET_SCREEN_TIMEOUT:
        s_display_settings.timeout_index = wrap(s_display_settings.timeout_index, direction, 0, FEED_TIMEOUT_COUNT - 1);
        break;
    case SET_RECORD_VOLUME:
        s_record_volume = adjust(s_record_volume, FEED_RECORD_VOLUME_STEP * step, FEED_RECORD_VOLUME_STEP, 100);
        break;
    case SET_RECORD_SOUND: s_record_silent = !s_record_silent; break;
    case SET_RECORD_GUARD: s_record_guard_disabled = !s_record_guard_disabled; break;
    }
}

static void save_birth(page_position_t destination, int64_t at)
{
    uint32_t stamp = 0;
    if (!s_date_clear && !movement_date_encode(s_date, &stamp)) {
        resume_editor();
        notify("日期时间无效", at);
        return;
    }
    uint32_t current;
    if (!s_date_clear && clock_at(at, &current) && stamp > current) {
        resume_editor();
        notify("出生时间不能晚于现在", at);
        return;
    }
    if (destination.page == PAGE_BIRTH_GUIDE) {
        destination = (page_position_t){s_clock_back, s_clock_back_focus};
    }
    uint16_t day = s_date_clear ? 0 : stamp / MOVEMENT_DAY + 1;
    uint16_t minute = s_date_clear ? 0 : stamp % MOVEMENT_DAY / 60 + 1;
    if (day != s_data.birth.birth_day || minute != s_data.birth.birth_minute ||
        (day && !s_data.birth_guide_done)) {
        s_write = s_data;
        s_write.birth.birth_day = day;
        s_write.birth.birth_minute = minute;
        if (day) {
            s_write.birth_guide_done = 1;
        }
        feeding_apply_birth_defaults(&s_write.settings, s_write.birth.birth_day);
        feeding_retain_schedule(&s_write, &s_data, clock_at(at, &current) ? current : UINT32_MAX);
        if (!persist()) {
            notify("保存失败，可重试", at);
            return;
        }
        s_birth.birth_day = s_data.birth.birth_day;
        s_birth.birth_minute = s_data.birth.birth_minute;
        feeding_apply_birth_defaults(&s_settings, s_birth.birth_day);
        rebase_alarm(at);
    }
    finish_editor(PAGE_BIRTH, destination);
    notify(s_date_clear ? "出生时间已清除" : "出生时间已保存", at);
}

static bool record_time_value(uint32_t *stamp)
{
    if (!movement_date_encode(s_date, stamp)) {
        return false;
    }
    if (*stamp / 60 == s_record.stamp / 60) {
        *stamp = s_record.stamp;
    }
    return true;
}

static void save_record_time(page_position_t destination, int64_t at)
{
    uint32_t stamp, current;
    if (!record_time_value(&stamp) || (stamp != s_record.stamp && (!clock_at(at, &current) || stamp > current))) {
        notify("记录时间必须已发生", at);
        return;
    }
    if (destination.page == PAGE_RECORD) {
        s_record.stamp = stamp;
        go(PAGE_RECORD, RECORD_TIME);
    } else {
        save_record_edit(destination, stamp, at);
    }
}

static void save_clock(page_position_t destination, int64_t at)
{
    if (!date_changed() && s_clock_ready) {
        finish_editor(PAGE_CLOCK, destination);
        return;
    }
    movement_clock_sample_t sample = {.started_at_us = at};
    uint32_t stamp;
    if (!movement_date_encode(s_date, &sample.stamp)) {
        resume_editor();
        notify("日期时间无效", at);
        return;
    }
    if (!movement_clock_at(sample, at, &stamp) || !apply_clock(sample, at)) {
        notify("保存失败，可重试", at);
        return;
    }
    const feeding_record_t *latest = feeding_latest(&s_data);
    const char *message = latest && latest->stamp > stamp ? "请核对历史记录时间"
                         : "时间已确认";
    if (destination.page == PAGE_HOME && confirm_parent_exit(PAGE_CLOCK)) {
        notify(message, at);
    } else {
        finish_clock(destination.page, destination.focus, message, at);
    }
}

static void save_first_reminder(page_position_t destination, int64_t at)
{
    if (s_data.count) {
        go(PAGE_SETTINGS_GROUP, SET_ENABLED);
        notify("已有喂奶记录", at);
        return;
    }
    uint32_t stamp = 0, current;
    if (!s_date_clear && (!movement_date_encode(s_date, &stamp) || !clock_at(at, &current) || stamp <= current)) {
        resume_editor();
        notify("提醒时间须晚于现在", at);
        return;
    }
    if (s_data.settings.first_at != stamp) {
        s_write = s_data;
        s_write.settings.first_at = stamp;
        if (!persist()) {
            notify("保存失败，可重试", at);
            return;
        }
        rebase_alarm(at);
    }
    s_settings.first_at = stamp;
    finish_editor(PAGE_FIRST, destination);
    notify("设置已保存", at);
}

static void open_preparation(void)
{
    const feeding_plan_t *saved = saved_preparation();
    s_preparation_water_c = saved ? saved->water_c : 0;
    s_preparation_basis = saved ? saved->basis : FEED_BASIS_NONE;
    s_preparation_clear = false;
    go(PAGE_PREPARATION, PREP_WATER);
}

static void save_preparation(page_position_t destination, int64_t at)
{
    if (!preparation_changed()) {
        finish_editor(PAGE_PREPARATION, destination);
        return;
    }
    if (!s_preparation_clear && !s_preparation_water_c) {
        go(PAGE_PREPARATION, PREP_WATER);
        notify("请填写冲调用水温度", at);
        return;
    }

    // Save only this field. The parent settings page may still contain unrelated edits.
    s_write = s_data;
    s_write.preparation_configured = !s_preparation_clear;
    s_write.plans[FEEDING_PREPARATION_SLOT] = s_preparation_clear ? (feeding_plan_t){0}
        : feeding_preparation_for_save(s_preparation_water_c, s_preparation_basis);
    if (!persist()) {
        notify("保存失败，可重试", at);
        return;
    }
    finish_editor(PAGE_PREPARATION, destination);
    notify(s_preparation_clear ? "温度已清除" : "设置已保存", at);
}

static void save_editor(page_t editor, page_position_t destination, int64_t at)
{
    switch (editor) {
    case PAGE_SETTINGS_GROUP: save_settings(destination, at); break;
    case PAGE_BIRTH: save_birth(destination, at); break;
    case PAGE_FIRST: save_first_reminder(destination, at); break;
    case PAGE_CLOCK: save_clock(destination, at); break;
    case PAGE_PREPARATION: save_preparation(destination, at); break;
    case PAGE_RECORD: save_record_edit(destination, s_record.stamp, at); break;
    case PAGE_RECORD_TIME: save_record_time(destination, at); break;
    default: break;
    }
}

static unsigned record_delete_row(void)
{
    // Quick review combines confirmation and saving in a single row.
    return s_record_from_home ? RECORD_CONFIRM + 1 : RECORD_DELETE;
}

static unsigned rows_on_page(void)
{
    switch (s_page) {
    case PAGE_MENU: return MENU_ITEMS;
    case PAGE_NOISE: return s_noise_until ? NOISE_TIMER : NOISE_ITEMS;
    case PAGE_SETTINGS: return SETTINGS_GROUP_COUNT;
    case PAGE_AGE:
    case PAGE_DAILY: return 7;
    case PAGE_SCHEDULE: return SCHEDULE_ITEMS;
    case PAGE_EDIT_EXIT: return EDIT_EXIT_ITEMS;
    case PAGE_CLEAR_RECORDS: return CLEAR_ITEMS;
    case PAGE_CLOCK: return CLOCK_ITEMS;
    case PAGE_RECORD_TIME: return DATE_FIELDS + 1;
    case PAGE_FIRST: return DATE_FIELDS + (s_data.settings.first_at != 0);
    case PAGE_BIRTH: return DATE_FIELDS + (s_data.birth.birth_day != 0);
    case PAGE_BIRTH_GUIDE: return BIRTH_GUIDE_ITEMS;
    case PAGE_RECORD: return record_delete_row() + 1;
    case PAGE_RECORD_DELETE:
    case PAGE_UNDO_CONFIRM: return REMOVE_ITEMS;
    case PAGE_RETRY:
    case PAGE_UNDO: return 1;
    case PAGE_PREPARATION: return saved_preparation() ? PREP_ITEMS : PREP_CLEAR;
    default: return 0;
    }
}

static void leave_record_editor(page_position_t destination)
{
    uint32_t stamp;
    bool time_changed = s_page == PAGE_RECORD_TIME && (!record_time_value(&stamp) || stamp != s_record.stamp);
    if (time_changed || (destination.page != PAGE_RECORD && record_changed())) {
        request_editor_exit(destination);
    } else {
        finish_editor(s_page, destination);
    }
}

static void back(int64_t now)
{
    if (is_settings_editor(s_page)) {
        request_editor_exit(editor_parent(s_page));
        return;
    }
    switch (s_page) {
    case PAGE_MENU:
    case PAGE_WEEK:
    case PAGE_TODAY:
    case PAGE_RETRY:
        go(PAGE_HOME, 0);
        break;
    case PAGE_STATS:
        go(PAGE_TREND_OPTIONS, 2);
        break;
    case PAGE_TREND_OPTIONS:
        go(s_options_back.page, s_options_back.focus);
        break;
    case PAGE_HISTORY:
        if (s_history_back == PAGE_TODAY && s_history_day != today_day()) {
            open_hours(s_history_day);
            break;
        }
        if (s_history_back == PAGE_HOURS) {
            s_hours_day = s_history_day;
        }
        go(s_history_back, 0);
        break;
    case PAGE_HOURS:
        s_week_day = s_hours_day;
        go(s_day_from_home ? PAGE_HOME : PAGE_WEEK, 0);
        break;
    case PAGE_RECORD:
        leave_record_editor((page_position_t){s_record_from_home ? PAGE_HOME : PAGE_HISTORY, 0});
        break;
    case PAGE_SETTINGS: go(PAGE_MENU, MENU_SETTINGS); break;
    case PAGE_AGE: go(PAGE_SETTINGS_GROUP, SET_AGE); break;
    case PAGE_DAILY: go(PAGE_AGE, 6); break;
    case PAGE_SCHEDULE: go(PAGE_SETTINGS_GROUP, s_schedule.focus); break;
    case PAGE_EDIT_EXIT: resume_editor(); break;
    case PAGE_BIRTH_GUIDE: skip_birth_guide(false, now); break;
    case PAGE_CLEAR_RECORDS: go(PAGE_SETTINGS_GROUP, SET_CLEAR_RECORDS); break;
    case PAGE_RECORD_TIME: leave_record_editor((page_position_t){PAGE_RECORD, RECORD_TIME}); break;
    case PAGE_NOISE:
        stop_noise();
        go(PAGE_MENU, MENU_NOISE);
        break;
    case PAGE_RECORD_DELETE: go(PAGE_RECORD, record_delete_row()); break;
    case PAGE_UNDO_CONFIRM:
    case PAGE_UNDO: go(PAGE_MENU, MENU_UNDO); break;
    case PAGE_REFERENCE: go(PAGE_MENU, MENU_REFERENCE); break;
    case PAGE_TRANSFER: leave_transfer(false, now); break;
    default: break;
    }
}

static void return_home(int64_t now)
{
    s_alarm_prompt = FEED_ALARM_PROMPT_NONE;
    if (s_page == PAGE_NOISE) {
        stop_noise();
    }
    if (s_page == PAGE_TRANSFER) {
        leave_transfer(true, now);
        return;
    }
    if (s_page == PAGE_BIRTH_GUIDE) {
        skip_birth_guide(true, now);
        return;
    }
    const page_position_t home = {PAGE_HOME, 0};
    if (s_page == PAGE_RECORD_DELETE) {
        go(PAGE_RECORD, record_delete_row());
    }
    if (s_page == PAGE_SCHEDULE) {
        go(PAGE_SETTINGS_GROUP, s_schedule.focus);
    }
    if (is_settings_editor(s_page)) {
        request_editor_exit(home);
    } else if (s_page == PAGE_RECORD || s_page == PAGE_RECORD_TIME) {
        leave_record_editor(home);
    } else if (s_page == PAGE_EDIT_EXIT) {
        s_editor_exit.destination = home;
    } else {
        finish_editor(s_page, home);
    }
}

static void screen_turned_off(input_state_t *keys, int64_t now)
{
    // Only start the minute once the backlight has actually switched off.
    keys->screen_home_at = s_page == PAGE_HOME ? 0 : now + INT64_C(60000000);
}

static bool poll_screen_home(input_state_t *keys, int64_t now)
{
    if (!keys->screen_home_at || now < keys->screen_home_at) {
        return false;
    }
    keys->screen_home_at = 0;
    if (s_page == PAGE_HOME || s_page == PAGE_TRANSFER || s_page == PAGE_RETRY ||
        s_alarm_prompt == FEED_ALARM_PROMPT_RETRY) {
        return false;
    }
    // Inactivity must not stop playback, persist a skipped guide or accept a pending edit.
    if (s_page == PAGE_NOISE || s_page == PAGE_BIRTH_GUIDE) {
        finish_editor(s_page, (page_position_t){PAGE_HOME, 0});
    } else {
        return_home(now);
    }
    if (s_page == PAGE_EDIT_EXIT) {
        s_focus = EDIT_EXIT_CONTINUE;
    }
    return true;
}

static unsigned filter_index(void)
{
    unsigned index = 0;
    while (index < FEED_TYPE_COUNT && filters[index] != s_filter) {
        ++index;
    }
    return index;
}

static void open_filter(void)
{
    s_filter_before = s_filter;
    s_options_back = (page_position_t){s_page, s_focus};
    s_filter_index = filter_index();
    s_filter_focus = true;
    s_notice = NULL;
}

static void filter_action(bsp_btn_t button, bool held)
{
    if (button == BSP_BTN_OK || held) {
        if (held || s_filter_index == FILTER_OPTIONS) {
            s_filter = s_filter_before;
            s_focus = s_options_back.focus;
        }
        s_filter_focus = false;
        if (!held && s_filter_index == FILTER_OPTIONS) {
            go(PAGE_TREND_OPTIONS, 0);
        }
        return;
    }
    s_filter_index = wrap(s_filter_index, button == BSP_BTN_UP ? -1 : 1, 0, FILTER_OPTIONS);
    s_filter = s_filter_index == FILTER_OPTIONS ? s_filter_before : filters[s_filter_index];
    s_focus = s_filter == s_filter_before ? s_options_back.focus : 0;
}

static void trend_options_action(bsp_btn_t button)
{
    if (s_page == PAGE_STATS) {
        if (button == BSP_BTN_OK) {
            go(PAGE_TREND_OPTIONS, 2);
        }
        return;
    }
    if (button != BSP_BTN_OK) {
        s_focus = wrap(s_focus, button == BSP_BTN_UP ? -1 : 1, 0, 3);
        return;
    }
    unsigned action = s_focus;
    if (action == 2) {
        go(PAGE_STATS, 0);
        return;
    }
    go(s_options_back.page, s_options_back.focus);
    if (action == 0) {
        open_filter();
    } else if (action == 1) {
        s_trend_volume = !s_trend_volume;
    } else {
        s_filter = FEED_TYPE_COUNT;
        s_focus = 0;
    }
}

static int adjacent_day(int from, int direction, int64_t now)
{
    int day, today = today_day();
    bool found = feeding_adjacent_filtered(&s_data, from, direction, s_filter, &day);
    if (today >= 0 &&
        ((direction > 0 && today > from && (!found || today < day)) ||
         (direction < 0 && today < from && (!found || today > day)))) {
        return today;
    }
    if (!found) {
        notify(direction < 0 ? "没有更早记录" : "没有更新记录", now);
        return from;
    }
    return day;
}

static void history_action(bsp_btn_t button, bool held, int64_t now)
{
    if (s_history_day < 0) {
        if (button == BSP_BTN_OK) {
            open_clock(s_history_back);
        }
        return;
    }
    int direction = button == BSP_BTN_UP ? -1 : 1;
    if (held && button != BSP_BTN_OK) {
        int day = adjacent_day(s_history_day, direction, now);
        if (day != s_history_day) {
            s_history_day = day;
            s_history_follow_today = s_history_back == PAGE_TODAY && day == today_day();
            go(PAGE_HISTORY, 0);
        }
        return;
    }
    unsigned count = feeding_filtered_records(&s_data, s_history_day, s_filter, s_record_order);
    if (!count || (button == BSP_BTN_UP && !s_focus) ||
        (button == BSP_BTN_DOWN && s_focus + 1 == count)) {
        open_filter();
    } else if (button != BSP_BTN_OK) {
        s_focus = adjust(s_focus, direction, 0, count - 1);
    } else if (s_focus < count) {
        s_history_focus = s_focus;
        open_record(feeding_record_at(&s_data, s_record_order[s_focus].index), false);
    } else {
        notify("当日暂无记录", now);
    }
}

static bool editing_date(void)
{
    return s_page == PAGE_CLOCK || s_page == PAGE_BIRTH || s_page == PAGE_FIRST || s_page == PAGE_RECORD_TIME;
}

static void step_field(int direction, bool held)
{
    // A ten-unit stride skips most values on a wrapping date/time selector.
    int step = direction * (held && !editing_date() ? 10 : 1);
    switch (s_page) {
    case PAGE_NOISE:
        if (s_focus == NOISE_VOLUME) {
            s_noise_volume = adjust(s_noise_volume, direction, 0, sizeof(noise_volumes) / sizeof(noise_volumes[0]) - 1);
            if (s_noise_until) {
                feeding_noise_set_volume(noise_volumes[s_noise_volume]);
            }
        } else if (s_focus == NOISE_TIMER) {
            s_noise_timer = adjust(s_noise_timer, direction, 0, sizeof(noise_minutes) / sizeof(noise_minutes[0]) - 1);
        }
        break;
    case PAGE_SETTINGS_GROUP:
        adjust_settings(direction, step);
        break;
    case PAGE_CLOCK:
        s_date.second = 0;
        movement_date_adjust(&s_date, (movement_date_field_t)(s_focus - CLOCK_YEAR), step);
        break;
    case PAGE_RECORD_TIME:
        movement_date_adjust(&s_date, (movement_date_field_t)s_focus, step);
        break;
    case PAGE_FIRST:
    case PAGE_BIRTH:
        s_date_clear = false;
        movement_date_adjust(&s_date, (movement_date_field_t)s_focus, step);
        break;
    case PAGE_RECORD:
        if (s_focus == RECORD_TYPE) {
            s_record.type = wrap(s_record.type, direction, 0, FEED_TYPE_COUNT - 1);
        } else {
            s_record.ml = adjust(s_record.ml, step, 0, FEEDING_MAX_ML);
        }
        break;
    case PAGE_PREPARATION:
        s_preparation_clear = false;
        if (s_focus == PREP_WATER) {
            s_preparation_water_c = adjust(s_preparation_water_c, step, 0, 99);
        } else {
            s_preparation_basis = wrap(s_preparation_basis, direction, 0, FEED_BASIS_COUNT - 1);
        }
        break;
    default:
        break;
    }
}

static bool repeat_field(void)
{
    return s_editing && (editing_date() || (s_page == PAGE_RECORD && s_focus == RECORD_AMOUNT) ||
                        (s_page == PAGE_SETTINGS_GROUP &&
                         (s_focus == SET_INTERVAL || (s_focus >= SET_EXPRESSED_ML && s_focus <= SET_LIQUID_ML) || s_focus == SET_BRIGHTNESS)) ||
                        (s_page == PAGE_PREPARATION && s_focus == PREP_WATER));
}

static bool poll_key_repeat(input_state_t *keys, movement_idle_t *idle, int64_t now)
{
    if (!keys->repeat_at || now < keys->repeat_at) {
        return false;
    }
    bsp_btn_t button = keys->repeat_button;
    if (s_attention || s_alarm_prompt != FEED_ALARM_PROMPT_NONE || keys->press_page[button] != s_page ||
        !repeat_field() || !(idle->pressed & (UINT32_C(1) << button))) {
        keys->repeat_at = 0;
        return false;
    }
    step_field(button == BSP_BTN_UP ? 1 : -1, true);
    idle->last_input_us = now;
    keys->repeat_at = now + 140000;
    return true;
}

static void remove_record(int64_t now)
{
    bool undo = s_page != PAGE_RECORD_DELETE;
    unsigned index;
    const feeding_record_t *saved = feeding_find_record(&s_data, s_record.id, &index);
    if (!saved || (undo && index != 0)) {
        if (undo) {
            go(PAGE_MENU, MENU_UNDO);
        } else {
            finish_editor(PAGE_RECORD, (page_position_t){s_record_from_home ? PAGE_HOME : PAGE_HISTORY, 0});
        }
        notify(saved ? "最近记录已变化" : "无法找到原记录", now);
        return;
    }
    if (s_page == PAGE_UNDO) {
        uint32_t current;
        if (!clock_at(now, &current) || current < saved->stamp || current - saved->stamp > 10 * 60) {
            go(PAGE_UNDO_CONFIRM, REMOVE_CANCEL);
            return;
        }
    }
    s_write = s_data;
    if (!feeding_delete(&s_write, index) || !persist()) {
        notify(undo ? "撤销失败，可重试" : "删除失败，可重试", now);
        return;
    }
    rebase_alarm(now);
    if (undo || s_record_from_home) {
        go(PAGE_HOME, 0);
    } else {
        return_from_record();
    }
    notify(undo ? "已撤销最近记录" : "记录已删除", now);
}

static void choose_field(int64_t now)
{
    switch (s_page) {
    case PAGE_NOISE:
        s_notice = NULL;
        if (s_focus != NOISE_PLAY) {
            s_editing = !s_editing;
        } else if (s_noise_until) {
            stop_noise();
        } else if (feeding_sound_noise(noise_volumes[s_noise_volume], noise_minutes[s_noise_timer])) {
            s_noise_seconds = noise_minutes[s_noise_timer] * 60;
            s_noise_until = now + (int64_t)s_noise_seconds * 1000000;
        } else {
            notify("播放失败，请重试", now);
        }
        return;
    case PAGE_MENU:
        menu_action(now);
        return;
    case PAGE_AGE:
        if (s_focus == 4) {
            s_age_type = wrap(s_age_type, 1, FEED_TYPE_EXPRESSED, FEED_TYPE_LIQUID);
        } else {
            go(PAGE_DAILY, 0);
        }
        return;
    case PAGE_DAILY:
        go(PAGE_AGE, 6);
        return;
    case PAGE_SCHEDULE:
        if (s_focus == SCHEDULE_SAVE) {
            save_settings(s_schedule.destination, now);
        } else if (s_focus == SCHEDULE_NEXT && !feeding_interval_minutes(&s_settings, s_birth, s_clock_ready, s_now)) {
            s_schedule.fallback = !s_schedule.fallback;
        } else if (s_focus == SCHEDULE_BACK) {
            back(now);
        }
        return;
    case PAGE_EDIT_EXIT:
        if (s_focus == EDIT_EXIT_SAVE) {
            save_editor(s_editor_exit.editor.page, s_editor_exit.destination, now);
        } else if (s_focus == EDIT_EXIT_DISCARD) {
            if (s_editor_exit.editor.page == PAGE_BIRTH && s_birth_from_guide &&
                s_editor_exit.destination.page == PAGE_HOME) {
                skip_birth_guide(true, now);
            } else {
                finish_editor(s_editor_exit.editor.page, s_editor_exit.destination);
            }
        } else {
            resume_editor();
        }
        return;
    case PAGE_RETRY:
        save_new_record(now);
        return;
    case PAGE_UNDO:
    case PAGE_UNDO_CONFIRM:
    case PAGE_RECORD_DELETE:
        if (s_page != PAGE_UNDO && s_focus == REMOVE_CANCEL) {
            back(now);
        } else {
            remove_record(now);
        }
        return;
    case PAGE_CLEAR_RECORDS:
        if (s_focus == CLEAR_CONFIRM) {
            clear_records(now);
        } else {
            go(PAGE_SETTINGS_GROUP, SET_CLEAR_RECORDS);
        }
        return;
    case PAGE_SETTINGS:
        open_settings_group((settings_group_t)s_focus);
        return;
    case PAGE_BIRTH_GUIDE:
        if (s_focus == BIRTH_GUIDE_EDIT) {
            s_birth_from_guide = true;
            open_date(PAGE_BIRTH, s_now);
        } else {
            skip_birth_guide(false, now);
        }
        return;
    case PAGE_SETTINGS_GROUP:
        if (s_focus >= SET_PROFILE && s_focus <= SET_PREFILL) {
            open_settings_group(SETTINGS_PROFILE + s_focus - SET_PROFILE);
            return;
        }
        if (s_focus == SET_AGE) {
            s_age_type = feeding_resolve_type(&s_settings, &s_prefs, FEED_TYPE_UNKNOWN);
            if (s_age_type < FEED_TYPE_EXPRESSED || s_age_type > FEED_TYPE_LIQUID) {
                s_age_type = FEED_TYPE_EXPRESSED;
            }
            go(PAGE_AGE, 0);
            return;
        }
        if (s_focus == SET_RECENT_INTERVAL) {
            feeding_recent_t recent = s_clock_ready ? feeding_recent(&s_data, s_now, s_record_order) : (feeding_recent_t){0};
            if (recent.minutes) {
                s_prefs.recent_min = recent.minutes;
                notify("已选用，保存后生效", now);
            } else {
                notify(!s_clock_ready ? "请先校时" : recent.gaps < FEED_RECENT_MIN - 1 ?
                       "近七天需五次记录" : "间隔超出设置范围", now);
            }
            return;
        }
        if (s_focus == SET_RECOMMEND) {
            s_record_keys = feeding_recommended_keys(&s_settings);
            notify(settings_changed() ? "已选择，保存后生效" : "已是推荐键位", now);
            return;
        }
        if (s_focus == SET_DEFAULT_TYPE && (!s_settings.pattern || s_settings.pattern == FEED_PATTERN_FORMULA)) {
            notify(s_settings.pattern ? "默认记录随配方产品" : "请先选择日常模式", now);
            return;
        }
        if (s_focus == SET_FIRST && s_data.count) {
            s_focus = SET_ENABLED;
        }
        if (s_focus == SET_BIRTH) {
            uint32_t stamp = s_birth.birth_day ? feeding_birth_stamp(s_birth)
                                              : s_clock_ready ? s_now : s_clock_seed;
            s_birth_from_guide = false;
            open_date(PAGE_BIRTH, stamp);
            return;
        }
        if (s_focus == SET_FIRST) {
            if (!s_clock_ready) {
                open_clock(PAGE_SETTINGS_GROUP);
            } else {
                uint32_t next = s_settings.first_at > s_now ? s_settings.first_at : s_now + 300;
                open_date(PAGE_FIRST, movement_stamp_valid(next) ? next : s_now);
            }
            return;
        }
        if (s_focus == SET_CLOCK) {
            open_clock(PAGE_SETTINGS_GROUP);
            return;
        }
        if (s_focus == SET_PREPARATION) {
            if (feeding_uses_powder(&s_settings)) {
                open_preparation();
            } else {
                notify("仅用于配方奶粉", now);
            }
            return;
        }
        if (s_display_settings.power_save && (s_focus == SET_BRIGHTNESS || s_focus == SET_SCREEN_TIMEOUT)) {
            notify("请先关闭省电模式", now);
            return;
        }
        if (s_focus == SET_THEME || s_focus == SET_POWER_SAVE ||
            s_focus == SET_RECORD_SOUND || s_focus == SET_RECORD_GUARD ||
            s_focus == SET_ENABLED || s_focus == SET_SPECIAL || s_focus == SET_FALLBACK ||
            (s_focus >= SET_EXPRESSED && s_focus <= SET_LIQUID)) {
            adjust_settings(1, 1);
            return;
        }
        if (s_focus == SET_ACTIVE_INTERVAL) {
            return;
        }
        if (s_focus == SET_CLEAR_RECORDS) {
            if (s_data.count) {
                go(PAGE_CLEAR_RECORDS, CLEAR_CANCEL);
            } else {
                notify("暂无记录", now);
            }
            return;
        }
        break;
    case PAGE_CLOCK:
        if (s_focus == CLOCK_AUTO) {
            open_transfer(true, PAGE_CLOCK, now);
            return;
        }
        break;
    case PAGE_BIRTH:
    case PAGE_FIRST:
        if (s_focus == DATE_CLEAR) {
            s_date_clear = !s_date_clear;
            return;
        }
        break;
    case PAGE_RECORD_TIME:
        if (s_focus == RECORD_TIME_CONFIRM) {
            save_record_time((page_position_t){PAGE_RECORD, RECORD_TIME}, now);
            return;
        }
        break;
    case PAGE_RECORD:
        if (s_focus == RECORD_TIME) {
            if (s_clock_ready) {
                open_date(PAGE_RECORD_TIME, s_record.stamp);
            } else {
                open_clock(PAGE_RECORD);
                notify("校时后可修改记录", now);
            }
            return;
        }
        if (s_focus == record_delete_row()) {
            go(PAGE_RECORD_DELETE, REMOVE_CANCEL);
            return;
        }
        if (s_focus == RECORD_SAVE) {
            save_record_edit((page_position_t){PAGE_HISTORY, 0}, s_record.stamp, now);
            return;
        }
        if (s_focus == RECORD_CONFIRM) {
            if (s_record_from_home) {
                s_record_confirm_values = true;
                save_record_edit((page_position_t){PAGE_HOME, 0}, s_record.stamp, now);
                return;
            }
            const feeding_record_t *saved = feeding_find_record(&s_data, s_record.id, NULL);
            if (saved) {
                feeding_record_t draft = record_for_save(saved, false);
                s_record_confirm_values = record_has_pending_values(&draft) && !s_record_confirm_values;
            }
            return;
        }
        break;
    case PAGE_PREPARATION:
        if (s_focus == PREP_CLEAR) {
            s_preparation_clear = !s_preparation_clear;
            return;
        }
        break;
    default: return;
    }
    // A suggested timestamp has no stored value. Confirm its minute to use it as-is.
    if (s_editing && suggested_minute_selected() && !date_changed()) {
        s_date_adopted = true;
    }
    s_editing = !s_editing;
}

static unsigned reference_pages(void)
{
    return feeding_uses_powder(&s_data.settings) && !s_data.settings.special ? FEED_REF_COUNT : FEED_REF_COUNT - 1;
}

static void apply_action(input_t input, bool held, int64_t now)
{
    if (s_page == PAGE_HOME) {
        home_action(input.button, held, input.at, now);
        return;
    }
    if (s_filter_focus) {
        filter_action(input.button, held);
        // Long direction presses keep their normal day/week navigation.
        if (!held || input.button == BSP_BTN_OK) {
            return;
        }
    }
    if (input.button == BSP_BTN_OK && held) {
        back(now);
        return;
    }
    if (s_page == PAGE_TRANSFER) {
        if (input.button == BSP_BTN_OK && s_phone_only && !s_closing && !s_transfer_synced) {
            page_t destination = s_transfer_back;
            close_transfer(TRANSFER_CANCEL, now);
            if (!s_closing) {
                if (destination == PAGE_CLOCK) {
                    go(PAGE_CLOCK, CLOCK_YEAR);
                } else {
                    open_clock(destination);
                    s_focus = CLOCK_YEAR;
                }
            }
        }
        return;
    }
    if (s_page == PAGE_TREND_OPTIONS || s_page == PAGE_STATS) {
        trend_options_action(input.button);
        return;
    }
    if (s_page == PAGE_WEEK) {
        int direction = input.button == BSP_BTN_UP ? -1 : 1;
        week_selection_t week = week_selection(held ? direction : 0);
        if (week.end < 0) {
            if (input.button == BSP_BTN_OK) {
                open_clock(PAGE_HOME);
            }
        } else if (held) {
            // A long press always moves by a full week, even from the filter header.
            s_week_day = week.selected;
        } else if (input.button == BSP_BTN_OK) {
            open_hours(week.selected);
        } else if (direction > 0 && week.selected == week.last) {
            open_filter();
        } else {
            s_week_day = adjust(week.selected, direction, week.first, week.last);
        }
        return;
    }
    if (s_page == PAGE_REFERENCE) {
        unsigned count = reference_pages();
        s_focus = wrap(s_focus, input.button == BSP_BTN_UP ? -1 : 1, 0, count - 1);
        return;
    }
    if (s_page == PAGE_HOURS || s_page == PAGE_TODAY) {
        int day = s_page == PAGE_TODAY ? today_day() : s_hours_day;
        if (day < 0 || !s_storage) {
            if (input.button == BSP_BTN_OK && s_storage) {
                open_clock(s_page);
            }
        } else if (input.button == BSP_BTN_OK) {
            open_history(s_page);
        } else if (held) {
            int next = adjacent_day(day, input.button == BSP_BTN_UP ? -1 : 1, now);
            if (next != day) {
                if (s_day_from_home && next == today_day()) {
                    go(PAGE_TODAY, 0);
                } else {
                    open_hours(next);
                }
            }
        } else {
            int direction = input.button == BSP_BTN_UP ? -1 : 1;
            s_filter = filters[wrap(filter_index(), direction, 0, FEED_TYPE_COUNT)];
            s_notice = NULL;
        }
        return;
    }
    if (s_page == PAGE_HISTORY) {
        history_action(input.button, held, now);
        return;
    }
    if (input.button == BSP_BTN_OK) {
        choose_field(now);
        return;
    }
    int direction = input.button == BSP_BTN_UP ? -1 : 1;
    if (s_editing) {
        step_field(-direction, held);
    } else if (s_page == PAGE_SETTINGS_GROUP) {
        s_notice = NULL;
        unsigned fields[SET_ITEMS];
        unsigned count = settings_fields(fields);
        s_focus = fields[wrap(settings_focus(fields, count), direction, 0, count - 1)];
    } else {
        unsigned rows = rows_on_page();
        if (rows) {
            s_focus = wrap(s_focus, direction, 0, rows - 1);
        }
    }
}

static bool handle_input_event(input_state_t *keys, movement_idle_t *idle, input_t input, int64_t now)
{
    bool alarm_keys = s_attention || s_alarm_prompt != FEED_ALARM_PROMPT_NONE;
    if (input.event == MOVEMENT_KEY_RELEASE || alarm_keys) {
        keys->repeat_at = 0;
    }
    if (input.event == MOVEMENT_KEY_PRESS) {
        keys->screen_home_at = 0;
        keys->press_page[input.button] = s_page;
        if (input.button == BSP_BTN_OK) {
            keys->noise_playing_on_press = s_noise_until != 0;
        }
    }
    bool center = input.button == BSP_BTN_OK;
    bool data_management = s_page == PAGE_TRANSFER && !s_phone_only;
    bool home_hold = center && s_page != PAGE_HOME && (!s_attention || data_management);
    movement_key_action_t action = movement_idle_key(idle, input.button, input.event, input.at, home_hold);
    if (s_attention) {
        if (data_management && center && input.event == MOVEMENT_KEY_PRESS) {
            // Silence the reminder while keeping this gesture eligible to close the hotspot.
            acknowledge();
            return true;
        }
        if (!center || (input.event != MOVEMENT_KEY_PRESS && action == MOVEMENT_KEY_NONE)) {
            return false;
        }
        // Stop on press and consume the rest of this gesture, including its release.
        idle->consumed |= UINT32_C(1) << BSP_BTN_OK;
        idle->home_button = 0;
        idle->home_deadline_us = 0;
        acknowledge();
        s_notice = NULL;
        if (s_page != PAGE_HOME) {
            s_alarm_prompt = FEED_ALARM_PROMPT_RECORD;
        }
        return true;
    }
    if (action == MOVEMENT_KEY_NONE) {
        return false;
    }
    if (action == MOVEMENT_KEY_HOME_ACTION) {
        return_home(now);
        return true;
    }
    if (s_alarm_prompt != FEED_ALARM_PROMPT_NONE) {
        if (!center || action != MOVEMENT_KEY_SHORT_ACTION) {
            s_alarm_prompt = FEED_ALARM_PROMPT_NONE;
        } else if (s_alarm_prompt == FEED_ALARM_PROMPT_RETRY) {
            save_new_record(now);
        } else {
            record_now(FEED_CENTER, input.at, now);
        }
        return true;
    }
    if (keys->press_page[input.button] != s_page) {
        return false;
    }
    // A stop gesture must not start another session if playback ended before release.
    if (center && s_page == PAGE_NOISE && action == MOVEMENT_KEY_SHORT_ACTION &&
        keys->noise_playing_on_press != (s_noise_until != 0)) {
        return false;
    }
    bool held = action == MOVEMENT_KEY_LONG_ACTION;
    apply_action(input, held, now);
    if (held && !center && repeat_field()) {
        keys->repeat_button = input.button;
        keys->repeat_at = now + 180000;
    }
    return true;
}

static void value_text(feeding_view_t *view, unsigned row, const char *text)
{
    snprintf(view->rows[row].value, sizeof(view->rows[row].value), "%s", text);
}

static void value_amount(feeding_view_t *view, unsigned row, unsigned ml)
{
    if (ml) {
        snprintf(view->rows[row].value, sizeof(view->rows[row].value), "%u mL", ml);
    } else {
        value_text(view, row, "未填写");
    }
}

static void view_list_pages(feeding_view_t *view, unsigned focus, unsigned count, unsigned per_page)
{
    if (count > per_page) {
        view->page_number = focus / per_page + 1;
        view->page_count = (count + per_page - 1) / per_page;
    }
}

static void row_names(feeding_view_t *view, const char *const names[], unsigned count)
{
    view->row_count = count;
    view_list_pages(view, view->focus, count, feeding_ui_page_size(view));
    for (unsigned i = 0; i < count; ++i) {
        view->rows[i].name = names[i];
    }
}

static const char *birth_age_hint(feeding_birth_settings_t birth)
{
    return !birth.birth_day ? "请填写出生时间"
           : !s_clock_ready ? "请先校时" : "请核对出生时间";
}

static const char *auto_interval_hint(const feeding_settings_t *settings, feeding_birth_settings_t birth)
{
    if (birth.interval_mode == FEED_INTERVAL_LEGACY_PLAN) {
        return "请重选提醒间隔";
    }
    if (!feeding_birth_age(birth, s_clock_ready, s_now).known) {
        return birth_age_hint(birth);
    }
    if (settings->special) {
        return "间隔以儿科方案为准";
    }
    if (birth.interval_mode == FEED_INTERVAL_AUTO_FORMULA && settings->pattern != FEED_PATTERN_FORMULA) {
        return "仅纯配方可用此模式";
    }
    if (settings->formula_type == FEED_TYPE_UNKNOWN) {
        return "请选择配方产品";
    }
    feeding_age_t age = feeding_birth_age(birth, s_clock_ready, s_now);
    return !age.time_known && age.days < 3 ? "请补填出生时分" : "当前年龄无自动间隔";
}

static void age_text(char *value, size_t size, feeding_age_t age)
{
    if (!age.known) {
        snprintf(value, size, "待补充");
    } else if (!age.days && age.time_known) {
        snprintf(value, size, "%u时%u分", age.minutes / 60, age.minutes % 60);
    } else if (!age.months) {
        snprintf(value, size, "%u天", age.days);
    } else {
        snprintf(value, size, "%u月%u天", age.months, age.days_in_current_month);
    }
}

static const char *stage_name(feeding_age_t age)
{
    if (!age.known) return "待补充";
    if (!age.months) return age.days < 7 ? "出生首周" : "未满月";
    if (age.months == 1) return "满月期";
    if (age.months < 6) return "未满六月龄";
    if (age.months < 12) return "未满周岁";
    return age.months <= FEEDING_MAX_AGE ? "已满周岁" : "超出参考";
}

static void view_age_summary(feeding_view_t *view, char detail[48])
{
    static const char *const overview[] = {
        "宝宝年龄", "当前阶段", "单次参考", "间隔参考", "近期常用", "近期间隔", "每日参考与来源",
    };
    static const char *const daily[] = {
        "次数参考", "全天参考", "日均笔数", "日均确认量", "下一阶段", "单次来源", "每日来源",
    };
    bool second = s_page == PAGE_DAILY;
    view->title = second ? "每日参考" : "按龄参考";
    row_names(view, second ? daily : overview, rows_on_page());
    feeding_age_t age = feeding_birth_age(s_data.birth, s_clock_ready, s_now);
    feeding_guide_t guide = feeding_guide(&s_data.settings, age);
    feeding_amount_range_t range = feeding_general_amount_per_feed(guide);
    feeding_recent_t recent = s_clock_ready ? feeding_recent(&s_data, s_now, s_record_order) : (feeding_recent_t){0};
    feeding_ui_row_t *rows = view->rows;
    size_t size = sizeof(rows[0].value);
    view->footer = second ? "OK键 返回按龄参考" : "OK键 查看每日参考";
    view->subtitle = !age.known ? birth_age_hint(s_data.birth) :
                     s_data.settings.special ? "特殊喂养请遵医嘱" : "通用参考，按饥饱信号喂";
    if (!second) {
        age_text(rows[0].value, size, age);
        value_text(view, 1, stage_name(age));
        if (range.max_ml) {
            snprintf(rows[2].value, size, "%u–%u mL", range.min_ml, range.max_ml);
        } else {
            value_text(view, 2, "暂无");
        }
        feeding_birth_settings_t birth = s_data.birth;
        birth.interval_mode = FEED_INTERVAL_AUTO_FORMULA;
        unsigned interval = feeding_interval_minutes(&s_data.settings, birth, s_clock_ready, s_now);
        value_text(view, 3, interval == 120 ? "2–3小时" : interval == 180 ? "3–4小时" : "暂无");
        unsigned i = s_age_type - FEED_TYPE_EXPRESSED;
        if (recent.ml[i]) {
            value_amount(view, 4, recent.ml[i]);
        } else {
            value_text(view, 4, "样本不足");
        }
        if (recent.minutes) {
            snprintf(rows[5].value, size, "%u 分钟", recent.minutes);
        } else {
            value_text(view, 5, recent.gaps < FEED_RECENT_MIN - 1 ? "样本不足" : "超出范围");
        }
        snprintf(detail, 48, "%s · 近七天 %u 笔", feeding_ui_type(s_age_type), recent.count[i]);
        view->subtitle_detail = detail;
        if (s_focus == 4) {
            view->subtitle = "至少五笔，取中位数";
            view->footer = "OK键 切换奶类";
        } else if (s_focus == 5) {
            view->subtitle_detail = "近七天各次间隔中位数";
        } else if (s_focus == 3) {
            view->subtitle_detail = interval ? "来源 CDC · 仅纯配方" : auto_interval_hint(&s_data.settings, birth);
        } else if (s_focus == 2 && !range.max_ml) {
            view->subtitle_detail = "不从全天量推算单次量";
        }
        return;
    }

    feeding_daily_t ref = feeding_daily_reference(&s_data.settings, age);
    if (ref.max_times) {
        snprintf(rows[0].value, size, "%u–%u 次", ref.min_times, ref.max_times);
    } else {
        value_text(view, 0, "暂无");
    }
    if (ref.max_ml) {
        snprintf(rows[1].value, size, "%u–%u mL", ref.min_ml, ref.max_ml);
    } else {
        value_text(view, 1, "暂无");
    }
    if (recent.days) {
        snprintf(rows[2].value, size, "%u 笔", recent.average_count);
    } else {
        value_text(view, 2, "暂无记录");
    }
    if (recent.volume_days) {
        value_amount(view, 3, recent.average_ml);
    } else {
        value_text(view, 3, "暂无记录");
    }
    static const unsigned milestones[] = {1, 2, 3, 6, 8, 12, 18, 24};
    value_text(view, 4, "暂无");
    if (age.known && !s_data.settings.special) {
        if (!age.months && age.time_known && age.days < 7) {
            snprintf(rows[4].value, size, "满 %u 天", age.days < 3 ? age.days + 1 : 7);
        } else {
            for (unsigned i = 0; i < sizeof(milestones) / sizeof(*milestones); ++i) {
                if (age.months < milestones[i]) {
                    snprintf(rows[4].value, size, "满 %u 月", milestones[i]);
                    break;
                }
            }
        }
    }
    value_text(view, 5, !range.max_ml ? "暂无" : guide == FEED_GUIDE_FORMULA_MONTH_ONE ? "美国儿科学会" : "Westmead 医院");
    value_text(view, 6, ref.max_ml ? "国家卫健委" : ref.max_times ? "CDC" : "暂无");
    if (s_focus == 2 || s_focus == 3) {
        unsigned n = s_focus == 2 ? recent.days : recent.volume_days;
        snprintf(detail, 48, "前七天中有数据的 %u 天", n);
        view->subtitle = s_focus == 2 ? "只统计已保存的记录" : "仅统计已确认奶量";
        view->subtitle_detail = detail;
    } else if (s_focus == 4) {
        view->subtitle_detail = !age.known || s_data.settings.special ? "按个人喂养方案安排" :
            !age.months && age.days < 3 && age.time_known ? "满三天后请核对间隔" :
            !age.months && age.days < 7 && age.time_known ? "首周后无单次预填参考" :
            age.months == 1 ? "满两月后无单次预填参考" :
            age.months >= 3 && age.months < 6 ? "满六月后请核对间隔" : "阶段变化不改本次提醒";
    } else {
        view->subtitle_detail = "每日数据仅供对照";
    }
}

static const char *feeding_pattern_name(unsigned pattern)
{
    static const char *const names[] = {"未填写", "母乳喂养", "母乳喂养", "混合喂养", "纯配方"};
    return names[pattern];
}

static const char *const settings_group_titles[] = {
    "宝宝与记录", "喂奶提醒", "设备与数据", "喂养方式", "首页按键", "奶量预填",
};

static void view_settings_groups(feeding_view_t *view)
{
    static const char *const hints[] = {"出生时间、喂养和记录", "提醒间隔和响铃音量", "校时、屏幕、提示音和数据"};
    view->title = "设置";
    view->subtitle = hints[s_focus];
    row_names(view, settings_group_titles, SETTINGS_GROUP_COUNT);
}

static void view_feeding_hints(feeding_view_t *view, feeding_age_t age, const feeding_recent_t *recent,
                               char hint[48], char detail[48])
{
    feeding_type_t usual = feeding_resolve_type(&s_settings, &s_prefs, FEED_TYPE_UNKNOWN);
    switch (s_settings_group) {
    case SETTINGS_FEEDING:
        if (s_focus == SET_PROFILE) {
            view->subtitle = "设置日常喂养和默认记录";
            view->subtitle_detail = "不修改过去的记录";
        } else if (s_focus == SET_AGE) {
            view->subtitle = "查看按龄范围和近期习惯";
            view->subtitle_detail = "通用参考，留意饥饱信号";
        } else if (s_focus == SET_KEYS) {
            view->subtitle = "设置首页三个键的短按";
        } else if (s_focus == SET_PREFILL) {
            view->subtitle = "按喂养方式分别设置";
            view->subtitle_detail = "预填量需要确认";
        } else if (s_focus == SET_PREPARATION) {
            view->subtitle = age.known && age.months < 2 ? "未满两月请核对冲调要求" : "水温和配比请核对说明";
            view->subtitle_detail = "不按月龄自动修改水温";
        } else if (s_focus == SET_BIRTH) {
            view->subtitle = s_birth.birth_day && !s_birth.birth_minute ? "请补填出生时分" : "用于计算宝宝年龄";
        }
        break;
    case SETTINGS_PROFILE: {
        unsigned follow = 0;
        for (unsigned i = 0; i < FEED_KEY_COUNT; ++i) {
            if (feeding_key_type(s_record_keys, i) == FEED_TYPE_UNKNOWN) {
                follow |= 1u << i;
            }
        }
        static const char *const keys[] = {"", "上键", "OK键", "上键和OK键", "下键", "上下键", "OK键和下键", "三个键"};
        if (!usual) {
            view->subtitle = "请选择日常模式和产品";
        } else if (s_focus == SET_SPECIAL) {
            view->subtitle = "特殊喂养停用按龄参考";
            view->subtitle_detail = "固定预填量仍可使用";
        } else {
            view->subtitle = s_focus == SET_FORMULA && s_settings.pattern == FEED_PATTERN_FORMULA
                           ? "默认记录随配方产品" : usual == FEED_TYPE_MIXED
                           ? "同顿混合只计一次" : "固定键位不受影响";
            snprintf(detail, 48, "%s记%s", keys[follow], feeding_ui_type(usual));
            view->subtitle_detail = follow ? detail : "目前没有键随默认";
        }
        break;
    }
    case SETTINGS_KEYS:
        if (s_focus == SET_RECOMMEND) {
            view->subtitle = "OK键随默认，上键亲喂";
            snprintf(detail, 48, "下键记%s", feeding_ui_type(feeding_key_type(feeding_recommended_keys(&s_settings), FEED_DOWN)));
            view->subtitle_detail = detail;
        } else if (s_focus >= SET_UP_RECORD && s_focus <= SET_DOWN_RECORD) {
            unsigned key = s_focus - SET_UP_RECORD;
            feeding_type_t type = feeding_resolve_type(&s_settings, &s_prefs, feeding_key_type(s_record_keys, key));
            unsigned ml = feeding_prefill_ml(&s_settings, &s_prefs, type, age, recent);
            snprintf(hint, 48, "当前记录%s", feeding_ui_type(type));
            view->subtitle = type ? hint : "请先设置喂养方式";
            snprintf(detail, 48, "预填 %u mL，待确认", ml);
            view->subtitle_detail = ml ? detail : "奶量留空";
            static const char *const duplicates[] = {"与上键方式相同", "与OK键方式相同", "与下键方式相同"};
            for (unsigned i = 0; i < FEED_KEY_COUNT; ++i) {
                if (i != key && type && feeding_resolve_type(&s_settings, &s_prefs, feeding_key_type(s_record_keys, i)) == type) {
                    view->subtitle_detail = duplicates[i];
                    break;
                }
            }
        }
        break;
    case SETTINGS_PREFILL: {
        bool amount = s_focus >= SET_EXPRESSED_ML && s_focus <= SET_LIQUID_ML;
        unsigned i = s_focus - (amount ? SET_EXPRESSED_ML : SET_EXPRESSED);
        if (i >= FEED_PREFILL_COUNT) {
            break;
        }
        view->subtitle = amount ? "上下键调量，长按快调" : "OK键切换预填方式";
        view->subtitle_detail = "预填量需要确认";
        if (s_prefs.ml[i] == FEED_PREFILL_RECENT) {
            snprintf(detail, 48, "近七天 %u 笔中位数", recent->count[i]);
            view->subtitle_detail = !s_clock_ready ? "请先校时" : recent->ml[i] ? detail : "需五笔同类已确认记录";
        } else if (s_prefs.ml[i] == FEED_PREFILL_AGE) {
            feeding_amount_range_t range = feeding_general_amount_per_feed(draft_guide());
            if (range.max_ml) {
                snprintf(detail, 48, "参考 %u–%u mL，待确认", range.min_ml, range.max_ml);
                view->subtitle_detail = detail;
            } else {
                view->subtitle_detail = !age.known ? birth_age_hint(s_birth) : s_settings.special ? "特殊喂养请遵医嘱"
                    : s_settings.pattern != FEED_PATTERN_FORMULA ? "仅纯配方可按龄预填"
                    : !age.time_known && age.days < 7 ? "请补填出生时分" : "暂无单次量，可选近期";
            }
        }
        break;
    }
    default: break;
    }
}

static void view_settings(feeding_view_t *view, char hint[48], char detail[48])
{
    static const char *const names[SET_ITEMS] = {
        [SET_BIRTH] = "出生时间", [SET_PROFILE] = "喂养方式", [SET_KEYS] = "首页按键", [SET_PREFILL] = "奶量预填", [SET_AGE] = "按龄参考",
        [SET_PATTERN] = "日常模式", [SET_FORMULA] = "配方产品", [SET_DEFAULT_TYPE] = "默认记录", [SET_SPECIAL] = "特殊喂养",
        [SET_UP_RECORD] = "上键", [SET_CENTER_RECORD] = "OK键", [SET_DOWN_RECORD] = "下键", [SET_RECOMMEND] = "使用推荐键位",
        [SET_EXPRESSED] = "瓶喂母乳", [SET_POWDER] = "配方奶粉", [SET_LIQUID] = "即饮配方奶",
        [SET_EXPRESSED_ML] = "母乳奶量", [SET_POWDER_ML] = "奶粉奶量", [SET_LIQUID_ML] = "即饮奶量",
        [SET_PREPARATION] = "奶粉冲调", [SET_ENABLED] = "提醒开关", [SET_FIRST] = "第一次提醒",
        [SET_INTERVAL_MODE] = "提醒模式", [SET_ACTIVE_INTERVAL] = "下一笔", [SET_RECENT_INTERVAL] = "近期中位", [SET_FALLBACK] = "无按龄间隔",
        [SET_INTERVAL] = "固定间隔", [SET_VOLUME] = "响铃音量", [SET_CLOCK] = "设备校时",
        [SET_THEME] = "主题",
        [SET_POWER_SAVE] = "省电模式", [SET_BRIGHTNESS] = "屏幕亮度", [SET_SCREEN_TIMEOUT] = "息屏时间",
        [SET_RECORD_SOUND] = "记录提示音", [SET_RECORD_VOLUME] = "提示音音量",
        [SET_RECORD_GUARD] = "防误记录", [SET_CLEAR_RECORDS] = "清空记录",
    };
    static const char *const modes[] = {"固定间隔", "待重选", "按龄", "近期规律"};
    unsigned fields[SET_ITEMS];
    unsigned count = settings_fields(fields);
    bool automatic = s_birth.interval_mode == FEED_INTERVAL_AUTO_FORMULA;
    bool use_recent = s_birth.interval_mode == FEED_INTERVAL_RECENT;
    feeding_recent_t recent = {0};
    if (s_clock_ready && (s_settings_group == SETTINGS_PREFILL || s_settings_group == SETTINGS_KEYS ||
                          (s_settings_group == SETTINGS_REMINDER && use_recent))) {
        recent = feeding_recent(&s_data, s_now, s_record_order);
    }
    unsigned minutes = feeding_interval_minutes(&s_settings, s_birth, s_clock_ready, s_now);
    feeding_age_t age = feeding_birth_age(s_birth, s_clock_ready, s_now);
    feeding_display_policy_t display = feeding_display_policy(s_display_settings);
    view->title = settings_group_titles[s_settings_group];
    if (s_settings_group == SETTINGS_REMINDER) {
        if (reminder_rule_changed() && s_alarm.armed && s_focus == SET_ENABLED) {
            view->subtitle = s_settings.enabled ? "保留本次，下笔起生效" : "保存后取消本次提醒";
        } else if (s_focus == SET_VOLUME) {
            view->subtitle = "调整喂奶提醒音量";
        } else if (s_focus == SET_FIRST) {
            view->subtitle = "仅在没有记录时使用";
        } else if (s_focus == SET_INTERVAL) {
            view->subtitle = "下次记录后按间隔提醒";
        } else if (use_recent && s_settings.enabled) {
            view->subtitle = s_focus == SET_RECENT_INTERVAL ? "OK键选用当前中位数" : "近七天相邻记录的间隔";
            view->subtitle_detail = !s_clock_ready ? "请先校时" : recent.gaps < FEED_RECENT_MIN - 1 ?
                "需五次不同时间的记录" : !recent.minutes ? "间隔超出设置范围" :
                !s_prefs.recent_min ? "请选用近期中位数" : "保存后间隔保持固定";
        } else if (automatic && (s_focus == SET_INTERVAL_MODE || s_focus == SET_ACTIVE_INTERVAL)) {
            view->subtitle = minutes ? "仅适用足月且只喝配方奶" : auto_interval_hint(&s_settings, s_birth);
        } else {
            view->subtitle = !s_settings.enabled ? "开启后可设置提醒"
                             : s_data.count ? "按最近一笔安排提醒" : "可设置第一次提醒";
        }
    } else if (s_settings_group == SETTINGS_DEVICE) {
        switch (s_focus) {
        case SET_CLOCK: view->subtitle = "手机自动校时或手动调整"; break;
        case SET_THEME: view->subtitle = "OK键切换主题"; break;
        case SET_POWER_SAVE: view->subtitle = "自动调整亮度和息屏时间"; break;
        case SET_BRIGHTNESS:
        case SET_SCREEN_TIMEOUT:
            view->subtitle = s_display_settings.power_save ? "关闭省电后可手动调整"
                           : s_focus == SET_BRIGHTNESS ? "调整屏幕亮度" : "设置自动息屏时间";
            break;
        case SET_RECORD_SOUND:
        case SET_RECORD_VOLUME:
            view->subtitle = s_record_silent ? "开启后可调整音量" : "记奶和防误记录时播放";
            break;
        case SET_RECORD_GUARD:
            view->subtitle = s_record_guard_disabled ? "开启后防止重复记录" : "防误记录时按原键看明细";
            break;
        case SET_CLEAR_RECORDS: view->subtitle = "清空后无法撤销"; break;
        default: break;
        }
    } else {
        view_feeding_hints(view, age, &recent, hint, detail);
    }
    view->focus = settings_focus(fields, count);
    if (fields[view->focus] != s_focus) {
        // An age boundary can hide an editable amount, even with no key pressed.
        s_focus = fields[view->focus];
        s_editing = view->editing = false;
    }
    view->row_count = count;
    view_list_pages(view, view->focus, count, feeding_ui_page_size(view));
    for (unsigned row = 0; row < count; ++row) {
        unsigned field = fields[row];
        char *value = view->rows[row].value;
        size_t size = sizeof(view->rows[row].value);
        view->rows[row].name = names[field];
        switch (field) {
        case SET_BIRTH:
            if (s_birth.birth_day && s_birth.birth_minute) {
                feeding_ui_time(value, size, feeding_birth_stamp(s_birth), true);
            } else if (s_birth.birth_day) {
                movement_date_t birth = movement_date_decode(feeding_birth_stamp(s_birth));
                snprintf(value, size, "%04d-%02d-%02d", birth.year, birth.month, birth.day);
            } else {
                value_text(view, row, "未填写");
            }
            break;
        case SET_AGE: age_text(value, size, age); break;
        case SET_PROFILE:
        case SET_PATTERN: value_text(view, row, feeding_pattern_name(s_settings.pattern)); break;
        case SET_KEYS: value_text(view, row, s_record_keys == feeding_recommended_keys(&s_settings)
                                          ? "推荐" : s_record_keys == FEED_KEY_DEFAULTS ? "初始" : "自定义"); break;
        case SET_PREFILL: value_text(view, row, "按方式"); break;
        case SET_DEFAULT_TYPE:
            value_text(view, row, feeding_ui_type(feeding_resolve_type(&s_settings, &s_prefs, FEED_TYPE_UNKNOWN)));
            break;
        case SET_UP_RECORD:
        case SET_CENTER_RECORD:
        case SET_DOWN_RECORD: {
            feeding_type_t type = feeding_key_type(s_record_keys, field - SET_UP_RECORD);
            value_text(view, row, type == FEED_TYPE_UNKNOWN ? "随默认" : feeding_ui_type(type));
            break;
        }
        case SET_FORMULA: value_text(view, row, feeding_ui_type(s_settings.formula_type)); break;
        case SET_EXPRESSED:
        case SET_POWDER:
        case SET_LIQUID: {
            unsigned i = field - SET_EXPRESSED;
            unsigned ml = feeding_prefill_ml(&s_settings, &s_prefs, FEED_TYPE_EXPRESSED + i, age, &recent);
            if (s_prefs.ml[i] == FEED_PREFILL_RECENT) {
                if (ml) {
                    snprintf(value, size, "近期 %u mL", ml);
                } else {
                    value_text(view, row, "近期留空");
                }
            } else if (s_prefs.ml[i] == FEED_PREFILL_AGE && ml) {
                feeding_amount_range_t range = feeding_general_amount_per_feed(draft_guide());
                snprintf(value, size, "按龄 %u–%u", range.min_ml, range.max_ml);
            } else {
                value_text(view, row, s_prefs.ml[i] == FEED_PREFILL_AGE ? "按龄留空" : ml ? "固定" : "留空");
            }
            break;
        }
        case SET_EXPRESSED_ML:
        case SET_POWDER_ML:
        case SET_LIQUID_ML: {
            unsigned i = field - SET_EXPRESSED_ML;
            if (s_prefs.ml[i] == FEED_PREFILL_AGE) {
                view->rows[row].name = "本阶段预填";
                value_amount(view, row, feeding_prefill_ml(&s_settings, &s_prefs, FEED_TYPE_EXPRESSED + i, age, &recent));
            } else {
                value_amount(view, row, s_fixed_draft[i]);
            }
            break;
        }
        case SET_SPECIAL: value_text(view, row, s_settings.special ? "是" : "否"); break;
        case SET_PREPARATION: {
            const feeding_plan_t *preparation = saved_preparation();
            if (preparation) {
                bool applies = feeding_preparation_applies(preparation, &s_settings, age);
                snprintf(value, size, "%u °C · %s", preparation->water_c, applies ? "已核对" : "已保存");
            } else {
                value_text(view, row, "未填写");
            }
            break;
        }
        case SET_ENABLED: value_text(view, row, s_settings.enabled ? "开启" : "关闭"); break;
        case SET_FIRST:
            if (s_settings.first_at) {
                feeding_ui_time(value, size, s_settings.first_at, true);
            } else {
                value_text(view, row, "未安排");
            }
            break;
        case SET_INTERVAL_MODE: value_text(view, row, modes[s_birth.interval_mode]); break;
        case SET_RECENT_INTERVAL:
            if (recent.minutes) {
                snprintf(value, size, "%u 分钟", recent.minutes);
            } else {
                value_text(view, row, "暂无");
            }
            break;
        case SET_ACTIVE_INTERVAL:
            if (automatic) {
                view->rows[row].name = "配方记录";
            }
            if (use_recent) {
                if (s_prefs.recent_min) {
                    snprintf(value, size, "%u 分钟", s_prefs.recent_min);
                } else {
                    value_text(view, row, "待选用");
                }
            } else if (minutes) {
                snprintf(value, size, "按龄 · %u 分钟", minutes);
            } else if (s_settings.use_fixed_fallback) {
                snprintf(value, size, "备用 · %u 分钟", s_settings.interval_min);
            } else {
                value_text(view, row, "暂停");
            }
            break;
        case SET_FALLBACK:
            value_text(view, row, s_settings.use_fixed_fallback ? "用备用间隔" : "暂停");
            break;
        case SET_INTERVAL:
            view->rows[row].name = automatic ? "备用间隔" : names[field];
            snprintf(value, size, "%u 分钟", s_settings.interval_min);
            break;
        case SET_VOLUME:
            if (s_settings.volume) {
                snprintf(value, size, "%u%%", s_settings.volume);
            } else {
                value_text(view, row, "静音");
            }
            break;
        case SET_THEME: value_text(view, row, s_settings.dark ? "暗黑" : "浅黄"); break;
        case SET_POWER_SAVE: value_text(view, row, s_display_settings.power_save ? "开启" : "关闭"); break;
        case SET_BRIGHTNESS: snprintf(value, size, "%u%%", display.brightness); break;
        case SET_SCREEN_TIMEOUT:
            if (display.off_seconds < 60) {
                snprintf(value, size, "%u 秒", display.off_seconds);
            } else {
                snprintf(value, size, "%u 分钟", display.off_seconds / 60);
            }
            break;
        case SET_RECORD_SOUND: value_text(view, row, s_record_silent ? "关闭" : "开启"); break;
        case SET_RECORD_VOLUME: snprintf(value, size, "%u%%", s_record_volume); break;
        case SET_RECORD_GUARD: value_text(view, row, s_record_guard_disabled ? "关闭" : "开启 · 1 分钟"); break;
        default: break;
        }
    }
}

static void view_date(feeding_view_t *view, const char *title, const char *subtitle)
{
    bool clock = s_page == PAGE_CLOCK;
    unsigned first = clock ? CLOCK_YEAR : 0;
    const char *const rows[] = {
        "自动校时", "年份", "月份", "日期", "小时", "分钟",
        s_page == PAGE_RECORD_TIME ? "确认时间" : s_date_clear ? "取消清除" :
        s_page == PAGE_BIRTH ? "清除出生时间" : "清除第一次提醒",
    };
    view->title = title;
    if (view->editing) {
        view->footer = "长按上下键快调  OK键完成";
    }
    view->subtitle = s_date_clear ? "保存并退出后清除" :
                     suggested_minute_selected() && !view->dirty ? "确认分钟可用初始值" : subtitle;
    row_names(view, clock ? rows : rows + CLOCK_YEAR, rows_on_page());
    if (clock) {
        value_text(view, CLOCK_AUTO, "手机对时");
    }
    const int values[] = {s_date.year, s_date.month, s_date.day, s_date.hour, s_date.minute};
    for (unsigned i = 0; i < DATE_FIELDS; ++i) {
        snprintf(view->rows[first + i].value, sizeof(view->rows[0].value), i ? "%02d" : "%04d", values[i]);
    }
    if (s_page == PAGE_RECORD_TIME) {
        snprintf(view->rows[RECORD_TIME_CONFIRM].value, sizeof(view->rows[0].value), "%02d/%02d %02d:%02d",
                 s_date.month, s_date.day, s_date.hour, s_date.minute);
    }
}

static const char *record_source(uint8_t flags, uint8_t confirmed)
{
    return flags & confirmed ? "已确认" : flags & FEED_RECORD_DEFAULTS ? "默认" : "待确认";
}

static void view_record(feeding_view_t *view, char subtitle[48])
{
    static const char *const rows[] = {"方式", "喝入量", "喂奶时间", "确认方式和奶量", "保存记录", "删除记录"};
    view->title = "喂奶明细";
    if (s_record.edited_at) {
        movement_date_t edited = movement_date_decode(s_record.edited_at - 1);
        snprintf(subtitle, 48, "修改于 %04d-%02d-%02d %02d:%02d",
                 edited.year, edited.month, edited.day, edited.hour, edited.minute);
        view->subtitle = subtitle;
    }
    row_names(view, rows, rows_on_page());
    value_text(view, RECORD_TYPE, feeding_ui_type(s_record.type));
    value_amount(view, RECORD_AMOUNT, s_record.ml);
    feeding_ui_time(view->rows[RECORD_TIME].value, sizeof(view->rows[0].value), s_record.stamp, true);
    if (s_record_from_home) {
        view->rows[RECORD_CONFIRM].name = "确认并保存";
        view->rows[record_delete_row()].name = rows[RECORD_DELETE];
        if (!view->subtitle) {
            view->subtitle = "请核对本次记录";
        }
        if (s_focus == RECORD_CONFIRM) {
            view->footer = "OK键确认 · 长按返回";
        }
        return;
    }
    const feeding_record_t *saved = feeding_find_record(&s_data, s_record.id, NULL);
    if (!saved || (!s_record.type && !s_record.ml)) {
        value_text(view, RECORD_CONFIRM, "未填写");
    } else {
        feeding_record_t draft = record_for_save(saved, false);
        const char *confirmation = record_has_pending_values(&draft) ?
            (s_record_confirm_values ? "本次确认" : "待确认") : draft.flags == saved->flags ? "已确认" : "待保存";
        value_text(view, RECORD_CONFIRM, confirmation);
    }
}

enum { ROW_TIME_BYTES = 12 };

static void view_filter(feeding_view_t *view)
{
    view->filter = s_filter == FEED_TYPE_COUNT ? "全部" : feeding_ui_type(s_filter);
    view->filter_focus = s_filter_focus;
    if (s_filter_focus) {
        if (s_filter_index == FILTER_OPTIONS) {
            view->filter = "趋势选项";
            view->footer = "OK键进入 · 长按取消";
        } else {
            view->footer = "上下切换 OK确认 长按取消";
        }
    }
}

static void view_history(feeding_view_t *view, char date_title[32], char summary[48], char detail[48],
                         char times[FEED_UI_RECORDS_PER_PAGE][ROW_TIME_BYTES])
{
    view->title = "今日记录";
    if (s_history_day < 0) {
        view->subtitle = "确认设备时间后查看今日";
        view->footer = "OK键 校时   长按 返回";
        return;
    }
    if (s_history_day != today_day()) {
        movement_date_t date = movement_date_decode((uint32_t)s_history_day * MOVEMENT_DAY);
        snprintf(date_title, 32, "%02d/%02d 记录", date.month, date.day);
        view->title = date_title;
    }
    feeding_day_t days[7];
    feeding_week_filtered(&s_data, s_history_day, s_filter, days);
    feeding_day_t stats = days[6];
    if (!stats.count) {
        snprintf(summary, 48, "%s", s_filter == FEED_TYPE_COUNT ? "当日暂无记录" : "当日无匹配记录");
    } else if (stats.confirmed_ml) {
        snprintf(summary, 48, "%u 次 · 已确认 %u mL", stats.count, stats.confirmed_ml);
        if (stats.pending_ml) {
            snprintf(detail, 48, "待确认 %u mL", stats.pending_ml);
            view->subtitle_detail = detail;
        }
    } else if (stats.pending_ml) {
        snprintf(summary, 48, "%u 次 · 待确认 %u mL", stats.count, stats.pending_ml);
    } else {
        snprintf(summary, 48, "%u 次 · 暂无奶量", stats.count);
    }
    if (stats.count >= 100 || stats.confirmed_ml >= 10000 || stats.pending_ml >= 10000) {
        snprintf(summary, 48, "%u次  确认%u mL", stats.count, stats.confirmed_ml);
        if (stats.pending_ml) {
            snprintf(detail, 48, "待确认 %u mL", stats.pending_ml);
            view->subtitle_detail = detail;
        }
    }
    view->subtitle = summary;
    unsigned record_count = feeding_filtered_records(&s_data, s_history_day, s_filter, s_record_order);
    view_list_pages(view, s_focus, record_count, FEED_UI_RECORDS_PER_PAGE);
    unsigned start = s_focus / FEED_UI_RECORDS_PER_PAGE * FEED_UI_RECORDS_PER_PAGE;
    view->footer = record_count ? "上至筛选 长按换日 OK明细" : "OK键筛选 · 长按返回";
    view_filter(view);
    view->focus = s_filter_focus ? FEED_UI_MAX_ROWS : s_focus - start;
    for (unsigned row = 0; row < FEED_UI_RECORDS_PER_PAGE && start + row < record_count; ++row) {
        const feeding_record_t *record = feeding_record_at(&s_data, s_record_order[start + row].index);
        bool has_type = record->type != FEED_TYPE_UNKNOWN;
        feeding_ui_time(times[row], sizeof(times[row]), record->stamp, false);
        view->rows[row].name = times[row];
        view->rows[row].status = record->edited_at ? FEED_ROW_EDITED : FEED_ROW_UNEDITED;
        view->rows[row].needs_review = (!has_type && !record->ml) ||
            (has_type && !(record->flags & FEED_RECORD_TYPE_CONFIRMED)) ||
            (record->ml && !(record->flags & FEED_RECORD_AMOUNT_CONFIRMED));
        if (record->ml) {
            snprintf(view->rows[row].value, sizeof(view->rows[row].value), "%s %u mL",
                     feeding_ui_type(record->type), (unsigned)record->ml);
        } else {
            value_text(view, row, has_type ? feeding_ui_type(record->type) : "待补填");
        }
        ++view->row_count;
    }
}

static void load_trend(int day, bool week)
{
    // Fall back only for this view. Switching back to a measured bottle
    // feed restores the preferred metric, including its forecast.
    bool volume = s_trend_volume && (week || (s_filter != FEED_TYPE_NURSING && s_filter != FEED_TYPE_MIXED));
    feeding_trend(&s_data, day, week, s_filter, volume, s_clock_ready, s_now, &s_trend);
    if (!week && volume && !s_trend.actual.measured &&
        (s_trend.actual.count || (s_trend.counts_comparable && !s_trend.previous.measured))) {
        feeding_trend(&s_data, day, false, s_filter, false, s_clock_ready, s_now, &s_trend);
    }
}

static void view_week(feeding_view_t *view, char range[48])
{
    view->kind = FEED_UI_WEEK;
    view->title = "七日趋势";
    week_selection_t week = week_selection(0);
    view->week_end = week.end;
    if (week.end < 0) {
        view->subtitle = "暂无日期或记录";
        view->footer = "OK键 校时   长按 返回";
        return;
    }
    movement_date_t first = movement_date_decode((uint32_t)week.first * MOVEMENT_DAY);
    movement_date_t last = movement_date_decode((uint32_t)week.last * MOVEMENT_DAY);
    if (first.year == last.year) {
        snprintf(range, 48, "%04d/%02d/%02d - %02d/%02d", first.year, first.month, first.day, last.month, last.day);
    } else {
        snprintf(range, 48, "%04d/%02d/%02d - %04d/%02d/%02d",
                 first.year, first.month, first.day, last.year, last.month, last.day);
    }
    view->subtitle = range;
    view->week_last_day = week.last;
    view->page_count = week.pages;
    view->page_number = week.page;
    view->focus = week.selected - week.end + MOVEMENT_WEEK_DAYS - 1;
    feeding_week_filtered(&s_data, week.end, s_filter, view->week);
    view->footer = "上下选日 长按切周 OK查看";
    view_filter(view);
    load_trend(week.end, true);
    view->trend = &s_trend;
}

static void view_hours(feeding_view_t *view, char date[48], int day)
{
    bool follows_today = s_page == PAGE_TODAY;
    view->title = follows_today || day == today_day() ? "今日趋势" : "当日趋势";
    if (follows_today && !s_storage) {
        view->subtitle = "本机存储不可用";
        view->footer = "长按OK键 返回";
        return;
    }
    if (day < 0) {
        view->subtitle = "确认设备时间后查看今日";
        view->footer = "OK键 校时   长按 返回";
        return;
    }
    view->kind = FEED_UI_HOURS;
    movement_date_t selected = movement_date_decode((uint32_t)day * MOVEMENT_DAY);
    snprintf(date, 48, "%04d/%02d/%02d · 按小时", selected.year, selected.month, selected.day);
    view->subtitle = date;
    view->footer = "上下筛选 长按换日 OK记录";
    view->hours = feeding_hours_filtered(&s_data, day, s_filter);
    view_filter(view);
    load_trend(day, false);
    view->trend = &s_trend;
}

static void view_trend_options(feeding_view_t *view, char detail[48])
{
    view->hints_below = true;
    const char *type = s_filter == FEED_TYPE_COUNT ? "全部" : feeding_ui_type(s_filter);
    if (s_page == PAGE_TREND_OPTIONS) {
        const char *const names[] = {"喂养筛选", "切换指标", "统计详情", "恢复全部"};
        view->title = "趋势选项";
        row_names(view, names, 4);
        value_text(view, 0, type);
        value_text(view, 1, s_trend_volume ? "奶量" : "次数");
        view->subtitle = "金线本期  灰线同期";
        view->subtitle_detail = "虚线预计  矮柱次数";
        return;
    }
    bool week = s_options_back.page == PAGE_WEEK;
    int day = week ? week_selection(0).end : s_options_back.page == PAGE_TODAY ? today_day() :
              s_options_back.page == PAGE_HISTORY ? s_history_day : s_hours_day;
    load_trend(day, week);
    const feeding_series_t *a = &s_trend.actual;
    const char *const names[] = {"喂养方式", "总次数", "已确认量", "待确认量", "未填奶量", "次均奶量", "预测样本"};
    view->title = week ? "七日统计" : "当日统计";
    row_names(view, names, 7);
    view->focus = 7;
    value_text(view, 0, type);
    snprintf(view->rows[1].value, 48, "%u 次", a->count);
    value_amount(view, 2, a->ml);
    if (a->pending_ml) {
        value_amount(view, 3, a->pending_ml);
    } else {
        value_text(view, 3, "无");
    }
    snprintf(view->rows[4].value, 48, "%u 笔", a->missing);
    value_amount(view, 5, a->measured ? (a->ml + a->measured / 2) / a->measured : 0);
    if (s_trend.current) {
        snprintf(view->rows[6].value, 48, "%u 天", s_trend.usable_days);
    } else {
        value_text(view, 6, "不预测");
    }
    snprintf(detail, 48, "次均按已确认的%u笔", a->measured);
    view->subtitle = detail;
    view->subtitle_detail = "预计仅反映记录习惯";
    if (week) {
        if (s_trend.volume_days) {
            snprintf(detail, 48, "%u天日均 %u mL", s_trend.volume_days, s_trend.daily_ml);
        } else {
            snprintf(detail, 48, "有记录 %u 天", a->days);
        }
    }
    if (!week && s_trend.current && s_filter >= FEED_TYPE_EXPRESSED && s_filter <= FEED_TYPE_LIQUID) {
        feeding_recent_t recent = feeding_recent(&s_data, s_now, s_record_order);
        unsigned k = s_filter - FEED_TYPE_EXPRESSED;
        if (recent.count[k] >= FEED_RECENT_MIN) {
            snprintf(detail, 48, "近期单次 %u-%u mL", recent.lower[k], recent.upper[k]);
        }
    }
    view->footer = "OK键 返回";
}

static void view_preparation(feeding_view_t *view)
{
    const char *const rows[] = {"冲调用水温度", "冲调指南", s_preparation_clear ? "取消清除" : "清除温度"};
    view->title = "奶粉冲调";
    view->subtitle = s_focus == PREP_BASIS && s_preparation_basis == FEED_BASIS_CDC
        ? "满2个月且用水安全" : "按产品说明和指南核对";
    row_names(view, rows, rows_on_page());
    if (s_preparation_water_c) {
        snprintf(view->rows[PREP_WATER].value, sizeof(view->rows[0].value), "%u °C", s_preparation_water_c);
    } else {
        value_text(view, PREP_WATER, "未填写");
    }
    value_text(view, PREP_BASIS, s_preparation_basis ? feeding_ui_basis(s_preparation_basis) : "仅保存温度");
    if (s_preparation_clear) {
        view->subtitle = "保存并退出后清除";
    }
}

static bool preview_settings(void)
{
    page_t appearance = s_page == PAGE_EDIT_EXIT ? s_editor_exit.editor.page
                      : s_page == PAGE_TRANSFER && s_transfer_back == PAGE_CLOCK ? PAGE_CLOCK : s_page;
    return appearance == PAGE_SETTINGS_GROUP || settings_parent_field(appearance) != SET_ITEMS;
}

static unsigned update_screen(movement_idle_t *idle, int64_t now)
{
    feeding_display_policy_t policy = feeding_display_policy(preview_settings() ? s_display_settings : s_data.display);
    movement_idle_update_timed(idle, now, policy.dim_seconds * INT64_C(1000000), policy.off_seconds * INT64_C(1000000));
    if (idle->screen == MOVEMENT_SCREEN_OFF && s_page == PAGE_TRANSFER) {
        idle->screen = MOVEMENT_SCREEN_DIM;
    }
    if (idle->screen == MOVEMENT_SCREEN_OFF) {
        return 0;
    }
    return idle->screen == MOVEMENT_SCREEN_DIM ? policy.dim_brightness : policy.brightness;
}

static feeding_elapsed_t home_elapsed(uint32_t seconds)
{
    unsigned minutes = seconds / 60;
    if (!minutes) {
        return (feeding_elapsed_t){.unit = "刚刚"};
    }
    if (seconds < MOVEMENT_HOUR) {
        return (feeding_elapsed_t){minutes, 0, "分钟前"};
    }
    if (seconds < MOVEMENT_DAY) {
        return (feeding_elapsed_t){seconds / MOVEMENT_HOUR, minutes % 60, minutes % 60 ? "小时" : "小时前"};
    }
    return (feeding_elapsed_t){seconds / MOVEMENT_DAY, 0, "天前"};
}

static void view_last_feed(feeding_view_t *view, const feeding_record_t *latest)
{
    if (!latest) {
        return;
    }
    view->has_latest = true;
    view->latest = latest->stamp;
    view->latest_type = latest->type;
    view->latest_ml = latest->ml;
    view->show_amount = latest->type != FEED_TYPE_NURSING || latest->ml;
    if (latest->ml) {
        view->amount_prefilled = (latest->flags & FEED_RECORD_DEFAULTS) &&
                                 !(latest->flags & FEED_RECORD_AMOUNT_CONFIRMED);
        view->latest_amount_source = view->amount_prefilled ? "预填" :
                                     record_source(latest->flags, FEED_RECORD_AMOUNT_CONFIRMED);
    }
    if (view->clock_ready && latest->stamp <= view->now) {
        view->elapsed = home_elapsed(view->now - latest->stamp);
    }
}

static void render(void)
{
    static const char *const menu[] = {"撤销最近", "喂养参考", "白噪音", "数据管理", "设置"};
    feeding_view_t view = {
        .kind = FEED_UI_LIST,
        .settings_list = is_settings_editor(s_page) || s_page == PAGE_SETTINGS || s_page == PAGE_AGE ||
                         s_page == PAGE_DAILY || s_page == PAGE_SCHEDULE || s_page == PAGE_BIRTH_GUIDE ||
                         s_page == PAGE_CLEAR_RECORDS ||
                         (s_page == PAGE_EDIT_EXIT && is_settings_editor(s_editor_exit.editor.page)),
        .dirty = is_settings_editor(s_page) && settings_editor_changed(s_page),
        .hints_below = s_page == PAGE_NOISE || s_page == PAGE_RECORD_TIME,
        .dark = preview_settings() ? s_settings.dark : s_data.settings.dark,
        .battery = s_battery,
        .focus = s_focus,
        .editing = s_editing,
        .notice = s_notice,
        .attention = s_attention,
        .alarm_muted = !s_data.settings.volume,
        .alarm_confirmed = s_alarm_confirmed,
        .alarm_prompt = s_alarm_prompt,
        .sound_failed = feeding_sound_failed(),
        .footer = s_editing ? "上下键 调整   OK键 完成" : "OK键 选择   长按 返回",
    };
    if (view.settings_list) {
        view.hints_below = true;
        if (!s_editing && is_settings_editor(s_page)) {
            view.footer = "OK键 选择   长按 退出";
        }
    }
    char title[32], subtitle[48], subtitle_detail[48], row_times[FEED_UI_RECORDS_PER_PAGE][ROW_TIME_BYTES];
    switch (s_page) {
    case PAGE_HOME: {
        const feeding_record_t *latest = s_clock_ready ? feeding_latest_through(&s_data, s_now)
                                                        : feeding_latest(&s_data);
        view.kind = FEED_UI_HOME;
        view.storage_ready = s_storage;
        for (unsigned i = 0; i < FEED_KEY_COUNT; ++i) {
            feeding_type_t type = feeding_key_type(s_data.record_keys, i);
            view.record_types[i] = feeding_resolve_type(&s_data.settings, &s_data.prefs, type);
        }
        view.due = s_alarm.due;
        view.clock_ready = s_clock_ready;
        view.now = s_now;
        view.future_only = s_clock_ready && !latest && s_data.count;
        view_last_feed(&view, latest);
        view.alarm = feeding_alarm_check(&s_alarm, s_now);
        view.reminders_off = !s_data.settings.enabled;
        if (s_clock_ready && s_storage) {
            feeding_day_t days[7];
            feeding_week(&s_data, s_now / MOVEMENT_DAY, days);
            view.today_count = days[6].count;
            view.record_wait = feeding_record_wait(&s_data, s_now);
            if (view.record_wait && review_matches(latest)) {
                static const char *const names[] = {"上键", "OK键", "下键"};
                view.review_key = names[s_review.key];
            }
            view.birth_age = feeding_birth_age(s_data.birth, true, s_now);
        }
        if (!view.reminders_off && s_clock_ready && s_data.birth.interval_mode != FEED_INTERVAL_MANUAL &&
            !s_alarm_interval) {
            view.interval_hint = auto_interval_hint(&s_data.settings, s_data.birth);
        } else if (!view.reminders_off && latest && !s_alarm.due &&
                   s_data.birth.interval_mode == FEED_INTERVAL_AUTO_FORMULA &&
                   latest->type != FEED_TYPE_POWDER && latest->type != FEED_TYPE_LIQUID) {
            view.interval_hint = "本笔不适用配方间隔";
        }
        break;
    }
    case PAGE_MENU:
        view.title = "菜单";
        row_names(&view, menu, MENU_ITEMS);
        if (s_noise_until) {
            value_text(&view, MENU_NOISE, "播放中");
        }
        break;
    case PAGE_NOISE:
        view.title = "白噪音";
        view.row_count = rows_on_page();
        view.subtitle = "请低音量播放，远离宝宝";
        view.rows[NOISE_PLAY].name = s_noise_until ? "停止播放" : "开始播放";
        if (s_noise_until) {
            view.noise_playing = true;
            snprintf(view.rows[NOISE_PLAY].value, sizeof(view.rows[0].value), "%02u:%02u",
                     s_noise_seconds / 60, s_noise_seconds % 60);
            view.subtitle_detail = "熄屏后继续播放";
        } else {
            view.rows[NOISE_TIMER].name = "定时停止";
            snprintf(view.rows[NOISE_TIMER].value, sizeof(view.rows[0].value), "%u 分钟", noise_minutes[s_noise_timer]);
        }
        view.rows[NOISE_VOLUME].name = "播放音量";
        snprintf(view.rows[NOISE_VOLUME].value, sizeof(view.rows[0].value), "%u%%", noise_volumes[s_noise_volume]);
        if (s_focus == NOISE_PLAY) {
            view.footer = s_noise_until ? "OK键 停止   长按 返回" : "OK键 播放   长按 返回";
        }
        break;
    case PAGE_TREND_OPTIONS:
    case PAGE_STATS: view_trend_options(&view, subtitle); break;
    case PAGE_WEEK: view_week(&view, subtitle); break;
    case PAGE_TODAY: view_hours(&view, subtitle, today_day()); break;
    case PAGE_HOURS: view_hours(&view, subtitle, s_hours_day); break;
    case PAGE_HISTORY: view_history(&view, title, subtitle, subtitle_detail, row_times); break;
    case PAGE_RECORD: view_record(&view, subtitle); break;
    case PAGE_RETRY:
        view.title = "保存记录";
        view.subtitle = "原记录时间已保留";
        view.row_count = 1;
        view.rows[0].name = "重试保存";
        feeding_ui_time(view.rows[0].value, sizeof(view.rows[0].value), s_new_record.stamp, true);
        break;
    case PAGE_AGE:
    case PAGE_DAILY: view_age_summary(&view, subtitle_detail); break;
    case PAGE_SETTINGS: view_settings_groups(&view); break;
    case PAGE_SETTINGS_GROUP: view_settings(&view, subtitle, subtitle_detail); break;
    case PAGE_SCHEDULE: {
        static const char *const rows[] = {"本次提醒", "下次记录后", "返回修改", "确认保存"};
        view.title = "提醒将变化";
        row_names(&view, rows, SCHEDULE_ITEMS);
        if (s_alarm.armed) {
            movement_date_t date = movement_date_decode(s_alarm.due);
            snprintf(view.rows[SCHEDULE_CURRENT].value, sizeof(view.rows[SCHEDULE_CURRENT].value),
                     "保留 %02d:%02d", date.hour, date.minute);
        } else {
            value_text(&view, SCHEDULE_CURRENT, !s_alarm.due ? "未安排" : s_alarm.due > s_now ? "已处理" : "已到时");
        }
        unsigned minutes = feeding_interval_minutes(&s_settings, s_birth, s_clock_ready, s_now);
        if (minutes || s_schedule.fallback) {
            snprintf(view.rows[SCHEDULE_NEXT].value, sizeof(view.rows[SCHEDULE_NEXT].value),
                     "%s %u分", minutes ? "按龄" : "备用", minutes ? minutes : s_settings.interval_min);
        } else {
            value_text(&view, SCHEDULE_NEXT, "暂停提醒");
        }
        view.subtitle = minutes ? "按龄间隔恢复可用" : "当前无按龄间隔";
        view.subtitle_detail = minutes ? "下次记录后按龄安排" : "选第二行切换暂停或备用";
        break;
    }
    case PAGE_EDIT_EXIT: {
        static const char *const rows[] = {"继续编辑", "保存并退出", "不保存退出"};
        static const char *const time_rows[] = {"继续编辑", "保留并返回", "放弃并返回"};
        page_t editor = s_editor_exit.editor.page;
        bool only_time = editor == PAGE_RECORD_TIME && s_editor_exit.destination.page == PAGE_RECORD;
        view.title = only_time ? "退出改时" : editor == PAGE_RECORD || editor == PAGE_RECORD_TIME ? "退出记录" : "退出设置";
        row_names(&view, only_time ? time_rows : rows, EDIT_EXIT_ITEMS);
        if (editor == PAGE_BIRTH || editor == PAGE_FIRST || editor == PAGE_CLOCK) {
            view.title = editor == PAGE_BIRTH ? "核对出生时间" : editor == PAGE_FIRST ? "第一次提醒" : "设备校时";
            snprintf(subtitle, sizeof(subtitle), "%04d/%02d/%02d %02d:%02d",
                     s_date.year, s_date.month, s_date.day, s_date.hour, s_date.minute);
            view.subtitle = s_date_clear ? "确认清除时间" : subtitle;
        } else if (editor == PAGE_SETTINGS_GROUP) {
            view.subtitle = settings_group_titles[s_settings_group];
        } else if (editor == PAGE_PREPARATION) {
            view.subtitle = s_preparation_clear ? "确认清除温度" : "奶粉冲调";
        }
        break;
    }
    case PAGE_BIRTH: {
        const char *hint = !s_data.birth.birth_day && s_clock_ready ? "初始值为设备时间"
                         : s_data.birth.birth_day && !s_data.birth.birth_minute ? "请补填出生时分"
                         : "请填写宝宝出生时间";
        view_date(&view, "出生时间", hint);
        break;
    }
    case PAGE_BIRTH_GUIDE: {
        static const char *const rows[] = {"现在填写", "以后再填"};
        view.title = "宝宝出生时间";
        view.subtitle = "填写后自动计算月龄";
        view.subtitle_detail = "按龄更新参考和默认奶量";
        row_names(&view, rows, BIRTH_GUIDE_ITEMS);
        value_text(&view, BIRTH_GUIDE_LATER, "设置中补填");
        break;
    }
    case PAGE_CLEAR_RECORDS: {
        static const char *const rows[] = {"取消", "确认清空"};
        view.title = "清空记录";
        snprintf(subtitle, sizeof(subtitle), "将删除全部 %u 笔记录", s_data.count);
        view.subtitle = subtitle;
        view.subtitle_detail = "清空后无法撤销";
        row_names(&view, rows, CLEAR_ITEMS);
        break;
    }
    case PAGE_CLOCK:
        view_date(&view, "设备校时", "请核对本地时间");
        break;
    case PAGE_FIRST: view_date(&view, "第一次提醒", "仅在没有记录时使用"); break;
    case PAGE_RECORD_TIME: view_date(&view, "修改喂奶时间", "保存明细后生效"); break;
    case PAGE_UNDO:
    case PAGE_UNDO_CONFIRM:
    case PAGE_RECORD_DELETE: {
        bool deleting = s_page == PAGE_RECORD_DELETE;
        const feeding_record_t *saved = deleting ? feeding_find_record(&s_data, s_record.id, NULL) : &s_record;
        view.title = deleting ? "删除记录" : "撤销最近";
        if (!saved) {
            view.subtitle = "无法找到原记录";
            view.footer = "OK键 返回";
            break;
        }
        movement_date_t date = movement_date_decode(saved->stamp);
        snprintf(subtitle, sizeof(subtitle), "%04d/%02d/%02d %02d:%02d:%02d",
                 date.year, date.month, date.day, date.hour, date.minute, date.second);
        view.subtitle = subtitle;
        if (saved->ml) {
            snprintf(subtitle_detail, sizeof(subtitle_detail), "%s · %u mL", feeding_ui_type(saved->type), saved->ml);
            view.subtitle_detail = subtitle_detail;
        } else {
            view.subtitle_detail = feeding_ui_type(saved->type);
        }
        if (!view.notice) {
            view.notice = deleting ? "删除后无法撤销" : s_page == PAGE_UNDO ? "会重新计算提醒" :
                          s_clock_ready && s_now >= saved->stamp ? "已超过10分钟，再次确认" : "请再次核对记录时间";
        }
        const char *const actions[] = {"取消", deleting ? "确认删除" : "确认撤销"};
        unsigned first = s_page == PAGE_UNDO ? REMOVE_CONFIRM : REMOVE_CANCEL;
        row_names(&view, actions + first, REMOVE_ITEMS - first);
        break;
    }
    case PAGE_TRANSFER: {
        const char *const rows[] = {s_ssid, "连接", "网页地址"};
        view.title = s_transfer_back == PAGE_CLOCK ? "自动校时" : s_phone_only ? "手机对时" : "数据管理";
        view.subtitle = "连接后打开网页";
        if (s_phone_only) {
            snprintf(subtitle, sizeof(subtitle), "连接后打开网页 · %u 秒", s_transfer_seconds);
            view.subtitle = subtitle;
        }
        if (s_closing) {
            view.subtitle = "正在关闭热点";
        }
        row_names(&view, rows, sizeof(rows) / sizeof(*rows));
        value_text(&view, 1, "手机直接加入");
        value_text(&view, 2, MOVEMENT_TRANSFER_HOST);
        view.focus = view.row_count;
        view.footer = s_phone_only ? "OK键 手动校时  长按 返回" : "长按OK键 关闭热点";
        if (s_phone_only && s_transfer_synced) {
            view.subtitle = "手机时间已同步";
            view.footer = "正在关闭热点";
        }
        break;
    }
    case PAGE_REFERENCE: {
        static const char *const titles[] = {"喂养参考", "奶粉冲调", "注意事项"};
        unsigned count = reference_pages();
        view.reference_page = s_focus == 0 ? FEED_REF_OVERVIEW
                            : s_focus == 1 && count == FEED_REF_COUNT ? FEED_REF_PREPARATION : FEED_REF_NOTES;
        view.title = titles[view.reference_page];
        view.kind = FEED_UI_REFERENCE;
        feeding_age_t age = feeding_birth_age(s_data.birth, s_clock_ready, s_now);
        if (!age.known) {
            view.subtitle = birth_age_hint(s_data.birth);
        } else {
            if (age.time_known && !age.days) {
                snprintf(subtitle, sizeof(subtitle), "%u小时 %u分钟", age.minutes / 60, age.minutes % 60);
            } else if (age.months) {
                snprintf(subtitle, sizeof(subtitle), "%u月龄 · %u日龄", age.months, age.days);
            } else {
                snprintf(subtitle, sizeof(subtitle), "%u日龄%s", age.days,
                         age.time_known ? "" : " · 补填出生时分");
            }
            view.subtitle = subtitle;
        }
        const feeding_plan_t *preparation = saved_preparation();
        view.preparation_saved = preparation != NULL;
        if (preparation && feeding_preparation_applies(preparation, &s_data.settings, age)) {
            view.preparation = preparation;
        }
        view.guide = feeding_guide(&s_data.settings, age);
        view.page_number = s_focus + 1;
        view.page_count = count;
        view.reference_type = feeding_record_type(&s_data.settings);
        if (view.reference_type == FEED_TYPE_MIXED && s_data.settings.formula_type == FEED_TYPE_LIQUID) {
            view.reference_type = FEED_TYPE_LIQUID;
        }
        view.reference_month = age.months;
        view.reference_age_known = age.known;
        view.powdered = feeding_uses_powder(&s_data.settings);
        view.footer = s_focus == FEED_REF_OVERVIEW ? "下键 看详情"
                    : view.reference_page == FEED_REF_PREPARATION ? "上键 参考   下键 注意事项"
                    : count == FEED_REF_COUNT ? "上键 返回冲调" : "上键 返回参考";
        break;
    }
    case PAGE_PREPARATION: view_preparation(&view); break;
    }
    feeding_ui_draw(&view);
}

static void load_storage(void)
{
    esp_err_t error = feeding_store_open(&s_data);
    s_storage = error == ESP_OK;
    if (!s_storage) {
        ESP_LOGE(TAG, "Storage unavailable: %s", esp_err_to_name(error));
    } else {
        feeding_apply_birth_defaults(&s_data.settings, s_data.birth.birth_day);
    }
    movement_date_t date = {.year = MOVEMENT_FIRST_YEAR, .month = 1, .day = 1};
    if (sscanf(FEEDING_BUILD_DATE, "%d-%d-%d", &date.year, &date.month, &date.day) == 3) {
        movement_date_encode(date, &s_clock_seed);
    }
    if (s_data.clock_seed) {
        s_clock_seed = s_data.clock_seed;
    }
}

static TickType_t next_wait(movement_screen_t screen, int64_t now, int64_t screen_home_at)
{
    if (screen != MOVEMENT_SCREEN_OFF) {
        return pdMS_TO_TICKS(200);
    }
    bool auto_wakeup = s_clock_ready && s_data.settings.enabled &&
                       s_data.birth.interval_mode == FEED_INTERVAL_AUTO_FORMULA && s_data.birth.birth_day;
    // The display can enter standby while the local clock keeps a monotonic deadline.
    int64_t deadline = INT64_MAX;
    if (s_alarm.armed) {
        deadline = s_clock.started_at_us + ((int64_t)s_alarm.due - s_clock.stamp) * 1000000;
        if (s_alarm_retry_at > deadline) {
            deadline = s_alarm_retry_at;
        }
    }
    if (s_alarm.next_record) {
        int64_t record_at = s_clock.started_at_us + ((int64_t)s_alarm.next_record - s_clock.stamp) * 1000000;
        if (record_at < deadline) {
            deadline = record_at;
        }
    }
    if (auto_wakeup) {
        uint32_t next_day = next_birth_day(s_now);
        int64_t next_day_at = s_clock.started_at_us + ((int64_t)next_day - s_clock.stamp) * 1000000;
        if (next_day_at < deadline) {
            deadline = next_day_at;
        }
    }
    if (s_noise_until && s_noise_until < deadline) {
        deadline = s_noise_until;
    }
    if (screen_home_at && screen_home_at < deadline) {
        deadline = screen_home_at;
    }
    if (deadline == INT64_MAX) {
        return portMAX_DELAY;
    }
    int64_t remaining = deadline - now;
    if (remaining <= 0) {
        return 0;
    }
    unsigned ms = remaining > 60000000 ? 60000 : (unsigned)((remaining + 999) / 1000);
    return pdMS_TO_TICKS(ms) + 1;
}

static void on_refresh(lv_event_t *event)
{
    (void)event;
    atomic_store(&s_refresh_pending, false);
}

void app_main(void)
{
    load_storage();
    lv_display_t *display = bsp_display_init() == ESP_OK ? bsp_lvgl_init() : NULL;
    if (!display || !bsp_lvgl_lock(1000)) {
        ESP_LOGE(TAG, "Display initialization failed");
        return;
    }
    unsigned count = lv_display_get_event_count(display);
    lv_display_add_event_cb(display, on_refresh, LV_EVENT_REFR_READY, NULL);
    bool wait_for_refresh = lv_display_get_event_count(display) > count;
    render();
    bsp_lvgl_unlock();
    unsigned backlight = feeding_display_policy(s_data.display).brightness;
    bsp_display_backlight(backlight);

    s_queue = xQueueCreate(24, sizeof(input_t));
    bool buttons_ready = s_queue && bsp_button_init(on_button, NULL) == ESP_OK;
    if (!buttons_ready) {
        ESP_LOGE(TAG, "Buttons unavailable");
        return;
    }
    if (!feeding_sound_init()) {
        ESP_LOGW(TAG, "Reminder audio worker unavailable");
    }

    bool battery_ready = bsp_battery_init() == ESP_OK;
    if (battery_ready) {
        s_battery = bsp_battery_soc();
    }
    if (s_storage) {
        open_transfer(true, PAGE_HOME, esp_timer_get_time());
    }

    movement_idle_t idle = {.last_input_us = esp_timer_get_time()};
    input_state_t keys = {0};
    int64_t next_battery_sample = idle.last_input_us + 30000000;
    bool dirty = true, waking = false, last_sound_error = false;
    uint32_t rendered_at = UINT32_MAX;
    for (;;) {
        movement_screen_t previous = idle.screen;
        input_t input;
        int64_t at = esp_timer_get_time();
        TickType_t wait = next_wait(previous, at, keys.screen_home_at);
        if (idle.home_deadline_us && !s_attention) {
            int64_t remaining = idle.home_deadline_us - at;
            TickType_t home_wait = remaining <= 0 ? 0 : pdMS_TO_TICKS((remaining + 999) / 1000);
            if (home_wait < wait) {
                wait = home_wait;
            }
        }
        if (keys.repeat_at) {
            TickType_t repeat_wait =
                keys.repeat_at > at ? pdMS_TO_TICKS((keys.repeat_at - at + 999) / 1000) : 0;
            if (repeat_wait < wait) {
                wait = repeat_wait;
            }
        }
        bool got_key = xQueueReceive(s_queue, &input, wait) == pdTRUE;
        int64_t now = esp_timer_get_time();
        dirty |= poll_alarm(now);
        dirty |= poll_noise(now);
        // A wake press queued before the deadline takes precedence, even if handled later.
        dirty |= poll_screen_home(&keys, got_key ? input.at : now);
        // Consume an already received phone sample before handling a switch to manual entry.
        if (got_key && s_page == PAGE_TRANSFER && s_phone_only && !s_closing) {
            dirty |= take_phone_clock();
        }
        if (atomic_exchange(&s_input_lost, false)) {
            xQueueReset(s_queue);
            idle = (movement_idle_t){.last_input_us = now};
            keys.repeat_at = keys.screen_home_at = 0;
            notify("请重试按键", now);
            dirty = true;
        } else if (got_key) {
            dirty |= handle_input_event(&keys, &idle, input, now);
        } else if (!s_attention && movement_idle_poll_home(&idle, now)) {
            return_home(now);
            dirty = true;
        } else {
            dirty |= poll_key_repeat(&keys, &idle, now);
        }

        bool portal_was_open = s_page == PAGE_TRANSFER;
        dirty |= poll_transfer(now);
        if (portal_was_open && s_page != PAGE_TRANSFER) {
            now = esp_timer_get_time();
            idle.last_input_us = now;
        }

        if (s_page == PAGE_HISTORY && s_history_follow_today) {
            int day = today_day();
            if (day != s_history_day) {
                s_history_day = day;
                if (s_filter_focus) {
                    s_options_back.focus = 0;
                }
                s_focus = 0;
                dirty = true;
            }
        }
        dirty |= expire_feedback(now);
        bool sound_error = feeding_sound_failed();
        dirty |= s_attention && sound_error != last_sound_error;
        last_sound_error = sound_error;

        unsigned desired = update_screen(&idle, now);
        if (idle.screen == MOVEMENT_SCREEN_OFF) {
            if (previous != MOVEMENT_SCREEN_OFF) {
                backlight = 0;
                bsp_display_backlight(backlight);
                screen_turned_off(&keys, esp_timer_get_time());
                esp_err_t error = bsp_lvgl_set_standby(true);
                if (error != ESP_OK) {
                    ESP_LOGW(TAG, "Display standby: %s", esp_err_to_name(error));
                }
                waking = false;
            }
            continue;
        }
        if (previous == MOVEMENT_SCREEN_OFF) {
            waking = true;
            dirty = true;
            next_battery_sample = 0;
        }
        if (battery_ready && now >= next_battery_sample) {
            int battery = bsp_battery_soc();
            dirty |= battery != s_battery;
            s_battery = battery;
            next_battery_sample = now + 30000000;
        }
        if (waking && bsp_lvgl_set_standby(false) != ESP_OK) {
            continue;
        }
        if (!waking && backlight != desired) {
            backlight = desired;
            bsp_display_backlight(backlight);
        }
        bool home_tick = s_page == PAGE_HOME && rendered_at != s_now;
        bool page_tick = (s_page == PAGE_REFERENCE || s_page == PAGE_SETTINGS_GROUP ||
                         s_page == PAGE_AGE || s_page == PAGE_DAILY || s_page == PAGE_SCHEDULE ||
                         s_page == PAGE_TODAY || s_page == PAGE_HOURS || s_page == PAGE_WEEK || s_page == PAGE_STATS) &&
                        rendered_at / 60 != s_now / 60;
        if (!(dirty || home_tick || page_tick || waking) || !bsp_lvgl_lock(50)) {
            continue;
        }
        render();
        if (waking) {
            atomic_store(&s_refresh_pending, wait_for_refresh);
            lv_obj_invalidate(lv_screen_active());
        }
        bsp_lvgl_unlock();
        dirty = false;
        rendered_at = s_now;
        if (waking) {
            for (unsigned i = 0; i < 10 && atomic_load(&s_refresh_pending); ++i) {
                vTaskDelay(pdMS_TO_TICKS(10));
            }
            backlight = desired;
            bsp_display_backlight(backlight);
            waking = false;
        }
    }
}
