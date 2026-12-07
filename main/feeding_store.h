#pragma once

#include "esp_err.h"
#include "feeding_model.h"

esp_err_t feeding_store_open(feeding_data_t *data);
esp_err_t feeding_store_save(const feeding_data_t *data);
