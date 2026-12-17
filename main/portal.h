#ifndef FLIGHT_SETUP_PORTAL_H
#define FLIGHT_SETUP_PORTAL_H
#include "flight_portal.h"
#include <stdbool.h>
#include <stddef.h>

/* Called on the HTTP server task with a validated form. Return false if busy. */
typedef bool (*flight_setup_submit)(const flight_portal_form *form);

/* Start the first-boot SoftAP (WPA2, random 8-digit password), captive DNS and
 * the setup page on http://192.168.4.1. Needs flight_wifi_start() first.
 * ap_name and password receive what the screen must show. */
bool flight_setup_portal_start(flight_setup_submit submit, char *ap_name, size_t ap_capacity,
                               char *password, size_t password_capacity);
void flight_setup_portal_stop(void);
/* Status line for the setup page (for example a pending or failed home address lookup).
 * Any task; NULL or "" clears it. */
void flight_setup_portal_set_message(const char *message, bool error);
#endif
