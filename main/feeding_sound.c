#include "feeding_sound.h"

#include <stdatomic.h>
#include <string.h>

#include "bsp_audio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

enum {
    SAMPLE_RATE = 16000,
    FRAMES = 240,
    TONE_FRAMES = 12 * FRAMES,
    TONE_SPACING = 20 * FRAMES,
    REPEAT_FRAMES = 120 * FRAMES,
    PLAY_FRAMES = 4 * REPEAT_FRAMES,
    SAVE_FRAMES = 7 * FRAMES,
    BLOCKED_FADE_IN = SAMPLE_RATE * 5 / 1000,
    BLOCKED_FADE_OUT = SAMPLE_RATE * 20 / 1000,
    RECORD_VOLUME = 45,
    EDGE_FRAMES = 96,
};

typedef enum {
    SOUND_SAVED,
    SOUND_BLOCKED,
    SOUND_REMINDER,
} sound_kind_t;

typedef struct {
    unsigned token;
    uint8_t volume;
    sound_kind_t kind;
} sound_request_t;

static QueueHandle_t s_queue;
static atomic_uint s_token;
static atomic_bool s_failed;
static const char *const TAG = "feeding_sound";

// One period of a 1 kHz sine wave at 16 kHz.
static const int16_t wave[] = {
    0, 6123, 11314, 14782, 16000, 14782, 11314, 6123,
    0, -6123, -11314, -14782, -16000, -14782, -11314, -6123,
};
enum { WAVE_SAMPLES = sizeof(wave) / sizeof(wave[0]) };

static esp_err_t play_blocked(unsigned token)
{
    // Match the descending two-note cue in passport-td v0.5.1.
    static const struct {
        int period, chunks;
    } notes[] = {
        {20, 2},
        {30, 3},
    };
    int16_t pcm[FRAMES];
    for (unsigned note = 0; note < sizeof(notes) / sizeof(notes[0]); ++note) {
        int period = notes[note].period;
        int tone_frames = notes[note].chunks * FRAMES;
        // Leave one block of silence after each note.
        for (int base = 0; base <= tone_frames; base += FRAMES) {
            if (token != atomic_load(&s_token)) {
                return ESP_OK;
            }
            if (base == tone_frames) {
                memset(pcm, 0, sizeof(pcm));
            } else {
                for (int i = 0; i < FRAMES; ++i) {
                    int frame = base + i;
                    int phase = (frame % period) * WAVE_SAMPLES;
                    int index = phase / period;
                    int level = wave[index];
                    level += (wave[(index + 1) % WAVE_SAMPLES] - level) * (phase % period) / period;
                    int remaining = tone_frames - 1 - frame;
                    if (frame < BLOCKED_FADE_IN) {
                        level = level * frame / BLOCKED_FADE_IN;
                    } else if (remaining < BLOCKED_FADE_OUT) {
                        level = level * remaining / BLOCKED_FADE_OUT;
                    }
                    pcm[i] = level;
                }
            }
            esp_err_t error = bsp_audio_write(pcm, sizeof(pcm));
            if (error != ESP_OK) {
                return error;
            }
        }
    }
    return ESP_OK;
}

static esp_err_t play(sound_request_t request)
{
    int16_t pcm[FRAMES];
    bool reminder = request.kind == SOUND_REMINDER;
    int tone_frames = reminder ? TONE_FRAMES : SAVE_FRAMES;
    int duration = reminder ? PLAY_FRAMES : tone_frames;
    for (int base = 0; base < duration && request.token == atomic_load(&s_token); base += FRAMES) {
        for (int i = 0; i < FRAMES; ++i) {
            int position = (base + i) % REPEAT_FRAMES;
            if (position >= 2 * TONE_SPACING || position % TONE_SPACING >= tone_frames) {
                pcm[i] = 0;
                continue;
            }
            int frame = position % TONE_SPACING;
            int edge = frame < tone_frames / 2 ? frame : tone_frames - 1 - frame;
            int level = wave[frame % WAVE_SAMPLES];
            pcm[i] = edge < EDGE_FRAMES ? level * edge / EDGE_FRAMES : level;
        }
        esp_err_t error = bsp_audio_write(pcm, sizeof(pcm));
        if (error != ESP_OK) {
            return error;
        }
    }
    return ESP_OK;
}

static void sound_task(void *context)
{
    (void)context;
    static const char *const names[] = {
        [SOUND_SAVED] = "Record confirmation",
        [SOUND_BLOCKED] = "Record blocked",
        [SOUND_REMINDER] = "Reminder",
    };
    sound_request_t request;
    for (;;) {
        if (xQueueReceive(s_queue, &request, portMAX_DELAY) != pdTRUE ||
            request.token != atomic_load(&s_token)) {
            continue;
        }
        esp_err_t error = bsp_audio_init();
        if (error == ESP_OK) {
            bsp_audio_set_volume(request.volume);
            error = bsp_audio_wake();
        }
        if (error == ESP_OK) {
            error = bsp_audio_set_format(SAMPLE_RATE, 16, 1);
        }
        if (error == ESP_OK) {
            error = request.kind == SOUND_BLOCKED ? play_blocked(request.token) : play(request);
        }
        if (error != ESP_OK) {
            if (request.kind == SOUND_REMINDER && request.token == atomic_load(&s_token)) {
                atomic_store(&s_failed, true);
            }
            ESP_LOGW(TAG, "%s audio: %s", names[request.kind], esp_err_to_name(error));
        } else {
            // Drain the six DMA blocks before suspending, including after acknowledgement.
            vTaskDelay(pdMS_TO_TICKS(100));
        }
        error = bsp_audio_sleep();
        if (error != ESP_OK) {
            ESP_LOGW(TAG, "Audio standby: %s", esp_err_to_name(error));
        }
    }
}

bool feeding_sound_init(void)
{
    s_queue = xQueueCreate(1, sizeof(sound_request_t));
    if (!s_queue) {
        return false;
    }
    if (xTaskCreate(sound_task, "feeding_sound", 4096, NULL, 3, NULL) != pdPASS) {
        vQueueDelete(s_queue);
        s_queue = NULL;
        return false;
    }
    return true;
}

static void queue_sound(sound_kind_t kind, uint8_t volume)
{
    if (volume && s_queue) {
        sound_request_t request = {atomic_fetch_add(&s_token, 1) + 1, volume, kind};
        xQueueOverwrite(s_queue, &request);
    }
}

void feeding_sound_saved(void)
{
    queue_sound(SOUND_SAVED, RECORD_VOLUME);
}

void feeding_sound_blocked(void)
{
    queue_sound(SOUND_BLOCKED, RECORD_VOLUME);
}

void feeding_sound_start(uint8_t volume)
{
    atomic_store(&s_failed, volume != 0 && !s_queue);
    queue_sound(SOUND_REMINDER, volume);
}

void feeding_sound_stop(void)
{
    atomic_fetch_add(&s_token, 1);
}

bool feeding_sound_failed(void)
{
    return atomic_load(&s_failed);
}
