#ifndef FLIGHT_PHONE_H
#define FLIGHT_PHONE_H
#include "flight_ui.h"
#include <stdbool.h>
#include <stddef.h>
typedef bool (*flight_phone_submit)(flight_ui_action action, unsigned value, const char *text);
bool flight_phone_start(flight_phone_submit submit, char *url, size_t capacity);
/* Called on the app task, alongside start and stop. */
bool flight_phone_address_current(void);
void flight_phone_stop(void);
#endif
