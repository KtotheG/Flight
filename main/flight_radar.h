#ifndef FLIGHT_RADAR_H
#define FLIGHT_RADAR_H

#include "flight_map.h"

/* Serialize all calls, including across queue handoffs.
 * Poll outside the display lock only while
 * enabled and online. Each call performs at most one HTTPS exchange.
 * now is synchronized Unix time. On true call publish under the lock with
 * the CURRENT viewport and replace the UI reference before unlocking. */
bool flight_radar_refresh(const flight_map *map, int64_t now);
bool flight_radar_failed(void);

/* NULL if incomplete or the viewport changed. On success returns borrowed
 * straight BGRA pixels (1024x600) stable until publish or idle release.
 * Discard LVGL cache entries before reusing a descriptor. Hide on viewport
 * change, clock regression before observation, or age >= 1800 seconds.
 * Attribute RainViewer.com and mark stale offline, on failure or at 900s. */
const uint8_t *flight_radar_publish(const flight_map *map, int64_t *observed);

/* Only after detaching the image, dropping its cache references and
 * draining the worker. True if the published frame is also gone. */
bool flight_radar_release_idle(void);

#endif
