#pragma once
#include "freertos/FreeRTOS.h"
#define taskENTER_CRITICAL(lock) ((void)(lock))
#define taskEXIT_CRITICAL(lock) ((void)(lock))
