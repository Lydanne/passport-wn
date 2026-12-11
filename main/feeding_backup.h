#pragma once

#include "feeding_model.h"

enum {
    FEED_BACKUP_HEADER = 16,
    FEED_BACKUP_ENTRY = 20,
    FEED_BACKUP_MAX = FEED_BACKUP_HEADER + FEED_BACKUP_ENTRY * FEEDING_CAPACITY,
};

typedef struct {
    unsigned additions, uncertain, retained, changed, available;
    unsigned type_confirmed, amount_confirmed, review_type_confirmed, review_amount_confirmed;
    uint8_t review[FEEDING_CAPACITY / 8];
} feeding_import_t;

size_t feeding_backup_size(const feeding_data_t *data);
bool feeding_backup_write(const feeding_data_t *data, uint8_t *out, size_t size);
bool feeding_backup_read(const uint8_t *file, size_t size, unsigned *count);
// Access a record after validating the upload. Preparation compacts the records in the same buffer.
feeding_record_t feeding_backup_record(const uint8_t *file, unsigned index);
bool feeding_backup_prepare(const feeding_data_t *data, uint8_t *file, unsigned count,
                            feeding_import_t *report);
bool feeding_import_uncertain(const feeding_import_t *report, unsigned index);
