// Minimal FreeRTOS declarations for hardware-free worker tests.
#pragma once

#include <stdint.h>

typedef uint32_t TickType_t;

#define pdMS_TO_TICKS(ms) ((TickType_t)(ms))
#define pdPASS 1

int xTaskCreate(void (*entry)(void *), const char *name, unsigned stack,
                void *context, unsigned priority, void **handle);
void vTaskDelay(TickType_t ticks);
