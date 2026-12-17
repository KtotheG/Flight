#pragma once
#include "FreeRTOS.h"
typedef void *QueueHandle_t;
QueueHandle_t xQueueCreate(unsigned len, unsigned size);
int xQueueSend(QueueHandle_t q, const void *item, unsigned wait);
int xQueueReceive(QueueHandle_t q, void *item, unsigned wait);
