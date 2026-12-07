#pragma once

typedef struct _lv_display_t lv_display_t;
typedef struct lv_event_t lv_event_t;
typedef struct lv_obj_t lv_obj_t;

enum { LV_EVENT_REFR_READY };
unsigned lv_display_get_event_count(lv_display_t *display);
void lv_display_add_event_cb(lv_display_t *display, void (*callback)(lv_event_t *), int event, void *data);
void lv_obj_invalidate(lv_obj_t *object);
lv_obj_t *lv_screen_active(void);
