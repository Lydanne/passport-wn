#include "feeding_backup.h"

#include <string.h>

#include "backup_format.h"

static const uint8_t magic[] = {'P', 'A', 'S', 'S', 'W', 'N'};
enum { LEGACY_FORMAT = 1, RECORD_ID_FORMAT = 2 };

static unsigned entry_size(const uint8_t *file)
{
    return file[6] == LEGACY_FORMAT ? FEED_BACKUP_V1_ENTRY : FEED_BACKUP_ENTRY;
}

static uint64_t entry_id(const uint8_t *entry)
{
    return (uint64_t)backup_read_u32(entry + 12) << 32 | backup_read_u32(entry + 8);
}

size_t feeding_backup_size(const feeding_data_t *data)
{
    return FEED_BACKUP_HEADER + FEED_BACKUP_ENTRY * data->count;
}

bool feeding_backup_write(const feeding_data_t *data, uint8_t *out, size_t size)
{
    if (data->count > FEEDING_CAPACITY || size != feeding_backup_size(data)) {
        return false;
    }

    memcpy(out, magic, sizeof(magic));
    out[6] = RECORD_ID_FORMAT;
    out[7] = 0;
    backup_write_u32(out + 8, data->count);
    uint8_t *payload = out + FEED_BACKUP_HEADER;
    for (unsigned i = 0; i < data->count; ++i) {
        const feeding_record_t *record = feeding_record_at(data, data->count - 1 - i);
        uint8_t *entry = payload + FEED_BACKUP_ENTRY * i;
        backup_write_u32(entry, record->stamp);
        backup_write_u32(entry + 4, (uint32_t)record->type << 16 | record->ml);
        backup_write_u32(entry + 8, (uint32_t)record->id);
        backup_write_u32(entry + 12, (uint32_t)(record->id >> 32));
    }
    backup_write_u32(out + 12, backup_crc32(payload, size - FEED_BACKUP_HEADER));
    return true;
}

feeding_record_t feeding_backup_record(const uint8_t *file, unsigned index)
{
    const uint8_t *entry = file + FEED_BACKUP_HEADER + entry_size(file) * index;
    uint32_t details = backup_read_u32(entry + 4);
    return (feeding_record_t){
        .stamp = backup_read_u32(entry), .ml = (uint16_t)details,
        .type = (uint8_t)(details >> 16), .reserved = (uint8_t)(details >> 24),
        .id = file[6] == RECORD_ID_FORMAT ? entry_id(entry) : 0,
    };
}

bool feeding_backup_read(uint8_t *file, size_t size, unsigned *count)
{
    if (size < FEED_BACKUP_HEADER || memcmp(file, magic, sizeof(magic)) || file[7] ||
        (file[6] != LEGACY_FORMAT && file[6] != RECORD_ID_FORMAT)) {
        return false;
    }
    uint32_t entries = backup_read_u32(file + 8);
    const uint8_t *payload = file + FEED_BACKUP_HEADER;
    if (entries > FEEDING_CAPACITY || size != FEED_BACKUP_HEADER + entry_size(file) * entries ||
        backup_crc32(payload, size - FEED_BACKUP_HEADER) != backup_read_u32(file + 12)) {
        return false;
    }
    for (unsigned i = 0; i < entries; ++i) {
        feeding_record_t record = feeding_backup_record(file, i);
        if (!feeding_record_valid(record)) {
            return false;
        }
        if (file[6] == RECORD_ID_FORMAT) {
            if (!record.id) {
                return false;
            }
            for (unsigned j = 0; j < i; ++j) {
                if (entry_id(payload + FEED_BACKUP_ENTRY * j) == record.id) {
                    return false;
                }
            }
        }
    }
    *count = entries;
    return true;
}

static bool bit_set(const uint8_t *flags, unsigned index)
{
    return flags[index / 8] & (1u << (index % 8));
}

static void mark(uint8_t *flags, unsigned index)
{
    flags[index / 8] |= 1u << (index % 8);
}

bool feeding_import_uncertain(const feeding_import_t *report, unsigned index)
{
    return bit_set(report->review, index);
}

bool feeding_backup_prepare(const feeding_data_t *data, uint8_t *file, unsigned count,
                            feeding_import_t *report)
{
    uint8_t legacy_matched[FEEDING_CAPACITY / 8] = {0};
    *report = (feeding_import_t){.legacy = file[6] == LEGACY_FORMAT};
    unsigned width = entry_size(file);
    uint8_t *payload = file + FEED_BACKUP_HEADER;
    for (unsigned i = 0; i < count; ++i) {
        feeding_record_t incoming = feeding_backup_record(file, i);
        const feeding_record_t *match = NULL;
        bool same_time = false;
        for (unsigned j = 0; j < data->count; ++j) {
            const feeding_record_t *local = feeding_record_at(data, j);
            same_time |= local->stamp == incoming.stamp;
            if (report->legacy ? (local->stamp == incoming.stamp && !bit_set(legacy_matched, j))
                               : local->id == incoming.id) {
                match = local;
                if (report->legacy) {
                    mark(legacy_matched, j);
                }
                break;
            }
        }
        if (match) {
            ++report->retained;
            if (match->stamp != incoming.stamp || match->ml != incoming.ml || match->type != incoming.type) {
                ++report->changed;
            }
            continue;
        }
        // Without a stable ID an edited legacy record cannot be matched after a time change.
        if (same_time || (report->legacy && data->count)) {
            mark(report->review, report->additions);
            ++report->uncertain;
        }
        memmove(payload + width * report->additions, payload + width * i, width);
        ++report->additions;
    }
    return report->additions <= FEEDING_CAPACITY - data->count;
}
