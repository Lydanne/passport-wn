#include "feeding_backup.h"
#include "feeding_sound.h"
#include "feeding_store.h"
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
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "lvgl.h"

#ifndef FEEDING_BUILD_DATE
#define FEEDING_BUILD_DATE "2020-01-01"
#endif

typedef enum {
    PAGE_HOME, PAGE_MENU, PAGE_WEEK, PAGE_HISTORY, PAGE_RECORD, PAGE_RETRY,
    PAGE_SETTINGS, PAGE_SETTINGS_GROUP, PAGE_CLOCK, PAGE_FIRST, PAGE_RECORD_TIME, PAGE_UNDO,
    PAGE_REFERENCE, PAGE_PREPARATION, PAGE_TRANSFER, PAGE_IMPORT, PAGE_HOURS,
    PAGE_BIRTH, PAGE_BIRTH_GUIDE, PAGE_BIRTH_CONFIRM, PAGE_CLEAR_RECORDS, PAGE_SETTINGS_EXIT, PAGE_IMPORT_REVIEW,
} page_t;

enum {
    MENU_UNDO, MENU_REFERENCE, MENU_SETTINGS, MENU_ITEMS,
};
typedef enum {
    SETTINGS_FEEDING, SETTINGS_REMINDER, SETTINGS_DEVICE, SETTINGS_GROUP_COUNT,
} settings_group_t;

enum {
    SET_BIRTH, SET_PATTERN, SET_FORMULA, SET_AMOUNT_MODE, SET_DEFAULT_ML, SET_SPECIAL, SET_PREPARATION,
    SET_ENABLED, SET_FIRST, SET_INTERVAL_MODE, SET_ACTIVE_INTERVAL, SET_FALLBACK, SET_INTERVAL, SET_VOLUME,
    SET_CLOCK, SET_PHONE, SET_BACKUP, SET_THEME, SET_RECORD_SOUND, SET_RECORD_GUARD, SET_CLEAR_RECORDS,
    SET_ITEMS,
};
enum { PREP_WATER, PREP_BASIS, PREP_SAVE, PREP_CLEAR, PREP_ITEMS };
enum { RECORD_TYPE, RECORD_AMOUNT, RECORD_TIME, RECORD_SAVE, RECORD_ITEMS };
enum { DATE_SAVE = MOVEMENT_CONFIRM_TIME, DATE_CLEAR, DATE_ITEMS = DATE_CLEAR };
enum { BIRTH_GUIDE_EDIT, BIRTH_GUIDE_LATER, BIRTH_GUIDE_ITEMS };
enum { BIRTH_CONFIRM_EDIT, BIRTH_CONFIRM_SAVE, BIRTH_CONFIRM_ITEMS };
enum { CLEAR_CANCEL, CLEAR_CONFIRM, CLEAR_ITEMS };
enum { SET_EXIT_SAVE, SET_EXIT_CONTINUE, SET_EXIT_DISCARD, SET_EXIT_ITEMS };
enum { IMPORT_SAFE, IMPORT_ALL, IMPORT_REVIEW, IMPORT_CANCEL, IMPORT_ITEMS };

typedef struct {
    bsp_btn_t button;
    movement_key_event_t event;
    int64_t at;
} input_t;

typedef struct {
    page_t press_page[BSP_BTN_COUNT];
    int64_t repeat_at;
    bsp_btn_t repeat_button;
} input_state_t;

static const char *const TAG = "feeding";
extern const char feeding_transfer_page[] __asm__("_binary_feeding_transfer_html_start");
static feeding_data_t s_data, s_write;
static feeding_settings_t s_settings;
static feeding_birth_settings_t s_birth;
static bool s_record_silent, s_record_guard_disabled;
static uint8_t s_preparation_water_c, s_preparation_basis;
static feeding_record_t s_record, s_new_record, s_alarm_record;
static feeding_alarm_t s_alarm;
static feeding_alarm_prompt_t s_alarm_prompt;
static movement_clock_sample_t s_clock;
static movement_date_t s_date;
static QueueHandle_t s_queue;
static atomic_bool s_input_lost, s_refresh_pending;

static bool s_storage, s_clock_ready, s_attention, s_editing, s_history_follow_today;
static bool s_record_from_home, s_birth_from_guide;
static unsigned s_focus, s_history_focus, s_clock_back_focus;
static unsigned s_settings_resume, s_default_ml_draft;
static bool s_use_fixed_ml;
static settings_group_t s_settings_group;
static int s_history_day, s_week_day, s_hours_day;
static page_t s_page, s_clock_back, s_history_back, s_settings_destination;
static const feeding_record_t *s_day_records[FEEDING_CAPACITY];
static uint32_t s_now, s_clock_seed;
static unsigned s_alarm_interval;
static int64_t s_notice_until, s_quick_fill_until, s_alarm_retry_at;
static const char *s_notice;
static uint64_t s_quick_fill_id;
static char s_record_wait_notice[48];
static int s_battery = -1;

typedef enum {
    TRANSFER_CANCEL, TRANSFER_SYNCED, TRANSFER_EXPORTED, TRANSFER_IMPORT, TRANSFER_EXPIRED, TRANSFER_FAILED,
} transfer_result_t;

static bool s_phone_only, s_closing, s_transfer_synced, s_transfer_go_home;
static page_t s_transfer_back;
static transfer_result_t s_close_result;
static int64_t s_close_retry;
static unsigned s_transfer_seconds;
static uint8_t *s_export, *s_import;
static feeding_import_t s_import_report;
static char s_ssid[MOVEMENT_TRANSFER_SSID_SIZE], s_wifi_password[PASSPORT_TRANSFER_PASSWORD_SIZE];

static void leave_settings(page_t destination, unsigned resume);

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

static void go(page_t page, unsigned focus)
{
    s_page = page;
    s_focus = focus;
    s_editing = false;
    s_notice = NULL;
    s_quick_fill_id = 0;
}

static void notify(const char *message, int64_t at)
{
    s_notice = message;
    s_notice_until = at + 3500000;
}

static bool expire_feedback(int64_t now)
{
    bool changed = false;
    if (s_notice && now >= s_notice_until) {
        s_notice = NULL;
        changed = true;
    }
    if (s_quick_fill_id && now >= s_quick_fill_until) {
        s_quick_fill_id = 0;
        changed = true;
    }
    return changed;
}

static bool persist(void)
{
    esp_err_t error = feeding_store_save(&s_write);
    if (error == ESP_OK) {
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

static void acknowledge(void)
{
    s_attention = false;
    feeding_sound_stop();
}

static void rebase_alarm(int64_t at)
{
    uint32_t stamp = 0;
    bool valid = clock_at(at, &stamp);
    uint32_t previous_due = s_alarm.due;
    s_alarm_interval = feeding_reminder_minutes(&s_data.settings, s_data.birth, valid, stamp);
    feeding_alarm_rebase(&s_alarm, &s_data, valid, stamp);
    if (previous_due != s_alarm.due) {
        acknowledge();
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
    if (s_data.birth.interval_mode == FEED_INTERVAL_AUTO_FORMULA && s_now >= next_birth_day(previous)) {
        unsigned minutes = feeding_reminder_minutes(&s_data.settings, s_data.birth, true, s_now);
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
    s_attention = true;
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
    if (home && s_clock_back == PAGE_SETTINGS_GROUP) {
        leave_settings(PAGE_HOME, s_clock_back_focus);
    } else {
        go(home ? PAGE_HOME : s_clock_back, home ? 0 : s_clock_back_focus);
    }
}

static unsigned transfer_setting(void)
{
    return s_phone_only ? SET_PHONE : SET_BACKUP;
}

static void close_transfer(transfer_result_t result, int64_t now)
{
    void *upload = NULL;
    unsigned count = 0;
    esp_err_t error = passport_transfer_stop(result == TRANSFER_IMPORT ? &upload : NULL, &count);
    if (error != ESP_OK) {
        ESP_LOGW(TAG, "Portal cleanup: %s", esp_err_to_name(error));
        s_closing = true;
        s_close_result = result;
        s_close_retry = esp_timer_get_time() + 1000000;
        return;
    }

    s_closing = false;
    free(s_export);
    s_export = NULL;
    s_wifi_password[0] = '\0';
    if (s_transfer_go_home) {
        if (s_transfer_back == PAGE_SETTINGS_GROUP) {
            leave_settings(PAGE_HOME, transfer_setting());
        } else {
            go(PAGE_HOME, 0);
        }
        return;
    }
    unsigned focus = s_transfer_back == PAGE_SETTINGS_GROUP ? transfer_setting() : 0;
    if (result == TRANSFER_SYNCED) {
        finish_clock(s_transfer_back, focus, "手机时间已同步", now);
        return;
    }
    go(s_transfer_back, focus);
    if (result == TRANSFER_IMPORT) {
        if (!upload) {
            notify("未收到备份文件", now);
        } else if (!feeding_backup_prepare(&s_data, upload, count, &s_import_report)) {
            notify("空间不足，未导入", now);
        } else if (!s_import_report.additions) {
            notify(s_import_report.changed ? "有差异，已保留本机" : "没有要新增的记录", now);
        } else {
            s_import = upload;
            go(PAGE_IMPORT, s_import_report.additions == s_import_report.uncertain
                                ? IMPORT_REVIEW : IMPORT_SAFE);
            return;
        }
        free(upload);
    } else if (result != TRANSFER_CANCEL) {
        const char *message = "热点启动或保存失败";
        switch (result) {
        case TRANSFER_EXPORTED: message = "备份已发到浏览器"; break;
        case TRANSFER_EXPIRED:
            message = s_phone_only ? "中键手动校时" : "热点已超时关闭";
            break;
        default: break;
        }
        notify(message, now);
    }
}

static void open_transfer(bool phone_only, page_t back, int64_t now)
{
    if (!s_storage) {
        notify("本机存储不可用", now);
        return;
    }
    size_t size = 0;
    if (!phone_only) {
        size = feeding_backup_size(&s_data);
        s_export = malloc(size);
        if (!s_export || !feeding_backup_write(&s_data, s_export, size)) {
            free(s_export);
            s_export = NULL;
            notify("无法生成备份", now);
            return;
        }
    }
    const passport_transfer_options_t options = {
        .page = feeding_transfer_page,
        .ssid_prefix = phone_only ? "Passport-WN" : "WN-Backup",
        .download_header = "attachment; filename=passport-wn.wnbak",
        .backup = s_export, .backup_size = size,
        .min_upload = FEED_BACKUP_HEADER, .max_upload = FEED_BACKUP_MAX,
        .decode_upload = feeding_backup_read,
    };
    s_phone_only = phone_only;
    s_transfer_synced = false;
    s_transfer_go_home = false;
    s_transfer_back = back;
    s_transfer_seconds = phone_only ? 60 : 120;
    go(PAGE_TRANSFER, 0);
    esp_err_t error = passport_transfer_start(&options, phone_only || !s_clock_ready, s_ssid, s_wifi_password);
    if (error != ESP_OK) {
        ESP_LOGW(TAG, "Portal startup: %s", esp_err_to_name(error));
        close_transfer(TRANSFER_FAILED, esp_timer_get_time());
    }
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
    movement_clock_sample_t sample;
    if (movement_transfer_take_clock(&sample) && apply_clock(sample, esp_timer_get_time())) {
        s_transfer_synced = true;
        ESP_LOGI(TAG, "Clock synchronized from phone");
    }
    unsigned seconds;
    movement_transfer_event_t event = movement_transfer_poll(now, &seconds);
    switch (event) {
    case MOVEMENT_TRANSFER_EXPORTED: close_transfer(TRANSFER_EXPORTED, now); return true;
    case MOVEMENT_TRANSFER_UPLOADED: close_transfer(TRANSFER_IMPORT, now); return true;
    case MOVEMENT_TRANSFER_CLOCK_RECEIVED:
        close_transfer(s_transfer_synced ? TRANSFER_SYNCED : TRANSFER_FAILED, now);
        return true;
    case MOVEMENT_TRANSFER_EXPIRED: close_transfer(TRANSFER_EXPIRED, now); return true;
    case MOVEMENT_TRANSFER_ACTIVE: {
        bool changed = s_transfer_seconds != seconds;
        s_transfer_seconds = seconds;
        return changed;
    }
    }
    return false;
}

static void leave_transfer(bool home, int64_t now)
{
    s_transfer_go_home = home;
    close_transfer(TRANSFER_CANCEL, now);
}

static void discard_import(void)
{
    free(s_import);
    s_import = NULL;
    s_import_report = (feeding_import_t){0};
}

static void confirm_import(bool include_uncertain, int64_t now)
{
    if (!include_uncertain && s_import_report.additions == s_import_report.uncertain) {
        notify("没有可直接新增的记录", now);
        return;
    }
    s_write = s_data;
    for (unsigned i = 0; i < s_import_report.additions; ++i) {
        if (!include_uncertain && feeding_import_uncertain(&s_import_report, i)) {
            continue;
        }
        if (s_write.count == FEEDING_CAPACITY || !feeding_append(&s_write, feeding_backup_record(s_import, i))) {
            notify("无法导入此备份", now);
            return;
        }
    }
    if (!persist()) {
        notify("保存失败，可重试", now);
        return;
    }
    discard_import();
    rebase_alarm(now);
    go(PAGE_SETTINGS_GROUP, SET_BACKUP);
    notify("导入完成", now);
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
    go(page, MOVEMENT_YEAR);
    s_date = movement_date_decode(stamp);
    s_date.second = 0;
}

static void open_clock(page_t back)
{
    s_clock_back = back;
    s_clock_back_focus = back == PAGE_RECORD || back == PAGE_SETTINGS_GROUP ? s_focus : 0;
    open_date(PAGE_CLOCK, s_clock_ready ? s_now : s_clock_seed);
}

static int history_end(void)
{
    const feeding_record_t *latest = feeding_latest(&s_data);
    int latest_day = latest ? (int)(latest->stamp / MOVEMENT_DAY) : -1;
    int today = s_clock_ready ? (int)(s_now / MOVEMENT_DAY) : -1;
    return today > latest_day ? today : latest_day;
}

static int oldest_history_day(int end)
{
    int anchor = s_clock_ready ? (int)(s_now / MOVEMENT_DAY) : end;
    int oldest = anchor < 6 ? 0 : anchor - 6;
    for (unsigned i = 0; i < s_data.count; ++i) {
        int day = feeding_record_at(&s_data, i)->stamp / MOVEMENT_DAY;
        if (day < oldest) {
            oldest = day;
        }
    }
    return oldest;
}

static int today_day(void)
{
    return s_clock_ready ? (int)(s_now / MOVEMENT_DAY) : -1;
}

static void open_history(bool from_home)
{
    go(PAGE_HISTORY, 0);
    s_history_back = from_home ? PAGE_HOME : PAGE_HOURS;
    s_history_follow_today = from_home;
    s_history_day = from_home ? today_day() : s_hours_day;
    s_history_focus = 0;
}

static void open_hours(int day)
{
    s_hours_day = day;
    go(PAGE_HOURS, 0);
}

static void open_record(const feeding_record_t *record, bool from_home)
{
    s_record = *record;
    s_record_from_home = from_home;
    go(PAGE_RECORD, RECORD_TYPE);
}

static void return_from_record(void)
{
    if (s_record_from_home) {
        go(PAGE_HOME, 0);
        return;
    }
    if (s_history_follow_today) {
        int day = today_day();
        if (day != s_history_day) {
            s_history_day = day;
            s_history_focus = 0;
        }
    }
    unsigned count = feeding_day_records(&s_data, s_history_day, s_day_records);
    if (s_history_focus >= count) {
        s_history_focus = count ? count - 1 : 0;
    }
    for (unsigned i = 0; i < count; ++i) {
        if (s_day_records[i]->id == s_record.id) {
            s_history_focus = i;
            break;
        }
    }
    go(PAGE_HISTORY, s_history_focus);
}

static void save_record(bool append, int64_t at)
{
    bool from_alarm = append && s_alarm_prompt != FEED_ALARM_PROMPT_NONE;
    const feeding_record_t *record = from_alarm ? &s_alarm_record : append ? &s_new_record : &s_record;
    unsigned index = 0;
    const feeding_record_t *old = append ? NULL : feeding_find_record(&s_data, s_record.id, &index);
    if (!append && !old) {
        notify("无法找到原记录", at);
        return;
    }
    if (old && feeding_record_same_values(old, &s_record) && old->flags == s_record.flags) {
        return_from_record();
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
    bool changes_schedule = append || old->stamp != record->stamp;
    if (changes_schedule && record->stamp > current) {
        notify("核对设备和记录时间", at);
        return;
    }
    if (append) {
        unsigned wait = feeding_record_wait(&s_data, record->stamp);
        if (wait) {
            if (s_page == PAGE_HOME && !from_alarm) {
                notify("本次未记", at);
            } else {
                snprintf(s_record_wait_notice, sizeof(s_record_wait_notice), "本次未记 · 请等 %u 秒", wait);
                notify(s_record_wait_notice, at);
            }
            if (!s_data.record_silent) {
                feeding_sound_blocked();
            }
            return;
        }
    }
    s_write = s_data;
    s_write.clock_seed = current;
    bool changed = append ? feeding_append(&s_write, *record)
                          : feeding_update(&s_write, index, *record, current);
    if (!changed || !persist()) {
        if (from_alarm) {
            s_alarm_prompt = FEED_ALARM_PROMPT_RETRY;
        } else if (append && s_page == PAGE_HOME) {
            go(PAGE_RETRY, 0);
        }
        notify("保存失败，可重试", at);
        return;
    }
    if (changes_schedule) {
        rebase_alarm(at);
    }
    if (append) {
        if (from_alarm) {
            s_alarm_prompt = FEED_ALARM_PROMPT_NONE;
        } else {
            go(PAGE_HOME, 0);
            s_quick_fill_id = feeding_record_at(&s_data, 0)->id;
            s_quick_fill_until = at + 8000000;
        }
        notify("已记一笔", at);
        if (!from_alarm) {
            s_notice_until = s_quick_fill_until;
        }
        if (!s_data.record_silent) {
            feeding_sound_saved();
        }
    } else {
        return_from_record();
        notify("已更新记录", at);
    }
}

static void record_now(int64_t input_at, int64_t now)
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
    feeding_age_t age = feeding_birth_age(s_data.birth, true, stamp);
    feeding_record_t *draft = s_alarm_prompt == FEED_ALARM_PROMPT_NONE ? &s_new_record : &s_alarm_record;
    *draft = (feeding_record_t){
        .stamp = stamp,
        .type = feeding_record_type(&s_data.settings),
        .ml = feeding_record_default_ml(&s_data.settings, age),
        .flags = FEED_RECORD_DEFAULTS,
    };
    save_record(true, now);
}

static void home_action(bsp_btn_t button, bool held, int64_t input_at, int64_t now)
{
    if (button == BSP_BTN_UP && held) {
        open_transfer(true, PAGE_HOME, now);
    } else if (button == BSP_BTN_UP) {
        s_week_day = s_clock_ready ? (int)(s_now / MOVEMENT_DAY) : history_end();
        go(PAGE_WEEK, 0);
    } else if (button == BSP_BTN_DOWN) {
        const feeding_record_t *quick = input_at < s_quick_fill_until
            ? feeding_find_record(&s_data, s_quick_fill_id, NULL) : NULL;
        if (quick) {
            open_record(quick, true);
        } else {
            open_history(true);
        }
    } else if (held) {
        go(PAGE_MENU, 0);
    } else {
        record_now(input_at, now);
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
            go(PAGE_UNDO, 0);
        } else {
            notify("暂无记录", now);
        }
        break;
    case MENU_SETTINGS:
        go(PAGE_SETTINGS, SETTINGS_FEEDING);
        break;
    }
}

static void open_settings_group(settings_group_t group)
{
    static const unsigned first[] = {SET_BIRTH, SET_ENABLED, SET_CLOCK};
    s_settings_group = group;
    s_settings = s_data.settings;
    s_birth = s_data.birth;
    s_use_fixed_ml = s_settings.default_ml != 0;
    s_default_ml_draft = s_settings.default_ml;
    s_record_silent = s_data.record_silent;
    s_record_guard_disabled = s_data.record_guard_disabled;
    go(PAGE_SETTINGS_GROUP, first[group]);
}

static bool setting_visible(unsigned field)
{
    bool automatic = s_birth.interval_mode == FEED_INTERVAL_AUTO_FORMULA;
    switch (field) {
    case SET_FORMULA: return s_settings.pattern == FEED_PATTERN_FORMULA || s_settings.pattern == FEED_PATTERN_MIXED;
    case SET_DEFAULT_ML: return s_use_fixed_ml;
    case SET_PREPARATION: return feeding_uses_powder(&s_settings) && !s_settings.special;
    case SET_FIRST: return s_settings.enabled && !s_data.count;
    case SET_INTERVAL_MODE:
    case SET_VOLUME: return s_settings.enabled;
    case SET_ACTIVE_INTERVAL:
    case SET_FALLBACK: return s_settings.enabled && automatic;
    case SET_INTERVAL: return s_settings.enabled &&
                              (s_birth.interval_mode == FEED_INTERVAL_MANUAL ||
                               (automatic && s_settings.use_fixed_fallback));
    default: return true;
    }
}

static unsigned settings_fields(unsigned fields[SET_ITEMS])
{
    static const unsigned feeding[] = {
        SET_BIRTH, SET_PATTERN, SET_FORMULA, SET_AMOUNT_MODE, SET_DEFAULT_ML, SET_SPECIAL,
        SET_PREPARATION,
    };
    static const unsigned reminder[] = {
        SET_ENABLED, SET_INTERVAL_MODE, SET_ACTIVE_INTERVAL, SET_FALLBACK, SET_INTERVAL, SET_FIRST, SET_VOLUME,
    };
    static const unsigned device[] = {
        SET_CLOCK, SET_PHONE, SET_BACKUP, SET_THEME, SET_RECORD_SOUND, SET_RECORD_GUARD, SET_CLEAR_RECORDS,
    };
    static const struct {
        const unsigned *fields;
        unsigned count;
    } groups[] = {
        {feeding, sizeof(feeding) / sizeof(*feeding)},
        {reminder, sizeof(reminder) / sizeof(*reminder)},
        {device, sizeof(device) / sizeof(*device)},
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
           s_use_fixed_ml != (s_data.settings.default_ml != 0) ||
           memcmp(&s_birth, &s_data.birth, sizeof(s_birth)) != 0 ||
           s_record_silent != !!s_data.record_silent ||
           s_record_guard_disabled != !!s_data.record_guard_disabled;
}

static void finish_settings(page_t destination)
{
    go(destination, destination == PAGE_SETTINGS ? s_settings_group : 0);
}

static void leave_settings(page_t destination, unsigned resume)
{
    if (settings_changed()) {
        s_settings_destination = destination;
        s_settings_resume = resume;
        go(PAGE_SETTINGS_EXIT, SET_EXIT_SAVE);
    } else {
        finish_settings(destination);
    }
}

static void save_settings(page_t destination, int64_t at)
{
    if (s_use_fixed_ml && !s_settings.default_ml) {
        go(PAGE_SETTINGS_GROUP, SET_DEFAULT_ML);
        notify("请填写固定奶量", at);
        return;
    }
    uint32_t now;
    if (s_settings.enabled && !s_data.count && s_settings.first_at &&
        s_settings.first_at != s_data.settings.first_at &&
        (!clock_at(at, &now) || s_settings.first_at <= now)) {
        go(PAGE_SETTINGS_GROUP, SET_FIRST);
        notify("提醒时间须晚于现在", at);
        return;
    }
    s_write = s_data;
    s_write.settings = s_settings;
    s_write.birth = s_birth;
    s_write.record_silent = s_record_silent;
    s_write.record_guard_disabled = s_record_guard_disabled;
    if (!persist()) {
        notify("保存失败，可重试", at);
        return;
    }
    rebase_alarm(at);
    finish_settings(destination);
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
    case SET_ENABLED: s_settings.enabled ^= 1; break;
    case SET_FALLBACK: s_settings.use_fixed_fallback ^= 1; break;
    case SET_INTERVAL_MODE:
        s_birth.interval_mode = s_birth.interval_mode == FEED_INTERVAL_LEGACY_PLAN
                              ? (direction > 0 ? FEED_INTERVAL_AUTO_FORMULA : FEED_INTERVAL_MANUAL)
                              : (s_birth.interval_mode == FEED_INTERVAL_MANUAL
                                 ? FEED_INTERVAL_AUTO_FORMULA : FEED_INTERVAL_MANUAL);
        break;
    case SET_INTERVAL:
        s_settings.interval_min = adjust(s_settings.interval_min, step, FEEDING_MIN_INTERVAL, FEEDING_MAX_INTERVAL);
        break;
    case SET_VOLUME:
        s_settings.volume = adjust(s_settings.volume, 5 * step, 0, 100);
        break;
    case SET_PATTERN:
        s_settings.pattern = wrap(s_settings.pattern, direction, 0, FEED_PATTERN_COUNT - 1);
        break;
    case SET_FORMULA: {
        static const uint8_t types[] = {FEED_TYPE_UNKNOWN, FEED_TYPE_POWDER, FEED_TYPE_LIQUID};
        int selected = s_settings.formula_type == FEED_TYPE_UNKNOWN ? 0
                        : 1 + s_settings.formula_type - FEED_TYPE_POWDER;
        s_settings.formula_type = types[wrap(selected, direction, 0, 2)];
        break;
    }
    case SET_DEFAULT_ML:
        s_default_ml_draft = adjust(s_default_ml_draft, step, 0, FEEDING_MAX_ML);
        s_settings.default_ml = s_default_ml_draft;
        break;
    case SET_AMOUNT_MODE:
        s_use_fixed_ml = !s_use_fixed_ml;
        if (s_use_fixed_ml && !s_default_ml_draft) {
            s_default_ml_draft = feeding_record_default_ml(
                &s_settings, feeding_birth_age(s_birth, s_clock_ready, s_now));
        }
        s_settings.default_ml = s_use_fixed_ml ? s_default_ml_draft : 0;
        break;
    case SET_SPECIAL: s_settings.special ^= 1; break;
    case SET_THEME: s_settings.dark ^= 1; break;
    case SET_RECORD_SOUND: s_record_silent = !s_record_silent; break;
    case SET_RECORD_GUARD: s_record_guard_disabled = !s_record_guard_disabled; break;
    }
}

static void save_date(bool clear, int64_t at)
{
    uint32_t stamp = 0;
    if (!clear && !movement_date_encode(s_date, &stamp)) {
        notify("日期时间无效", at);
        return;
    }
    if (s_page == PAGE_BIRTH || s_page == PAGE_BIRTH_CONFIRM) {
        if (!clear && s_clock_ready && stamp > s_now) {
            notify("出生时间不能晚于现在", at);
            return;
        }
        if (!clear && s_page == PAGE_BIRTH) {
            go(PAGE_BIRTH_CONFIRM, BIRTH_CONFIRM_EDIT);
            return;
        }
        s_write = s_data;
        s_write.birth.birth_day = clear ? 0 : stamp / MOVEMENT_DAY + 1;
        s_write.birth.birth_minute = clear ? 0 : stamp % MOVEMENT_DAY / 60 + 1;
        if (!clear) {
            s_write.birth_guide_done = 1;
        }
        feeding_apply_birth_defaults(&s_write.settings, s_write.birth.birth_day);
        if (!persist()) {
            notify("保存失败，可重试", at);
            return;
        }
        s_birth.birth_day = s_data.birth.birth_day;
        s_birth.birth_minute = s_data.birth.birth_minute;
        feeding_apply_birth_defaults(&s_settings, s_birth.birth_day);
        rebase_alarm(at);
        go(s_birth_from_guide ? s_clock_back : PAGE_SETTINGS_GROUP,
           s_birth_from_guide ? s_clock_back_focus : SET_BIRTH);
        notify(clear ? "出生时间已清除" : "出生时间已保存", at);
        return;
    }
    if (s_page == PAGE_RECORD_TIME) {
        if (!s_clock_ready || stamp > s_now) {
            notify("记录时间必须已发生", at);
            return;
        }
        if (stamp / 60 != s_record.stamp / 60) {
            s_record.stamp = stamp;
        }
        go(PAGE_RECORD, RECORD_TIME);
        return;
    }
    if (s_page == PAGE_CLOCK) {
        if (!apply_clock((movement_clock_sample_t){.stamp = stamp, .started_at_us = at}, at)) {
            notify("保存失败，可重试", at);
            return;
        }
        const feeding_record_t *latest = feeding_latest(&s_data);
        const char *message = latest && latest->stamp > stamp ? "请核对历史记录时间" : "时间已确认";
        finish_clock(s_clock_back, s_clock_back_focus, message, at);
        return;
    }

    if (s_data.count) {
        go(PAGE_SETTINGS_GROUP, SET_ENABLED);
        notify("已有喂奶记录", at);
        return;
    }
    if (!clear && (!s_clock_ready || stamp <= s_now)) {
        notify("提醒时间须晚于现在", at);
        return;
    }
    s_settings.first_at = stamp;
    go(PAGE_SETTINGS_GROUP, SET_FIRST);
    if (settings_changed()) {
        notify("保存提醒设置后生效", at);
    }
}

static const feeding_plan_t *saved_preparation(void)
{
    const feeding_plan_t *preparation = &s_data.plans[FEEDING_PREPARATION_SLOT];
    return s_data.preparation_configured && preparation->water_c ? preparation : NULL;
}

static void open_preparation(void)
{
    const feeding_plan_t *saved = saved_preparation();
    s_preparation_water_c = saved ? saved->water_c : 0;
    s_preparation_basis = saved ? saved->basis : FEED_BASIS_NONE;
    go(PAGE_PREPARATION, PREP_WATER);
}

static void save_preparation(bool clear, int64_t at)
{
    if (!clear && !s_preparation_water_c) {
        go(PAGE_PREPARATION, PREP_WATER);
        notify("请填写冲调用水温度", at);
        return;
    }

    // Save only this field. The parent settings page may still contain unrelated edits.
    s_write = s_data;
    s_write.preparation_configured = !clear;
    s_write.plans[FEEDING_PREPARATION_SLOT] = clear ? (feeding_plan_t){0}
        : feeding_preparation_for_save(s_preparation_water_c, s_preparation_basis);
    if (!persist()) {
        notify("保存失败，可重试", at);
        return;
    }
    go(PAGE_SETTINGS_GROUP, SET_PREPARATION);
    notify(clear ? "温度已清除" : "温度已保存", at);
}

static unsigned rows_on_page(void)
{
    switch (s_page) {
    case PAGE_MENU: return MENU_ITEMS;
    case PAGE_SETTINGS: return SETTINGS_GROUP_COUNT;
    case PAGE_SETTINGS_EXIT: return SET_EXIT_ITEMS;
    case PAGE_CLEAR_RECORDS: return CLEAR_ITEMS;
    case PAGE_CLOCK:
    case PAGE_RECORD_TIME: return DATE_ITEMS;
    case PAGE_FIRST: return DATE_ITEMS + 1;
    case PAGE_BIRTH: return s_birth_from_guide ? DATE_ITEMS : DATE_ITEMS + 1;
    case PAGE_BIRTH_GUIDE: return BIRTH_GUIDE_ITEMS;
    case PAGE_BIRTH_CONFIRM: return BIRTH_CONFIRM_ITEMS;
    case PAGE_RECORD: return RECORD_ITEMS;
    case PAGE_IMPORT: return s_import_report.uncertain ? IMPORT_ITEMS : 2;
    case PAGE_IMPORT_REVIEW: return s_import_report.uncertain;
    case PAGE_RETRY:
    case PAGE_UNDO: return 1;
    case PAGE_PREPARATION: return saved_preparation() ? PREP_ITEMS : PREP_CLEAR;
    default: return 0;
    }
}

static void back(int64_t now)
{
    switch (s_page) {
    case PAGE_MENU:
    case PAGE_WEEK:
    case PAGE_RETRY:
        go(PAGE_HOME, 0);
        break;
    case PAGE_HISTORY:
        if (s_history_back == PAGE_HOURS) {
            s_hours_day = s_history_day;
        }
        go(s_history_back, 0);
        break;
    case PAGE_HOURS:
        s_week_day = s_hours_day;
        go(PAGE_WEEK, 0);
        break;
    case PAGE_RECORD: return_from_record(); break;
    case PAGE_SETTINGS: go(PAGE_MENU, MENU_SETTINGS); break;
    case PAGE_SETTINGS_GROUP: leave_settings(PAGE_SETTINGS, s_focus); break;
    case PAGE_SETTINGS_EXIT: go(PAGE_SETTINGS_GROUP, s_settings_resume); break;
    case PAGE_BIRTH:
        if (s_birth_from_guide) {
            go(PAGE_BIRTH_GUIDE, BIRTH_GUIDE_EDIT);
        } else {
            go(PAGE_SETTINGS_GROUP, SET_BIRTH);
        }
        break;
    case PAGE_BIRTH_GUIDE: skip_birth_guide(false, now); break;
    case PAGE_BIRTH_CONFIRM: go(PAGE_BIRTH, DATE_SAVE); break;
    case PAGE_CLEAR_RECORDS: go(PAGE_SETTINGS_GROUP, SET_CLEAR_RECORDS); break;
    case PAGE_CLOCK: go(s_clock_back, s_clock_back_focus); break;
    case PAGE_FIRST: go(PAGE_SETTINGS_GROUP, s_data.count ? SET_ENABLED : SET_FIRST); break;
    case PAGE_RECORD_TIME: go(PAGE_RECORD, RECORD_TIME); break;
    case PAGE_UNDO: go(PAGE_MENU, MENU_UNDO); break;
    case PAGE_REFERENCE: go(PAGE_MENU, MENU_REFERENCE); break;
    case PAGE_PREPARATION: go(PAGE_SETTINGS_GROUP, SET_PREPARATION); break;
    case PAGE_TRANSFER: leave_transfer(false, now); break;
    case PAGE_IMPORT: discard_import(); go(PAGE_SETTINGS_GROUP, SET_BACKUP); break;
    case PAGE_IMPORT_REVIEW: go(PAGE_IMPORT, IMPORT_REVIEW); break;
    default: break;
    }
}

static void return_home(int64_t now)
{
    s_alarm_prompt = FEED_ALARM_PROMPT_NONE;
    if (s_page == PAGE_TRANSFER) {
        leave_transfer(true, now);
        return;
    }
    if (s_page == PAGE_BIRTH_GUIDE || ((s_page == PAGE_BIRTH || s_page == PAGE_BIRTH_CONFIRM) && s_birth_from_guide)) {
        skip_birth_guide(true, now);
        return;
    }
    unsigned resume;
    switch (s_page) {
    case PAGE_SETTINGS_GROUP: resume = s_focus; break;
    case PAGE_BIRTH:
    case PAGE_BIRTH_CONFIRM: resume = SET_BIRTH; break;
    case PAGE_FIRST: resume = s_data.count ? SET_ENABLED : SET_FIRST; break;
    case PAGE_CLEAR_RECORDS: resume = SET_CLEAR_RECORDS; break;
    case PAGE_PREPARATION: resume = SET_PREPARATION; break;
    case PAGE_CLOCK:
        if (s_clock_back != PAGE_SETTINGS_GROUP) {
            go(PAGE_HOME, 0);
            return;
        }
        resume = s_clock_back_focus;
        break;
    case PAGE_IMPORT:
    case PAGE_IMPORT_REVIEW:
        discard_import();
        resume = SET_BACKUP;
        break;
    case PAGE_SETTINGS_EXIT:
        s_settings_destination = PAGE_HOME;
        return;
    default:
        go(PAGE_HOME, 0);
        return;
    }
    leave_settings(PAGE_HOME, resume);
}

static void history_action(bsp_btn_t button, bool held, int64_t now)
{
    if (s_history_day < 0) {
        if (button == BSP_BTN_OK) {
            open_clock(PAGE_HOME);
        }
        return;
    }
    if (held && button != BSP_BTN_OK) {
        int direction = button == BSP_BTN_UP ? -1 : 1;
        int day;
        bool found = feeding_adjacent_day(&s_data, s_history_day, direction, &day);
        int today = today_day();
        // Include today even when there are no records on that date yet.
        if (today >= 0 &&
            ((direction > 0 && today > s_history_day && (!found || today < day)) ||
             (direction < 0 && today < s_history_day && (!found || today > day)))) {
            day = today;
            found = true;
        }
        if (found) {
            s_history_day = day;
            s_history_follow_today = s_history_back == PAGE_HOME && day == today;
            s_focus = 0;
        } else {
            notify(direction < 0 ? "没有更早记录" : "没有更新记录", now);
        }
        return;
    }
    unsigned count = feeding_day_records(&s_data, s_history_day, s_day_records);
    if (button != BSP_BTN_OK) {
        int direction = button == BSP_BTN_UP ? -1 : 1;
        s_focus = count ? adjust(s_focus, direction, 0, count - 1) : 0;
    } else if (s_focus < count) {
        s_history_focus = s_focus;
        open_record(s_day_records[s_focus], false);
    } else {
        notify("当日暂无记录", now);
    }
}

static void step_field(int direction, bool held)
{
    int step = direction * (held ? 10 : 1);
    switch (s_page) {
    case PAGE_SETTINGS_GROUP:
        adjust_settings(direction, step);
        break;
    case PAGE_CLOCK:
    case PAGE_FIRST:
    case PAGE_RECORD_TIME:
    case PAGE_BIRTH:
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
    return s_editing && ((s_page == PAGE_RECORD && s_focus == RECORD_AMOUNT) ||
                        (s_page == PAGE_SETTINGS_GROUP && (s_focus == SET_INTERVAL || s_focus == SET_DEFAULT_ML)) ||
                        (s_page == PAGE_PREPARATION && s_focus == PREP_WATER));
}

static void choose_field(int64_t now)
{
    switch (s_page) {
    case PAGE_MENU:
        menu_action(now);
        return;
    case PAGE_IMPORT:
        if (s_focus == IMPORT_SAFE) {
            confirm_import(false, now);
        } else if (!s_import_report.uncertain || s_focus == IMPORT_CANCEL) {
            discard_import();
            go(PAGE_SETTINGS_GROUP, SET_BACKUP);
        } else if (s_focus == IMPORT_ALL) {
            confirm_import(true, now);
        } else {
            go(PAGE_IMPORT_REVIEW, 0);
        }
        return;
    case PAGE_SETTINGS_EXIT:
        if (s_focus == SET_EXIT_SAVE) {
            save_settings(s_settings_destination, now);
        } else if (s_focus == SET_EXIT_DISCARD) {
            finish_settings(s_settings_destination);
        } else {
            go(PAGE_SETTINGS_GROUP, s_settings_resume);
        }
        return;
    case PAGE_RETRY:
        save_record(true, now);
        return;
    case PAGE_UNDO:
        s_write = s_data;
        if (!feeding_undo(&s_write) || !persist()) {
            notify("撤销失败，可重试", now);
            return;
        }
        rebase_alarm(now);
        go(PAGE_HOME, 0);
        notify("已撤销最近一笔", now);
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
    case PAGE_BIRTH_CONFIRM:
        if (s_focus == BIRTH_CONFIRM_SAVE) {
            save_date(false, now);
        } else {
            back(now);
        }
        return;
    case PAGE_SETTINGS_GROUP:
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
        if (s_focus == SET_PHONE || s_focus == SET_BACKUP) {
            open_transfer(s_focus == SET_PHONE, PAGE_SETTINGS_GROUP, now);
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
        if (s_focus == SET_THEME || s_focus == SET_RECORD_SOUND || s_focus == SET_RECORD_GUARD ||
            s_focus == SET_ENABLED || s_focus == SET_SPECIAL || s_focus == SET_FALLBACK ||
            s_focus == SET_AMOUNT_MODE) {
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
    case PAGE_BIRTH:
    case PAGE_CLOCK:
    case PAGE_FIRST:
    case PAGE_RECORD_TIME:
        if (s_focus >= DATE_SAVE) {
            save_date(s_focus == DATE_CLEAR, now);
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
        if (s_focus == RECORD_SAVE) {
            s_record.flags &= ~(FEED_RECORD_TYPE_CONFIRMED | FEED_RECORD_AMOUNT_CONFIRMED);
            if (s_record.type != FEED_TYPE_UNKNOWN) {
                s_record.flags |= FEED_RECORD_TYPE_CONFIRMED;
            }
            if (s_record.ml) {
                s_record.flags |= FEED_RECORD_AMOUNT_CONFIRMED;
            }
            save_record(false, now);
            return;
        }
        break;
    case PAGE_PREPARATION:
        if (s_focus == PREP_SAVE || s_focus == PREP_CLEAR) {
            save_preparation(s_focus == PREP_CLEAR, now);
            return;
        }
        if (s_editing) {
            go(PAGE_PREPARATION, PREP_SAVE);
            return;
        }
        break;
    default: return;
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
    if (input.button == BSP_BTN_OK && held) {
        back(now);
        return;
    }
    if (s_page == PAGE_TRANSFER) {
        if (input.button == BSP_BTN_OK && s_phone_only && !s_closing) {
            page_t destination = s_transfer_back;
            close_transfer(TRANSFER_CANCEL, now);
            if (!s_closing) {
                open_clock(destination);
            }
        }
        return;
    }
    if (s_page == PAGE_WEEK) {
        int end = history_end();
        if (end < 0) {
            if (input.button == BSP_BTN_OK) {
                open_clock(PAGE_HOME);
            }
        } else if (input.button == BSP_BTN_OK) {
            s_week_day = adjust(s_week_day, 0, oldest_history_day(end), end);
            open_hours(s_week_day);
        } else {
            int direction = input.button == BSP_BTN_UP ? -1 : 1;
            s_week_day = adjust(s_week_day, direction * (held ? 7 : 1), oldest_history_day(end), end);
        }
        return;
    }
    if (s_page == PAGE_REFERENCE) {
        unsigned count = reference_pages();
        if (input.button == BSP_BTN_OK) {
            s_focus = wrap(s_focus, 1, 0, count - 1);
        } else {
            s_focus = adjust(s_focus, input.button == BSP_BTN_UP ? -1 : 1, 0, count - 1);
        }
        return;
    }
    if (s_page == PAGE_HOURS) {
        if (input.button == BSP_BTN_OK) {
            open_history(false);
        } else {
            int direction = input.button == BSP_BTN_UP ? -1 : 1;
            feeding_adjacent_day(&s_data, s_hours_day, direction, &s_hours_day);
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
        unsigned fields[SET_ITEMS];
        unsigned count = settings_fields(fields);
        s_focus = fields[wrap(settings_focus(fields, count), direction, 0, count - 1)];
    } else {
        unsigned rows = rows_on_page();
        if (rows) {
            bool wrap_rows = s_page == PAGE_MENU || s_page == PAGE_SETTINGS;
            s_focus = wrap_rows ? wrap(s_focus, direction, 0, rows - 1)
                                : adjust(s_focus, direction, 0, rows - 1);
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
        keys->press_page[input.button] = s_page;
    }
    bool center = input.button == BSP_BTN_OK;
    bool home_hold = center && s_page != PAGE_HOME && !s_attention;
    movement_key_action_t action = movement_idle_key(idle, input.button, input.event, input.at, home_hold);
    if (s_attention) {
        if (!center || (input.event != MOVEMENT_KEY_PRESS && action == MOVEMENT_KEY_NONE)) {
            return false;
        }
        // Stop on press and consume the rest of this gesture, including its release.
        idle->consumed |= UINT32_C(1) << BSP_BTN_OK;
        idle->home_button = 0;
        idle->home_deadline_us = 0;
        acknowledge();
        if (s_page == PAGE_HOME) {
            notify("已确认提醒", now);
        } else {
            s_alarm_prompt = FEED_ALARM_PROMPT_RECORD;
            s_notice = NULL;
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
            save_record(true, now);
        } else {
            record_now(input.at, now);
        }
        return true;
    }
    if (keys->press_page[input.button] != s_page) {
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

static void view_list_pages(feeding_view_t *view, unsigned focus, unsigned count)
{
    view->page_number = focus / FEED_UI_ROWS_ON_SCREEN + 1;
    view->page_count = (count + FEED_UI_ROWS_ON_SCREEN - 1) / FEED_UI_ROWS_ON_SCREEN;
}

static void row_names(feeding_view_t *view, const char *const names[], unsigned count)
{
    view->row_count = count;
    if (count > FEED_UI_ROWS_ON_SCREEN) {
        view_list_pages(view, view->focus, count);
    }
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
    return "当前年龄无自动间隔";
}

static const char *feeding_pattern_name(unsigned pattern)
{
    static const char *const names[] = {"未填写", "母乳亲喂", "瓶喂母乳", "混合喂养", "纯配方"};
    return names[pattern];
}

static const char *const settings_group_titles[] = {"宝宝与记录", "提醒", "设备与数据"};

static void view_settings_groups(feeding_view_t *view)
{
    view->title = "设置";
    row_names(view, settings_group_titles, SETTINGS_GROUP_COUNT);
}

static void view_settings(feeding_view_t *view)
{
    static const char *const names[SET_ITEMS] = {
        [SET_BIRTH] = "出生时间", [SET_PATTERN] = "常用喂养方式", [SET_FORMULA] = "配方产品",
        [SET_AMOUNT_MODE] = "奶量带入", [SET_DEFAULT_ML] = "固定奶量", [SET_SPECIAL] = "特殊喂养",
        [SET_PREPARATION] = "奶粉冲调", [SET_ENABLED] = "喂奶提醒", [SET_FIRST] = "第一次提醒",
        [SET_INTERVAL_MODE] = "提醒模式", [SET_ACTIVE_INTERVAL] = "下一笔", [SET_FALLBACK] = "无按龄间隔",
        [SET_INTERVAL] = "固定间隔", [SET_VOLUME] = "响铃音量", [SET_CLOCK] = "手动校时",
        [SET_PHONE] = "手机对时", [SET_BACKUP] = "记录备份", [SET_THEME] = "主题",
        [SET_RECORD_SOUND] = "记录提示音", [SET_RECORD_GUARD] = "防误记录", [SET_CLEAR_RECORDS] = "清空记录",
    };
    static const char *const modes[] = {"固定间隔", "待重选", "按龄"};
    unsigned fields[SET_ITEMS];
    unsigned count = settings_fields(fields);
    bool automatic = s_birth.interval_mode == FEED_INTERVAL_AUTO_FORMULA;
    unsigned minutes = feeding_interval_minutes(&s_settings, s_birth, s_clock_ready, s_now);
    feeding_age_t age = feeding_birth_age(s_birth, s_clock_ready, s_now);
    view->title = settings_group_titles[s_settings_group];
    if (settings_changed()) {
        view->subtitle = "修改待保存";
        if (!view->editing) {
            view->footer = "长按中键 保存或返回";
        }
    }
    if (s_settings_group == SETTINGS_REMINDER) {
        if (automatic && (s_focus == SET_INTERVAL_MODE || s_focus == SET_ACTIVE_INTERVAL)) {
            const char *hint = minutes ? "仅适用足月且只喝配方奶" : auto_interval_hint(&s_settings, s_birth);
            if (view->subtitle) {
                view->subtitle_detail = hint;
            } else {
                view->subtitle = hint;
            }
        } else if (!view->subtitle) {
            view->subtitle = !s_settings.enabled ? "开启后可设置提醒"
                             : s_data.count ? "按最近一笔安排提醒" : "可设置第一次提醒";
        }
    } else if (s_focus == SET_BIRTH && s_birth.birth_day && !s_birth.birth_minute && !view->subtitle) {
        view->subtitle = "请补填出生时分";
    }
    view->focus = settings_focus(fields, count);
    view->row_count = count;
    if (count > FEED_UI_ROWS_ON_SCREEN) {
        view_list_pages(view, view->focus, count);
    }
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
        case SET_PATTERN: value_text(view, row, feeding_pattern_name(s_settings.pattern)); break;
        case SET_FORMULA: value_text(view, row, feeding_ui_type(s_settings.formula_type)); break;
        case SET_AMOUNT_MODE: {
            unsigned ml = feeding_record_default_ml(&s_settings, age);
            if (s_use_fixed_ml) {
                value_text(view, row, "固定奶量");
            } else if (ml) {
                snprintf(value, size, "按龄 · %u mL", ml);
            } else {
                value_text(view, row, "按龄 · 暂留空");
            }
            break;
        }
        case SET_DEFAULT_ML: value_amount(view, row, s_settings.default_ml); break;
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
        case SET_ACTIVE_INTERVAL:
            if (minutes) {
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
        case SET_RECORD_SOUND: value_text(view, row, s_record_silent ? "关闭" : "开启"); break;
        case SET_RECORD_GUARD: value_text(view, row, s_record_guard_disabled ? "关闭" : "开启 · 1 分钟"); break;
        default: break;
        }
    }
}

static void view_date(feeding_view_t *view, const char *title, const char *subtitle)
{
    const char *action = s_page == PAGE_BIRTH ? "核对出生时间"
                         : s_page == PAGE_FIRST ? "使用这个时间" : "确认时间";
    const char *const rows[] = {
        "年份", "月份", "日期", "小时", "分钟", action,
        s_page == PAGE_BIRTH ? "清除出生时间" : "清除第一次提醒",
    };
    view->title = title;
    view->subtitle = subtitle;
    row_names(view, rows, rows_on_page());
    const int values[] = {s_date.year, s_date.month, s_date.day, s_date.hour, s_date.minute};
    for (unsigned i = 0; i < DATE_SAVE; ++i) {
        snprintf(view->rows[i].value, sizeof(view->rows[i].value), i ? "%02d" : "%04d", values[i]);
    }
    snprintf(view->rows[DATE_SAVE].value, sizeof(view->rows[0].value), "%02d/%02d %02d:%02d",
             s_date.month, s_date.day, s_date.hour, s_date.minute);
}

static const char *record_source(uint8_t flags, uint8_t confirmed)
{
    return flags & confirmed ? "已确认" : flags & FEED_RECORD_DEFAULTS ? "默认" : "待确认";
}

static void view_record(feeding_view_t *view, char subtitle[48])
{
    static const char *const rows[] = {"方式", "喝入量", "喂奶时间", "确认并保存"};
    view->title = "喂奶明细";
    if (s_record.edited_at) {
        movement_date_t edited = movement_date_decode(s_record.edited_at - 1);
        snprintf(subtitle, 48, "修改于 %04d-%02d-%02d %02d:%02d",
                 edited.year, edited.month, edited.day, edited.hour, edited.minute);
        view->subtitle = subtitle;
    }
    row_names(view, rows, RECORD_ITEMS);
    value_text(view, RECORD_TYPE, feeding_ui_type(s_record.type));
    value_amount(view, RECORD_AMOUNT, s_record.ml);
    feeding_ui_time(view->rows[RECORD_TIME].value, sizeof(view->rows[0].value), s_record.stamp, true);
}

enum { ROW_TIME_BYTES = 12 };

static void view_history(feeding_view_t *view, char date_title[32], char summary[48], char detail[48],
                         char times[FEED_UI_ROWS_ON_SCREEN][ROW_TIME_BYTES])
{
    view->title = "今日记录";
    if (s_history_day < 0) {
        view->subtitle = "确认设备时间后查看今日";
        view->footer = "中键 校时   长按 返回";
        return;
    }
    if (s_history_day != today_day()) {
        movement_date_t date = movement_date_decode((uint32_t)s_history_day * MOVEMENT_DAY);
        snprintf(date_title, 32, "%02d/%02d 明细", date.month, date.day);
        view->title = date_title;
    }
    feeding_day_t days[7];
    feeding_week(&s_data, s_history_day, days);
    feeding_day_t stats = days[6];
    if (stats.confirmed_ml) {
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
    view->subtitle = summary;
    view->footer = stats.count ? "长按上下换日 · 中键明细" : "长按上下键切换记录日期";
    unsigned record_count = feeding_day_records(&s_data, s_history_day, s_day_records);
    view_list_pages(view, s_focus, record_count);
    unsigned start = (view->page_number - 1) * FEED_UI_ROWS_ON_SCREEN;
    view->focus = s_focus - start;
    for (unsigned row = 0; row < FEED_UI_ROWS_ON_SCREEN && start + row < record_count; ++row) {
        const feeding_record_t *record = s_day_records[start + row];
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

static void view_week(feeding_view_t *view)
{
    view->kind = FEED_UI_WEEK;
    view->title = "七日趋势";
    int end = history_end();
    view->week_end = end;
    if (end < 0) {
        view->subtitle = "暂无日期或记录";
        view->footer = "中键 校时   长按 返回";
        return;
    }
    view->subtitle = "上下键换日 · 长按跳七天";
    view->footer = "中键 时段   长按 返回";
    int oldest = oldest_history_day(end);
    int day = adjust(s_week_day, 0, oldest, end);
    int anchor = s_clock_ready ? (int)(s_now / MOVEMENT_DAY) : end;
    int future_weeks = (end - anchor + 6) / 7;
    view->page_count = future_weeks + (anchor - oldest) / 7 + 1;
    if (day <= anchor) {
        int weeks_ago = (anchor - day) / 7;
        view->week_end = anchor - weeks_ago * 7;
        view->page_number = future_weeks + weeks_ago + 1;
    } else {
        // A backward clock correction can leave records after today's calendar page.
        int future_page = (day - anchor - 1) / 7;
        int week_end = anchor + (future_page + 1) * 7;
        view->week_end = week_end < end ? week_end : end;
        view->page_number = future_weeks - future_page;
    }
    view->focus = day - view->week_end + 6;
    feeding_week(&s_data, view->week_end, view->week);
    movement_date_t selected = movement_date_decode((uint32_t)day * MOVEMENT_DAY);
    feeding_day_t stats = view->week[view->focus];
    snprintf(view->rows[0].value, sizeof(view->rows[0].value), "%02d/%02d · %u 次",
             selected.month, selected.day, stats.count);
    if (stats.confirmed_ml) {
        snprintf(view->rows[1].value, sizeof(view->rows[1].value), "已确认 %u mL", stats.confirmed_ml);
        if (stats.pending_ml) {
            snprintf(view->rows[2].value, sizeof(view->rows[2].value), "待确认 %u mL", stats.pending_ml);
        }
    } else if (stats.pending_ml) {
        snprintf(view->rows[1].value, sizeof(view->rows[1].value), "待确认 %u mL", stats.pending_ml);
    } else {
        value_text(view, 1, "暂无奶量");
    }
}

static void view_hours(feeding_view_t *view, char date[48])
{
    view->kind = FEED_UI_HOURS;
    view->title = "时段分布";
    movement_date_t selected = movement_date_decode((uint32_t)s_hours_day * MOVEMENT_DAY);
    snprintf(date, 48, "%04d/%02d/%02d", selected.year, selected.month, selected.day);
    view->subtitle = date;
    view->footer = "上下键换日  中键看明细";
    view->hours = feeding_hours(&s_data, s_hours_day);
}

static void view_preparation(feeding_view_t *view)
{
    static const char *const rows[] = {"冲调用水温度", "冲调指南", "保存温度", "清除温度"};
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
}

static void view_import(feeding_view_t *view, char summary[48])
{
    static const char *const ordinary[] = {"确认导入", "取消"};
    static const char *const with_uncertain[] = {"导入可确认项", "导入全部", "待核对项", "取消"};
    view->title = "确认导入";
    if (s_import_report.retained) {
        snprintf(summary, 48, "保留本机 %u · 差异 %u", s_import_report.retained, s_import_report.changed);
        view->subtitle = summary;
    } else {
        view->subtitle = "仅添加喂奶记录";
    }
    bool uncertain = s_import_report.uncertain != 0;
    row_names(view, uncertain ? with_uncertain : ordinary, rows_on_page());
    snprintf(view->rows[IMPORT_SAFE].value, sizeof(view->rows[0].value), "%u 笔",
             s_import_report.additions - s_import_report.uncertain);
    if (uncertain) {
        snprintf(view->rows[IMPORT_ALL].value, sizeof(view->rows[0].value), "%u 笔", s_import_report.additions);
        snprintf(view->rows[IMPORT_REVIEW].value, sizeof(view->rows[0].value), "%u 笔",
                 s_import_report.uncertain);
    }
    view->footer = "中键 选择   长按 取消";
}

static void view_import_review(feeding_view_t *view, char detail[48],
                               char times[FEED_UI_ROWS_ON_SCREEN][ROW_TIME_BYTES])
{
    view->title = "待核对记录";
    view->subtitle = "同一时间已有其他记录";
    view->footer = "上下键浏览 · 长按返回";
    view_list_pages(view, s_focus, s_import_report.uncertain);
    unsigned start = (view->page_number - 1) * FEED_UI_ROWS_ON_SCREEN;
    view->focus = s_focus - start;
    unsigned seen = 0;
    for (unsigned i = 0; i < s_import_report.additions && view->row_count < FEED_UI_ROWS_ON_SCREEN; ++i) {
        if (!feeding_import_uncertain(&s_import_report, i) || seen++ < start) {
            continue;
        }
        feeding_record_t record = feeding_backup_record(s_import, i);
        unsigned row = view->row_count++;
        if (row == view->focus) {
            movement_date_t date = movement_date_decode(record.stamp);
            snprintf(detail, 48, "%04d/%02d/%02d %02d:%02d:%02d",
                     date.year, date.month, date.day, date.hour, date.minute, date.second);
            view->subtitle_detail = detail;
        }
        feeding_ui_time(times[row], sizeof(times[row]), record.stamp, false);
        view->rows[row].name = times[row];
        if (record.ml) {
            snprintf(view->rows[row].value, sizeof(view->rows[0].value), "%s %u mL",
                     feeding_ui_type(record.type), record.ml);
        } else {
            value_text(view, row, feeding_ui_type(record.type));
        }
    }
}

static void render(void)
{
    static const char *const menu[] = {"撤销最近一笔", "喂养参考", "设置"};
    feeding_view_t view = {
        .kind = FEED_UI_LIST,
        .dark = s_page == PAGE_SETTINGS_GROUP || ((s_page == PAGE_BIRTH || s_page == PAGE_BIRTH_CONFIRM) &&
                                                !s_birth_from_guide) ||
                s_page == PAGE_CLEAR_RECORDS || s_page == PAGE_SETTINGS_EXIT || s_page == PAGE_PREPARATION
                    ? s_settings.dark : s_data.settings.dark,
        .battery = s_battery,
        .focus = s_focus,
        .editing = s_editing,
        .notice = s_notice,
        .attention = s_attention,
        .alarm_prompt = s_alarm_prompt,
        .sound_failed = feeding_sound_failed(),
        .footer = s_editing ? "上下键 调整   中键 完成" : "中键 选择   长按 返回",
    };
    char title[32], subtitle[48], subtitle_detail[48], row_times[FEED_UI_ROWS_ON_SCREEN][ROW_TIME_BYTES];
    switch (s_page) {
    case PAGE_HOME: {
        const feeding_record_t *latest = s_clock_ready ? feeding_latest_through(&s_data, s_now)
                                                        : feeding_latest(&s_data);
        view.kind = FEED_UI_HOME;
        view.has_latest = latest != NULL;
        view.storage_ready = s_storage;
        view.quick_fill = s_quick_fill_id != 0;
        view.latest = latest ? latest->stamp : 0;
        view.latest_ml = latest ? latest->ml : 0;
        if (view.latest_ml) {
            view.latest_amount_source = record_source(latest->flags, FEED_RECORD_AMOUNT_CONFIRMED);
        }
        view.due = s_alarm.due;
        view.clock_ready = s_clock_ready;
        view.now = s_now;
        view.alarm = feeding_alarm_check(&s_alarm, s_now);
        view.silent = !s_data.settings.enabled;
        if (s_clock_ready && s_storage) {
            feeding_day_t days[7];
            feeding_week(&s_data, s_now / MOVEMENT_DAY, days);
            view.today_count = days[6].count;
            view.record_wait = feeding_record_wait(&s_data, s_now);
            view.birth_age = feeding_birth_age(s_data.birth, true, s_now);
        }
        if (!view.silent && s_clock_ready && s_data.birth.interval_mode != FEED_INTERVAL_MANUAL &&
            !s_alarm_interval) {
            view.interval_hint = auto_interval_hint(&s_data.settings, s_data.birth);
        }
        break;
    }
    case PAGE_MENU:
        view.title = "菜单";
        row_names(&view, menu, MENU_ITEMS);
        break;
    case PAGE_WEEK: view_week(&view); break;
    case PAGE_HOURS: view_hours(&view, subtitle); break;
    case PAGE_HISTORY: view_history(&view, title, subtitle, subtitle_detail, row_times); break;
    case PAGE_RECORD: view_record(&view, subtitle); break;
    case PAGE_RETRY:
        view.title = "保存记录";
        view.subtitle = "原记录时间已保留";
        view.row_count = 1;
        view.rows[0].name = "重试保存";
        feeding_ui_time(view.rows[0].value, sizeof(view.rows[0].value), s_new_record.stamp, true);
        break;
    case PAGE_SETTINGS: view_settings_groups(&view); break;
    case PAGE_SETTINGS_GROUP: view_settings(&view); break;
    case PAGE_SETTINGS_EXIT: {
        static const char *const rows[] = {"保存并生效", "继续编辑", "放弃修改"};
        view.title = "设置未保存";
        view.subtitle = "请选择如何处理修改";
        row_names(&view, rows, SET_EXIT_ITEMS);
        break;
    }
    case PAGE_BIRTH: {
        const char *hint = !s_data.birth.birth_day && s_clock_ready ? "初始值为设备时间"
                         : s_data.birth.birth_day && !s_data.birth.birth_minute ? "请补填出生时分"
                         : "请填写宝宝出生时间";
        view_date(&view, "出生时间", hint);
        break;
    }
    case PAGE_BIRTH_CONFIRM: {
        static const char *const rows[] = {"返回修改", "确认保存"};
        view.title = "核对出生时间";
        snprintf(subtitle, sizeof(subtitle), "%04d/%02d/%02d %02d:%02d",
                 s_date.year, s_date.month, s_date.day, s_date.hour, s_date.minute);
        view.subtitle = subtitle;
        view.subtitle_detail = "用于计算月龄和默认奶量";
        row_names(&view, rows, BIRTH_CONFIRM_ITEMS);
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
    case PAGE_CLOCK: view_date(&view, "设备校时", "请与现在的本地时间核对"); break;
    case PAGE_FIRST: view_date(&view, "第一次提醒", "仅在没有记录时使用"); break;
    case PAGE_RECORD_TIME: view_date(&view, "修改喂奶时间", "保存明细后生效"); break;
    case PAGE_UNDO:
        view.title = "撤销最近一笔";
        view.subtitle = "会重新计算提醒";
        view.row_count = 1;
        view.rows[0].name = "确认撤销";
        feeding_ui_time(view.rows[0].value, sizeof(view.rows[0].value),
                        feeding_record_at(&s_data, 0)->stamp, true);
        break;
    case PAGE_TRANSFER: {
        const char *const rows[] = {
            s_ssid, s_phone_only ? "连接" : "密码", "网页地址", "备份范围",
        };
        view.title = s_phone_only ? "手机对时" : "记录备份";
        snprintf(subtitle, sizeof(subtitle), "连接后打开网页 · %u 秒", s_transfer_seconds);
        view.subtitle = s_closing ? "正在关闭热点" : subtitle;
        row_names(&view, rows, s_phone_only ? 3 : 4);
        value_text(&view, 1, s_phone_only ? "手机直接加入" : s_wifi_password);
        value_text(&view, 2, MOVEMENT_TRANSFER_HOST);
        if (!s_phone_only) {
            value_text(&view, 3, "仅喂奶记录");
        }
        view.focus = view.row_count;
        view.footer = s_phone_only ? "中键 手动校时  长按 返回" : "长按中键 关闭热点";
        break;
    }
    case PAGE_IMPORT: view_import(&view, subtitle); break;
    case PAGE_IMPORT_REVIEW: view_import_review(&view, subtitle_detail, row_times); break;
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

static TickType_t next_wait(movement_screen_t screen, int64_t now)
{
    if (screen != MOVEMENT_SCREEN_OFF) {
        return pdMS_TO_TICKS(200);
    }
    bool auto_wakeup = s_clock_ready && s_data.settings.enabled &&
                       s_data.birth.interval_mode == FEED_INTERVAL_AUTO_FORMULA && s_data.birth.birth_day;
    if (!s_alarm.armed && !auto_wakeup) {
        return portMAX_DELAY;
    }
    // The display can enter standby while the local clock keeps a monotonic deadline.
    int64_t deadline = INT64_MAX;
    if (s_alarm.armed) {
        deadline = s_clock.started_at_us + ((int64_t)s_alarm.due - s_clock.stamp) * 1000000;
        if (s_alarm_retry_at > deadline) {
            deadline = s_alarm_retry_at;
        }
    }
    if (auto_wakeup) {
        uint32_t next_day = next_birth_day(s_now);
        int64_t next_day_at = s_clock.started_at_us + ((int64_t)next_day - s_clock.stamp) * 1000000;
        if (next_day_at < deadline) {
            deadline = next_day_at;
        }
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
    bsp_display_backlight(85);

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
        TickType_t wait = next_wait(previous, at);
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
        if (atomic_exchange(&s_input_lost, false)) {
            xQueueReset(s_queue);
            idle = (movement_idle_t){.last_input_us = now};
            keys.repeat_at = 0;
            notify("请重试按键", now);
            dirty = true;
        } else if (got_key) {
            dirty |= handle_input_event(&keys, &idle, input, now);
        } else if (!s_attention && movement_idle_poll_home(&idle, now)) {
            return_home(now);
            dirty = true;
        } else if (keys.repeat_at && now >= keys.repeat_at) {
            if (s_attention || !repeat_field() || !(idle.pressed & (UINT32_C(1) << keys.repeat_button))) {
                keys.repeat_at = 0;
            } else {
                step_field(keys.repeat_button == BSP_BTN_UP ? 1 : -1, true);
                keys.repeat_at = now + 140000;
                dirty = true;
            }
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
                s_focus = 0;
                dirty = true;
            }
        }
        dirty |= expire_feedback(now);
        bool sound_error = feeding_sound_failed();
        dirty |= s_attention && sound_error != last_sound_error;
        last_sound_error = sound_error;

        movement_idle_update(&idle, now);
        if (idle.screen == MOVEMENT_SCREEN_OFF && s_page == PAGE_TRANSFER) {
            idle.screen = MOVEMENT_SCREEN_DIM;
        }
        if (idle.screen == MOVEMENT_SCREEN_OFF) {
            if (previous != MOVEMENT_SCREEN_OFF) {
                bsp_display_backlight(0);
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
        if (!waking && previous != idle.screen) {
            bsp_display_backlight(idle.screen == MOVEMENT_SCREEN_DIM ? 25 : 85);
        }
        bool home_tick = s_page == PAGE_HOME && rendered_at != s_now;
        bool age_tick = (s_page == PAGE_REFERENCE || s_page == PAGE_SETTINGS_GROUP) &&
                        rendered_at / 60 != s_now / 60;
        if (!(dirty || home_tick || age_tick || waking) || !bsp_lvgl_lock(50)) {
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
            bsp_display_backlight(idle.screen == MOVEMENT_SCREEN_DIM ? 25 : 85);
            waking = false;
        }
    }
}
