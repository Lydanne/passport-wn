#include "feeding_ui.h"
#include "feeding_trend_layout.h"

#include <stdio.h>
#include <string.h>

#include "lvgl.h"

LV_FONT_DECLARE(feeding_font_16);
LV_FONT_DECLARE(feeding_font_24);
LV_IMAGE_DECLARE(feeding_plum);

typedef struct {
    uint32_t paper, sheet, highlight, gold, bar, grid, accent, ink, muted;
    uint32_t home_timer, home_action, home_alarm;
    uint32_t unedited_mark, edited_mark;
} feeding_palette_t;

static const feeding_palette_t light_palette = {
    0xfffbef, 0xfffdfc, 0xffefa8, 0xffd324, 0xe6bf51, 0xe9ddb1, 0x78520c, 0x382334, 0x715664,
    0xfff3cc, 0xffdf6b, 0xffe494,
    0xb17c00, 0x287a46,
};
static const feeding_palette_t dark_palette = {
    0x1b1714, 0x272019, 0x483517, 0xffd324, 0xb78c41, 0x493c34, 0xffdb67, 0xfff3d0, 0xc9b7a6,
    0x332819, 0x554019, 0x594421,
    0xffd45e, 0x67d98d,
};
static const feeding_palette_t *s_palette;

#define paper (s_palette->paper)
#define sheet (s_palette->sheet)
#define highlight (s_palette->highlight)
#define gold (s_palette->gold)
#define bar (s_palette->bar)
#define grid (s_palette->grid)
#define accent (s_palette->accent)
#define ink (s_palette->ink)
#define muted (s_palette->muted)

static lv_obj_t *s_screen, *s_overlay;
static lv_font_t s_countdown_font;
enum { DIGIT_WIDTH = 31 };
typedef enum { HOME_NONE, HOME_REMINDER, HOME_RECORDS, HOME_STATUS } home_layout_t;
static home_layout_t s_home_layout;
static struct {
    lv_obj_t *current_time, *today_count, *birth_age, *date, *battery;
    lv_obj_t *reminder_card, *reminder_label, *reminder_time, *reminder_value, *reminder_detail;
    lv_obj_t *countdown, *seconds, *progress;
    lv_obj_t *last_time, *last_elapsed, *last_type, *last_amount, *amount_label;
    lv_obj_t *feedback, *action_card, *action, *record_keys, *key_labels[FEED_KEY_COUNT];
    lv_obj_t *shortcuts, *status_hint, *wait;
} s_home;
static struct {
    lv_obj_t *digits[2], *units[2], *divider;
} s_records_home;
static unsigned s_overlay_state;
static struct {
    lv_obj_t *values[2]; // Remaining time and volume while playing.
    unsigned focus;
    bool editing;
} s_noise;

const char *feeding_ui_type(unsigned type)
{
    static const char *const names[] = {"未填写", "母乳亲喂", "瓶喂母乳", "配方奶粉", "即饮配方奶", "同顿混合"};
    return names[type];
}

const char *feeding_ui_basis(unsigned basis)
{
    static const char *const names[] = {"待核对", "WHO 家庭指南", "CDC 美国常规", "中国食药监总局"};
    return names[basis];
}

void feeding_ui_time(char *buffer, size_t size, uint32_t stamp, bool include_date)
{
    movement_date_t date = movement_date_decode(stamp);
    if (include_date) {
        snprintf(buffer, size, "%02d/%02d %02d:%02d", date.month, date.day, date.hour, date.minute);
    } else {
        snprintf(buffer, size, "%02d:%02d", date.hour, date.minute);
    }
}

static lv_obj_t *block(lv_obj_t *parent, int x, int y, int w, int h, int radius, uint32_t color)
{
    lv_obj_t *item = lv_obj_create(parent);
    lv_obj_remove_style_all(item);
    lv_obj_remove_flag(item, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(item, x, y);
    lv_obj_set_size(item, w, h);
    lv_obj_set_style_radius(item, radius, 0);
    lv_obj_set_style_bg_color(item, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(item, LV_OPA_COVER, 0);
    return item;
}

static lv_obj_t *text_at(lv_obj_t *parent, int x, int y, int w, const lv_font_t *font,
                         uint32_t color, lv_text_align_t align, const char *value)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_width(label, w);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(label, align, 0);
    lv_label_set_text(label, value);
    return label;
}

static lv_obj_t *small(int x, int y, int w, uint32_t color, const char *value)
{
    return text_at(s_screen, x, y, w, &feeding_font_16, color, LV_TEXT_ALIGN_LEFT, value);
}

static lv_obj_t *center(int x, int y, int w, const lv_font_t *font, uint32_t color, const char *value)
{
    return text_at(s_screen, x, y, w, font, color, LV_TEXT_ALIGN_CENTER, value);
}

static bool reminder_controls_active(const feeding_view_t *view)
{
    return view->attention || view->alarm_prompt != FEED_ALARM_PROMPT_NONE;
}

static void footer(const feeding_view_t *view)
{
    // The ninth row ends at y=263. Reserve the last two lines for help and controls.
    const char *hint = view->settings_list ? view->subtitle : NULL;
    if (view->settings_list && view->subtitle_detail && view->row_count < FEED_UI_SETTINGS_PER_PAGE) {
        center(10, 246, 220, &feeding_font_16, muted, view->subtitle_detail);
    }
    center(10, 270, 220, &feeding_font_16, view->notice ? accent : muted,
           view->notice ? view->notice : hint ? hint : "");
    if (!reminder_controls_active(view)) {
        center(10, 294, 220, &feeding_font_16, ink, view->footer ? view->footer : "");
    }
}

static int label_width(const char *text, const lv_font_t *font)
{
    lv_point_t size;
    lv_text_get_size(&size, text, font, 0, 0, INT32_MAX, LV_TEXT_FLAG_NONE);
    return size.x;
}

// Shared by both trend pages and the paged record list. The right
// edge remains fixed as the selected type changes length.
static void filter_title(const feeding_view_t *view)
{
    block(s_screen, 18, 8, 19, 3, 1, gold);
    if (label_width(view->title, &feeding_font_24) > 100) {
        small(16, 19, 94, ink, view->title);
    } else {
        text_at(s_screen, 13, 13, 100, &feeding_font_24, ink, LV_TEXT_ALIGN_LEFT, view->title);
    }
    char label[40];
    snprintf(label, sizeof(label), "◀%s▶", view->filter);
    if (view->filter_focus) {
        block(s_screen, 113, 16, 114, 25, 6, highlight);
    }
    text_at(s_screen, 112, 19, 112, &feeding_font_16, view->filter_focus ? accent : muted,
            LV_TEXT_ALIGN_RIGHT, label);
}

static void title(const feeding_view_t *view)
{
    if (view->filter) {
        filter_title(view);
    } else {
        block(s_screen, 18, 13, 19, 3, 1, gold);
        text_at(s_screen, 17, 20, 206, &feeding_font_24, ink, LV_TEXT_ALIGN_LEFT, view->title);
        if (view->dirty) {
            int x = 17 + label_width(view->title, &feeding_font_24) + 7;
            block(s_screen, x, 30, 8, 8, 4, gold);
        }
    }
    if (!view->hints_below) {
        small(18, 54, 204, muted, view->subtitle ? view->subtitle : "");
        if (view->subtitle_detail) {
            small(18, 73, 204, muted, view->subtitle_detail);
        }
    }
    if (view->page_count) {
        char marker[24];
        snprintf(marker, sizeof(marker), "%u/%u", view->page_number, view->page_count);
        if (view->filter) {
            if (!view->notice) {
                text_at(s_screen, 141, 268, 82, &lv_font_montserrat_14, muted, LV_TEXT_ALIGN_RIGHT, marker);
            }
        } else {
            text_at(s_screen, 140, 28, 82, &feeding_font_16, muted, LV_TEXT_ALIGN_RIGHT, marker);
        }
    }
}

static bool countdown_glyph(const lv_font_t *font, lv_font_glyph_dsc_t *glyph,
                            uint32_t letter, uint32_t next)
{
    (void)next;
    bool found = lv_font_montserrat_48.get_glyph_dsc(font, glyph, letter, 0);
    if (found && letter >= '0' && letter <= '9') {
        // Fixed digit widths keep the clock still as the seconds change.
        glyph->ofs_x += (DIGIT_WIDTH - glyph->adv_w) / 2;
        glyph->adv_w = DIGIT_WIDTH;
    }
    return found;
}

static lv_obj_t *right_text(int x, int y, int w, uint32_t color)
{
    return text_at(s_screen, x, y, w, &feeding_font_16, color, LV_TEXT_ALIGN_RIGHT, "");
}

static void build_reminder_home(void)
{
    s_home.reminder_card = block(s_screen, 14, 55, 212, 102, 16, sheet);
    s_home.reminder_label = small(25, 65, 89, accent, "");
    s_home.reminder_time = right_text(115, 65, 100, ink);
    s_home.reminder_value = center(18, 89, 204, &feeding_font_24, ink, "");
    s_home.reminder_detail = center(18, 125, 204, &feeding_font_16, muted, "");
    s_home.countdown = text_at(s_screen, 26, 85, 143, &s_countdown_font, ink, LV_TEXT_ALIGN_RIGHT, "");
    s_home.seconds = text_at(s_screen, 172, 105, 47, &feeding_font_24, accent, LV_TEXT_ALIGN_LEFT, "");
    s_home.progress = lv_bar_create(s_screen);
    lv_obj_remove_style_all(s_home.progress);
    lv_obj_set_pos(s_home.progress, 27, 143);
    lv_obj_set_size(s_home.progress, 186, 4);
    lv_obj_set_style_radius(s_home.progress, 2, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_home.progress, lv_color_hex(grid), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_home.progress, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(s_home.progress, 2, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_home.progress, lv_color_hex(accent), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(s_home.progress, LV_OPA_COVER, LV_PART_INDICATOR);

    s_home.last_elapsed = small(18, 165, 115, ink, "");
    s_home.today_count = right_text(134, 165, 88, muted);
    s_home.last_time = small(18, 190, 104, muted, "");
    s_home.last_type = right_text(124, 190, 98, ink);
    s_home.amount_label = small(18, 213, 91, muted, "");
    s_home.last_amount = right_text(110, 213, 112, ink);
}

static void build_records_home(void)
{
    block(s_screen, 14, 55, 212, 176, 16, sheet);
    small(25, 69, 92, muted, "上次喂奶");
    s_home.last_type = right_text(119, 69, 96, ink);
    s_home.last_elapsed = center(16, 106, 208, &feeding_font_24, ink, "");
    for (unsigned i = 0; i < 2; ++i) {
        s_records_home.digits[i] = text_at(s_screen, 0, 93, 64, &s_countdown_font, ink, LV_TEXT_ALIGN_LEFT, "");
        s_records_home.units[i] = small(0, 119, 50, muted, "");
    }
    s_home.last_time = small(25, 155, 101, muted, "");
    s_home.today_count = right_text(127, 155, 88, muted);
    s_records_home.divider = block(s_screen, 25, 185, 190, 1, 0, grid);
    s_home.amount_label = small(25, 196, 80, muted, "");
    s_home.last_amount = right_text(106, 196, 109, ink);
}

static void build_home(home_layout_t layout)
{
    s_home.date = small(20, 9, 101, muted, "");
    s_home.current_time = small(20, 30, 88, ink, "");
    s_home.birth_age = right_text(108, 30, 112, ink);
    s_home.battery = text_at(s_screen, 141, 12, 79, &lv_font_montserrat_14, ink, LV_TEXT_ALIGN_RIGHT, "");
    if (layout == HOME_RECORDS) {
        build_records_home();
    } else if (layout == HOME_REMINDER) {
        build_reminder_home();
    } else {
        s_home.reminder_card = block(s_screen, 14, 60, 212, 154, 17, sheet);
        s_home.reminder_value = center(19, 88, 202, &feeding_font_24, ink, "");
        s_home.reminder_detail = center(15, 135, 210, &feeding_font_16, muted, "");
        s_home.status_hint = center(15, 162, 210, &feeding_font_16, muted, "");
    }
    s_home.action_card = block(s_screen, 12, 241, 216, 48, 11, highlight);
    s_home.action = center(14, 249, 212, &feeding_font_24, ink, "");
    s_home.feedback = center(14, 243, 212, &feeding_font_16, ink, "");
    s_home.wait = center(14, 264, 212, &feeding_font_16, muted, "");
    s_home.record_keys = block(s_screen, 12, 241, 216, 48, 11, highlight);
    static const char *const keys[] = {"上键", "OK键", "下键"};
    for (unsigned i = 0; i < FEED_KEY_COUNT; ++i) {
        int x = 72 * i;
        if (i) {
            block(s_home.record_keys, x, 8, 1, 32, 0, bar);
        }
        text_at(s_home.record_keys, x, 2, 72, &feeding_font_16, accent, LV_TEXT_ALIGN_CENTER, keys[i]);
        s_home.key_labels[i] = text_at(s_home.record_keys, x, 23, 72, &feeding_font_16, ink, LV_TEXT_ALIGN_CENTER, "");
    }
    s_home.shortcuts = center(10, 294, 220, &feeding_font_16, muted, "");
}

static void set_text(lv_obj_t *label, const char *value)
{
    if (strcmp(lv_label_get_text(label), value)) {
        lv_label_set_text(label, value);
    }
}

static void set_background(lv_obj_t *item, uint32_t color)
{
    lv_color_t target = lv_color_hex(color);
    if (!lv_color_eq(lv_obj_get_style_bg_color(item, LV_PART_MAIN), target)) {
        lv_obj_set_style_bg_color(item, target, LV_PART_MAIN);
    }
}

static void home_timestamp(char *buffer, size_t size, uint32_t stamp, const feeding_view_t *view)
{
    static const char *const nearby[] = {"昨天", "今天", "明天"};
    int days = (int)(stamp / MOVEMENT_DAY) - (int)(view->now / MOVEMENT_DAY);
    if (view->clock_ready && days >= -1 && days <= 1) {
        movement_date_t time = movement_date_decode(stamp);
        snprintf(buffer, size, "%s %02d:%02d", nearby[days + 1], time.hour, time.minute);
    } else {
        feeding_ui_time(buffer, size, stamp, true);
    }
}

static void draw_home_header(const feeding_view_t *view)
{
    char date[32] = "时间待确认", clock[16] = "--:--", battery[16] = "", age[48] = "";
    feeding_age_t baby = view->birth_age;
    if (baby.known) {
        if (baby.days > 30) {
            snprintf(age, sizeof(age), "%u个月%u天", baby.months, baby.days_in_current_month);
        } else if (!baby.time_known) {
            snprintf(age, sizeof(age), "%u日龄", baby.days);
        } else if (baby.days) {
            snprintf(age, sizeof(age), "%u天%u小时", baby.days, baby.minutes / 60 % 24);
        } else {
            snprintf(age, sizeof(age), "%u小时%u分", baby.minutes / 60, baby.minutes % 60);
        }
    }
    if (view->clock_ready) {
        movement_date_t now = movement_date_decode(view->now);
        snprintf(date, sizeof(date), "%d月%d日", now.month, now.day);
        feeding_ui_time(clock, sizeof(clock), view->now, false);
    }
    if (view->battery >= 0 && view->battery <= 100) {
        static const char *const levels[] = {
            LV_SYMBOL_BATTERY_EMPTY, LV_SYMBOL_BATTERY_1, LV_SYMBOL_BATTERY_2,
            LV_SYMBOL_BATTERY_3, LV_SYMBOL_BATTERY_FULL,
        };
        unsigned level = view->battery <= 5 ? 0 : (view->battery + 24) / 25;
        snprintf(battery, sizeof(battery), "%s  %d%%", levels[level], view->battery);
    }
    set_text(s_home.current_time, clock);
    set_text(s_home.birth_age, age);
    set_text(s_home.date, date);
    set_text(s_home.battery, battery);
}

static void draw_home_status(const feeding_view_t *view)
{
    const char *title = "记下第一笔", *detail = "短按上键、OK键或下键";
    const char *hint = "";
    char saved[40];
    if (!view->storage_ready) {
        title = "存储不可用";
        detail = "暂时无法保存记录";
    } else if (!view->clock_ready) {
        title = "请先校时";
        detail = "校时后即可记录";
        if (view->has_latest) {
            char time[20];
            feeding_ui_time(time, sizeof(time), view->latest, true);
            snprintf(saved, sizeof(saved), "上次 %s", time);
            hint = saved;
        }
    } else if (view->future_only) {
        title = "请核对时间";
        detail = "已有记录晚于当前时间";
        hint = "长按OK键进入菜单";
    } else if (!view->reminders_off) {
        hint = view->interval_hint ? view->interval_hint : "记录后开始提醒倒计时";
    }
    set_background(s_home.reminder_card, view->reminders_off ? sheet : s_palette->home_timer);
    set_text(s_home.reminder_value, title);
    set_text(s_home.reminder_detail, detail);
    set_text(s_home.status_hint, hint);
}

static void draw_home_reminder(const feeding_view_t *view)
{
    char countdown[48] = "", seconds[8] = "", time[20] = "";
    const char *label = "下次提醒", *value = "暂未安排", *detail = "记一笔后安排";
    uint32_t card = sheet;
    bool show_progress = false;
    if (view->due) {
        home_timestamp(time, sizeof(time), view->due, view);
    }
    if (view->attention) {
        label = "本次提醒";
        value = "提醒时间到了";
        detail = view->sound_failed ? "声音播放失败" : view->alarm_muted ? "静音提醒" : "";
        card = s_palette->home_alarm;
    } else if (view->alarm == FEED_ALARM_WAITING) {
        label = "距下次提醒";
        detail = "";
        uint32_t left = view->due - view->now;
        if (left >= MOVEMENT_DAY) {
            snprintf(countdown, sizeof(countdown), "%u 天 %02u:%02u", (unsigned)(left / MOVEMENT_DAY),
                     (unsigned)(left / MOVEMENT_HOUR % 24), (unsigned)(left / 60 % 60));
            value = countdown;
        } else {
            snprintf(countdown, sizeof(countdown), "%02u:%02u", (unsigned)(left / MOVEMENT_HOUR),
                     (unsigned)(left / 60 % 60));
            snprintf(seconds, sizeof(seconds), ":%02u", (unsigned)(left % 60));
        }
        show_progress = view->has_latest && view->latest <= view->now;
        if (show_progress) {
            uint64_t elapsed = view->now - view->latest;
            lv_bar_set_value(s_home.progress, elapsed * 100 / (view->due - view->latest), LV_ANIM_OFF);
        }
        card = s_palette->home_timer;
    } else if (view->alarm == FEED_ALARM_SETTLED) {
        label = "本次提醒";
        value = "提醒已处理";
        detail = "不会重复响铃";
    } else if (view->alarm == FEED_ALARM_DUE || view->alarm == FEED_ALARM_FIRE) {
        label = view->alarm_confirmed ? "提醒已确认" : "本次提醒";
        unsigned late = (view->now - view->due) / 60;
        if (late >= 1440) {
            snprintf(countdown, sizeof(countdown), "已过 %u 天", late / 1440);
        } else if (late >= 60) {
            snprintf(countdown, sizeof(countdown), "已过 %u 小时 %u 分", late / 60, late % 60);
        } else if (late) {
            snprintf(countdown, sizeof(countdown), "已过 %u 分钟", late);
        }
        value = late ? countdown : "已到提醒时间";
        detail = view->interval_hint ? "下一笔无提醒 · 可设备用" : "暂无新记录";
    } else if (view->interval_hint) {
        value = "提醒暂停";
        detail = view->interval_hint;
    }
    bool show_clock = seconds[0] != '\0';
    lv_obj_set_flag(s_home.countdown, LV_OBJ_FLAG_HIDDEN, !show_clock);
    lv_obj_set_flag(s_home.seconds, LV_OBJ_FLAG_HIDDEN, !show_clock);
    lv_obj_set_flag(s_home.reminder_value, LV_OBJ_FLAG_HIDDEN, show_clock);
    lv_obj_set_flag(s_home.progress, LV_OBJ_FLAG_HIDDEN, !show_progress);
    if (show_clock) {
        set_text(s_home.countdown, countdown);
        set_text(s_home.seconds, seconds);
    } else {
        lv_obj_set_y(s_home.reminder_value, *detail ? 89 : 96);
        set_text(s_home.reminder_value, value);
    }
    set_background(s_home.reminder_card, card);
    set_text(s_home.reminder_label, label);
    set_text(s_home.reminder_time, time);
    set_text(s_home.reminder_detail, detail);
}

// The digit font has a fixed advance. Keep units on the same baseline without
// rebuilding labels as minutes change. Longer day counts use the compact text.
static void draw_elapsed(feeding_elapsed_t elapsed, bool large, bool show_amount)
{
    char text[48] = "";
    bool split = large && elapsed.major && elapsed.major < 1000;
    if (!elapsed.unit) {
        snprintf(text, sizeof(text), "首次提醒");
    } else if (!split) {
        if (elapsed.minor) {
            snprintf(text, sizeof(text), "%u小时%u分前", elapsed.major, elapsed.minor);
        } else if (elapsed.major) {
            snprintf(text, sizeof(text), "%u%s", elapsed.major, elapsed.unit);
        } else {
            snprintf(text, sizeof(text), "%s", elapsed.unit);
        }
    }
    set_text(s_home.last_elapsed, text);
    if (!large) {
        return;
    }
    int y = show_amount ? 93 : 111;
    lv_obj_set_y(s_home.last_elapsed, y + 12);
    bool paired = split && elapsed.minor;
    for (unsigned i = 0; i < 2; ++i) {
        bool hide = i == 0 ? !split : !paired;
        lv_obj_set_flag(s_records_home.digits[i], LV_OBJ_FLAG_HIDDEN, hide);
        lv_obj_set_flag(s_records_home.units[i], LV_OBJ_FLAG_HIDDEN, hide);
    }
    if (!split) {
        return;
    }
    char digits[2][12];
    snprintf(digits[0], sizeof(digits[0]), "%u", elapsed.major);
    snprintf(digits[1], sizeof(digits[1]), "%u", elapsed.minor);
    const char *units[] = {elapsed.unit, "分前"};
    int digit_widths[2], widths[2], total = paired ? 5 : 0;
    unsigned count = paired ? 2 : 1;
    for (unsigned i = 0; i < count; ++i) {
        lv_point_t size;
        lv_text_get_size(&size, units[i], &feeding_font_16, 0, 0, INT32_MAX, LV_TEXT_FLAG_NONE);
        digit_widths[i] = (int)strlen(digits[i]) * DIGIT_WIDTH;
        widths[i] = digit_widths[i] + 4 + size.x;
        total += widths[i];
    }
    int x = (240 - total) / 2;
    for (unsigned i = 0; i < count; ++i) {
        lv_obj_set_pos(s_records_home.digits[i], x, y);
        lv_obj_set_width(s_records_home.digits[i], digit_widths[i] + 1);
        set_text(s_records_home.digits[i], digits[i]);
        lv_obj_set_pos(s_records_home.units[i], x + digit_widths[i] + 4, y + 26);
        set_text(s_records_home.units[i], units[i]);
        x += widths[i] + 5;
    }
}

static void draw_last_feed(const feeding_view_t *view, bool records)
{
    char time[20] = "", today[24], amount[32] = "";
    if (view->has_latest) {
        if (!records && view->latest / MOVEMENT_DAY == view->now / MOVEMENT_DAY) {
            snprintf(time, sizeof(time), "上次 %02u:%02u", (unsigned)(view->latest % MOVEMENT_DAY / MOVEMENT_HOUR),
                     (unsigned)(view->latest / 60 % 60));
        } else {
            home_timestamp(time, sizeof(time), view->latest, view);
        }
    }
    snprintf(today, sizeof(today), view->today_count < 100 ? "今日 %u 次" : "今日%u次", view->today_count);
    set_text(s_home.today_count, today);
    set_text(s_home.last_time, time);
    const char *type = view->latest_type == FEED_TYPE_UNKNOWN ? "方式未填" : feeding_ui_type(view->latest_type);
    set_text(s_home.last_type, view->has_latest ? type : "");
    set_text(s_home.amount_label, !view->show_amount ? "" : view->amount_prefilled ? "奶量待确认" : "奶量");
    if (view->latest_ml) {
        snprintf(amount, sizeof(amount), "%s %u mL", view->latest_amount_source, view->latest_ml);
    } else if (view->show_amount) {
        snprintf(amount, sizeof(amount), "未填写");
    }
    set_text(s_home.last_amount, amount);
    if (records) {
        lv_obj_set_flag(s_records_home.divider, LV_OBJ_FLAG_HIDDEN, !view->show_amount);
        lv_obj_set_y(s_home.today_count, view->show_amount ? 155 : 190);
        lv_obj_set_y(s_home.last_time, view->show_amount ? 155 : 190);
    } else {
        lv_obj_set_y(s_home.today_count, view->show_amount ? 165 : 172);
        lv_obj_set_y(s_home.last_elapsed, view->show_amount ? 165 : 172);
        lv_obj_set_y(s_home.last_time, view->show_amount ? 190 : 201);
        lv_obj_set_y(s_home.last_type, view->show_amount ? 190 : 201);
    }
    draw_elapsed(view->elapsed, records, view->show_amount);
}

static void draw_home(const feeding_view_t *view, home_layout_t layout)
{
    draw_home_header(view);
    if (layout == HOME_STATUS) {
        draw_home_status(view);
    } else {
        if (layout == HOME_REMINDER) {
            draw_home_reminder(view);
        }
        draw_last_feed(view, layout == HOME_RECORDS);
    }

    const char *action = "", *feedback = "", *shortcut = "长按 ↑七日 OK键菜单 ↓今日";
    char wait[64] = "";
    if (view->attention) {
        bool silent = view->sound_failed || view->alarm_muted;
        action = silent ? "OK键 确认" : "OK键 停铃";
        shortcut = silent ? "只确认，不新增记录" : "本次按键只停铃";
    } else if (!view->storage_ready) {
        action = "暂不可记录";
    } else if (!view->clock_ready) {
        action = "OK键 校时";
        shortcut = "长按OK键打开菜单";
    } else if (view->record_wait) {
        feedback = view->notice ? view->notice : "防误记录中";
        if (view->review_key) {
            snprintf(wait, sizeof(wait), "%s看明细 · %u秒后可记", view->review_key, view->record_wait);
        } else {
            snprintf(wait, sizeof(wait), "%u 秒后可再记", view->record_wait);
        }
    }
    if (view->notice && !view->attention && !*wait) {
        shortcut = view->notice;
    }
    bool keys = !*action && !*wait;
    set_background(s_home.action_card, *action ? s_palette->home_action : highlight);
    set_text(s_home.action, action);
    set_text(s_home.feedback, feedback);
    set_text(s_home.wait, wait);
    set_text(s_home.shortcuts, view->alarm_prompt == FEED_ALARM_PROMPT_NONE ? shortcut : "");
    lv_obj_set_flag(s_home.record_keys, LV_OBJ_FLAG_HIDDEN, !keys);
    if (keys) {
        static const char *const labels[] = {"记一笔", "母乳亲喂", "瓶喂母乳", "配方奶粉", "即饮配方", "同顿混合"};
        for (unsigned i = 0; i < FEED_KEY_COUNT; ++i) {
            set_text(s_home.key_labels[i], labels[view->record_types[i]]);
        }
    }
}

static void draw_list(const feeding_view_t *view, lv_obj_t **live_values)
{
    title(view);
    enum { text_left = 23, text_right = 219, value_gap = 8 };
    const bool compact = view->settings_list || view->row_count > 4 || view->page_count > 1;
    // History is already sliced into six records. Options keep a global focus across pages.
    unsigned per_page = feeding_ui_page_size(view);
    unsigned first = view->focus < view->row_count ? view->focus / per_page * per_page : 0;
    unsigned visible = LV_MIN(view->row_count - first, per_page);
    int row_height = compact ? 26 : 40;
    int row_step = row_height + (compact ? 3 : 5);
    int top = view->subtitle_detail ? 94 : compact ? 78 : 82;
    if (view->settings_list) {
        top = 50;
        row_step = 24;
        row_height = 22;
    } else if (view->hints_below && visible) {
        // Leave two lines for hints, then the notification and key guide at y=270 and 294.
        top = 55;
        row_step = LV_MIN(44, 168 / (int)LV_MIN(view->row_count, per_page));
        row_height = row_step - (compact ? 2 : 4);
    }
    const int line_height = lv_font_get_line_height(&feeding_font_16);
    for (unsigned row = 0; row < visible; ++row) {
        unsigned index = first + row;
        const feeding_ui_row_t *entry = &view->rows[index];
        int y = top + row_step * row;
        int text_y = y + (row_height - line_height) / 2;
        int x = text_left;
        bool active = index == view->focus;
        block(s_screen, 13, y, 214, row_height, compact ? 7 : 10, active ? highlight : sheet);
        if (entry->status != FEED_ROW_NO_STATUS) {
            uint32_t color = entry->status == FEED_ROW_EDITED ? s_palette->edited_mark : s_palette->unedited_mark;
            lv_obj_t *dot = block(s_screen, 17, y + (row_height - 8) / 2, 8, 8, 4, color);
            if (entry->needs_review) {
                lv_obj_set_style_bg_opa(dot, LV_OPA_TRANSP, 0);
                lv_obj_set_style_border_color(dot, lv_color_hex(color), 0);
                lv_obj_set_style_border_width(dot, 2, 0);
            }
            x += 6;
        } else if (active && view->editing) {
            block(s_screen, 17, text_y, 3, line_height, 2, gold);
        }
        int name_width = text_right - x;
        if (entry->value[0]) {
            lv_point_t name_size;
            lv_text_get_size(&name_size, entry->name, &feeding_font_16, 0, 0, INT32_MAX, LV_TEXT_FLAG_NONE);
            name_width = LV_MIN(name_size.x + 2, name_width - value_gap - 1);
            int value_x = x + name_width + value_gap;
            lv_obj_t *value = text_at(s_screen, value_x, text_y, text_right - value_x, &feeding_font_16,
                                      active ? accent : muted, LV_TEXT_ALIGN_RIGHT, entry->value);
            lv_obj_set_height(value, line_height);
            if (live_values) {
                live_values[index] = value;
            }
        }
        lv_obj_set_height(small(x, text_y, name_width, ink, entry->name), line_height);
    }
    if (!view->settings_list && view->hints_below && view->subtitle) {
        int hint_y = top + row_step * (int)visible + 5;
        small(18, hint_y, 204, muted, view->subtitle);
        if (view->subtitle_detail) {
            small(18, hint_y + 20, 204, muted, view->subtitle_detail);
        }
    }
    footer(view);
}

static uint32_t count_mark_color(void)
{
    return s_palette == &dark_palette ? 0xc6bdb6 : 0x847b78;
}

static void trend_header(const feeding_view_t *view)
{
    const feeding_trend_t *t = view->trend;
    const feeding_series_t *a = &t->actual;
    bool week = view->kind == FEED_UI_WEEK;
    char range[48], count[24], amount[24], prior[48], delta[24] = "";
    filter_title(view);
    const char *left = t->volume ? "已确认" : "次数";
    if (week) {
        int first = LV_MAX(view->week_end - 6, 0);
        movement_date_t start = movement_date_decode((uint32_t)first * MOVEMENT_DAY);
        movement_date_t end = movement_date_decode((uint32_t)view->week_last_day * MOVEMENT_DAY);
        snprintf(range, sizeof(range), "%02d/%02d - %02d/%02d", start.month, start.day, end.month, end.day);
        left = range;
    } else if (!t->current) {
        snprintf(range, sizeof(range), "%.10s", view->subtitle);
        left = range;
    }
    const char *right = t->volume ? "次数" : "已确认量";
    text_at(s_screen, 136, 43, 88, &feeding_font_16, muted, LV_TEXT_ALIGN_RIGHT, right);
    snprintf(count, sizeof(count), "%u 次", a->count);
    if (a->measured) {
        snprintf(amount, sizeof(amount), "%u mL", a->ml);
    } else {
        snprintf(amount, sizeof(amount), "-- mL");
    }
    int split = t->volume ? 141 : 102;
    const char *primary = t->volume ? amount : count;
    const char *secondary = t->volume ? count : amount;
    const lv_font_t *large = &feeding_font_24;
    const lv_font_t *normal = &feeding_font_16;
    const lv_font_t *delta_font = normal;
    int delta_x = 0, delta_y = 68, prior_right = 224;
    bool fit_left = label_width(primary, large) <= split - 20;
    if (t->comparable || (!week && t->counts_comparable)) {
        bool volume = t->volume && t->comparable;
        unsigned current = volume ? a->ml : a->count;
        unsigned previous = volume ? t->previous.ml : t->previous.count;
        const char *unit = volume ? "mL" : "次";
        const char *when = week ? "前七日同期" : t->current ? "昨日此时" : "前一日";
        if (current) {
            if (current == previous) {
                snprintf(delta, sizeof(delta), "持平");
            } else {
                snprintf(delta, sizeof(delta), "%+d%s%s", (int)current - (int)previous, week ? " " : "", unit);
            }
        }
        // Keep the daily volume change next to the value it describes.
        // Reserve space for the count before moving the divider.
        if (!week && volume && current && current != previous) {
            int limit = 220 - label_width(secondary, normal);
            for (int compact = 0; compact <= 1; ++compact) {
                delta_font = compact ? &lv_font_montserrat_12 : &lv_font_montserrat_14;
                int x = 16 + label_width(primary, compact ? normal : large) + 5;
                int required = x + label_width(delta, delta_font) + 4;
                if (required <= limit) {
                    delta_x = x;
                    fit_left = !compact;
                    split = LV_MAX(split, required);
                    break;
                }
            }
        }
        // Anchor the previous day's count to the same right edge as today's.
        if (!week) {
            char prior_count[24];
            snprintf(prior_count, sizeof(prior_count), "%u 次", t->previous.count);
            int w = label_width(prior_count, normal);
            text_at(s_screen, 224 - w, 89, w, normal, muted, LV_TEXT_ALIGN_RIGHT, prior_count);
            prior_right -= w + 10;
        }
        if (!delta_x && delta[0]) {
            prior_right -= label_width(delta, delta_font);
        }
        int available = prior_right - 16 - 6;
        if (week) {
            snprintf(prior, sizeof(prior), "%s %u %s", when, previous, unit);
            if (label_width(prior, normal) > available) {
                snprintf(prior, sizeof(prior), "%s %u", when, previous);
            }
            if (label_width(prior, normal) > available) {
                snprintf(prior, sizeof(prior), "同期 %u", previous);
            }
        } else if (t->previous.measured) {
            snprintf(prior, sizeof(prior), "%s %umL", when, t->previous.ml);
            if (label_width(prior, normal) > available) {
                snprintf(prior, sizeof(prior), "%s %umL", t->current ? "昨日" : "前一日", t->previous.ml);
            }
            // If both rows are full, place the change beside the metric
            // heading. Its unit is already shown in the value below.
            if (label_width(prior, normal) > available && !delta_x && delta[0]) {
                prior_right += label_width(delta, delta_font);
                delta_y = 45;
                delta_font = &lv_font_montserrat_12;
                snprintf(delta, sizeof(delta), "%+d", (int)current - (int)previous);
                if (!t->current && label_width(left, normal) + label_width(delta, delta_font) +
                                   label_width(right, normal) > 198) {
                    left = range + 5; // MM/DD
                }
                delta_x = 16 + label_width(left, normal) + 5;
            }
        } else {
            snprintf(prior, sizeof(prior), "%s", when);
        }
    } else if (!week && t->current) {
        snprintf(prior, sizeof(prior), "昨日此时暂无记录");
    } else {
        snprintf(prior, sizeof(prior), "%s", week && a->days < 6 ? "七日记录不全" : "暂无同期数据");
    }
    small(16, 43, 120, muted, left);
    block(s_screen, split, 63, 1, 23, 0, grid);
    bool fit_right = label_width(secondary, large) <= 220 - split;
    text_at(s_screen, 16, fit_left ? 60 : 65, split - 20, fit_left ? large : normal, ink,
            LV_TEXT_ALIGN_LEFT, primary);
    text_at(s_screen, split + 4, fit_right ? 60 : 65, 220 - split, fit_right ? large : normal, ink,
            LV_TEXT_ALIGN_RIGHT, secondary);
    small(16, 89, prior_right - 18, muted, prior);
    if (delta[0]) {
        uint32_t yellow = s_palette == &dark_palette ? gold : 0xc28b00;
        text_at(s_screen, delta_x ? delta_x : prior_right, delta_x ? delta_y : 89,
                label_width(delta, delta_font), delta_font, delta_font == normal ? accent : yellow,
                LV_TEXT_ALIGN_LEFT, delta);
    }
}

// LVGL retains the point arrays until the chart is destroyed. The screen
// is cleaned before these arrays are reused, under the same LVGL lock.
enum { PLOT_TOP = 130, PLOT_BASE = 182, BAR_BASE = 215 };
static lv_point_precise_t s_steps[2][FEED_TREND_SAMPLES * 2 + 2];

static int trend_y(unsigned value, unsigned maximum)
{
    return PLOT_BASE - (int)(value * (PLOT_BASE - PLOT_TOP) / maximum);
}

static uint32_t prior_color(void)
{
    return s_palette == &dark_palette ? 0x958985 : 0xb5acaa;
}

static void draw_steps(const feeding_trend_t *t, bool previous, int x, int width, int stop, unsigned maximum)
{
    const feeding_series_t *series = previous ? &t->previous : &t->actual;
    if (!series->total) {
        return;
    }
    lv_point_precise_t *points = s_steps[previous];
    unsigned n = 0, total = 0;
    int y = PLOT_BASE;
    points[n++] = (lv_point_precise_t){x, y};
    for (unsigned i = 0; i < t->samples; ++i) {
        if (!series->increments[i]) {
            continue;
        }
        int px = x + (int)((2 * i + 1) * width / (2 * t->samples));
        px = LV_MIN(px, stop);
        points[n++] = (lv_point_precise_t){px, y};
        total += series->increments[i];
        y = trend_y(total, maximum);
        points[n++] = (lv_point_precise_t){px, y};
    }
    points[n++] = (lv_point_precise_t){stop, y};
    lv_obj_t *line = lv_line_create(s_screen);
    lv_obj_remove_style_all(line);
    lv_obj_set_pos(line, 0, 0);
    lv_obj_set_size(line, 240, PLOT_BASE + 2);
    uint32_t color = previous ? prior_color() : 0xf4b400;
    lv_obj_set_style_line_color(line, lv_color_hex(color), 0);
    lv_obj_set_style_line_width(line, 2, 0);
    lv_line_set_points(line, points, n);
}

static void plot_label(int x, int y, int w, const char *value, uint32_t color)
{
    block(s_screen, x - 1, y, w + 2, 14, 2, sheet);
    center(x, y, w, &lv_font_montserrat_12, color, value);
}

static void plot_points(const feeding_trend_t *t, int x, int end, int stop, unsigned maximum, unsigned projection)
{
    const lv_font_t *font = &lv_font_montserrat_12;
    unsigned current = t->actual.total;
    int y = trend_y(current, maximum);
    char value[16];
    int right = 223;
    if (maximum > current) {
        bool predicted = projection > (t->comparable ? t->previous.total : 0);
        snprintf(value, sizeof(value), "%s%u", predicted ? "~" : "", maximum);
        int w = label_width(value, font);
        right = LV_MAX(17, (predicted ? end : stop) - w);
        plot_label(right, PLOT_TOP - 16, w, value, predicted ? accent : muted);
        right -= 4;
    }
    snprintf(value, sizeof(value), "%u", current);
    int w = label_width(value, font);
    int left = LV_CLAMP(17, stop - w / 2, 223 - w);
    int top = y - 18;
    if (left + w > right && top < 130) {
        if (right >= w + 17) {
            left = right - w;
        } else {
            top = 131;
        }
    }
    if (current) {
        plot_label(left, top, w, value, accent);
        block(s_screen, stop - 3, y - 3, 7, 7, 4, 0xd89300);
    }
    int low_y = PLOT_BASE - 16;
    if (current && left < x + 12 && top > low_y - 14) {
        low_y = top - 15;
    }
    plot_label(x - 4, low_y, 10, "0", muted);
}

static void draw_hour_bar(int cx, feeding_bar_t levels)
{
    // A thin guide anchors a higher previous count to its hour.
    if (levels.mark > levels.fill) {
        block(s_screen, cx, BAR_BASE - levels.mark, 1, levels.mark - levels.fill, 0, prior_color());
    }
    if (levels.fill) {
        block(s_screen, cx - 2, BAR_BASE - levels.fill, 5, levels.fill, 1, bar);
    }
    if (levels.mark) {
        block(s_screen, cx - 3, BAR_BASE - levels.mark - 1, 7, 2, 1, count_mark_color());
    }
}

static void trend_plot(const feeding_view_t *view)
{
    const feeding_trend_t *t = view->trend;
    bool week = view->kind == FEED_UI_WEEK;
    bool compare = !week && t->counts_comparable;
    int width = week ? 196 : 192;
    int x = (240 - width) / 2;
    int end = x + width;
    int stop = x + (int)(t->elapsed * width / t->duration);
    unsigned projection = (t->lower + t->upper + 1) / 2;
    unsigned maximum = LV_MAX(t->actual.total, projection);
    if (t->comparable) {
        maximum = LV_MAX(maximum, t->previous.total);
    }
    int step = width / (int)t->bins;
    unsigned peak = week ? 1 : FEED_HOURLY_MIN_SCALE;
    for (unsigned i = 0; i < t->bins; ++i) {
        peak = LV_MAX(peak, t->bars[i]);
        if (compare) {
            peak = LV_MAX(peak, t->previous_bars[i]);
        }
    }
    block(s_screen, 11, 111, 218, 128, 12, sheet);
    block(s_screen, x, PLOT_BASE, width, 1, 0, grid);
    if (maximum) {
        if (t->comparable) {
            draw_steps(t, true, x, width, stop, maximum);
        }
        draw_steps(t, false, x, width, stop, maximum);
        if (t->estimate == FEED_EST_READY && end > stop) {
            int y = trend_y(t->actual.total, maximum);
            int rise = y - trend_y(projection, maximum);
            for (int dx = 3; dx < end - stop; dx += 8) {
                int py = y - rise * dx / (end - stop);
                block(s_screen, stop + dx, py - 1, LV_MIN(4, end - stop - dx), 2, 1, 0xd89300);
            }
        }
        plot_points(t, x, end, stop, maximum, projection);
    } else {
        center(16, 138, 208, &feeding_font_16, muted, t->actual.count ? "暂无已确认奶量" : "暂无记录");
    }
    block(s_screen, x, BAR_BASE, width, 1, 0, grid);
    for (unsigned i = 0; i < t->bins; ++i) {
        int cx = x + i * step + step / 2;
        if (!week) {
            unsigned previous = compare ? t->previous_bars[i] : 0;
            draw_hour_bar(cx, feeding_bar(t->bars[i], previous, peak));
            continue;
        }
        int day = view->week_end - 6 + (int)i;
        if (day < 0 || day > view->week_last_day) {
            continue;
        }
        bool active = i == view->focus && !view->filter_focus;
        int h = feeding_bar_height(t->bars[i], peak);
        if (h) {
            block(s_screen, cx - 6, BAR_BASE - h, 12, h, 2, active ? 0xf1b300 : bar);
        }
        if (active) {
            block(s_screen, cx - 12, 217, 24, 19, 6, highlight);
        }
        char label[8];
        snprintf(label, sizeof(label), "%02d", movement_date_decode((uint32_t)day * MOVEMENT_DAY).day);
        center(cx - 13, 218, 26, &lv_font_montserrat_14, active ? ink : muted, label);
    }
    if (!week) {
        for (int hour = 0; hour <= 24; hour += 6) {
            char label[8];
            snprintf(label, sizeof(label), "%02d", hour);
            center(x + hour * step - 11, 218, 22, &lv_font_montserrat_14, muted, label);
        }
    }
}

static void feed_times(char *text, size_t size, const feeding_hours_t *hours)
{
    char first[12], last[12];
    feeding_ui_time(first, sizeof(first), hours->first, false);
    feeding_ui_time(last, sizeof(last), hours->last, false);
    snprintf(text, size, "首次 %s  末次 %s", first, last);
}

static void draw_trend(const feeding_view_t *view)
{
    if (!view->trend) {
        title(view);
        footer(view);
        return;
    }
    trend_header(view);
    trend_plot(view);
    const feeding_trend_t *t = view->trend;
    const feeding_series_t *a = &t->actual;
    bool week = view->kind == FEED_UI_WEEK;
    if (!week && !a->count && !t->counts_comparable && t->estimate != FEED_EST_READY) {
        block(s_screen, 20, 245, 5, 12, 1, bar);
        small(34, 242, 86, ink, t->current ? "今日次数" : "当日次数");
        block(s_screen, 125, 250, 10, 2, 1, count_mark_color());
        small(142, 242, 86, ink, t->current ? "昨日同期" : "前一日");
        if (!view->notice) {
            small(16, 263, 208, muted, "每小时对比同类记录");
        }
        footer(view);
        return;
    }
    char forecast[64], detail[64];
    const char *unit = t->volume ? "mL" : "次";
    switch (t->estimate) {
    case FEED_EST_READY:
        if (t->lower == t->upper) {
            snprintf(forecast, sizeof(forecast), "预计 %u %s", t->lower, unit);
        } else {
            snprintf(forecast, sizeof(forecast), "预计 %u-%u %s", t->lower, t->upper, unit);
        }
        break;
    case FEED_EST_GAPS: snprintf(forecast, sizeof(forecast), "记录不全，暂不预测"); break;
    case FEED_EST_COUNTS_ONLY: snprintf(forecast, sizeof(forecast), "可切换次数查看预测"); break;
    case FEED_EST_CHECK: snprintf(forecast, sizeof(forecast), "核对记录后再预测"); break;
    case FEED_EST_SPARSE:
        snprintf(forecast, sizeof(forecast), "预测样本 %u/%u 天", t->usable_days, FEED_TREND_MIN_DAYS);
        break;
    default:
        if (a->pending_ml && (week || a->measured)) {
            snprintf(forecast, sizeof(forecast), "待确认 %u mL", a->pending_ml);
        } else if (week) {
            snprintf(forecast, sizeof(forecast), "有记录 %u 天", a->days);
        } else if (view->hours.total) {
            feed_times(forecast, sizeof(forecast), &view->hours);
        } else {
            snprintf(forecast, sizeof(forecast), "长按上下键切换日期");
        }
    }
    if (week) {
        const feeding_day_t *day = &view->week[view->focus];
        unsigned date = movement_date_decode((view->week_end + view->focus - 6) * MOVEMENT_DAY).day;
        if (day->confirmed_ml) {
            snprintf(detail, sizeof(detail), "%02u日 %u次  %u mL", date, day->count, day->confirmed_ml);
        } else {
            snprintf(detail, sizeof(detail), "%02u日 %u次  %s", date, day->count,
                     day->pending_ml ? "奶量待确认" : "暂无奶量");
        }
    } else if (t->current && a->pending_ml) {
        snprintf(detail, sizeof(detail), "待确认 %u mL", a->pending_ml);
    } else if (a->measured) {
        snprintf(detail, sizeof(detail), "次均 %u mL · 已确认%u笔",
                 (a->ml + a->measured / 2) / a->measured, a->measured);
    } else if (a->pending_ml) {
        snprintf(detail, sizeof(detail), "待确认 %u mL", a->pending_ml);
    } else if (t->current && a->count && !t->volume && a->count == view->hours.total) {
        feed_times(detail, sizeof(detail), &view->hours);
    } else if (a->missing) {
        snprintf(detail, sizeof(detail), "未填奶量 %u 笔", a->missing);
    } else {
        snprintf(detail, sizeof(detail), "%s", t->current ? "今日暂无记录" : "当日暂无记录");
    }
    if (label_width(forecast, &feeding_font_16) > 208 && t->estimate == FEED_EST_READY) {
        snprintf(forecast, sizeof(forecast), "约 %u-%u", t->lower, t->upper);
    }
    if (!week && a->measured && label_width(detail, &feeding_font_16) > 208) {
        snprintf(detail, sizeof(detail), "次均 %u mL · %u笔", (a->ml + a->measured / 2) / a->measured, a->measured);
    }
    small(16, 242, 208, ink, forecast);
    if (!view->notice) {
        small(16, 263, 208, muted, detail);
    }
    footer(view);
}

typedef struct {
    const char *scope, *frequency, *amount, *basis;
} guide_copy_t;

static const guide_copy_t guide_copy[] = {
    [FEED_GUIDE_UNSET] =
        {"先填写出生时间和喂养方式", "按宝宝的饥饱信号喂", NULL, "CDC 饥饱信号"},
    [FEED_GUIDE_SPECIAL] =
        {"特殊喂养 · 以儿科方案为准", "用量和间隔由儿科评估", NULL, NULL},
    [FEED_GUIDE_NURSING_NEWBORN] =
        {"出生最初几周 · 亲喂", "通用 · 每天约 8–12 次", "按需亲喂，观察吞咽", "CDC 母乳喂养"},
    [FEED_GUIDE_NURSING_EARLY] =
        {"纯母乳亲喂", "通用 · 平均每 2–4 小时", "有饥饿信号就可喂", "CDC 母乳喂养"},
    [FEED_GUIDE_NURSING_LATER] =
        {"亲喂 · 结合辅食", "继续按需哺乳", "留意饥饱和生长趋势", "CDC 母乳喂养"},
    [FEED_GUIDE_BOTTLED] =
        {"瓶喂母乳 · 顺应喂养", "见到饥饿信号就喂", NULL, "CDC 奶瓶喂养"},
    [FEED_GUIDE_FORMULA_FIRST_DAY] =
        {"未满 24 小时 · 纯配方", "按饥饱信号调整", NULL, "Westmead 医院"},
    [FEED_GUIDE_FORMULA_SECOND_DAY] =
        {"出生第 2 天 · 纯配方", "按饥饱信号调整", NULL, "Westmead 医院"},
    [FEED_GUIDE_FORMULA_THIRD_DAY] =
        {"出生第 3 天 · 纯配方", "按饥饱信号调整", NULL, "Westmead 医院"},
    [FEED_GUIDE_FORMULA_FIRST_WEEK] =
        {"出生第 4–7 天 · 纯配方", "按饥饱信号调整", NULL, "Westmead 医院"},
    [FEED_GUIDE_FORMULA_MONTH_ONE] =
        {"约满月 · 纯配方", "通用 · 约每 3–4 小时", NULL, "美国儿科学会 AAP"},
    [FEED_GUIDE_MILK_THREE] =
        {"奶量合计 · 月龄评估", "间隔随饥饿信号调整", "通用 · 全天约 800–900 mL", "国家卫健委评估指南"},
    [FEED_GUIDE_FORMULA_EARLY] =
        {"纯配方", "通用 · 常见每 3–4 小时", NULL, "CDC 配方奶喂养"},
    [FEED_GUIDE_MILK_SIX] =
        {"奶类合计 · 月龄评估", "通用 · 每天 5–6 次", "通用 · 全天 800–1000 mL", "国家卫健委评估指南"},
    [FEED_GUIDE_MILK_EIGHT] =
        {"奶类合计 · 月龄评估", "通用 · 每天 4–5 次", "通用 · 全天 700–800 mL", "国家卫健委评估指南"},
    [FEED_GUIDE_MILK_TWELVE] =
        {"奶类合计 · 月龄评估", "通用 · 每天 2–3 次", "通用 · 全天 600–700 mL", "国家卫健委评估指南"},
    [FEED_GUIDE_MILK_EIGHTEEN_OR_TWENTY_FOUR] =
        {"奶类合计 · 月龄评估", "通用 · 每天 2–3 次", "通用 · 全天 400–600 mL", "国家卫健委评估指南"},
    [FEED_GUIDE_COMPLEMENTARY] =
        {"奶类与辅食 · 通用参考", "按饥饱信号调整", NULL, "国家卫健委评估指南"},
    [FEED_GUIDE_TODDLER] =
        {"奶类和正餐 · 通用参考", "结合正餐和饮奶习惯", NULL, "具体用量可咨询儿保"},
    [FEED_GUIDE_FORMULA_FIRST_MONTH] =
        {"新生期 · 纯配方", "按饥饱信号调整", NULL, "CDC 配方奶喂养"},
    [FEED_GUIDE_OUT_OF_RANGE] =
        {"已超出设备参考月龄", "按日常饮食习惯安排", "有疑问可咨询儿保", NULL},
    [FEED_GUIDE_MIXED] =
        {"混合喂养", "按宝宝的饥饱信号喂", NULL, "CDC 饥饱信号"},
};

static void draw_reference_overview(const feeding_view_t *view)
{
    const guide_copy_t *guide = &guide_copy[view->guide];
    lv_obj_t *fruit = lv_image_create(s_screen);
    lv_image_set_src(fruit, &feeding_plum);
    lv_obj_align(fruit, LV_ALIGN_TOP_MID, 0, 88);
    center(14, 126, 212, &feeding_font_16, muted, "胃会长大 · 青梅作比喻");

    block(s_screen, 13, 163, 214, 102, 12, highlight);
    center(18, 172, 204, &feeding_font_16, accent, guide->scope);
    center(18, 201, 204, &feeding_font_16, ink, guide->frequency);
    const char *amount = guide->amount;
    char amount_text[48];
    feeding_amount_range_t range = feeding_general_amount_per_feed(view->guide);
    if (range.max_ml) {
        snprintf(amount_text, sizeof(amount_text), "通用 · 每次约 %u–%u mL", range.min_ml, range.max_ml);
        amount = amount_text;
    }
    if (amount) {
        center(18, 230, 204, &feeding_font_16, ink, amount);
    }
}

static void draw_reference_notes(const feeding_view_t *view)
{
    block(s_screen, 13, 80, 214, 84, 12, sheet);
    small(24, 88, 182, accent, "先看宝宝的饥饱信号");
    bool older = view->reference_age_known && view->reference_month >= 6;
    small(24, 111, 190, ink, older ? "伸手够食物可能是饿" : "找奶、吃手可能是饿");
    small(24, 135, 190, ink, older ? "推开食物就停，不强喂" : "转头闭嘴就停，不强喂");

    small(18, 172, 204, accent, "喂养安全");
    if (view->powdered) {
        small(18, 194, 204, ink, "按说明配比，喂后弃剩奶");
    } else if (view->reference_type == FEED_TYPE_LIQUID) {
        small(18, 194, 204, ink, "即饮奶按说明用，勿稀释");
    } else if (view->reference_type == FEED_TYPE_EXPRESSED) {
        small(18, 194, 204, ink, "奶瓶清洁，抱着慢慢喂");
    } else {
        small(18, 194, 204, ink, "留意尿布和体重趋势");
    }
    if (older && view->reference_month < 12) {
        small(18, 215, 204, ink, "满六月龄后逐步加辅食");
    } else if (older) {
        small(18, 215, 204, ink, "奶类搭配多样正餐");
    } else {
        small(18, 215, 204, ink, "通用参考适用于足月儿");
    }
    small(18, 236, 204, muted, "早产或体重不增请问儿科");
    const char *basis = guide_copy[view->guide].basis;
    if (basis && view->guide != FEED_GUIDE_TODDLER) {
        small(18, 257, 204, muted, basis);
    }
}

static void draw_reference_preparation(const feeding_view_t *view)
{
    const feeding_plan_t *preparation = view->preparation;
    block(s_screen, 13, 84, 214, 67, 12, highlight);
    small(25, 91, 186, accent, "冲调用水温度");
    if (!preparation) {
        text_at(s_screen, 25, 114, 193, &feeding_font_24, ink, LV_TEXT_ALIGN_LEFT,
                view->preparation_saved ? "待核对" : "未填写");
        if (view->preparation_saved) {
            small(18, 160, 204, accent, "温度已保存");
        }
        small(18, 185, 204, ink, "按产品说明和指南核对");
        small(18, 209, 204, muted, "设置 · 奶粉冲调");
        return;
    }
    char value[16];
    snprintf(value, sizeof(value), "%u °C", preparation->water_c);
    text_at(s_screen, 25, 114, 193, &feeding_font_24, ink, LV_TEXT_ALIGN_LEFT, value);
    small(18, 157, 204, accent, feeding_ui_basis(preparation->basis));
    small(18, 180, 204, ink, "按说明配比，冷却后试温");
    small(18, 204, 204, muted, "更换产品请重新核对");
}

static void draw_reference(const feeding_view_t *view)
{
    title(view);
    switch (view->reference_page) {
    case FEED_REF_OVERVIEW: draw_reference_overview(view); break;
    case FEED_REF_PREPARATION: draw_reference_preparation(view); break;
    case FEED_REF_NOTES: draw_reference_notes(view); break;
    default: break;
    }
    footer(view);
}

static void draw_attention(const feeding_view_t *view)
{
    enum { OVERLAY_OFF, OVERLAY_RINGING, OVERLAY_MUTED, OVERLAY_SOUND_FAILED, OVERLAY_RECORD, OVERLAY_RETRY };
    static const struct {
        const char *title, *detail, *shortcut;
    } copy[] = {
        [OVERLAY_RINGING] = {"已到提醒时间", "留意宝宝的饥饱信号", "OK键 停铃"},
        [OVERLAY_MUTED] = {"已到提醒时间", "静音提醒", "OK键 确认"},
        [OVERLAY_SOUND_FAILED] = {"已到提醒时间", "声音播放失败", "OK键 确认"},
        [OVERLAY_RECORD] = {"已确认提醒", "短按OK键记一笔", "上下键 返回"},
        [OVERLAY_RETRY] = {"保存失败", "OK键重试保存", "上下键 返回"},
    };
    unsigned state = OVERLAY_OFF;
    if (view->attention && view->kind != FEED_UI_HOME) {
        state = view->sound_failed ? OVERLAY_SOUND_FAILED : view->alarm_muted ? OVERLAY_MUTED : OVERLAY_RINGING;
    } else if (view->alarm_prompt == FEED_ALARM_PROMPT_RECORD) {
        state = OVERLAY_RECORD;
    } else if (view->alarm_prompt == FEED_ALARM_PROMPT_RETRY) {
        state = OVERLAY_RETRY;
    }
    if (state == s_overlay_state) {
        return;
    }
    if (s_overlay) {
        lv_obj_delete(s_overlay);
        s_overlay = NULL;
    }
    s_overlay_state = state;
    if (state) {
        s_overlay = block(s_screen, 13, 89, 214, 136, 15, highlight);
        block(s_overlay, 94, 11, 26, 3, 1, gold);
        text_at(s_overlay, 8, 20, 198, &feeding_font_24, ink, LV_TEXT_ALIGN_CENTER, copy[state].title);
        text_at(s_overlay, 8, 60, 198, &feeding_font_16, ink, LV_TEXT_ALIGN_CENTER, copy[state].detail);
        text_at(s_overlay, 8, 94, 198, &feeding_font_16, ink, LV_TEXT_ALIGN_CENTER, copy[state].shortcut);
    }
}

void feeding_ui_draw(const feeding_view_t *view)
{
    if (!s_screen) {
        s_screen = lv_screen_active();
        s_countdown_font = lv_font_montserrat_48;
        s_countdown_font.get_glyph_dsc = countdown_glyph;
        lv_obj_remove_flag(s_screen, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_pad_all(s_screen, 0, 0);
        lv_obj_set_style_bg_opa(s_screen, LV_OPA_COVER, 0);
    }
    const feeding_palette_t *palette = view->dark ? &dark_palette : &light_palette;
    bool palette_changed = palette != s_palette;
    if (palette_changed) {
        s_palette = palette;
        lv_obj_set_style_bg_color(s_screen, lv_color_hex(paper), 0);
    }
    // Only the two values change between ticks. Keep the rest of the list
    // intact so the display doesn't compete with audio for a full frame.
    bool live_noise = view->noise_playing && view->row_count == 2 &&
                      !view->notice && !reminder_controls_active(view);
    if (live_noise && !palette_changed && s_noise.values[0] && s_noise.values[1] &&
        s_noise.focus == view->focus && s_noise.editing == view->editing) {
        set_text(s_noise.values[0], view->rows[0].value);
        set_text(s_noise.values[1], view->rows[1].value);
        return;
    }
    home_layout_t home = HOME_NONE;
    if (view->kind == FEED_UI_HOME) {
        if (!view->storage_ready || !view->clock_ready || (!view->has_latest && !view->due && !view->attention)) {
            home = HOME_STATUS;
        } else {
            home = view->reminders_off && !view->attention ? HOME_RECORDS : HOME_REMINDER;
        }
    }
    if (home == HOME_NONE || home != s_home_layout || palette_changed) {
        memset(&s_noise, 0, sizeof(s_noise));
        lv_obj_clean(s_screen);
        s_overlay = NULL;
        s_overlay_state = 0;
        s_home_layout = home;
        switch (view->kind) {
        case FEED_UI_HOME: build_home(home); break;
        case FEED_UI_LIST:
            draw_list(view, live_noise ? s_noise.values : NULL);
            if (live_noise) {
                s_noise.focus = view->focus;
                s_noise.editing = view->editing;
            }
            break;
        case FEED_UI_WEEK:
        case FEED_UI_HOURS: draw_trend(view); break;
        case FEED_UI_REFERENCE: draw_reference(view); break;
        }
    }
    if (home != HOME_NONE) {
        draw_home(view, home);
    }
    draw_attention(view);
}
