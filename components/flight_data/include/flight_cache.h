#ifndef FLIGHT_CACHE_H
#define FLIGHT_CACHE_H

#include <stdbool.h>
#include <stdio.h>

#define FLIGHT_IMAGE_LIMIT (2U * 1024U * 1024U)

typedef enum {
    FLIGHT_CACHE_MISSING,
    FLIGHT_CACHE_UNREADABLE,
    FLIGHT_CACHE_INVALID,
    FLIGHT_CACHE_FRAMED
} flight_cache_status;

/* Bounded framing check only. A decoder must still validate the image data. */
flight_cache_status flight_cache_inspect(const char *path, bool png);
/* Prune inactive cache entries to make room for one bounded download. */
bool flight_cache_reserve(const char *dir, const char *keep_a, const char *keep_b);
#endif
