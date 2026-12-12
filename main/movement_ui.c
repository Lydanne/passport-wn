#include "movement_ui.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "lvgl.h"

LV_FONT_DECLARE(movement_font_16);
LV_FONT_DECLARE(movement_font_24);

#define INK (s_palette->ink)
#define MUTED (s_palette->muted)
#define ACCENT (s_palette->accent)
#define BAR_MUTED (s_palette->bar_muted)
#define ROSE (s_palette->rose)
#define PAPER (s_palette->paper)
#define SHEET (s_palette->sheet)
#define GRID (s_palette->grid)

typedef struct {
    uint32_t ink, muted, accent, bar_muted, rose, paper, sheet, grid;
} movement_palette_t;

static const movement_palette_t pink_palette = {
    .ink = 0x382334, .muted = 0x715664, .accent = 0xA23858, .bar_muted = 0xC9778C,
    .rose = 0xF8E1E4, .paper = 0xFFF6F1, .sheet = 0xFFFDFC, .grid = 0xEBD5D9,
};

static const movement_palette_t dark_palette = {
    .ink = 0xFFF2F7, .muted = 0xC6ABB9, .accent = 0xFF9FBE, .bar_muted = 0xC46F93,
    .rose = 0x422735, .paper = 0x18121A, .sheet = 0x29202B, .grid = 0x513949,
};

static const movement_palette_t *s_palette = &pink_palette;

static lv_obj_t *s_background;
static lv_obj_t *s_foreground;
// The daily chart can show one bar per hour plus the header, cards and axis.
static lv_obj_t *s_boxes[MOVEMENT_HOURS_PER_DAY + 4];
static lv_obj_t *s_labels[24];
static unsigned s_box_count, s_label_count;
static movement_page_t s_last_page = (movement_page_t)-1;
static const char back_hint[] = "0.5秒松手返回  1.5秒首页";
static const char cancel_hint[] = "0.5秒松手取消  1.5秒首页";

static void plain(lv_obj_t *obj)
{
    lv_obj_remove_style_all(obj);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
}

void movement_ui_init(void)
{
    lv_obj_t *screen = lv_screen_active();
    plain(screen);
    lv_obj_set_style_bg_color(screen, lv_color_hex(PAPER), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);

    s_background = lv_obj_create(screen);
    s_foreground = lv_obj_create(screen);
    plain(s_background);
    plain(s_foreground);
    lv_obj_set_size(s_background, LV_PCT(100), LV_PCT(100));
    lv_obj_set_size(s_foreground, LV_PCT(100), LV_PCT(100));
}

static void box(int x, int y, int w, int h, int radius, uint32_t color)
{
    LV_ASSERT(s_box_count < sizeof(s_boxes) / sizeof(*s_boxes));
    lv_obj_t **slot = &s_boxes[s_box_count++];
    if (!*slot) {
        *slot = lv_obj_create(s_background);
        plain(*slot);
        lv_obj_set_style_bg_opa(*slot, LV_OPA_COVER, 0);
    }
    lv_obj_set_pos(*slot, x, y);
    lv_obj_set_size(*slot, w, h);
    lv_obj_set_style_radius(*slot, radius, 0);
    lv_obj_set_style_bg_color(*slot, lv_color_hex(color), 0);
    lv_obj_remove_flag(*slot, LV_OBJ_FLAG_HIDDEN);
}

static void label(int x, int y, int width, lv_text_align_t alignment, const lv_font_t *font,
                  uint32_t color, const char *format, ...) __attribute__((format(printf, 7, 8)));

static void label(int x, int y, int width, lv_text_align_t alignment, const lv_font_t *font,
                  uint32_t color, const char *format, ...)
{
    char text[96];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);

    LV_ASSERT(s_label_count < sizeof(s_labels) / sizeof(*s_labels));
    lv_obj_t **slot = &s_labels[s_label_count++];
    if (!*slot) {
        *slot = lv_label_create(s_foreground);
        plain(*slot);
        lv_label_set_long_mode(*slot, LV_LABEL_LONG_CLIP);
    }
    lv_obj_set_pos(*slot, x, y);
    lv_obj_set_width(*slot, width);
    lv_obj_set_style_text_font(*slot, font, 0);
    lv_obj_set_style_text_letter_space(*slot, font == &lv_font_montserrat_12 ? -1 : 0, 0);
    lv_obj_set_style_text_color(*slot, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(*slot, alignment, 0);
    if (strcmp(lv_label_get_text(*slot), text) != 0) {
        lv_label_set_text(*slot, text);
    }
    lv_obj_remove_flag(*slot, LV_OBJ_FLAG_HIDDEN);
}

#define LEFT(x, y, w, color, ...) label(x, y, w, LV_TEXT_ALIGN_LEFT, &movement_font_16, color, __VA_ARGS__)
#define CENTER(x, y, w, color, ...) label(x, y, w, LV_TEXT_ALIGN_CENTER, &movement_font_16, color, __VA_ARGS__)
#define RIGHT(x, y, w, color, ...) label(x, y, w, LV_TEXT_ALIGN_RIGHT, &movement_font_16, color, __VA_ARGS__)

static void heading(const char *title, int battery)
{
    box(18, 22, 20, 3, 1, ACCENT);
    label(18, 30, 204, LV_TEXT_ALIGN_LEFT, &movement_font_24, INK, "%s", title);
    if (battery >= 0) {
        RIGHT(168, 23, 54, MUTED, "%d%%", battery);
    }
}

static void footer(const char *first, const char *second)
{
    box(18, 268, 204, 1, 0, GRID);
    CENTER(18, 275, 204, INK, "%s", first);
    if (second) {
        CENTER(18, 296, 204, MUTED, "%s", second);
    }
}

static void action(const char *title, bool enabled)
{
    box(16, 250, 208, 36, 9, enabled ? INK : GRID);
    CENTER(18, 257, 204, enabled ? SHEET : MUTED, "%s", title);
}

static void date_line(int day)
{
    movement_date_t date = movement_date_decode((uint32_t)day * MOVEMENT_DAY);
    LEFT(18, 59, 204, MUTED, "%04d-%02d-%02d", date.year, date.month, date.day);
}

static void count_text(int x, int y, unsigned value, bool available)
{
    label(x, y, 130, LV_TEXT_ALIGN_LEFT, &lv_font_montserrat_48, INK,
          available ? "%u" : "-", value);
    LEFT(x + 141, y + 24, 46, MUTED, "次");
}

static const char *status(const movement_view_t *view)
{
    if (!view->buttons_ready) {
        return "按键不可用";
    }
    if (!view->store_ready) {
        return "存储异常，请重启";
    }
    switch (view->notice) {
    case MOVEMENT_NOTICE_SAVED: return "已记录";
    case MOVEMENT_NOTICE_UNDONE: return "已撤销";
    case MOVEMENT_NOTICE_CLOCK_SET: return "时间已确认";
    case MOVEMENT_NOTICE_NO_RECORD: return "暂无记录";
    case MOVEMENT_NOTICE_INPUT_LOST: return "操作过快，请重试";
    case MOVEMENT_NOTICE_SETTINGS_SAVED: return "设置已保存";
    case MOVEMENT_NOTICE_SETTINGS_SAVE_FAILED: return "设置保存失败";
    case MOVEMENT_NOTICE_CLEARED: return "记录已清空";
    case MOVEMENT_NOTICE_NONE: return NULL;
    }
    return NULL;
}

static void draw_home(const movement_view_t *view)
{
    heading("胎动助手", view->battery);
    if (view->clock_ready) {
        movement_date_t date = movement_date_decode(view->now);
        LEFT(18, 59, 204, MUTED, "%04d-%02d-%02d  %02d:%02d",
             date.year, date.month, date.day, date.hour, date.minute);
    } else {
        LEFT(18, 59, 204, ACCENT, "设备时间待确认");
    }
    box(16, 85, 208, 105, 12, ROSE);
    LEFT(28, 93, 184, ACCENT, "今日记录");
    count_text(28, 110, view->home.today, view->clock_ready && view->store_ready);
    const char *notice = status(view);
    if (notice) {
        LEFT(28, 164, 184, ACCENT, "%s", notice);
    } else if (view->has_latest) {
        movement_date_t latest = movement_date_decode(view->latest);
        LEFT(28, 164, 184, MUTED, "最近 %02d-%02d %02d:%02d:%02d",
             latest.month, latest.day, latest.hour, latest.minute, latest.second);
    } else {
        LEFT(28, 164, 184, MUTED, "仅存在本机");
    }

    box(16, 199, 100, 43, 8, SHEET);
    box(124, 199, 100, 43, 8, SHEET);
    LEFT(24, 199, 88, MUTED, "近60分钟");
    LEFT(132, 199, 88, MUTED, "昨日");
    if (view->clock_ready && view->store_ready) {
        LEFT(24, 219, 88, INK, "%u 次", view->home.recent_hour);
        LEFT(132, 219, 88, INK, "%u 次", view->home.yesterday);
    } else {
        LEFT(24, 219, 88, INK, "-");
        LEFT(132, 219, 88, INK, "-");
    }
    action(view->clock_ready ? "OK键记录  长按菜单" : "OK键校时  长按上键同步",
           view->store_ready);
    CENTER(18, 293, 204, MUTED, "上键趋势  下键今日");
}

static void draw_week(const movement_view_t *view)
{
    heading("七日趋势", view->battery);
    if (view->selected_day < 0) {
        LEFT(18, 59, 204, MUTED, "暂无记录");
        footer(back_hint, NULL);
        return;
    }
    int start = view->week_end - MOVEMENT_WEEK_DAYS + 1;
    date_line(view->selected_day);
    box(16, 86, 208, 55, 9, ROSE);
    LEFT(26, 90, 190, ACCENT, "合计 %u 次", view->week.total);
    unsigned mean_tenths = (view->week.total * 10 + MOVEMENT_WEEK_DAYS / 2) / MOVEMENT_WEEK_DAYS;
    LEFT(26, 113, 190, INK, "日均 %u.%u / 有记录 %u 天",
         mean_tenths / 10, mean_tenths % 10, view->week.recorded_days);

    unsigned peak = 0;
    for (int i = 0; i < MOVEMENT_WEEK_DAYS; ++i) {
        if (view->week.counts[i] > peak) {
            peak = view->week.counts[i];
        }
    }
    box(18, 230, 204, 1, 0, GRID);
    for (int i = 0; i < MOVEMENT_WEEK_DAYS; ++i) {
        int x = 18 + 29 * i;
        int day = start + i;
        bool selected = day == view->selected_day;
        unsigned count = view->week.counts[i];
        int height = count > 0 ? 3 + (int)(count * 62 / peak) : 0;
        if (height) {
            box(x + 5, 230 - height, 19, height, 3, selected ? ACCENT : BAR_MUTED);
        }
        label(x, 215 - height, 29, LV_TEXT_ALIGN_CENTER, &lv_font_montserrat_12,
              selected ? ACCENT : INK, day < 0 ? "-" : "%u", count);
        if (day >= 0) {
            if (selected) {
                box(x + 3, 233, 23, 18, 5, ROSE);
            }
            movement_date_t date = movement_date_decode((uint32_t)day * MOVEMENT_DAY);
            label(x, 236, 29, LV_TEXT_ALIGN_CENTER, &lv_font_montserrat_12,
                  selected ? ACCENT : MUTED, "%02d", date.day);
        }
    }
    footer("上下选日 长按换周 OK键分布", back_hint);
}

static void first_and_last(const movement_day_stats_t *day, int y)
{
    movement_date_t first = movement_date_decode(day->first);
    movement_date_t last = movement_date_decode(day->last);
    LEFT(26, y, 87, MUTED, "首次");
    LEFT(26, y + 19, 87, INK, "%02d:%02d:%02d", first.hour, first.minute, first.second);
    RIGHT(126, y, 88, MUTED, "末次");
    RIGHT(126, y + 19, 88, INK, "%02d:%02d:%02d", last.hour, last.minute, last.second);
}

static void draw_day_chart(const movement_day_stats_t *day, bool compact)
{
    enum { chart_x = 23, chart_top = 134, hour_spacing = 8, bar_width = 6, card_top = 83 };
    int chart_bottom = compact ? 174 : 202;
    unsigned peak = 0;
    int peak_hour = 0;
    for (int hour = 0; hour < MOVEMENT_HOURS_PER_DAY; ++hour) {
        if (day->hours[hour] > peak) {
            peak = day->hours[hour];
            peak_hour = hour;
        }
    }
    box(16, card_top, 208, chart_bottom + 21 - card_top, 10, SHEET);
    LEFT(26, 86, 93, MUTED, "当日记录");
    label(26, 102, 99, LV_TEXT_ALIGN_LEFT, &movement_font_24, INK, "%u 次", day->total);
    RIGHT(111, 86, 103, MUTED, "峰值 %u 次", peak);
    label(111, 102, 103, LV_TEXT_ALIGN_RIGHT, &movement_font_24, ACCENT, "%02d:00", peak_hour);

    box(chart_x, chart_bottom, MOVEMENT_HOURS_PER_DAY * hour_spacing, 1, 0, GRID);
    for (int hour = 0; hour < MOVEMENT_HOURS_PER_DAY; ++hour) {
        int x = chart_x + hour * hour_spacing;
        unsigned count = day->hours[hour];
        if (count) {
            int height = 2 + (int)(count * (chart_bottom - chart_top - 2) / peak);
            box(x, chart_bottom - height, bar_width, height, 1,
                hour == peak_hour ? ACCENT : BAR_MUTED);
        }
        if (hour % 6 == 0 || hour == MOVEMENT_HOURS_PER_DAY - 1) {
            label(x - 9, chart_bottom + 4, 24, LV_TEXT_ALIGN_CENTER, &lv_font_montserrat_12,
                  MUTED, "%02d", hour);
        }
    }
    first_and_last(day, chart_bottom + 24);
}

static void draw_hour_reference(const movement_hour_reference_t *reference)
{
    box(16, 239, 208, 39, 8, ROSE);
    LEFT(26, 239, 94, ACCENT, "下小时参考");
    RIGHT(120, 239, 94, MUTED, "%02u:00-%02u:00", reference->hour, reference->hour + 1);
    if (reference->recorded_days < MOVEMENT_REFERENCE_MIN_DAYS) {
        LEFT(26, 258, 188, MUTED, "同段记录不足 %u/%u 天",
             reference->recorded_days, (unsigned)MOVEMENT_REFERENCE_MIN_DAYS);
    } else {
        LEFT(26, 258, 117, INK, "日均 %u.%u 次",
             reference->mean_tenths / 10, reference->mean_tenths % 10);
        RIGHT(140, 258, 74, MUTED, "样本 %u 天", reference->recorded_days);
    }
}

static void draw_distribution(const movement_view_t *view)
{
    bool today = view->page == MOVEMENT_TODAY;
    heading(today ? "今日分析" : "时段分布", view->battery);
    if (view->selected_day < 0) {
        const char *message = today ? "请先校时" : "暂无记录";
        LEFT(18, 59, 204, MUTED, "%s", view->store_ready ? message : "存储异常，请重启");
        footer(back_hint, NULL);
        return;
    }
    date_line(view->selected_day);
    bool show_reference = today && view->store_ready && view->hour_reference.hour < MOVEMENT_HOURS_PER_DAY;
    if (view->day.total) {
        draw_day_chart(&view->day, show_reference);
    } else {
        box(16, 83, 208, 112, 10, SHEET);
        CENTER(24, 127, 192, MUTED, view->store_ready ? "当天暂无记录" : "存储异常，请重启");
    }
    if (show_reference) {
        draw_hour_reference(&view->hour_reference);
    }
    if (!today) {
        CENTER(18, 280, 204, INK, view->day.total ? "上旧下新  OK键明细" : "上旧下新");
    } else if (view->day.total) {
        CENTER(18, 280, 204, INK, "OK键明细");
    }
    CENTER(18, 299, 204, MUTED, "%s", back_hint);
}

static void draw_backup(const movement_view_t *view)
{
    heading(view->phone_clock ? "手机校时" : "记录备份", view->battery);
    switch (view->backup) {
    case MOVEMENT_BACKUP_ONLINE: {
        box(16, 79, 208, 99, 10, ROSE);
        LEFT(27, 87, 186, MUTED, "热点名称");
        LEFT(27, 110, 186, INK, "%s", view->backup_ssid);
        LEFT(27, 141, 186, MUTED, "连接无需密码");
        LEFT(18, 189, 204, MUTED, "网页未弹出时打开");
        LEFT(18, 212, 204, INK, "http://" MOVEMENT_TRANSFER_HOST);
        if (view->phone_clock) {
            LEFT(18, 239, 204, MUTED, "OK键手动校时");
        }
        box(18, 268, 204, 1, 0, GRID);
        if (view->backup_seconds) {
            CENTER(18, 275, 204, INK, "热点剩余 %u 秒", view->backup_seconds);
        } else {
            CENTER(18, 275, 204, INK, "正在结束传输");
        }
        CENTER(18, 296, 204, MUTED, "0.5秒松手关闭  1.5秒首页");
        return;
    }
    case MOVEMENT_BACKUP_CONFIRM:
        box(16, 89, 208, 93, 10, ROSE);
        CENTER(18, 106, 204, INK, "可导入 %u 笔", view->backup_count);
        CENTER(18, 139, 204, MUTED, "保留已有记录");
        action("OK键确认导入", true);
        CENTER(18, 296, 204, MUTED, "%s", cancel_hint);
        return;
    case MOVEMENT_BACKUP_SAVED:
        CENTER(18, 108, 204, ACCENT, "已导入 %u 笔", view->backup_count);
        break;
    case MOVEMENT_BACKUP_CLOSING:
        CENTER(18, 108, 204, MUTED, "正在关闭热点");
        return;
    case MOVEMENT_BACKUP_SAVING:
        CENTER(18, 108, 204, MUTED, "正在保存记录");
        return;
    case MOVEMENT_BACKUP_SENT:
        CENTER(18, 108, 204, ACCENT, "备份已发送");
        break;
    case MOVEMENT_BACKUP_NO_CHANGES:
        CENTER(18, 108, 204, MUTED, "没有新的记录");
        break;
    case MOVEMENT_BACKUP_FULL:
        CENTER(18, 108, 204, ACCENT, "空间不足，未导入");
        break;
    case MOVEMENT_BACKUP_TIMEOUT:
        CENTER(18, 108, 204, MUTED, "热点已超时关闭");
        break;
    case MOVEMENT_BACKUP_FAILED:
        CENTER(18, 108, 204, ACCENT, view->phone_clock ? "校时失败" : "备份操作失败");
        break;
    case MOVEMENT_BACKUP_CANCELLED:
        break;
    }
    footer(back_hint, NULL);
}

static void draw_times(const movement_view_t *view)
{
    heading("记录明细", view->battery);
    if (view->selected_day >= 0) {
        date_line(view->selected_day);
    }
    if (!view->history_count) {
        const char *message = view->selected_day < 0 ? "请先校时" : "当天暂无记录";
        LEFT(18, 106, 204, MUTED, "%s", view->store_ready ? message : "存储异常，请重启");
        footer(back_hint, NULL);
        return;
    }
    for (unsigned i = 0; i < view->history_count; ++i) {
        int y = 83 + 27 * i;
        movement_date_t date = movement_date_decode(view->history[i]);
        box(16, y, 208, 25, 5, i % 2 == 0 ? SHEET : ROSE);
        LEFT(26, y + 2, 62, MUTED, "#%u", view->history_offset + i + 1);
        RIGHT(96, y + 2, 115, INK, "%02d:%02d:%02d", date.hour, date.minute, date.second);
    }
    CENTER(18, 246, 204, MUTED, "第 %u / %u 页",
           view->history_offset / MOVEMENT_HISTORY_ROWS + 1,
           (view->day.total + MOVEMENT_HISTORY_ROWS - 1) / MOVEMENT_HISTORY_ROWS);
    footer("上下键翻页", back_hint);
}

static void draw_menu(const movement_view_t *view)
{
    static const char *const options[MOVEMENT_MENU_ITEM_COUNT] = {
        [MOVEMENT_MENU_UNDO] = "撤销最近一笔",
        [MOVEMENT_MENU_CLOCK] = "校准设备时间",
        [MOVEMENT_MENU_BACKUP] = "导出与导入",
        [MOVEMENT_MENU_SETTINGS] = "设置",
    };
    heading("记录选项", view->battery);
    for (int item = 0; item < MOVEMENT_MENU_ITEM_COUNT; ++item) {
        int y = 76 + 42 * item;
        bool selected = view->menu_item == (movement_menu_item_t)item;
        box(16, y, 208, 36, 8, selected ? ROSE : SHEET);
        LEFT(30, y + 8, 172, selected ? ACCENT : INK, "%s", options[item]);
    }
    const char *message = status(view);
    if (message) {
        CENTER(18, 244, 204, ACCENT, "%s", message);
    }
    footer("上下键选择  OK键进入", back_hint);
}

static void draw_settings(const movement_view_t *view)
{
    static const char *const names[] = {"主题", "记录提示音", "屏幕亮度"};
    char volume[5], brightness[5];
    snprintf(volume, sizeof(volume), "%u%%", (unsigned)view->settings.volume);
    snprintf(brightness, sizeof(brightness), "%u%%", (unsigned)view->settings.brightness);
    const char *values[] = {
        view->settings.theme == MOVEMENT_THEME_DARK ? "暗黑" : "粉亮",
        view->settings.volume ? volume : "静音",
        brightness,
    };
    heading("设置", view->battery);
    for (unsigned field = 0; field < sizeof(names) / sizeof(names[0]); ++field) {
        int y = 73 + 39 * (int)field;
        bool selected = view->setting_field == (movement_setting_field_t)field;
        box(16, y, 208, 34, 9, selected ? ROSE : SHEET);
        LEFT(28, y + 7, 112, selected ? ACCENT : INK, "%s", names[field]);
        RIGHT(146, y + 7, 65, selected ? ACCENT : MUTED, "%s", values[field]);
    }

    bool ready_to_save = view->setting_field == MOVEMENT_SETTING_SAVE;
    box(16, 190, 208, 34, 8, ready_to_save ? INK : SHEET);
    CENTER(18, 197, 204, ready_to_save ? SHEET : MUTED, "保存设置");
    bool ready_to_clear = view->setting_field == MOVEMENT_SETTING_CLEAR;
    box(16, 229, 208, 34, 8, ready_to_clear ? ROSE : SHEET);
    CENTER(18, 236, 204, ready_to_clear ? ACCENT : MUTED, "清空记录");

    const char *hint = "上下键选择  OK键调整";
    if (!view->store_ready) {
        hint = "清空未完成，请重启";
    } else if (ready_to_clear) {
        hint = view->notice == MOVEMENT_NOTICE_CLEARED || view->notice == MOVEMENT_NOTICE_NO_RECORD
               ? status(view) : "上下键选择  OK键进入";
    } else if (ready_to_save) {
        hint = view->notice == MOVEMENT_NOTICE_SETTINGS_SAVE_FAILED ? "保存失败，按OK键重试" : "上下键选择  OK键保存";
    }
    footer(hint, cancel_hint);
}

static void draw_clear_records(const movement_view_t *view)
{
    heading("清空记录", view->battery);
    box(16, 88, 208, 84, 10, ROSE);
    if (view->clear == MOVEMENT_CLEAR_RUNNING) {
        CENTER(18, 111, 204, ACCENT, "正在清空 %u 笔记录", view->clear_count);
        return;
    }

    CENTER(18, 101, 204, INK, "清空全部 %u 笔记录？", view->clear_count);
    CENTER(18, 135, 204, ACCENT, "删除后无法撤销");
    bool cancel_selected = view->clear == MOVEMENT_CLEAR_CANCEL;
    box(16, 185, 208, 34, 8, cancel_selected ? INK : SHEET);
    CENTER(18, 192, 204, cancel_selected ? SHEET : INK, "取消");
    box(16, 226, 208, 34, 8, cancel_selected ? SHEET : ROSE);
    CENTER(18, 233, 204, cancel_selected ? MUTED : ACCENT, "确认清空");
    footer("上下键选择  OK键确认", cancel_hint);
}

static void draw_clock(const movement_view_t *view)
{
    static const char *const fields[] = {"年", "月", "日", "小时", "分钟"};
    int values[] = {view->edit_date.year, view->edit_date.month, view->edit_date.day,
                    view->edit_date.hour, view->edit_date.minute};
    heading("校准时间", view->battery);
    LEFT(18, 58, 204, MUTED, "请对照当前本地时间");
    for (unsigned i = 0; i < sizeof(values) / sizeof(*values); ++i) {
        int y = 86 + 30 * i;
        bool selected = (unsigned)view->edit_field == i;
        box(16, y, 208, 26, 6, selected ? ROSE : SHEET);
        LEFT(28, y + 2, 120, selected ? ACCENT : MUTED, "%s", fields[i]);
        RIGHT(148, y + 2, 62, INK, "%02d", values[i]);
    }
    if (view->edit_field == MOVEMENT_CONFIRM_TIME) {
        box(16, 238, 208, 27, 7, INK);
        CENTER(18, 240, 204, SHEET, "校对完成后按OK键确认");
        footer("上键返回修改", cancel_hint);
    } else {
        footer("上下键调整  OK键下一项", cancel_hint);
    }
}

static void draw_undo(const movement_view_t *view)
{
    heading("撤销记录", view->battery);
    movement_date_t date = movement_date_decode(view->latest);
    box(16, 93, 208, 105, 12, ROSE);
    CENTER(18, 104, 204, ACCENT, "删除最近记录？");
    CENTER(18, 137, 204, INK, "%04d-%02d-%02d", date.year, date.month, date.day);
    CENTER(18, 162, 204, INK, "%02d:%02d:%02d", date.hour, date.minute, date.second);
    action("OK键确认撤销", view->store_ready);
    CENTER(18, 293, 204, MUTED, "%s", cancel_hint);
}

void movement_ui_draw(const movement_view_t *view)
{
    const movement_palette_t *palette = view->settings.theme == MOVEMENT_THEME_DARK ? &dark_palette : &pink_palette;
    if (s_palette != palette) {
        s_palette = palette;
        lv_obj_set_style_bg_color(lv_screen_active(), lv_color_hex(PAPER), 0);
    }
    if (s_last_page != view->page) {
        lv_obj_clean(s_background);
        lv_obj_clean(s_foreground);
        memset(s_boxes, 0, sizeof(s_boxes));
        memset(s_labels, 0, sizeof(s_labels));
        s_last_page = view->page;
    }
    s_box_count = s_label_count = 0;
    switch (view->page) {
    case MOVEMENT_HOME: draw_home(view); break;
    case MOVEMENT_WEEK: draw_week(view); break;
    case MOVEMENT_HOURS_VIEW:
    case MOVEMENT_TODAY: draw_distribution(view); break;
    case MOVEMENT_TIMES: draw_times(view); break;
    case MOVEMENT_MENU: draw_menu(view); break;
    case MOVEMENT_SETTINGS: draw_settings(view); break;
    case MOVEMENT_CLEAR_RECORDS: draw_clear_records(view); break;
    case MOVEMENT_CLOCK: draw_clock(view); break;
    case MOVEMENT_UNDO: draw_undo(view); break;
    case MOVEMENT_BACKUP: draw_backup(view); break;
    }
    for (unsigned i = s_box_count; i < sizeof(s_boxes) / sizeof(*s_boxes) && s_boxes[i]; ++i) {
        lv_obj_add_flag(s_boxes[i], LV_OBJ_FLAG_HIDDEN);
    }
    for (unsigned i = s_label_count; i < sizeof(s_labels) / sizeof(*s_labels) && s_labels[i]; ++i) {
        lv_obj_add_flag(s_labels[i], LV_OBJ_FLAG_HIDDEN);
    }
}
