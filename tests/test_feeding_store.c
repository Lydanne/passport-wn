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

static void seed_legacy(unsigned version, unsigned interval_mode)
{
    uint8_t *raw = (uint8_t *)&flash_data;
    memset(raw, 0, sizeof(flash_data));
    backup_write_u32(raw, version);
    raw[12] = 180;
    raw[14] = 1;
    raw[15] = 55;
    raw[16] = 6;
    raw[17] = FEED_TYPE_POWDER;
    backup_write_u32(raw + 164, 11000);
    raw[228] = 2;
    raw[230] = 1;
    raw[232] = 1;
    raw[234] = 1;
    // Two active slots straddle the ring head.
    backup_write_u32(raw + 236, 200);
    backup_write_u32(raw + 240, (FEED_TYPE_POWDER << 16) | 100);
    backup_write_u32(raw + 8420, 100);
    flash_size = 8428;
    if (version == 2) {
        raw[8428] = 101;
        raw[8430] = 1;
        raw[8431] = interval_mode;
        flash_size = 8432;
    }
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
    data.settings.month = 6;
    data.record_guard_disabled = 1;
    data.settings.enabled = 1;
    assert(feeding_append(&data, (feeding_record_t){.stamp = 200, .ml = 100, .type = FEED_TYPE_POWDER}));
    assert(feeding_settle(&data, 11000));
    assert(feeding_store_save(&data) == ESP_OK);

    fail_write = true;
    assert(feeding_undo(&data));
    assert(feeding_store_save(&data) == ESP_FAIL);
    assert(feeding_store_open(&data) == ESP_OK);
    assert(data.count == 1 && data.settings.month == 6 && data.settled[0] == 11000);
    assert(data.record_guard_disabled == 1);
    assert(feeding_record_at(&data, 0)->ml == 100);

    seed_legacy(1, 0);
    assert(feeding_store_open(&data) == ESP_FAIL && flash_size == 8428);
    assert(data.count == 2 && feeding_record_at(&data, 0)->ml == 100);
    fail_write = false;
    assert(feeding_store_open(&data) == ESP_OK);
    assert(data.version == FEEDING_VERSION && data.count == 2 && data.settings.month == 6);
    assert(data.record_guard_disabled && data.settled[0] == 11000);
    assert(data.settings.formula_type == FEED_TYPE_POWDER && data.settings.pattern == FEED_PATTERN_UNKNOWN);
    assert(!data.birth.birth_day && !data.birth.age_automatic && data.birth.interval_mode == FEED_INTERVAL_MANUAL);
    uint64_t migrated_id = feeding_record_at(&data, 0)->id;
    assert(migrated_id && feeding_record_at(&data, 1)->id != migrated_id);
    assert(feeding_record_at(&data, 1)->stamp == 100 && flash_size == sizeof(data));
    assert(feeding_store_open(&data) == ESP_OK);
    assert(feeding_record_at(&data, 0)->id == migrated_id);

    seed_legacy(2, FEED_INTERVAL_AUTO_FORMULA);
    assert(feeding_store_open(&data) == ESP_OK);
    assert(data.birth.birth_day == 101 && data.birth.age_automatic && data.birth.interval_mode == FEED_INTERVAL_AUTO_FORMULA);
    assert(data.settings.formula_type == FEED_TYPE_POWDER && data.settings.pattern == FEED_PATTERN_FORMULA);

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
    for (unsigned i = 0; i <= FEEDING_CAPACITY; ++i) {
        assert(feeding_append(&data, (feeding_record_t){.stamp = 100 + i, .ml = 80}));
    }
    assert(feeding_store_save(&data) == ESP_OK);
    feeding_clear_records(&data);
    assert(feeding_store_save(&data) == ESP_OK);
    assert(feeding_store_open(&data) == ESP_OK);
    assert(!data.count && !data.head && !feeding_latest(&data));
    assert(!feeding_undo(&data));
    for (unsigned i = 0; i < FEEDING_CAPACITY; ++i) {
        assert(!data.records[i].stamp && !data.records[i].ml);
    }
    puts("Feeding storage tests passed");
}
