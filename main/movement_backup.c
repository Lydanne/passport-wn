#include "movement_backup.h"

#include "backup_format.h"

#include <stdlib.h>
#include <string.h>

static const uint8_t magic[] = {'P', 'A', 'S', 'S', 'T', 'D', 1, 0};

static uint32_t in_entry_order(const movement_log_t *log, unsigned index)
{
    uint32_t sequence = log->last_sequence - (log->count - 1 - index);
    return log->slots[movement_slot(sequence)] - 1;
}

size_t movement_backup_size(const movement_log_t *log)
{
    return MOVEMENT_BACKUP_HEADER_SIZE + 4 * log->count;
}

bool movement_backup_write(const movement_log_t *log, uint8_t *data, size_t size)
{
    if (log->count > MOVEMENT_CAPACITY || size != movement_backup_size(log)) {
        return false;
    }
    uint8_t *payload = data + MOVEMENT_BACKUP_HEADER_SIZE;
    memcpy(data, magic, sizeof(magic));
    backup_write_u32(data + 8, log->count);
    for (unsigned i = 0; i < log->count; ++i) {
        backup_write_u32(payload + 4 * i, in_entry_order(log, i));
    }
    backup_write_u32(data + 12, backup_crc32(payload, size - MOVEMENT_BACKUP_HEADER_SIZE));
    return true;
}

bool movement_backup_read(const uint8_t *data, size_t size, uint32_t *stamps,
                          unsigned capacity, unsigned *count)
{
    if (size < MOVEMENT_BACKUP_HEADER_SIZE || memcmp(data, magic, sizeof(magic))) {
        return false;
    }
    uint32_t entries = backup_read_u32(data + 8);
    if (entries > MOVEMENT_CAPACITY || entries > capacity ||
        size != MOVEMENT_BACKUP_HEADER_SIZE + 4 * entries) {
        return false;
    }
    const uint8_t *payload = data + MOVEMENT_BACKUP_HEADER_SIZE;
    if (backup_crc32(payload, size - MOVEMENT_BACKUP_HEADER_SIZE) != backup_read_u32(data + 12)) {
        return false;
    }
    // The destination may start at the input buffer. Decoded entries are
    // written behind the portion of the payload still being read.
    for (unsigned i = 0; i < entries; ++i) {
        uint32_t stamp = backup_read_u32(payload + 4 * i);
        if (!movement_stamp_valid(stamp)) {
            return false;
        }
        stamps[i] = stamp;
    }
    *count = entries;
    return true;
}

static int compare_stamps(const void *a, const void *b)
{
    uint32_t left = *(const uint32_t *)a;
    uint32_t right = *(const uint32_t *)b;
    return (left > right) - (left < right);
}

static unsigned stamp_lower_bound(const uint32_t *sorted, unsigned count, uint32_t stamp)
{
    unsigned first = 0;
    while (first < count) {
        unsigned mid = first + (count - first) / 2;
        if (sorted[mid] < stamp) {
            first = mid + 1;
        } else {
            count = mid;
        }
    }
    return first;
}

movement_backup_merge_t movement_backup_missing(const movement_log_t *log, uint32_t *stamps,
                                                 unsigned count, unsigned *missing)
{
    *missing = 0;
    if (!count || !log->count) {
        *missing = count;
        return count <= MOVEMENT_CAPACITY ? MOVEMENT_BACKUP_MERGE_OK : MOVEMENT_BACKUP_MERGE_FULL;
    }

    uint32_t *sorted = malloc(log->count * sizeof(*sorted));
    uint16_t *matched = calloc(log->count, sizeof(*matched));
    if (!sorted || !matched) {
        free(sorted);
        free(matched);
        return MOVEMENT_BACKUP_MERGE_NO_MEMORY;
    }
    for (unsigned i = 0; i < log->count; ++i) {
        sorted[i] = in_entry_order(log, i);
    }
    qsort(sorted, log->count, sizeof(*sorted), compare_stamps);

    unsigned added = 0;
    for (unsigned i = 0; i < count; ++i) {
        uint32_t stamp = stamps[i];
        unsigned first = stamp_lower_bound(sorted, log->count, stamp);
        if (first < log->count) {
            unsigned next = first + matched[first];
            if (next < log->count && sorted[next] == stamp) {
                ++matched[first];
                continue;
            }
        }
        stamps[added++] = stamp;
    }
    free(matched);
    free(sorted);

    if (added > MOVEMENT_CAPACITY - log->count || added > UINT32_MAX - log->last_sequence) {
        return MOVEMENT_BACKUP_MERGE_FULL;
    }
    *missing = added;
    return MOVEMENT_BACKUP_MERGE_OK;
}
