#ifndef FLIGHT_FOLLOW_H
#define FLIGHT_FOLLOW_H

#include "flight_map.h"
#include <math.h>
#include <string.h>

/* An explicit follow intent outlives panel visibility and traffic snapshots.
   Last coordinates are a genuine provider report, never extrapolated. */
typedef struct {
    char id[7];
    bool have_position;
    double lat, lon;
} flight_follow;

static inline bool flight_follow_start(flight_follow *f, const char *id)
{
    if (!f || !id || strlen(id) != 6 || !strcmp(f->id, id)) return false;
    memset(f, 0, sizeof *f);
    memcpy(f->id, id, sizeof f->id);
    return true;
}

static inline void flight_follow_stop(flight_follow *f)
{
    if (f) memset(f, 0, sizeof *f);
}

static inline bool flight_follow_observe(flight_follow *f, const char *id,
                                         double lat, double lon)
{
    if (!f || !f->id[0] || !id || strcmp(f->id, id) ||
        !isfinite(lat) || !isfinite(lon) || fabs(lat) > 85.051128 || fabs(lon) > 180)
        return false;
    f->have_position = true;
    f->lat = lat;
    f->lon = lon;
    return true;
}

#define FLIGHT_FOLLOW_QUERY_MARGIN 0.25f
typedef struct {
    bool active;
    uint32_t generation;
    flight_map map;
    char id[7];
} flight_follow_query;

/* Hold the search centre until the followed report moves another quarter radius.
   A quarter-radius margin on both axes covers that displacement and avoids
   rejecting nearly every in-flight request when the aircraft is moving.
   The returned geographic centre is separate from persistent Home. */
static inline flight_map flight_follow_query_map(flight_follow_query *q,
                                               const flight_follow *f,
                                               const flight_map *home,
                                               uint32_t generation)
{
    if (!f->id[0] || !f->have_position) {
        q->active = false;
        return *home;
    }
    float east = 0, north = 0;
    if (!q->active || q->generation != generation ||
        q->map.radius_tenths_nm != home->radius_tenths_nm || strcmp(q->id, f->id) ||
        !flight_map_project(&q->map, f->lat, f->lon, &east, &north) ||
        fabsf(east) > FLIGHT_FOLLOW_QUERY_MARGIN || fabsf(north) > FLIGHT_FOLLOW_QUERY_MARGIN) {
        flight_map next;
        if (!flight_map_init(&next, (int32_t)lround(f->lat * 1e6),
                             (int32_t)lround(f->lon * 1e6),
                             home->radius_tenths_nm)) {
            q->active = false;
            return *home;
        }
        /* The camera keeps Home's Mercator scale when it pans. */
        next.half_height = home->half_height;
        q->map = next;
        q->active = true;
        q->generation = generation;
        memcpy(q->id, f->id, sizeof q->id);
    }
    flight_map result = q->map;
    result.half_height *= 1.0 + FLIGHT_FOLLOW_QUERY_MARGIN;
    return result;
}
/* At tight zoom a responding provider can still miss a moving target after a
   short gap. Keep one modest search circle centered near the last actual
   report, independent of viewport size, for the whole Follow session. Using
   a stable floor avoids invalidating in-flight polls on stale/live changes.
   At 480 kt, 30 seconds is 4 NM; 12 NM leaves margin for the next eligible
   poll and small center hysteresis. Coverage beyond the circle is not
   promised; the provider clamp and poll budget still apply at the caller. */
#define FLIGHT_FOLLOW_MIN_QUERY_NM 12u

static inline unsigned flight_follow_query_radius_nm(const flight_follow_query *q,
                                                     const flight_map *area)
{
    unsigned radius_nm = flight_map_traffic_radius_nm(area);
    if (radius_nm && q->active && radius_nm < FLIGHT_FOLLOW_MIN_QUERY_NM)
        return FLIGHT_FOLLOW_MIN_QUERY_NM;
    return radius_nm;
}
#endif
