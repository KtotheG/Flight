#ifndef FLIGHT_PHONE_H
#define FLIGHT_PHONE_H
#include "flight_ui.h"
#include <stdbool.h>
#include <stddef.h>
typedef bool (*flight_phone_submit)(flight_ui_action action, unsigned value, const char *text);
/* Phone-only action (outside flight_ui's enum): text is a cleaned street address, city/state,
 * ZIP code or "lat, lon" (at most 95 bytes) for the app task to resolve and store as home. */
#define FLIGHT_PHONE_HOME ((flight_ui_action)0x1001)
bool flight_phone_start(flight_phone_submit submit, char *url, size_t capacity);
/* Called on the app task, alongside start and stop. */
bool flight_phone_address_current(void);
void flight_phone_stop(void);
/* Home lookup status for the phone page (escaped there). pending adds a short auto-refresh.
 * Any task; NULL or "" clears it. */
void flight_phone_set_home_status(const char *text, bool error, bool pending);
#endif
