#ifndef FLIGHT_RAIN_H
#define FLIGHT_RAIN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Unix seconds, or zero if invalid or missing. Input length excludes any NUL.
 * Only radar.past frames from the pinned host with a matching path qualify. */
int64_t flight_rain_latest(const char *body, size_t len, int64_t now);

/* Returns the same observation and writes a static, non-sensitive reason.
 * No provider-controlled strings are exposed to logs. */
int64_t flight_rain_inspect(const char *body, size_t len, int64_t now, const char **reason);

/* Fixed RainViewer 256px XYZ tiles at zoom 0..7. Never follows a supplied URL.
 * Failure clears out[0] when storage is provided. */
bool flight_rain_url(char *out, size_t size, int64_t observed, unsigned z, unsigned x, unsigned y);

/* Optional trial identifier, bounded to the fixed radar namespace. */
#define FLIGHT_RAIN_PATH 75
int64_t flight_rain_frame(const char *body, size_t len, int64_t now, const char **reason,
                          char selected[FLIGHT_RAIN_PATH]);
bool flight_rain_frame_url(char *out, size_t size, const char *path, int64_t observed,
                           unsigned z, unsigned x, unsigned y);
#endif
