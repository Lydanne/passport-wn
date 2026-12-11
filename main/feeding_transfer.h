#pragma once

#include "feeding_backup.h"
#include "movement_transfer.h"

typedef enum {
    FEED_WEB_LIST, FEED_WEB_ADD, FEED_WEB_EDIT, FEED_WEB_DELETE, FEED_WEB_DOWNLOAD, FEED_WEB_CLOCK,
    FEED_WEB_IMPORT_STATUS, FEED_WEB_CHECK_BACKUP, FEED_WEB_CONFIRM, FEED_WEB_CANCEL,
} feeding_web_action_t;

typedef enum {
    FEED_WEB_OK, FEED_WEB_CLOSED, FEED_WEB_INVALID, FEED_WEB_STALE, FEED_WEB_PENDING,
    FEED_WEB_FULL, FEED_WEB_MEMORY, FEED_WEB_STORAGE, FEED_WEB_CLOCK_REQUIRED, FEED_WEB_FUTURE,
} feeding_web_result_t;

typedef enum {
    FEED_IMPORT_IDLE, FEED_IMPORT_READY, FEED_IMPORT_UNCHANGED, FEED_IMPORT_SAVED,
    FEED_IMPORT_CANCELLED,
} feeding_import_state_t;

typedef struct {
    feeding_import_state_t state;
    feeding_import_t report;
    unsigned added, page, count;
    uint32_t ticket;
    feeding_record_t review[FEEDING_WEB_PAGE_SIZE];
} feeding_import_preview_t;

enum {
    FEED_WEB_FIELD_TIME = 1 << 0,
    FEED_WEB_FIELD_TYPE = 1 << 1,
    FEED_WEB_FIELD_ML = 1 << 2,
};

typedef struct {
    feeding_web_action_t action;
    feeding_web_result_t result;
    union {
        struct { uint32_t day, type, page; } list;
        struct {
            uint64_t id;
            uint32_t revision, stamp;
            uint16_t ml;
            uint8_t type, fields;
        } change;
        struct { uint32_t ticket, page; bool include_uncertain; } restore;
        movement_clock_sample_t clock;
    } input;
    union {
        struct { feeding_record_page_t records; uint32_t revision, now; bool clock_ready; } list;
        struct { uint64_t id; uint32_t revision; } change;
        feeding_import_preview_t restore;
    } output;
    // HTTP owns the upload unless the app takes it and clears this field. The
    // app hands downloads back here for HTTP to send and free.
    uint8_t *file;
    size_t size;
    unsigned file_count;
} feeding_web_request_t;

typedef void (*feeding_web_handler_t)(feeding_web_request_t *request, int64_t now);

esp_err_t feeding_transfer_start(bool needs_clock, char ssid[MOVEMENT_TRANSFER_SSID_SIZE]);
// The app task dispatches requests, including reads. Closing rejects new work
// and completes any request already handed off before the HTTP server stops.
void feeding_transfer_service(bool closing, feeding_web_handler_t handle, int64_t now);
