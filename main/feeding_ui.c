#include "feeding_ui.h"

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
typedef enum { HOME_NONE, HOME_REMINDER, HOME_RECORDS } home_layout_t;
static home_layout_t s_home_layout;
static struct {
    lv_obj_t *current_time, *today_count, *birth_age, *date, *battery;
    lv_obj_t *reminder_card, *reminder_label, *reminder_time, *reminder_value, *reminder_detail;
    lv_obj_t *countdown, *seconds, *progress;
    lv_obj_t *last_time, *last_elapsed, *last_amount;
    lv_obj_t *feedback, *action_card, *action, *record_keys, *key_labels[FEED_KEY_COUNT];
    lv_obj_t *shortcuts, *attention_hint;
} s_home;
static struct {
    lv_obj_t *title, *elapsed, *details, *time, *amount, *amount_label;
} s_records_home;
static unsigned s_overlay_state;

const char *feeding_ui_type(unsigned type)
{
    static const char *const names[] = {"未填写", "母乳亲喂", "瓶喂母乳", "配方奶粉", "即饮配方奶", "混合喂养"};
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
    center(10, 270, 220, &feeding_font_16, accent, view->notice ? view->notice : "");
    if (!reminder_controls_active(view)) {
        center(10, 294, 220, &feeding_font_16, ink, view->footer ? view->footer : "");
    }
}

static void title(const feeding_view_t *view)
{
    block(s_screen, 18, 13, 19, 3, 1, gold);
    text_at(s_screen, 17, 20, 206, &feeding_font_24, ink, LV_TEXT_ALIGN_LEFT, view->title);
    if (!view->hints_below) {
        small(18, 54, 204, muted, view->subtitle ? view->subtitle : "");
        if (view->subtitle_detail) {
            small(18, 73, 204, muted, view->subtitle_detail);
        }
    }
    if (view->page_count) {
        char marker[24];
        snprintf(marker, sizeof(marker), "%u/%u", view->page_number, view->page_count);
        text_at(s_screen, 140, 28, 82, &feeding_font_16, muted, LV_TEXT_ALIGN_RIGHT, marker);
    }
}

static bool countdown_glyph(const lv_font_t *font, lv_font_glyph_dsc_t *glyph,
                            uint32_t letter, uint32_t next)
{
    (void)next;
    bool found = lv_font_montserrat_48.get_glyph_dsc(font, glyph, letter, 0);
    if (found && letter >= '0' && letter <= '9') {
        // Fixed digit widths keep the clock still as the seconds change.
        const int advance = 31;
        glyph->ofs_x += (advance - glyph->adv_w) / 2;
        glyph->adv_w = advance;
    }
    return found;
}

static void build_reminder_home(void)
{
    s_home.reminder_card = block(s_screen, 14, 56, 212, 118, 16, sheet);
    s_home.reminder_label = text_at(s_home.reminder_card, 14, 11, 92, &feeding_font_16,
                                    accent, LV_TEXT_ALIGN_LEFT, "");
    s_home.reminder_time = text_at(s_home.reminder_card, 108, 11, 90, &feeding_font_16,
                                   ink, LV_TEXT_ALIGN_RIGHT, "");
    s_home.reminder_value = text_at(s_home.reminder_card, 10, 42, 192, &feeding_font_24,
                                    ink, LV_TEXT_ALIGN_CENTER, "");
    s_home.reminder_detail = text_at(s_home.reminder_card, 10, 82, 192, &feeding_font_16,
                                     muted, LV_TEXT_ALIGN_CENTER, "");
    // Align the two font sizes on the same baseline.
    const int baseline = 78;
    s_home.countdown = text_at(s_home.reminder_card, 18,
                                baseline - s_countdown_font.line_height + s_countdown_font.base_line,
                                139, &s_countdown_font, ink, LV_TEXT_ALIGN_RIGHT, "");
    s_home.seconds = text_at(s_home.reminder_card, 161,
                              baseline - feeding_font_24.line_height + feeding_font_24.base_line,
                              40, &feeding_font_24, accent, LV_TEXT_ALIGN_LEFT, "");
    s_home.progress = lv_bar_create(s_home.reminder_card);
    lv_obj_remove_style_all(s_home.progress);
    lv_obj_set_pos(s_home.progress, 14, 95);
    lv_obj_set_size(s_home.progress, 184, 4);
    lv_obj_set_style_radius(s_home.progress, 2, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_home.progress, lv_color_hex(grid), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_home.progress, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(s_home.progress, 2, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_home.progress, lv_color_hex(accent), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(s_home.progress, LV_OPA_COVER, LV_PART_INDICATOR);

    s_home.last_time = small(14, 181, 100, muted, "");
    s_home.last_elapsed = small(14, 204, 116, ink, "");
    s_home.today_count = text_at(s_screen, 138, 204, 88, &feeding_font_16, muted, LV_TEXT_ALIGN_RIGHT, "");
    s_home.last_amount = text_at(s_screen, 116, 181, 110, &feeding_font_16, ink, LV_TEXT_ALIGN_RIGHT, "");
}

static void build_records_home(void)
{
    lv_obj_t *card = block(s_screen, 14, 59, 212, 148, 16, sheet);
    s_records_home.title = text_at(card, 14, 12, 90, &feeding_font_16, muted, LV_TEXT_ALIGN_LEFT, "");
    s_records_home.elapsed = text_at(card, 14, 38, 184, &feeding_font_24, ink, LV_TEXT_ALIGN_LEFT, "");

    s_home.today_count = text_at(card, 110, 46, 88, &feeding_font_16, muted, LV_TEXT_ALIGN_RIGHT, "");
    s_records_home.details = block(card, 14, 83, 184, 53, 0, sheet);
    block(s_records_home.details, 0, 0, 184, 1, 0, grid);
    text_at(s_records_home.details, 0, 8, 98, &feeding_font_16, muted, LV_TEXT_ALIGN_LEFT, "记录时间");
    s_records_home.time = text_at(s_records_home.details, 0, 30, 104, &feeding_font_16, ink, LV_TEXT_ALIGN_LEFT, "");
    s_records_home.amount_label = text_at(s_records_home.details, 106, 8, 78, &feeding_font_16,
                                          muted, LV_TEXT_ALIGN_RIGHT, "奶量");
    s_records_home.amount = text_at(s_records_home.details, 106, 30, 78, &feeding_font_16,
                                    ink, LV_TEXT_ALIGN_RIGHT, "");
}

static void build_home(home_layout_t layout)
{
    s_home.date = small(20, 11, 98, muted, "");
    s_home.current_time = small(20, 32, 88, ink, "");
    s_home.birth_age = text_at(s_screen, 108, 32, 112, &feeding_font_16, ink, LV_TEXT_ALIGN_RIGHT, "");
    s_home.battery = text_at(s_screen, 141, 14, 79, &lv_font_montserrat_14, ink, LV_TEXT_ALIGN_RIGHT, "");
    if (layout == HOME_RECORDS) {
        build_records_home();
    } else {
        build_reminder_home();
    }
    s_home.feedback = center(14, 229, 212, &feeding_font_16, accent, "");
    s_home.action_card = block(s_screen, 14, 249, 212, 46, 9, s_palette->home_action);
    s_home.action = text_at(s_home.action_card, 0, 8, 212, &feeding_font_24,
                            ink, LV_TEXT_ALIGN_CENTER, "");
    s_home.record_keys = block(s_home.action_card, 0, 0, 212, 46, 0, s_palette->home_action);
    lv_obj_set_style_bg_opa(s_home.record_keys, LV_OPA_TRANSP, 0);
    static const char *const keys[] = {"上键", "OK键", "下键"};
    for (unsigned i = 0; i < FEED_KEY_COUNT; ++i) {
        int x = 1 + 70 * i;
        text_at(s_home.record_keys, x, 2, 70, &feeding_font_16, accent, LV_TEXT_ALIGN_CENTER, keys[i]);
        s_home.key_labels[i] = text_at(s_home.record_keys, x, 22, 70, &feeding_font_16, ink, LV_TEXT_ALIGN_CENTER, "");
    }

    s_home.shortcuts = block(s_screen, 14, 298, 212, 20, 0, paper);
    text_at(s_home.shortcuts, 4, 0, 34, &feeding_font_16, accent, LV_TEXT_ALIGN_LEFT, "长按");
    text_at(s_home.shortcuts, 38, 0, 48, &feeding_font_16, muted, LV_TEXT_ALIGN_LEFT, "↑七日");
    text_at(s_home.shortcuts, 86, 0, 76, &feeding_font_16, muted, LV_TEXT_ALIGN_CENTER, "OK键菜单");
    text_at(s_home.shortcuts, 162, 0, 48, &feeding_font_16, muted, LV_TEXT_ALIGN_RIGHT, "↓今日");
    s_home.attention_hint = center(14, 298, 212, &feeding_font_16, muted, "停铃后再按OK键记录");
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
    char date[32] = "时间待确认", clock[16] = "--:--", battery[16] = "", today[24] = "", age[48] = "";
    if (view->clock_ready && view->storage_ready) {
        snprintf(today, sizeof(today), "今日%u次", view->today_count);
    }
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
    set_text(s_home.today_count, today);
    set_text(s_home.birth_age, age);
    set_text(s_home.date, date);
    set_text(s_home.battery, battery);
}

static void draw_home_reminder(const feeding_view_t *view)
{
    char countdown[36] = "", seconds[8] = "", time[20] = "";
    const char *label = "下次提醒";
    const char *value = view->has_latest ? "暂未安排" : "等待首笔记录";
    const char *detail = view->has_latest ? "可在设置中调整" : "按OK键记一笔";
    uint32_t card = sheet;
    bool show_progress = false;
    if (!view->storage_ready) {
        value = "存储不可用";
        detail = "暂时无法保存记录";
    } else if (!view->clock_ready) {
        value = "请先校时";
        detail = "按OK键打开校时";
    } else if (view->attention) {
        label = "提醒待确认";
        value = "已到时间";
        home_timestamp(time, sizeof(time), view->due, view);
        detail = view->sound_failed ? "声音播放失败" : "";
        card = s_palette->home_alarm;
    } else {
        switch (view->alarm) {
        case FEED_ALARM_WAITING: {
            uint32_t left = view->due - view->now;
            home_timestamp(time, sizeof(time), view->due, view);
            detail = "";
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
            break;
        }
        case FEED_ALARM_FIRE:
        case FEED_ALARM_DUE:
        case FEED_ALARM_SETTLED:
            value = view->alarm == FEED_ALARM_SETTLED ? "提醒已处理" : "已到提醒时间";
            home_timestamp(time, sizeof(time), view->due, view);
            detail = view->interval_hint ? "下一笔无提醒 · 可设备用" : "";
            card = s_palette->home_timer;
            break;
        case FEED_ALARM_NONE:
            if (view->interval_hint) {
                value = "提醒暂停";
                detail = view->interval_hint;
            } else if (view->has_latest) {
                detail = "记一笔后安排";
            }
            break;
        }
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
        set_text(s_home.reminder_value, value);
    }
    set_background(s_home.reminder_card, card);
    set_text(s_home.reminder_label, label);
    set_text(s_home.reminder_time, time);
    set_text(s_home.reminder_detail, detail);
}

static void home_last_copy(const feeding_view_t *view, char time[20], char elapsed[32])
{
    if (!view->has_latest) {
        snprintf(time, 20, "%s", "暂无记录");
        return;
    }
    if (view->clock_ready && view->latest / MOVEMENT_DAY == view->now / MOVEMENT_DAY) {
        feeding_ui_time(time, 20, view->latest, false);
    } else {
        home_timestamp(time, 20, view->latest, view);
    }
    if (!view->clock_ready || view->latest > view->now) {
        return;
    }
    unsigned minutes = (view->now - view->latest) / 60;
    if (minutes == 0) {
        snprintf(elapsed, 32, "%s", "刚刚");
    } else if (minutes < 60) {
        snprintf(elapsed, 32, "%u 分钟前", minutes);
    } else if (minutes >= 24 * 60) {
        snprintf(elapsed, 32, "%u 天前", minutes / (24 * 60));
    } else if (minutes % 60) {
        snprintf(elapsed, 32, "%u小时%u分前", minutes / 60, minutes % 60);
    } else {
        snprintf(elapsed, 32, "%u 小时前", minutes / 60);
    }
}

static void draw_records_home(const feeding_view_t *view, const char *time, const char *elapsed)
{
    bool details = view->storage_ready && view->has_latest;
    const char *headline = !view->storage_ready ? "存储不可用" : !view->clock_ready ? "请先校时"
                         : details ? elapsed : "暂无喂奶记录";
    set_text(s_records_home.title, details ? "上次喂奶" : "喂奶记录");
    lv_point_t width, count;
    lv_text_get_size(&width, headline, &feeding_font_24, 0, 0, INT32_MAX, LV_TEXT_FLAG_NONE);
    lv_text_get_size(&count, lv_label_get_text(s_home.today_count), &feeding_font_16, 0, 0, INT32_MAX, LV_TEXT_FLAG_NONE);
    bool stacked = details && view->clock_ready && width.x + count.x + 6 > 184;
    lv_obj_set_y(s_records_home.elapsed, stacked ? 30 : 38);
    lv_obj_set_y(s_home.today_count, !details || !view->clock_ready ? 12 : stacked ? 60 : 46);
    set_text(s_records_home.elapsed, headline);
    lv_obj_set_flag(s_records_home.details, LV_OBJ_FLAG_HIDDEN, !details);
    if (details) {
        char amount[16] = "未填写";
        if (view->latest_ml) {
            snprintf(amount, sizeof(amount), "%u mL", view->latest_ml);
        }
        set_text(s_records_home.time, time);
        set_text(s_records_home.amount_label, view->latest_amount_source ? view->latest_amount_source : "奶量");
        set_text(s_records_home.amount, amount);
    }
}

static void draw_last_feed(const feeding_view_t *view, const char *time, const char *elapsed)
{
    char amount[32] = "";
    if (view->latest_ml && view->latest_amount_source) {
        snprintf(amount, sizeof(amount), "%s %u mL", view->latest_amount_source, view->latest_ml);
    }
    bool dated = view->has_latest && (!view->clock_ready || view->latest / MOVEMENT_DAY != view->now / MOVEMENT_DAY);
    char last[32];
    snprintf(last, sizeof(last), "%s%s", dated || !view->has_latest ? "" : "上次 ", time);
    set_text(s_home.last_time, last);
    set_text(s_home.last_elapsed, elapsed);
    set_text(s_home.last_amount, amount);
}

static void draw_home(const feeding_view_t *view, home_layout_t layout)
{
    char last_time[20], last_elapsed[32] = "";
    home_last_copy(view, last_time, last_elapsed);
    draw_home_header(view);
    if (layout == HOME_RECORDS) {
        draw_records_home(view, last_time, last_elapsed);
    } else {
        draw_home_reminder(view);
        draw_last_feed(view, last_time, last_elapsed);
    }

    const char *action = NULL;
    const char *feedback = view->notice ? view->notice : "";
    char wait[32];
    uint32_t action_color = s_palette->home_action;
    if (view->attention) {
        action = "确认提醒";
        feedback = "";
    } else if (!view->storage_ready) {
        action = "暂不可记录";
        action_color = paper;
    } else if (!view->clock_ready) {
        action = "校时";
    } else if (view->record_wait) {
        snprintf(wait, sizeof(wait), "%u 秒后可记", view->record_wait);
        action = wait;
        action_color = sheet;
    }
    set_background(s_home.action_card, action_color);
    lv_obj_set_flag(s_home.shortcuts, LV_OBJ_FLAG_HIDDEN, reminder_controls_active(view));
    lv_obj_set_flag(s_home.attention_hint, LV_OBJ_FLAG_HIDDEN, !view->attention);
    set_text(s_home.feedback, feedback);
    lv_obj_set_flag(s_home.action, LV_OBJ_FLAG_HIDDEN, !action);
    lv_obj_set_flag(s_home.record_keys, LV_OBJ_FLAG_HIDDEN, action != NULL);
    if (action) {
        set_text(s_home.action, action);
    } else {
        static const char *const labels[] = {"记一笔", "母乳亲喂", "瓶喂母乳", "配方奶粉", "即饮配方", "混合喂养"};
        for (unsigned i = 0; i < FEED_KEY_COUNT; ++i) {
            set_text(s_home.key_labels[i], labels[view->record_types[i]]);
        }
    }
}

static void draw_list(const feeding_view_t *view)
{
    title(view);
    enum { text_left = 23, text_right = 219, value_gap = 8 };
    const bool compact = view->row_count > 4 || view->page_count > 1;
    // History is already sliced into six records. Options keep a global focus across pages.
    unsigned first = view->focus < view->row_count
        ? view->focus / FEED_UI_OPTIONS_PER_PAGE * FEED_UI_OPTIONS_PER_PAGE : 0;
    unsigned visible = LV_MIN(view->row_count - first, FEED_UI_OPTIONS_PER_PAGE);
    int row_height = compact ? 26 : 40;
    int row_step = row_height + (compact ? 3 : 5);
    int top = view->subtitle_detail ? 94 : compact ? 78 : 82;
    if (view->hints_below && visible) {
        // Leave two lines for hints, then the notification and key guide at y=270 and 294.
        top = 55;
        row_step = LV_MIN(44, 168 / (int)LV_MIN(view->row_count, FEED_UI_OPTIONS_PER_PAGE));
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
        }
        lv_obj_set_height(small(x, text_y, name_width, ink, entry->name), line_height);
    }
    if (view->hints_below && view->subtitle) {
        int hint_y = top + row_step * (int)visible + 5;
        small(18, hint_y, 204, muted, view->subtitle);
        if (view->subtitle_detail) {
            small(18, hint_y + 20, 204, muted, view->subtitle_detail);
        }
    }
    footer(view);
}

static void draw_week(const feeding_view_t *view)
{
    title(view);
    if (view->week_end >= 0) {
        unsigned highest = 1;
        for (unsigned i = 0; i < MOVEMENT_WEEK_DAYS; ++i) {
            if (view->week[i].count > highest) {
                highest = view->week[i].count;
            }
        }
        enum { chart_bottom = 176 };
        block(s_screen, 13, 99, 214, 107, 14, sheet);
        block(s_screen, 22, chart_bottom + 1, 196, 1, 0, grid);
        for (int i = 0; i < MOVEMENT_WEEK_DAYS; ++i) {
            int x = 22 + 28 * i;
            int day = view->week_end - (MOVEMENT_WEEK_DAYS - 1) + i;
            if (day < 0 || day > view->week_last_day) {
                center(x, 181, 28, &feeding_font_16, muted, "–");
                continue;
            }
            const feeding_day_t *stats = &view->week[i];
            bool active = (unsigned)i == view->focus;
            int height = stats->count ? 6 + 46 * stats->count / highest : 2;
            block(s_screen, x + 3, chart_bottom - height, 22, height, 4, active ? gold : bar);
            char count[8];
            snprintf(count, sizeof(count), "%u", stats->count);
            center(x - 6, chart_bottom - 21 - height, 40, &feeding_font_16, ink, count);
            movement_date_t civil = movement_date_decode((uint32_t)day * MOVEMENT_DAY);
            char date[6];
            snprintf(date, sizeof(date), "%02d", civil.day);
            if (active) {
                block(s_screen, x + 1, 182, 26, 20, 6, highlight);
            }
            center(x, 181, 28, &feeding_font_16, active ? accent : muted, date);
        }
        small(19, 211, 202, ink, view->rows[0].value);
        small(19, 230, 202, ink, view->rows[1].value);
        small(19, 249, 202, muted, view->rows[2].value);
    }
    footer(view);
}

static void draw_hours(const feeding_view_t *view)
{
    title(view);
    const feeding_hours_t *hours = &view->hours;
    block(s_screen, 13, 83, 214, 146, 14, sheet);
    small(24, 91, 86, muted, "当日记录");
    char total[24];
    snprintf(total, sizeof(total), "%u 次", hours->total);
    text_at(s_screen, 24, 110, 88, &feeding_font_24, ink, LV_TEXT_ALIGN_LEFT, total);
    bool unique_peak = hours->peak_slots == 1;
    if (hours->total) {
        char peak_count[24], peak_time[16];
        snprintf(peak_count, sizeof(peak_count), "%s %u 次", unique_peak ? "峰值" : "最高", hours->peak);
        text_at(s_screen, 114, 91, 100, &feeding_font_16, muted, LV_TEXT_ALIGN_RIGHT, peak_count);
        snprintf(peak_time, sizeof(peak_time), "%02u:00", hours->peak_hour);
        text_at(s_screen, 114, unique_peak ? 110 : 116, 100, unique_peak ? &feeding_font_24 : &feeding_font_16,
                accent, LV_TEXT_ALIGN_RIGHT, unique_peak ? peak_time : "无明显峰值");
    } else {
        center(19, 159, 202, &feeding_font_16, muted, "当日暂无记录");
    }
    enum { chart_bottom = 200, bar_start = 24, step = 8 };
    block(s_screen, bar_start, chart_bottom, 24 * step, 1, 0, grid);
    for (unsigned hour = 0; hour < MOVEMENT_HOURS_PER_DAY; ++hour) {
        int x = bar_start + (int)hour * step;
        unsigned count = hours->counts[hour];
        if (count) {
            int height = 3 + 58 * count / hours->peak;
            block(s_screen, x, chart_bottom - height, 6, height, 2,
                  unique_peak && hour == hours->peak_hour ? gold : bar);
        }
        if (hour % 6 == 0 || hour == MOVEMENT_HOURS_PER_DAY - 1) {
            char tick[8];
            snprintf(tick, sizeof(tick), "%02u", hour);
            center(x - 8, 205, 22, &lv_font_montserrat_12, muted, tick);
        }
    }

    if (hours->total) {
        char first[12], last[12], times[48];
        feeding_ui_time(first, sizeof(first), hours->first, false);
        feeding_ui_time(last, sizeof(last), hours->last, false);
        snprintf(times, sizeof(times), "首次 %s   末次 %s", first, last);
        small(18, 241, 204, ink, times);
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
    enum { OVERLAY_OFF, OVERLAY_RINGING, OVERLAY_SOUND_FAILED, OVERLAY_RECORD, OVERLAY_RETRY };
    static const struct {
        const char *title, *detail, *shortcut;
    } copy[] = {
        [OVERLAY_RINGING] = {"已到提醒时间", "留意宝宝的饥饱信号", "OK键 停铃"},
        [OVERLAY_SOUND_FAILED] = {"已到提醒时间", "声音播放失败", "OK键 确认"},
        [OVERLAY_RECORD] = {"已确认提醒", "短按OK键记一笔", "上下键 返回"},
        [OVERLAY_RETRY] = {"保存失败", "OK键重试保存", "上下键 返回"},
    };
    unsigned state = OVERLAY_OFF;
    if (view->attention && view->kind != FEED_UI_HOME) {
        state = view->sound_failed ? OVERLAY_SOUND_FAILED : OVERLAY_RINGING;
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
    home_layout_t home = view->kind != FEED_UI_HOME ? HOME_NONE
                       : view->reminders_off && !view->attention ? HOME_RECORDS : HOME_REMINDER;
    if (home == HOME_NONE || home != s_home_layout || palette_changed) {
        lv_obj_clean(s_screen);
        s_overlay = NULL;
        s_overlay_state = 0;
        s_home_layout = home;
        switch (view->kind) {
        case FEED_UI_HOME: build_home(home); break;
        case FEED_UI_LIST: draw_list(view); break;
        case FEED_UI_WEEK: draw_week(view); break;
        case FEED_UI_HOURS: draw_hours(view); break;
        case FEED_UI_REFERENCE: draw_reference(view); break;
        }
    }
    if (home != HOME_NONE) {
        draw_home(view, home);
    }
    draw_attention(view);
}
