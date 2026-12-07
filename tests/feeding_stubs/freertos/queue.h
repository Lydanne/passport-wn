#pragma once

#include <stdint.h>
#include "freertos/task.h"

typedef void *QueueHandle_t;
#define pdTRUE 1
#define portMAX_DELAY UINT32_MAX

QueueHandle_t xQueueCreate(unsigned length, unsigned size);
int xQueueReceive(QueueHandle_t queue, void *value, TickType_t wait);
int xQueueSend(QueueHandle_t queue, const void *value, TickType_t wait);
int xQueueOverwrite(QueueHandle_t queue, const void *value);
int xQueueReset(QueueHandle_t queue);
void vQueueDelete(QueueHandle_t queue);
