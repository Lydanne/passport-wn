#pragma once

#include "esp_err.h"
#include "movement_clock.h"
#include "movement_log.h"

#define MOVEMENT_TRANSFER_HOST "192.168.4.1"

enum { MOVEMENT_TRANSFER_SSID_SIZE = sizeof("Passport-TD-000000") };

typedef enum {
    MOVEMENT_TRANSFER_ACTIVE,
    MOVEMENT_TRANSFER_EXPORTED,
    MOVEMENT_TRANSFER_UPLOADED,
    MOVEMENT_TRANSFER_CLOCK_RECEIVED,
    MOVEMENT_TRANSFER_EXPIRED,
} movement_transfer_event_t;

// These calls belong to the app task. The HTTP worker may read the log until
// stop succeeds, so the caller must keep it alive and refrain from mutating it.
// A null log starts a clock-only session.
esp_err_t movement_transfer_start(const movement_log_t *log, bool needs_clock,
                                  char ssid[MOVEMENT_TRANSFER_SSID_SIZE]);
movement_transfer_event_t movement_transfer_poll(int64_t now, unsigned *seconds_left);
bool movement_transfer_take_clock(movement_clock_sample_t *sample);
// On success, return the completed backup when requested.
esp_err_t movement_transfer_stop(uint32_t **stamps, unsigned *count);

struct httpd_uri;

// Application routes are available for the lifetime of a data management session.
typedef struct {
    const char *page, *ssid_prefix;
    const struct httpd_uri *routes;
    size_t route_count;
    bool (*sync_clock)(movement_clock_sample_t sample);
} passport_transfer_options_t;

esp_err_t passport_transfer_start(const passport_transfer_options_t *options, bool needs_clock,
                                  char ssid[MOVEMENT_TRANSFER_SSID_SIZE]);
void passport_transfer_begin_close(void);
esp_err_t passport_transfer_stop(void **upload, unsigned *count);
