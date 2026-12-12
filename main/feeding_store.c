#include "feeding_store.h"

#include <string.h>

#include "esp_random.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *const partition = "movement"; // Existing passport-wn baseline partition.
static const char *const name = "feeding";
static const char *const snapshot = "snapshot";
static nvs_handle_t s_handle;

enum { SNAPSHOT_V01 = 3 };

// Layout written by v0.1.0. It stored a birth date without a time and had no record confirmation flags.
typedef struct {
    uint32_t version, clock_seed;
    struct {
        uint32_t first_at;
        uint16_t interval_min;
        uint8_t enabled, volume, month, formula_type, special, dark, pattern, reserved[3];
    } settings;
    feeding_plan_t plans[FEEDING_PLAN_SLOTS];
    uint32_t settled[FEEDING_SETTLED_SLOTS];
    uint16_t count, head;
    uint8_t next_settled, record_silent, record_guard_disabled, reserved;
    uint16_t birth_day;
    uint8_t age_automatic, interval_mode;
    uint64_t next_id;
} legacy_header_t;

typedef struct {
    uint32_t stamp;
    uint16_t ml;
    uint8_t type, reserved;
    uint64_t id;
} legacy_record_t;

enum { SNAPSHOT_V01_SIZE = sizeof(legacy_header_t) + FEEDING_CAPACITY * sizeof(legacy_record_t) };
_Static_assert(sizeof(legacy_header_t) == 256 && sizeof(legacy_record_t) == 16, "v0.1.0 snapshot layout");
_Static_assert(offsetof(feeding_data_t, records) >= sizeof(legacy_header_t), "In-place migration");

static uint64_t initial_record_id(void)
{
    uint64_t seed;
    esp_fill_random(&seed, sizeof(seed));
    // Allocate from a randomly chosen range, independent of the device MAC and clock.
    return (seed & (UINT64_MAX >> 1)) + 1;
}

static void migrate_preferences(feeding_data_t *data)
{
    // Old fixed amounts only had an unambiguous destination for a single bottle type.
    feeding_type_t type = feeding_record_type(&data->settings);
    if (type == FEED_TYPE_EXPRESSED) {
        data->prefs.milk_type = type;
    } else if (type == FEED_TYPE_MIXED) {
        data->prefs.mixed_type = type;
    }
    if (data->settings.default_ml && data->settings.default_ml <= FEEDING_MAX_ML) {
        if (type >= FEED_TYPE_EXPRESSED && type <= FEED_TYPE_LIQUID) {
            data->prefs.ml[type - FEED_TYPE_EXPRESSED] = data->settings.default_ml;
        }
        data->settings.default_ml = 0;
    }
    data->version = FEEDING_VERSION;
}

static bool migrate_v01(feeding_data_t *data)
{
    legacy_header_t old;
    const uint8_t *bytes = (const uint8_t *)data;
    memcpy(&old, bytes, sizeof(old));
    if (old.count > FEEDING_CAPACITY || old.head >= FEEDING_CAPACITY || old.age_automatic > 1) {
        return false;
    }

    // Expand from the end to avoid overwriting any legacy slot that has yet to be read.
    for (unsigned slot = FEEDING_CAPACITY; slot-- > 0;) {
        feeding_record_t record = {0};
        unsigned age = (old.head + FEEDING_CAPACITY - 1 - slot) % FEEDING_CAPACITY;
        if (age < old.count) {
            legacy_record_t saved;
            memcpy(&saved, bytes + sizeof(old) + slot * sizeof(saved), sizeof(saved));
            if (saved.reserved || saved.type >= FEED_TYPE_MIXED) {
                return false;
            }
            record = (feeding_record_t){.stamp = saved.stamp, .ml = saved.ml, .type = saved.type, .id = saved.id};
        }
        data->records[slot] = record;
    }

    memset(data, 0, offsetof(feeding_data_t, records));
    data->version = FEEDING_VERSION;
    data->record_keys = FEED_KEY_LEGACY;
    data->clock_seed = old.clock_seed;
    data->settings = (feeding_settings_t){
        .first_at = old.settings.first_at, .interval_min = old.settings.interval_min,
        .enabled = old.settings.enabled, .volume = old.settings.volume, .formula_type = old.settings.formula_type,
        .special = old.settings.special, .dark = old.settings.dark, .pattern = old.settings.pattern,
    };
    memcpy(data->plans, old.plans, sizeof(data->plans));
    memcpy(data->settled, old.settled, sizeof(data->settled));
    data->count = old.count;
    data->head = old.head;
    data->next_settled = old.next_settled;
    data->record_silent = old.record_silent;
    data->record_guard_disabled = old.record_guard_disabled;
    data->birth.birth_day = old.birth_day;
    data->birth.interval_mode = old.interval_mode;
    data->birth_guide_done = old.clock_seed || old.birth_day;
    data->next_id = old.next_id;
    migrate_preferences(data);
    return feeding_validate(data);
}

// Older snapshots applied the profile interval to every feed. Preserve that one
// deadline when the actual type or a missing time would now change the schedule.
static void migrate_active_interval(feeding_data_t *data)
{
    if (data->retained.record_id || !data->settings.enabled ||
        data->birth.interval_mode != FEED_INTERVAL_AUTO_FORMULA) {
        return;
    }
    const feeding_record_t *latest = feeding_latest(data);
    if (!latest) {
        return;
    }
    feeding_birth_settings_t birth = data->birth;
    if (birth.birth_day && !birth.birth_minute) {
        birth.birth_minute = 1; // Old firmware used midnight when the time was missing.
    }
    unsigned old = feeding_reminder_minutes(&data->settings, &data->prefs, birth, FEED_TYPE_POWDER, true, latest->stamp);
    unsigned current = feeding_reminder_minutes(&data->settings, &data->prefs, data->birth,
                                                latest->type, true, latest->stamp);
    uint32_t due = latest->stamp + old * 60u;
    if (old && old != current && movement_stamp_valid(due)) {
        data->retained = (feeding_schedule_t){latest->id, latest->stamp, due};
    }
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
    bool needs_interval = error == ESP_OK && data->version < FEEDING_VERSION_WITH_RECENT;
    if (error == ESP_OK && size == sizeof(*data) && data->version == FEEDING_VERSION_WITH_RECENT) {
        // v13 has the same size but the volume byte used to be padding.
        data->record_volume = FEED_RECORD_VOLUME_DEFAULT;
        data->version = FEEDING_VERSION;
    }
    // Older blobs leave the suffix initialized by feeding_defaults intact.
    if (error == ESP_OK && size == offsetof(feeding_data_t, prefs.recent_min) &&
        data->version == FEEDING_VERSION_WITH_PREFILLS && data->birth.interval_mode < FEED_INTERVAL_RECENT) {
        data->version = FEEDING_VERSION;
        size = sizeof(*data);
    }
    if (error == ESP_OK && size == offsetof(feeding_data_t, retained) &&
        data->version == FEEDING_VERSION_WITH_DISPLAY) {
        migrate_preferences(data);
        size = sizeof(*data);
    }
    if (error == ESP_OK && size == offsetof(feeding_data_t, display) &&
        data->version <= FEEDING_VERSION_WITH_RECORD_KEYS) {
        if (data->version >= FEEDING_VERSION_WITHOUT_CONFIRMATION &&
            data->version <= FEEDING_VERSION_WITH_BIRTH_GUIDE) {
            if (data->version < FEEDING_VERSION_WITH_BIRTH_GUIDE) {
                data->birth_guide_done = data->clock_seed || data->birth.birth_day;
            }
            // Earlier snapshots used this byte as padding.
            data->record_keys = FEED_KEY_LEGACY;
            migrate_preferences(data);
        } else if (data->version == FEEDING_VERSION_CENTER_ONLY && data->record_keys < FEED_TYPE_COUNT) {
            data->record_keys = feeding_key_set(FEED_KEY_LEGACY, FEED_CENTER, data->record_keys);
            migrate_preferences(data);
        } else if (data->version == FEEDING_VERSION_WITH_RECORD_KEYS) {
            migrate_preferences(data);
        }
        size = sizeof(*data);
    }
    if (error == ESP_OK && size == sizeof(*data) && feeding_validate(data)) {
        if (needs_interval) {
            migrate_active_interval(data);
        }
        return ESP_OK;
    }
    if (error == ESP_OK && size == SNAPSHOT_V01_SIZE && data->version == SNAPSHOT_V01 && migrate_v01(data)) {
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
