#include "feeding_backup.h"
#include "backup_format.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void update_crc(uint8_t *file, size_t size)
{
    backup_write_u32(file + 12, backup_crc32(file + FEED_BACKUP_HEADER, size - FEED_BACKUP_HEADER));
}

static void numbered_backups(void)
{
    feeding_data_t source, local;
    feeding_defaults(&source);
    feeding_defaults(&local);
    source.next_id = (UINT64_C(1) << 40) + 99;
    assert(feeding_append(&source, (feeding_record_t){.stamp = 10}));
    assert(feeding_append(&source, (feeding_record_t){.stamp = 20, .ml = 85, .type = FEED_TYPE_POWDER}));
    assert(feeding_append(&source, (feeding_record_t){
        .stamp = 20, .ml = 25, .type = FEED_TYPE_MIXED, .edited_at = 61,
        .flags = FEED_RECORD_DEFAULTS | FEED_RECORD_AMOUNT_CONFIRMED,
    }));
    size_t size = feeding_backup_size(&source);
    uint8_t *file = malloc(size);
    assert(file && feeding_backup_write(&source, file, size));

    unsigned count;
    assert(!feeding_backup_read(file, size - 1, &count));
    file[4] ^= 1;
    assert(!feeding_backup_read(file, size, &count));
    file[4] ^= 1;
    file[size - 1] ^= 1;
    assert(!feeding_backup_read(file, size, &count));
    assert(feeding_backup_write(&source, file, size));
    file[FEED_BACKUP_HEADER + 7] = 0x80;
    update_crc(file, size);
    assert(!feeding_backup_read(file, size, &count)); // Malformed even with a fresh CRC.
    assert(feeding_backup_write(&source, file, size));
    memcpy(file + FEED_BACKUP_HEADER + FEED_BACKUP_ENTRY + 8, file + FEED_BACKUP_HEADER + 8, 8);
    update_crc(file, size);
    assert(!feeding_backup_read(file, size, &count)); // IDs must be unique within an upload.
    assert(feeding_backup_write(&source, file, size));
    backup_write_u32(file + FEED_BACKUP_HEADER + 16, UINT32_MAX);
    update_crc(file, size);
    assert(!feeding_backup_read(file, size, &count));

    assert(feeding_backup_write(&source, file, size) && feeding_backup_read(file, size, &count) && count == 3);
    feeding_record_t original = feeding_backup_record(file, 0);
    assert(original.stamp == 10 && original.id > UINT32_MAX && !original.ml && !original.edited_at);
    assert(feeding_backup_record(file, 1).ml == 85 && feeding_backup_record(file, 2).ml == 25);
    assert(feeding_backup_record(file, 2).edited_at == 61);
    assert(feeding_backup_record(file, 2).flags == (FEED_RECORD_DEFAULTS | FEED_RECORD_AMOUNT_CONFIRMED));
    file[6] = 3;
    assert(!feeding_backup_read(file, size, &count)); // Version 3 required the flags byte to be zero.
    file[FEED_BACKUP_HEADER + 2 * FEED_BACKUP_ENTRY + 7] = 0;
    update_crc(file, size);
    assert(feeding_backup_read(file, size, &count) && !feeding_backup_record(file, 2).flags);
    assert(feeding_backup_write(&source, file, size) && feeding_backup_read(file, size, &count));
    assert(feeding_append(&local, original));
    assert(feeding_update(&local, 0, (feeding_record_t){.stamp = 11, .ml = 90, .type = FEED_TYPE_POWDER}, 30));
    assert(feeding_latest(&local)->id == original.id);

    feeding_import_t report;
    assert(feeding_backup_prepare(&local, file, count, &report));
    assert(report.additions == 2 && report.retained == 1 && report.changed == 1 && !report.uncertain);
    assert(feeding_append(&local, feeding_backup_record(file, 0)));
    assert(feeding_append(&local, feeding_backup_record(file, 1)));
    assert(feeding_record_at(&local, 2)->ml == 90 && feeding_record_at(&local, 2)->stamp == 11);
    assert(feeding_record_at(&local, 2)->edited_at == 31 && feeding_record_at(&local, 0)->edited_at == 61);
    assert(feeding_backup_write(&source, file, size) && feeding_backup_read(file, size, &count));
    assert(feeding_backup_prepare(&local, file, count, &report) && !report.additions);
    assert(report.retained == 3 && report.changed == 1);

    // Distinct IDs at an already stored time are shown for inspection, not matched automatically.
    assert(feeding_backup_write(&source, file, size));
    backup_write_u32(file + FEED_BACKUP_HEADER, 20);
    backup_write_u32(file + FEED_BACKUP_HEADER + 8, 8000);
    update_crc(file, size);
    assert(feeding_backup_read(file, size, &count));
    assert(feeding_backup_prepare(&local, file, count, &report));
    assert(report.additions == 1 && report.uncertain == 1 && feeding_import_uncertain(&report, 0));
    for (unsigned i = 0; local.count < FEEDING_CAPACITY; ++i) {
        assert(feeding_append(&local, (feeding_record_t){.stamp = 200 + i}));
    }
    assert(feeding_backup_write(&source, file, size));
    backup_write_u32(file + FEED_BACKUP_HEADER + 8, 8000);
    update_crc(file, size);
    assert(feeding_backup_read(file, size, &count));
    assert(!feeding_backup_prepare(&local, file, count, &report));
    assert(local.count == FEEDING_CAPACITY && report.additions == 1);
    free(file);
}

static void legacy_backups(void)
{
    uint8_t file[FEED_BACKUP_HEADER + 16] = {'P', 'A', 'S', 'S', 'W', 'N', 1, 0};
    uint8_t *entries = file + FEED_BACKUP_HEADER;
    backup_write_u32(file + 8, 2);
    backup_write_u32(entries, 100);
    backup_write_u32(entries + 4, (FEED_TYPE_POWDER << 16) | 75);
    memcpy(entries + 8, entries, 8);
    update_crc(file, sizeof(file));
    unsigned count;
    assert(feeding_backup_read(file, sizeof(file), &count) && count == 2);
    feeding_data_t local;
    feeding_defaults(&local);
    feeding_import_t report;
    assert(feeding_backup_prepare(&local, file, count, &report) && report.additions == 2);
    assert(feeding_append(&local, feeding_backup_record(file, 0)));
    assert(feeding_backup_prepare(&local, file, count, &report));
    assert(report.additions == 1 && report.uncertain == 1 && report.retained == 1);
    assert(feeding_append(&local, feeding_backup_record(file, 0)));

    memcpy(entries + 8, entries, 8);
    update_crc(file, sizeof(file));
    assert(feeding_backup_read(file, sizeof(file), &count));
    assert(feeding_backup_prepare(&local, file, count, &report) && !report.additions && report.retained == 2);

    file[6] = 2;
    backup_write_u32(file + 8, 1);
    backup_write_u32(entries + 8, 20);
    backup_write_u32(entries + 12, 3);
    update_crc(file, sizeof(file));
    assert(feeding_backup_read(file, sizeof(file), &count) && count == 1);
    assert(!feeding_backup_read(file, sizeof(file) - 1, &count));
    feeding_record_t v2 = feeding_backup_record(file, 0);
    assert(v2.id == (3 * (UINT64_C(1) << 32) + 20) && v2.ml == 75 && !v2.flags && !v2.edited_at);
    assert(feeding_append(&local, v2));
    assert(feeding_backup_prepare(&local, file, 1, &report) && !report.additions && report.retained == 1);
    file[6] = 5;
    assert(!feeding_backup_read(file, sizeof(file), &count));
}

int main(void)
{
    numbered_backups();
    legacy_backups();
    puts("Feeding backup tests passed");
}
