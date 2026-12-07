#include "feeding_store.h"

#include <string.h>

#include "esp_random.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *const partition = "movement"; // Existing passport-wn baseline partition.
static const char *const name = "feeding";
static const char *const snapshot = "snapshot";
static nvs_handle_t s_handle;

typedef struct {
    uint32_t version, clock_seed;
    struct {
        uint32_t first_at;
        uint16_t interval_min;
        uint8_t enabled, volume, month, type, special, dark;
    } settings;
    feeding_plan_t plans[FEEDING_PLAN_SLOTS];
    uint32_t settled[FEEDING_SETTLED_SLOTS];
    uint16_t count, head;
    uint8_t next_settled, record_silent, record_guard_disabled, reserved;
} legacy_header_t;

typedef struct {
    uint32_t stamp;
    uint16_t ml;
    uint8_t type, reserved;
} legacy_record_t;

enum {
    LEGACY_V1_SIZE = sizeof(legacy_header_t) + FEEDING_CAPACITY * sizeof(legacy_record_t),
    LEGACY_V2_SIZE = LEGACY_V1_SIZE + sizeof(feeding_birth_settings_t),
};
_Static_assert(LEGACY_V1_SIZE == 8428 && LEGACY_V2_SIZE == 8432, "Legacy snapshot layout");
_Static_assert(offsetof(feeding_data_t, records) >= sizeof(legacy_header_t), "In-place expansion");

static uint64_t initial_record_id(void)
{
    uint64_t seed;
    esp_fill_random(&seed, sizeof(seed));
    // Allocate from a randomly chosen range, independent of the device MAC and clock.
    return (seed & (UINT64_MAX >> 1)) + 1;
}

static bool migrate_legacy(feeding_data_t *data, size_t size)
{
    uint8_t *bytes = (uint8_t *)data;
    legacy_header_t old;
    feeding_birth_settings_t birth = {0};
    memcpy(&old, bytes, sizeof(old));
    if (old.version == 2 && size == LEGACY_V2_SIZE) {
        memcpy(&birth, bytes + LEGACY_V1_SIZE, sizeof(birth));
    } else if (old.version != 1 || size != LEGACY_V1_SIZE) {
        return false;
    }
    if (old.head >= FEEDING_CAPACITY || old.count > FEEDING_CAPACITY ||
        old.settings.type >= FEED_TYPE_COUNT) {
        return false;
    }
    for (unsigned i = 0; i < FEEDING_PLAN_SLOTS; ++i) {
        if (old.plans[i].type >= FEED_TYPE_COUNT ||
            (old.version == 1 && old.plans[i].interval_units)) {
            return false;
        }
    }

    uint64_t seed = initial_record_id();
    // Read the legacy records from the end so widening them never overwrites an unread entry.
    for (unsigned slot = FEEDING_CAPACITY; slot-- > 0;) {
        unsigned age = (old.head + FEEDING_CAPACITY - 1 - slot) % FEEDING_CAPACITY;
        feeding_record_t record = {0};
        if (age < old.count) {
            legacy_record_t legacy;
            memcpy(&legacy, bytes + sizeof(old) + slot * sizeof(legacy), sizeof(legacy));
            record = (feeding_record_t){
                .stamp = legacy.stamp, .ml = legacy.ml, .type = legacy.type,
                .reserved = legacy.reserved, .id = seed + old.count - 1 - age,
            };
        }
        data->records[slot] = record;
    }

    data->version = FEEDING_VERSION;
    data->clock_seed = old.clock_seed;
    data->settings = (feeding_settings_t){
        .first_at = old.settings.first_at, .interval_min = old.settings.interval_min,
        .enabled = old.settings.enabled, .volume = old.settings.volume, .month = old.settings.month,
        .special = old.settings.special, .dark = old.settings.dark,
    };
    switch (old.settings.type) {
    case FEED_TYPE_NURSING: data->settings.pattern = FEED_PATTERN_NURSING; break;
    case FEED_TYPE_EXPRESSED: data->settings.pattern = FEED_PATTERN_EXPRESSED; break;
    case FEED_TYPE_POWDER:
    case FEED_TYPE_LIQUID:
        data->settings.formula_type = old.settings.type;
        if (birth.interval_mode == FEED_INTERVAL_AUTO_FORMULA) {
            data->settings.pattern = FEED_PATTERN_FORMULA;
        }
        break;
    default: break;
    }
    memcpy(data->plans, old.plans, sizeof(data->plans));
    memcpy(data->settled, old.settled, sizeof(data->settled));
    data->count = old.count;
    data->head = old.head;
    data->next_settled = old.next_settled;
    data->record_silent = old.record_silent;
    data->record_guard_disabled = old.record_guard_disabled;
    data->reserved = 0;
    data->birth = birth;
    data->next_id = seed + old.count;
    return feeding_validate(data);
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
    if (error == ESP_OK && size == sizeof(*data) && feeding_validate(data)) {
        return ESP_OK;
    }
    if (error == ESP_OK && (size == LEGACY_V1_SIZE || size == LEGACY_V2_SIZE) &&
        migrate_legacy(data, size)) {
        // Publish migrated IDs before exporting them. A failed write leaves the legacy log readable.
        error = feeding_store_save(data);
        if (error == ESP_OK) {
            return ESP_OK;
        }
    } else {
        feeding_defaults(data);
    }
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
