#include "feeding_sound.h"

#include <stdatomic.h>
#include <string.h>

#include "bsp_audio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

enum {
    // The LVGL port runs at 4. Refill DMA before redraws on the single-core
    // C3, then block in the I2S write until another buffer becomes available.
    SOUND_TASK_PRIORITY = 5,
    SAMPLE_RATE = 16000,
    FRAMES = 240,
    SAVE_FRAMES = 7 * FRAMES,
    BLOCKED_FADE_IN = SAMPLE_RATE * 5 / 1000,
    BLOCKED_FADE_OUT = SAMPLE_RATE * 20 / 1000,
    REMINDER_FADE_IN = SAMPLE_RATE * 20 / 1000,
    REMINDER_FADE_OUT = SAMPLE_RATE * 70 / 1000,
    REMINDER_RETRY_MS = 1000,
    EDGE_FRAMES = 96,
};

typedef enum {
    SOUND_SAVED,
    SOUND_BLOCKED,
    SOUND_REMINDER,
    SOUND_NOISE,
} sound_kind_t;

typedef struct {
    unsigned token;
    uint8_t volume;
    sound_kind_t kind;
    unsigned minutes;
} sound_request_t;

static QueueHandle_t s_queue;
static atomic_uint s_token;
static atomic_bool s_failed;
static atomic_uint s_failed_noise_token;
static atomic_uint s_noise_volume;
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

static esp_err_t play_saved(unsigned token)
{
    int16_t pcm[FRAMES];
    for (int base = 0; base < SAVE_FRAMES && token == atomic_load(&s_token); base += FRAMES) {
        for (int i = 0; i < FRAMES; ++i) {
            int frame = base + i;
            int edge = frame < SAVE_FRAMES / 2 ? frame : SAVE_FRAMES - 1 - frame;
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

static int sine_sample(uint32_t phase)
{
    uint32_t position = (phase >> 16) * WAVE_SAMPLES;
    unsigned index = position >> 16;
    int fraction = position & 0xffff;
    int level = wave[index];
    return level + (wave[(index + 1) % WAVE_SAMPLES] - level) * fraction / 65536;
}

static int16_t reminder_sample(uint32_t phase, int frame, int tone_frames)
{
    int remaining = tone_frames - 1 - frame;
    int fade = 256;
    if (frame < REMINDER_FADE_IN) {
        fade = frame * 256 / REMINDER_FADE_IN;
    } else if (remaining < REMINDER_FADE_OUT) {
        fade = remaining * 256 / REMINDER_FADE_OUT;
    }
    // The octave and the overall note soften toward the tail.
    int level = sine_sample(phase) * 3 / 4 + sine_sample(phase * 2) * remaining / (5 * tone_frames);
    int decay = 64 + remaining * 192 / tone_frames;
    return level * fade * decay / (256 * 256);
}

static esp_err_t play_reminder(unsigned token)
{
    // C5, E5, G5, E5. Each block holds 15 ms of PCM, including the rests.
    static const struct {
        unsigned hz;
        int tone_blocks, rest_blocks;
    } notes[] = {
        {523, 12, 5}, {659, 12, 5}, {784, 18, 9}, {659, 16, 50},
    };
    int16_t pcm[FRAMES];
    unsigned note = 0;
    while (token == atomic_load(&s_token)) {
        uint32_t phase = 0;
        uint32_t step = ((uint64_t)notes[note].hz << 32) / SAMPLE_RATE;
        int tone_frames = notes[note].tone_blocks * FRAMES;
        int end = tone_frames + notes[note].rest_blocks * FRAMES;
        for (int base = 0; base < end && token == atomic_load(&s_token); base += FRAMES) {
            if (base < tone_frames) {
                for (int i = 0; i < FRAMES; ++i) {
                    pcm[i] = reminder_sample(phase, base + i, tone_frames);
                    phase += step;
                }
            } else {
                memset(pcm, 0, sizeof(pcm));
            }
            esp_err_t error = bsp_audio_write(pcm, sizeof(pcm));
            if (error != ESP_OK) {
                return error;
            }
        }
        note = (note + 1) % (sizeof(notes) / sizeof(notes[0]));
    }
    return ESP_OK;
}

static esp_err_t play_noise(sound_request_t request)
{
    int16_t pcm[FRAMES];
    uint32_t state = 0x91e10da5;
    int64_t previous_write = 0, longest_gap = 0;
    const unsigned total = request.minutes * 60 * SAMPLE_RATE;
    // Bound playback by sample count even if the UI task stalls.
    for (unsigned base = 0; base < total; base += FRAMES) {
        if (request.token != atomic_load(&s_token)) {
            break;
        }
        uint8_t volume = atomic_load(&s_noise_volume);
        if (volume != request.volume) {
            bsp_audio_set_volume(volume);
            request.volume = volume;
        }
        for (unsigned i = 0; i < FRAMES; ++i) {
            state ^= state << 13;
            state ^= state >> 17;
            state ^= state << 5;
            int sample = (int)(state >> 18) - 8192;
            unsigned pos = base + i;
            unsigned edge = pos < total / 2 ? pos : total - 1 - pos;
            pcm[i] = edge < SAMPLE_RATE ? sample * (int)edge / SAMPLE_RATE : sample;
        }
        // Include blocking and scheduling time. Never log in the refill loop.
        int64_t now = esp_timer_get_time();
        if (previous_write && now - previous_write > longest_gap) {
            longest_gap = now - previous_write;
        }
        previous_write = now;
        esp_err_t error = bsp_audio_write(pcm, sizeof(pcm));
        if (error != ESP_OK) {
            return error;
        }
    }
    ESP_LOGI(TAG, "White noise max PCM write interval: %lld us", (long long)longest_gap);
    return ESP_OK;
}

static void sound_task(void *context)
{
    (void)context;
    static const char *const names[] = {
        [SOUND_SAVED] = "Record confirmation",
        [SOUND_BLOCKED] = "Record blocked",
        [SOUND_REMINDER] = "Reminder",
        [SOUND_NOISE] = "White noise",
    };
    sound_request_t request = {0};
    bool retry_reminder = false;
    for (;;) {
        sound_request_t next;
        TickType_t wait = retry_reminder ? pdMS_TO_TICKS(REMINDER_RETRY_MS) : portMAX_DELAY;
        if (xQueueReceive(s_queue, &next, wait) == pdTRUE) {
            request = next;
        } else if (!retry_reminder) {
            continue;
        }
        retry_reminder = false;
        if (request.token != atomic_load(&s_token)) {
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
            switch (request.kind) {
            case SOUND_NOISE: error = play_noise(request); break;
            case SOUND_SAVED: error = play_saved(request.token); break;
            case SOUND_BLOCKED: error = play_blocked(request.token); break;
            case SOUND_REMINDER:
                if (request.token == atomic_load(&s_token)) {
                    atomic_store(&s_failed, false);
                }
                error = play_reminder(request.token);
                break;
            }
        }
        if (error != ESP_OK) {
            if (request.kind == SOUND_NOISE) {
                atomic_store(&s_failed_noise_token, request.token);
            }
            retry_reminder = request.kind == SOUND_REMINDER && request.token == atomic_load(&s_token);
            if (retry_reminder) {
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
    if (xTaskCreate(sound_task, "feeding_sound", 4096, NULL, SOUND_TASK_PRIORITY, NULL) != pdPASS) {
        vQueueDelete(s_queue);
        s_queue = NULL;
        return false;
    }
    return true;
}

static void queue_sound(sound_kind_t kind, uint8_t volume)
{
    if (volume && s_queue) {
        sound_request_t request = {atomic_fetch_add(&s_token, 1) + 1, volume, kind, 0};
        xQueueOverwrite(s_queue, &request);
    }
}

bool feeding_sound_noise(uint8_t volume, unsigned minutes)
{
    if (!s_queue || !volume || volume > 25 || !minutes || minutes > 60) {
        return false;
    }
    atomic_store(&s_noise_volume, volume);
    sound_request_t request = {atomic_fetch_add(&s_token, 1) + 1, volume, SOUND_NOISE, minutes};
    return xQueueOverwrite(s_queue, &request) == pdTRUE;
}

void feeding_noise_set_volume(uint8_t volume)
{
    if (volume && volume <= 25) {
        atomic_store(&s_noise_volume, volume);
    }
}

bool feeding_noise_failed(void)
{
    unsigned failed = atomic_load(&s_failed_noise_token);
    return failed && failed == atomic_load(&s_token);
}

void feeding_sound_saved(uint8_t volume)
{
    queue_sound(SOUND_SAVED, volume);
}

void feeding_sound_blocked(uint8_t volume)
{
    queue_sound(SOUND_BLOCKED, volume);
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
