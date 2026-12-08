#include "feeding_store.h"

#include "esp_random.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *const partition = "movement"; // Existing passport-wn baseline partition.
static const char *const name = "feeding";
static const char *const snapshot = "snapshot";
static nvs_handle_t s_handle;

static uint64_t initial_record_id(void)
{
    uint64_t seed;
    esp_fill_random(&seed, sizeof(seed));
    // Allocate from a randomly chosen range, independent of the device MAC and clock.
    return (seed & (UINT64_MAX >> 1)) + 1;
}

esp_err_t feeding_store_open(feeding_data_t *data)
{
    feeding_defaults(data);
    esp_err_t error = nvs_flash_init_partition(partition);
    if (error == ESP_OK) {
        error = nvs_open_from_partition(partition, name, NVS_READWRITE, &s_handle);
    }
    if (error != ESP_OK) {
        return error;
    }
    size_t size = sizeof(*data);
    error = nvs_get_blob(s_handle, snapshot, data, &size);
    if (error == ESP_ERR_NVS_NOT_FOUND) {
        data->next_id = initial_record_id();
        return ESP_OK;
    }
    if (error == ESP_OK && size == sizeof(*data)) {
        if (data->version >= FEEDING_VERSION_WITHOUT_CONFIRMATION &&
            data->version <= FEEDING_VERSION_WITH_PREPARATION_PRESETS) {
            // The guide flag occupies padding in earlier snapshots with the same layout.
            data->birth_guide_done = data->clock_seed || data->birth.birth_day;
            data->version = FEEDING_VERSION;
        }
        if (feeding_validate(data)) {
            return ESP_OK;
        }
    }
    if (error == ESP_OK && size >= sizeof(data->version) && data->version &&
        data->version < FEEDING_VERSION_WITHOUT_CONFIRMATION) {
        // Start fresh on upgrade. Replace only this application's snapshot.
        feeding_defaults(data);
        data->next_id = initial_record_id();
        error = feeding_store_save(data);
        if (error == ESP_OK) {
            return ESP_OK;
        }
    }
    feeding_defaults(data);
    nvs_close(s_handle);
    s_handle = 0;
    return error == ESP_OK ? ESP_ERR_INVALID_STATE : error;
}

esp_err_t feeding_store_save(const feeding_data_t *data)
{
    if (!s_handle || !feeding_validate(data)) {
        return ESP_ERR_INVALID_STATE;
    }
    // NVS publishes one blob index at a time. A record and its metadata change together.
    esp_err_t error = nvs_set_blob(s_handle, snapshot, data, sizeof(*data));
    return error == ESP_OK ? nvs_commit(s_handle) : error;
}
