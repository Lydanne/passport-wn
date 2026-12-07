#include "feeding_backup.h"

#include <string.h>

#include "backup_format.h"

static const uint8_t magic[] = {'P', 'A', 'S', 'S', 'W', 'N'};
enum { BACKUP_VERSION_WITHOUT_CONFIRMATION = 3, BACKUP_VERSION = 4 };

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
    out[6] = BACKUP_VERSION;
    out[7] = 0;
    backup_write_u32(out + 8, data->count);
    uint8_t *payload = out + FEED_BACKUP_HEADER;
    for (unsigned i = 0; i < data->count; ++i) {
        const feeding_record_t *record = feeding_record_at(data, data->count - 1 - i);
        uint8_t *entry = payload + FEED_BACKUP_ENTRY * i;
        backup_write_u32(entry, record->stamp);
        backup_write_u32(entry + 4, (uint32_t)record->flags << 24 | (uint32_t)record->type << 16 | record->ml);
        backup_write_u32(entry + 8, (uint32_t)record->id);
        backup_write_u32(entry + 12, (uint32_t)(record->id >> 32));
        backup_write_u32(entry + 16, record->edited_at);
    }
    backup_write_u32(out + 12, backup_crc32(payload, size - FEED_BACKUP_HEADER));
    return true;
}

feeding_record_t feeding_backup_record(const uint8_t *file, unsigned index)
{
    const uint8_t *entry = file + FEED_BACKUP_HEADER + FEED_BACKUP_ENTRY * index;
    uint32_t details = backup_read_u32(entry + 4);
    return (feeding_record_t){
        .stamp = backup_read_u32(entry), .ml = (uint16_t)details,
        .type = (uint8_t)(details >> 16), .flags = (uint8_t)(details >> 24),
        .id = entry_id(entry), .edited_at = backup_read_u32(entry + 16),
    };
}

bool feeding_backup_read(uint8_t *file, size_t size, unsigned *count)
{
    if (size < FEED_BACKUP_HEADER || memcmp(file, magic, sizeof(magic)) ||
        (file[6] != BACKUP_VERSION && file[6] != BACKUP_VERSION_WITHOUT_CONFIRMATION) || file[7]) {
        return false;
    }
    uint32_t entries = backup_read_u32(file + 8);
    const uint8_t *payload = file + FEED_BACKUP_HEADER;
    if (entries > FEEDING_CAPACITY || size != FEED_BACKUP_HEADER + FEED_BACKUP_ENTRY * entries ||
        backup_crc32(payload, size - FEED_BACKUP_HEADER) != backup_read_u32(file + 12)) {
        return false;
    }
    for (unsigned i = 0; i < entries; ++i) {
        feeding_record_t record = feeding_backup_record(file, i);
        if (!record.id || !feeding_record_valid(record) ||
            (file[6] == BACKUP_VERSION_WITHOUT_CONFIRMATION && record.flags)) {
            return false;
        }
        for (unsigned j = 0; j < i; ++j) {
            if (entry_id(payload + FEED_BACKUP_ENTRY * j) == record.id) {
                return false;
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
    *report = (feeding_import_t){0};
    uint8_t *payload = file + FEED_BACKUP_HEADER;
    for (unsigned i = 0; i < count; ++i) {
        feeding_record_t incoming = feeding_backup_record(file, i);
        const feeding_record_t *match = NULL;
        bool same_time = false;
        for (unsigned j = 0; j < data->count; ++j) {
            const feeding_record_t *local = feeding_record_at(data, j);
            same_time |= local->stamp == incoming.stamp;
            if (local->id == incoming.id) {
                match = local;
                break;
            }
        }
        if (match) {
            ++report->retained;
            if (!feeding_record_same_values(match, &incoming) || match->edited_at != incoming.edited_at ||
                match->flags != incoming.flags) {
                ++report->changed;
            }
            continue;
        }
        if (same_time) {
            mark(report->review, report->additions);
            ++report->uncertain;
        }
        memmove(payload + FEED_BACKUP_ENTRY * report->additions, payload + FEED_BACKUP_ENTRY * i,
                FEED_BACKUP_ENTRY);
        ++report->additions;
    }
    return report->additions + data->count <= FEEDING_CAPACITY;
}
