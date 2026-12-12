#ifndef FLIGHT_RADAR_H
#define FLIGHT_RADAR_H
#include "flight_data.h"

/* One layer per source and viewport. The caller supplies the full expected
 * tile mask and the mask of decoded, geographically aligned tiles carrying
 * exactly this observation timestamp. A viewport/source change clears it. */
typedef struct {
    int64_t observed;
    bool failed;
} flight_radar;

static inline bool flight_radar_commit(flight_radar *layer, int64_t observed, int64_t now,
                                       uint64_t required, uint64_t decoded)
{
    if (!layer) return false;
    if (!required || required != decoded || observed <= 0 || observed > now ||
        observed < layer->observed || now - observed >= 1800) {
        layer->failed = true;
        return false;
    }
    layer->observed = observed;
    layer->failed = false;
    return true;
}

/* Provisional display bounds. Do not use download time as observation time. */
static inline flight_availability flight_radar_status(const flight_radar *layer,
                                                       int64_t now, bool online)
{
    if (!layer || layer->observed <= 0 || now < layer->observed ||
        now - layer->observed >= 1800) return FLIGHT_UNAVAILABLE;
    return !online || layer->failed || now - layer->observed >= 900
        ? FLIGHT_STALE : FLIGHT_CURRENT;
}
#endif
