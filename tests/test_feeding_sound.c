#include <assert.h>
#include <setjmp.h>
#include <stdio.h>

#include "esp_log.h"

static void discard_log(const char *tag, const char *format, ...)
{
    (void)tag;
    (void)format;
}
#undef ESP_LOGW
#define ESP_LOGW(tag, ...) discard_log(tag, __VA_ARGS__)

#include "../main/feeding_sound.c"

static jmp_buf worker_idle;
static void (*run_sound_task)(void *);
static sound_request_t queued;
static bool has_request, stop_on_retry, heard_late;
static unsigned writes, opens, sleeps, retries, stop_at, fail_at;
static uint8_t current_volume;

QueueHandle_t xQueueCreate(unsigned length, unsigned size)
{
    assert(length == 1 && size == sizeof(queued));
    return &queued;
}

int xQueueOverwrite(QueueHandle_t queue, const void *value)
{
    assert(queue == &queued);
    queued = *(const sound_request_t *)value;
    has_request = true;
    return pdTRUE;
}

int xQueueReceive(QueueHandle_t queue, void *value, TickType_t wait)
{
    assert(queue == &queued);
    if (has_request) {
        *(sound_request_t *)value = queued;
        has_request = false;
        return pdTRUE;
    }
    if (wait == portMAX_DELAY) {
        longjmp(worker_idle, 1);
    }
    assert(wait == pdMS_TO_TICKS(REMINDER_RETRY_MS) && feeding_sound_failed());
    ++retries;
    assert(retries == 1);
    if (stop_on_retry) {
        feeding_sound_stop();
    }
    return 0;
}

void vQueueDelete(QueueHandle_t queue) { assert(queue == &queued); }

int xTaskCreate(void (*entry)(void *), const char *name, unsigned stack,
                void *context, unsigned priority, void **handle)
{
    assert(name && stack && priority && !context && !handle);
    run_sound_task = entry;
    return pdPASS;
}

void vTaskDelay(TickType_t ticks) { assert(ticks > 0); }

esp_err_t bsp_audio_init(void) { ++opens; return ESP_OK; }
esp_err_t bsp_audio_wake(void) { return ESP_OK; }
esp_err_t bsp_audio_sleep(void) { ++sleeps; return ESP_OK; }
void bsp_audio_set_volume(uint8_t volume) { current_volume = volume; }

esp_err_t bsp_audio_set_format(uint32_t hz, uint8_t bits, uint8_t channels)
{
    assert(hz == SAMPLE_RATE && bits == 16 && channels == 1);
    return ESP_OK;
}

esp_err_t bsp_audio_write(const void *pcm, size_t bytes)
{
    assert(bytes == FRAMES * sizeof(int16_t));
    ++writes;
    assert(writes <= (stop_at ? stop_at : 7));
    if (writes == fail_at) {
        return ESP_FAIL;
    }
    if (writes > 45 * SAMPLE_RATE / FRAMES) {
        const int16_t *samples = pcm;
        for (unsigned i = 0; i < FRAMES; ++i) {
            heard_late |= samples[i] != 0;
        }
    }
    if (writes == stop_at) {
        feeding_sound_stop();
    }
    return ESP_OK;
}

static void reset_playback(void)
{
    assert(!has_request);
    writes = opens = sleeps = retries = stop_at = fail_at = 0;
    stop_on_retry = heard_late = false;
}

static void play_until_idle(void)
{
    if (setjmp(worker_idle) == 0) {
        run_sound_task(NULL);
        assert(0);
    }
}

int main(void)
{
    assert(feeding_sound_init() && run_sound_task);

    // Simulate a minute of playback, then stop at a PCM block boundary.
    stop_at = 60 * SAMPLE_RATE / FRAMES;
    feeding_sound_start(55);
    play_until_idle();
    assert(writes == stop_at && heard_late && opens == 1 && sleeps == 1 && current_volume == 55);
    assert(!retries && !feeding_sound_failed());

    reset_playback();
    fail_at = 1;
    stop_at = 25;
    feeding_sound_start(40);
    play_until_idle();
    assert(writes == stop_at && opens == 2 && sleeps == 2 && retries == 1);
    assert(!feeding_sound_failed() && current_volume == 40);

    reset_playback();
    fail_at = 1;
    stop_on_retry = true;
    feeding_sound_start(40);
    play_until_idle();
    assert(writes == 1 && opens == 1 && sleeps == 1 && retries == 1);

    reset_playback();
    feeding_sound_start(0);
    play_until_idle();
    assert(!opens && !writes && !feeding_sound_failed());

    feeding_sound_saved();
    play_until_idle();
    assert(writes == 7 && opens == 1 && sleeps == 1 && current_volume == RECORD_VOLUME);
    reset_playback();
    feeding_sound_blocked();
    play_until_idle();
    assert(writes == 7 && opens == 1 && sleeps == 1 && current_volume == RECORD_VOLUME);
    puts("Feeding reminder loop, cancellation, retry, mute, and record cues: PASS");
}
