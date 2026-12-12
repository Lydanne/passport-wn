#include "feeding_store.h"
#include "backup_format.h"
#include "esp_random.h"
#include "nvs.h"
#include "nvs_flash.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static feeding_data_t flash_data;
static size_t flash_size;
static bool fail_write;

void esp_fill_random(void *buf, size_t len)
{
    static uint64_t seed = UINT64_C(0x1234567812345000);
    assert(len == sizeof(seed));
    memcpy(buf, &seed, len);
    seed += FEEDING_CAPACITY;
}

static void seed_v01_snapshot(void)
{
    uint8_t *raw = (uint8_t *)&flash_data;
    memset(raw, 0, sizeof(flash_data));
    backup_write_u32(raw, 3);
    backup_write_u32(raw + 4, 100 * MOVEMENT_DAY + 50000);
    backup_write_u32(raw + 8, 100 * MOVEMENT_DAY + 60000);
    backup_write_u32(raw + 12, 155 | (1u << 16) | (48u << 24));
    raw[17] = FEED_TYPE_LIQUID;
    raw[19] = 1;
    raw[20] = FEED_PATTERN_FORMULA;
    raw[232] = 2; // The live slots cross the end of the old ring.
    raw[234] = 1;
    raw[237] = 1;
    raw[238] = 1;
    raw[240] = 101;
    raw[242] = 1;
    raw[243] = FEED_INTERVAL_AUTO_FORMULA;
    backup_write_u32(raw + 248, 3);
    backup_write_u32(raw + 256, 100 * MOVEMENT_DAY + 401);
    backup_write_u32(raw + 260, (FEED_TYPE_LIQUID << 16) | 100);
    backup_write_u32(raw + 264, 2);
    uint8_t *last_slot = raw + 256 + 16 * (FEEDING_CAPACITY - 1);
    backup_write_u32(last_slot, 100 * MOVEMENT_DAY + 400);
    backup_write_u32(last_slot + 4, (FEED_TYPE_LIQUID << 16) | 80);
    backup_write_u32(last_slot + 8, 1);
    flash_size = 16640;
}

esp_err_t nvs_flash_init_partition(const char *partition)
{
    assert(strcmp(partition, "movement") == 0);
    return ESP_OK;
}

esp_err_t nvs_open_from_partition(const char *partition, const char *name, int mode,
                                  nvs_handle_t *handle)
{
    assert(strcmp(partition, "movement") == 0 && strcmp(name, "feeding") == 0 && mode == NVS_READWRITE);
    *handle = 1;
    return ESP_OK;
}

void nvs_close(nvs_handle_t handle)
{
    assert(handle == 1);
}

esp_err_t nvs_get_blob(nvs_handle_t handle, const char *key, void *data, size_t *size)
{
    assert(handle == 1 && !strcmp(key, "snapshot"));
    if (!flash_size) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    if (*size < flash_size) {
        return ESP_ERR_INVALID_SIZE;
    }
    memcpy(data, &flash_data, flash_size);
    *size = flash_size;
    return ESP_OK;
}

esp_err_t nvs_set_blob(nvs_handle_t handle, const char *key, const void *data, size_t size)
{
    assert(handle == 1 && !strcmp(key, "snapshot") && size == sizeof(flash_data));
    if (fail_write) {
        return ESP_FAIL;
    }
    memcpy(&flash_data, data, size);
    flash_size = size;
    return ESP_OK;
}

esp_err_t nvs_commit(nvs_handle_t handle)
{
    assert(handle == 1);
    return ESP_OK;
}

int main(void)
{
    feeding_data_t data;
    assert(feeding_store_open(&data) == ESP_OK && !data.count);
    data.settings.birth_defaults_set = 1;
    data.prefs.ml[1] = 115;
    data.record_guard_disabled = 1;
    data.settings.enabled = 1;
    assert(feeding_append(&data, (feeding_record_t){.stamp = 200, .ml = 100, .type = FEED_TYPE_POWDER, .edited_at = 301}));
    assert(feeding_settle(&data, 11000));
    assert(feeding_store_save(&data) == ESP_OK);

    fail_write = true;
    assert(feeding_undo(&data));
    assert(feeding_store_save(&data) == ESP_FAIL);
    assert(feeding_store_open(&data) == ESP_OK);
    assert(data.count == 1 && data.settled[0] == 11000);
    assert(data.settings.birth_defaults_set && data.prefs.ml[1] == 115);
    assert(data.record_guard_disabled == 1);
    assert(feeding_record_at(&data, 0)->ml == 100 && feeding_record_at(&data, 0)->edited_at == 301);

    fail_write = false;
    assert(!data.preparation_configured);
    data.preparation_configured = 1;
    data.plans[FEEDING_PREPARATION_SLOT] = (feeding_plan_t){
        .type = FEED_TYPE_POWDER, .status = FEED_PLAN_VERIFIED, .water_c = 70,
        .basis = FEED_BASIS_WHO, .reference = "TEST-PRODUCT",
    };
    assert(feeding_store_save(&data) == ESP_OK);
    assert(feeding_store_open(&data) == ESP_OK && data.count == 1);
    assert(data.preparation_configured && data.plans[FEEDING_PREPARATION_SLOT].water_c == 70);
    flash_size = 20736;
    flash_data.version = FEEDING_VERSION_WITHOUT_CONFIRMATION;
    assert(feeding_store_open(&data) == ESP_OK && data.version == FEEDING_VERSION);
    assert(data.count == 1 && data.preparation_configured && !data.settings.use_fixed_fallback);
    assert(feeding_record_at(&data, 0)->ml == 100 && !feeding_record_at(&data, 0)->flags);

    data.records[0].flags = FEED_RECORD_AMOUNT_CONFIRMED;
    data.settings.use_fixed_fallback = 1;
    data.settings.enabled = 0;
    data.settings.pattern = FEED_PATTERN_NURSING;
    data.clock_seed = 1000;
    assert(feeding_store_save(&data) == ESP_OK);
    flash_size = 20736;
    flash_data.version = FEEDING_VERSION_WITH_CONFIRMATION;
    flash_data.birth_guide_done = UINT8_MAX;
    assert(feeding_store_open(&data) == ESP_OK && data.version == FEEDING_VERSION);
    assert(data.count == 1 && data.settings.use_fixed_fallback && data.preparation_configured);
    assert(!data.settings.enabled && data.settings.pattern == FEED_PATTERN_NURSING);
    assert(data.birth_guide_done && !data.birth.birth_day);
    assert(feeding_record_at(&data, 0)->flags == FEED_RECORD_AMOUNT_CONFIRMED);
    assert(strcmp(data.plans[FEEDING_PREPARATION_SLOT].reference, "TEST-PRODUCT") == 0);

    data.plans[FEEDING_PREPARATION_SLOT] = feeding_preparation_for_save(70, FEED_BASIS_WHO);
    data.clock_seed = 0;
    assert(feeding_store_save(&data) == ESP_OK);
    flash_size = 20736;
    flash_data.version = FEEDING_VERSION_WITH_PREPARATION_PRESETS;
    assert(feeding_store_open(&data) == ESP_OK && data.count == 1 && data.preparation_configured);
    assert(!data.birth_guide_done && !data.settings.enabled);
    assert(data.plans[FEEDING_PREPARATION_SLOT].water_c == 70);
    assert(!data.plans[FEEDING_PREPARATION_SLOT].reference[0]);

    flash_data.version = FEEDING_VERSION_WITH_BIRTH_GUIDE;
    flash_data.birth_guide_done = 1;
    flash_data.record_keys = FEED_TYPE_POWDER; // This was a padding byte in version 8.
    assert(feeding_store_open(&data) == ESP_OK && data.version == FEEDING_VERSION);
    assert(data.birth_guide_done && data.record_keys == FEED_KEY_LEGACY && data.count == 1);
    assert(data.settings.pattern == FEED_PATTERN_NURSING && feeding_record_at(&data, 0)->ml == 100);
    flash_data.version = FEEDING_VERSION_CENTER_ONLY;
    flash_data.record_keys = FEED_TYPE_MIXED;
    assert(feeding_store_open(&data) == ESP_OK);
    assert(feeding_key_type(data.record_keys, FEED_CENTER) == FEED_TYPE_MIXED);
    data.record_keys = feeding_key_set(data.record_keys, FEED_UP, FEED_TYPE_LIQUID);
    data.record_keys = feeding_key_set(data.record_keys, FEED_DOWN, FEED_TYPE_UNKNOWN);
    uint8_t saved_keys = data.record_keys;
    assert(feeding_store_save(&data) == ESP_OK);
    assert(feeding_store_open(&data) == ESP_OK && data.record_keys == saved_keys);

    // Upgrade the last three-button snapshot without losing records or key assignments.
    flash_size = 20736;
    assert(feeding_store_open(&data) == ESP_ERR_INVALID_STATE); // Truncated current snapshot.
    flash_data.version = FEEDING_VERSION_WITH_RECORD_KEYS;
    assert(feeding_store_open(&data) == ESP_OK && data.version == FEEDING_VERSION);
    assert(data.record_keys == saved_keys && data.count == 1 && feeding_record_at(&data, 0)->ml == 100);
    assert(!data.display.power_save && data.display.brightness == 85 && data.display.timeout_index == 2);
    data.display = (feeding_display_settings_t){.brightness = 65, .timeout_index = 4, .power_save = 1};
    assert(feeding_store_save(&data) == ESP_OK && feeding_store_open(&data) == ESP_OK);
    assert(data.display.power_save && data.display.brightness == 65 && data.display.timeout_index == 4);
    // A v11 snapshot has display settings, explicit shortcuts and one global amount.
    flash_size = 20744;
    assert(feeding_store_open(&data) == ESP_ERR_INVALID_STATE);
    flash_data.version = FEEDING_VERSION_WITH_DISPLAY;
    flash_data.settings.pattern = FEED_PATTERN_FORMULA;
    flash_data.settings.default_ml = 112;
    flash_data.record_keys = FEED_KEY_LEGACY;
    assert(feeding_store_open(&data) == ESP_OK && data.version == FEEDING_VERSION);
    assert(data.display.brightness == 65 && data.display.power_save && data.count == 1);
    assert(data.record_keys == FEED_KEY_LEGACY && !data.settings.default_ml);
    assert(!data.prefs.ml[0] && data.prefs.ml[1] == 112 && data.prefs.ml[2] == FEED_PREFILL_AGE);
    flash_data.settings.pattern = FEED_PATTERN_MIXED;
    assert(feeding_store_open(&data) == ESP_OK && data.prefs.mixed_type == FEED_TYPE_MIXED);
    assert(!data.prefs.ml[0] && data.prefs.ml[1] == FEED_PREFILL_AGE);
    flash_data.settings.pattern = FEED_PATTERN_EXPRESSED;
    assert(feeding_store_open(&data) == ESP_OK && data.prefs.milk_type == FEED_TYPE_EXPRESSED);
    assert(data.prefs.ml[0] == 112 && data.record_keys == FEED_KEY_LEGACY);
    data.settings.enabled = 1;
    data.retained = (feeding_schedule_t){feeding_latest(&data)->id, 200, 7400};
    assert(feeding_store_save(&data) == ESP_OK && feeding_store_open(&data) == ESP_OK);
    feeding_alarm_t alarm;
    feeding_alarm_rebase(&alarm, &data, true, 300);
    assert(alarm.armed && alarm.due == 7400 && data.prefs.ml[0] == 112);
    flash_size = 20768;
    assert(feeding_store_open(&data) == ESP_ERR_INVALID_STATE);
    flash_data.version = FEEDING_VERSION_WITH_PREFILLS;
    assert(feeding_store_open(&data) == ESP_OK && data.version == FEEDING_VERSION);
    assert(data.prefs.ml[0] == 112 && !data.prefs.recent_min && data.retained.due == 7400);
    data.prefs.ml[1] = FEED_PREFILL_RECENT;
    data.prefs.recent_min = 195;
    data.birth.interval_mode = FEED_INTERVAL_RECENT;
    data.prefs.stage[1] = FEED_GUIDE_FORMULA_MONTH_ONE;
    data.prefs.stage_ml[1] = 112;
    assert(feeding_store_save(&data) == ESP_OK && feeding_store_open(&data) == ESP_OK);
    assert(data.prefs.recent_min == 195 && data.prefs.stage_ml[1] == 112 && data.prefs.ml[1] == FEED_PREFILL_RECENT);
    data.prefs.ml[0] = FEED_PREFILL_AGE;
    assert(!feeding_validate(&data));
    data.prefs.ml[0] = 112;
    data.retained.stamp++;
    assert(!feeding_validate(&data));
    data.retained.stamp--;
    data.display.brightness = 0;
    assert(!feeding_validate(&data));
    data.display.brightness = 71;
    assert(!feeding_validate(&data));
    data.display.brightness = 100;
    data.display.timeout_index = FEED_TIMEOUT_COUNT;
    assert(!feeding_validate(&data));
    data.display.timeout_index = 0;
    data.display.power_save = 2;
    assert(!feeding_validate(&data));

    // An existing pre-upgrade reminder for nursing still fires once.
    feeding_defaults(&flash_data);
    flash_data.birth = (feeding_birth_settings_t){.birth_day = 1, .birth_minute = 1,
                                                   .interval_mode = FEED_INTERVAL_AUTO_FORMULA};
    assert(feeding_append(&flash_data, (feeding_record_t){.type = FEED_TYPE_NURSING, .stamp = 600}));
    flash_data.version = FEEDING_VERSION_WITH_PREFILLS;
    flash_size = 20768;
    assert(feeding_store_open(&data) == ESP_OK && data.retained.due == 7800);
    assert(data.record_volume == 45);
    assert(feeding_append(&data, (feeding_record_t){.type = FEED_TYPE_NURSING, .stamp = 8100}));
    feeding_alarm_rebase(&alarm, &data, true, 8100);
    assert(!alarm.due);
    // v13 already uses per-type scheduling. Ignore its padding without reviving a paused reminder.
    flash_size = sizeof(flash_data);
    flash_data.version = FEEDING_VERSION_WITH_RECENT;
    flash_data.record_silent = 1;
    flash_data.record_volume = 0xff;
    assert(feeding_store_open(&data) == ESP_OK && data.version == FEEDING_VERSION);
    assert(data.record_volume == 45 && data.record_silent && !data.retained.record_id);
    assert(data.count == 1 && feeding_latest(&data)->stamp == 600);
    data.record_volume = 25;
    assert(feeding_store_save(&data) == ESP_OK);
    assert(feeding_store_open(&data) == ESP_OK && data.record_silent && data.record_volume == 25);

    seed_v01_snapshot();
    flash_data.version = 4;
    assert(feeding_store_open(&data) == ESP_ERR_INVALID_STATE);
    assert(flash_data.version == 4 && flash_size == 16640);
    seed_v01_snapshot();
    fail_write = true;
    assert(feeding_store_open(&data) == ESP_FAIL && flash_data.version == 3 && flash_size == 16640);
    fail_write = false;
    assert(feeding_store_open(&data) == ESP_OK);
    assert(flash_data.version == FEEDING_VERSION && flash_size == sizeof(data));
    assert(data.count == 2 && data.clock_seed == 100 * MOVEMENT_DAY + 50000);
    assert(data.settings.enabled && data.settings.dark && data.settings.volume == 48);
    assert(data.record_volume == 45);
    assert(data.settings.interval_min == 155 && data.settings.first_at == 100 * MOVEMENT_DAY + 60000);
    assert(data.settings.formula_type == FEED_TYPE_LIQUID && data.settings.pattern == FEED_PATTERN_FORMULA);
    assert(data.birth_guide_done && data.birth.birth_day == 101 && !data.birth.birth_minute);
    assert(data.birth.interval_mode == FEED_INTERVAL_AUTO_FORMULA && data.record_silent && data.record_guard_disabled);
    assert(feeding_record_at(&data, 0)->id == 2 && feeding_record_at(&data, 0)->ml == 100);
    assert(feeding_record_at(&data, 1)->id == 1 && feeding_record_at(&data, 1)->ml == 80);
    assert(!feeding_record_at(&data, 0)->flags && !feeding_record_at(&data, 0)->edited_at);
    assert(feeding_append(&data, (feeding_record_t){.stamp = 220, .ml = 90, .edited_at = 401}));
    assert(feeding_store_save(&data) == ESP_OK);
    assert(feeding_store_open(&data) == ESP_OK && data.count == 3);
    assert(feeding_record_at(&data, 0)->edited_at == 401 && feeding_record_at(&data, 0)->id == 3);

    flash_data.version++;
    assert(feeding_store_open(&data) == ESP_ERR_INVALID_STATE);
    assert(feeding_store_save(&data) == ESP_ERR_INVALID_STATE && flash_data.version == FEEDING_VERSION + 1);
    flash_data.version = FEEDING_VERSION;
    flash_data.records[0].type = FEED_TYPE_COUNT;
    assert(feeding_store_open(&data) == ESP_ERR_INVALID_STATE);
    flash_size--;
    assert(feeding_store_open(&data) == ESP_ERR_INVALID_STATE);

    flash_size = 0;
    assert(feeding_store_open(&data) == ESP_OK);
    for (unsigned i = 0; i < FEEDING_CAPACITY; ++i) {
        assert(feeding_append(&data, (feeding_record_t){.stamp = 100 + i, .ml = 80}));
    }
    assert(feeding_store_save(&data) == ESP_OK);
    feeding_clear_records(&data);
    assert(feeding_store_save(&data) == ESP_OK);
    assert(feeding_store_open(&data) == ESP_OK);
    assert(!data.count && !data.head && !feeding_latest(&data));
    assert(!feeding_undo(&data));
    for (unsigned i = 0; i < FEEDING_CAPACITY; ++i) {
        assert(!data.records[i].stamp && !data.records[i].ml && !data.records[i].edited_at);
    }
    puts("Feeding storage tests passed");
}
