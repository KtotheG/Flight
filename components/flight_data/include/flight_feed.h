#ifndef FLIGHT_FEED_H
#define FLIGHT_FEED_H

/*
 * Aircraft provider schedule. This is the live-position poll, not a screen
 * refresh. A caller draws as often as it likes; a new provider request is
 * issued only when flight_feed_begin / flight_feed_poll says so.
 *
 * Primary: adsb.fi public API, personal non-commercial, 1 request/second,
 * no published daily cap. https://github.com/adsbfi/opendata/blob/main/README.md
 * https://opendata.adsb.fi/api/v3/lat/{lat}/lon/{lon}/dist/{nm}
 * Cite adsb.fi and link https://adsb.fi .
 *
 * Fallback: adsb.lol keyless, 500 requests per IP per Unix-epoch day.
 * https://www.adsb.lol/docs/open-data/free-adsb-api
 * https://api.adsb.lol/v2/point/{lat}/{lon}/{nm}
 * Data is ODbL 1.0. https://www.adsb.lol/docs/privacy-license
 * A 429 carries Retry-After until the bucket ends.
 *
 * The scheduled success interval is FLIGHT_FEED_INTERVAL_MS (4 s), inside the
 * 3–5 s gate and under adsb.fi's 1/s limit. The same provider is never started
 * again sooner than FLIGHT_FEED_MIN_GAP_MS. adsb.lol is used only after adsb.fi
 * has failed and is still in backoff. The ordinary 4 s spacing is not a
 * failure and does not call adsb.lol. adsb.lol stops for the rest of the UTC
 * day at 500 requests.
 */

#include "flight_data.h"

#include <stdbool.h>
#include <stdint.h>

#define FLIGHT_FEED_INTERVAL_MS 4000
#define FLIGHT_FEED_MIN_GAP_MS 1000
#define FLIGHT_FEED_BACKOFF_CAP_MS 300000
#define FLIGHT_FEED_RETRY_AFTER_DEFAULT_S 60
#define FLIGHT_FEED_HTTP_TIMEOUT_MS 7000
#define FLIGHT_ADSB_LOL_DAILY_CAP 500
#define FLIGHT_FEED_QUOTA_MAGIC 0x31305146u
#define FLIGHT_FEED_QUOTA_VERSION 2
/* Native little-endian sizes of the ac_quota NVS record. v1 has no cooldown. */
#define FLIGHT_FEED_QUOTA_V1_BYTES 20u
#define FLIGHT_FEED_QUOTA_V2_BYTES 40u
/* Same instant as CORE_SOLAR_MIN_SYNCED_UTC. An earlier clock is not a UTC day. */
#define FLIGHT_FEED_MIN_TRUSTED_UTC 1704067200LL

typedef enum {
    FLIGHT_PROV_ADSB_FI = 0,
    FLIGHT_PROV_ADSB_LOL = 1,
    FLIGHT_PROV_COUNT
} flight_provider_id;

typedef enum {
    FLIGHT_FEED_WAIT = 0,
    FLIGHT_FEED_OK,
    FLIGHT_FEED_HTTP_429,
    FLIGHT_FEED_HTTP_5XX,
    FLIGHT_FEED_HTTP_OTHER,
    FLIGHT_FEED_TIMEOUT,
    FLIGHT_FEED_TRANSPORT,
    FLIGHT_FEED_PARSE,
    /* Durable quota or cooldown commit failed. No request was sent, or the
       next request is held until a later commit succeeds. */
    FLIGHT_FEED_COMMIT_FAILED
} flight_feed_class;

typedef enum {
    FLIGHT_FEED_PLAN_WAIT = 0,
    FLIGHT_FEED_PLAN_FETCH
} flight_feed_action;

typedef struct {
    int64_t not_before_ms[FLIGHT_PROV_COUNT];
    int64_t last_start_ms[FLIGHT_PROV_COUNT];
    int failures[FLIGHT_PROV_COUNT];
    int requests_today[FLIGHT_PROV_COUNT];
    int64_t quota_day;
    /* Absolute Unix second when this provider may be tried again. 0 means none.
       Survives reboot; not_before_ms does not. */
    int64_t cooldown_until_s[FLIGHT_PROV_COUNT];
    uint32_t rng;
    bool expedite;
    int last_status;
    flight_feed_class last_class;
    flight_provider_id last_provider;
    /* A cooldown or reservation was observed and is not on disk yet. */
    bool durable_pending;
    bool have_committed;
    int committed_lol_requests;
    int64_t committed_quota_day;
    int64_t committed_cooldown_s[FLIGHT_PROV_COUNT];
} flight_feed;

typedef struct {
    flight_feed_action action;
    flight_provider_id provider;
    char url[192];
    int64_t ready_at_ms;
    int64_t started_ms;
    int timeout_ms;
    /* Set when the adsb.lol counter was incremented before HTTP. observe must not count it again. */
    bool metered_reserved;
} flight_feed_plan;

typedef struct {
    int status;
    bool timed_out;
    int retry_after_s;
    const char *body;
    size_t length;
    int64_t device_now_s;
    double home_lat;
    double home_lon;
    const char *follow_id; /* Used only during observe. */
} flight_feed_response;

typedef struct {
    const char *url;
    int timeout_ms;
} flight_http_request;

typedef struct {
    int status;
    bool timed_out;
    int retry_after_s;
    char *body;
    size_t length;
    bool owns_body;
    /* Monotonic time the transport took. Scheduling uses this. */
    int64_t elapsed_ms;
    /* Wall clock when the response completed. 0 if the caller does not know it.
       Fetched timestamps use this value and do not round elapsed_ms up to the next second. */
    int64_t completed_unix_s;
    /* Completion on the poller's monotonic clock. Zero uses elapsed_ms
       for transports without that clock. Includes pre-send persistence. */
    int64_t completed_mono_ms;
} flight_http_response;

typedef int (*flight_http_fn)(const flight_http_request *request, flight_http_response *response,
                              void *context);

typedef struct {
    uint32_t magic;
    int32_t version; /* 1 counts only; 2 also stores cooldown_until_s */
    int32_t quota_day;
    int32_t requests[FLIGHT_PROV_COUNT];
    int64_t cooldown_until_s[FLIGHT_PROV_COUNT];
} flight_feed_quota;

/* Persist the quota blob before a metered send or before another request is allowed.
   Return false when the store did not commit. */
typedef bool (*flight_feed_commit_fn)(const flight_feed_quota *blob, void *context);

/* One query view. identity tracks coordinates, generation, selected range,
   location availability and Follow target. */
typedef struct {
    uint32_t identity;
    int32_t lat_e6;
    int32_t lon_e6;
    uint32_t generation;
    /* Raw UI selection. On the tenths-of-a-mile branch this is not nautical miles. */
    unsigned range_nm;
    /* Whole-NM provider query. Not part of the snapshot identity. */
    unsigned query_nm;
    bool located;
    bool online;
    bool expedite;
    char follow_id[7];
} flight_feed_fix;

typedef enum {
    FLIGHT_FEED_QUOTA_APPLIED = 0,
    FLIGHT_FEED_QUOTA_UNSYNCED, /* clock earlier than FLIGHT_FEED_MIN_TRUSTED_UTC; feed unchanged */
    FLIGHT_FEED_QUOTA_IGNORED   /* magic or version rejected; feed unchanged */
} flight_feed_quota_result;

void flight_feed_init(flight_feed *feed);
/* Non-zero seed enables ±10% jitter on failure backoff only. The 4 s success
   cadence stays exact. Seed 0 disables jitter. */
void flight_feed_seed(flight_feed *feed, uint32_t seed);
/* Ask for a new poll as soon as the 1 s floor allows, without skipping a
   failure backoff. Used after the home or the range changes. */
void flight_feed_expedite(flight_feed *feed);

void flight_feed_begin(flight_feed *feed, int64_t mono_ms, int64_t device_now_s,
                       double latitude, double longitude, unsigned range_nm,
                       flight_feed_plan *plan);
flight_feed_class flight_feed_observe(flight_feed *feed, const flight_feed_plan *plan,
                                      const flight_feed_response *response, int64_t mono_ms,
                                      flight_traffic *out);
/* begin + one HTTP call + observe. WAIT does not call http. The callback owns
   response->body when owns_body is set; this function frees it. */
flight_feed_class flight_feed_poll(flight_feed *feed, int64_t mono_ms, int64_t device_now_s,
                                   double latitude, double longitude, unsigned range_nm,
                                   flight_http_fn http, void *context, flight_feed_plan *plan,
                                   flight_traffic *out);
/* Same as flight_feed_poll, but commits a metered adsb.lol reservation before HTTP
   and commits an observed cooldown before a later request may start. A false commit
   does not send, and holds the next request until a commit succeeds. */
flight_feed_class flight_feed_poll_committed(flight_feed *feed, int64_t mono_ms, int64_t device_now_s,
                                             double latitude, double longitude, unsigned range_nm,
                                             flight_http_fn http, void *http_context,
                                             flight_feed_commit_fn commit, void *commit_context,
                                             flight_feed_plan *plan, flight_traffic *out);
/* Same schedule and quota path, using the captured query and wanted ID. */
flight_feed_class flight_feed_poll_fix_committed(flight_feed *feed, int64_t mono_ms, int64_t device_now_s,
                                                 const flight_feed_fix *fix,
                                                 flight_http_fn http, void *http_context,
                                                 flight_feed_commit_fn commit, void *commit_context,
                                                 flight_feed_plan *plan, flight_traffic *out);
/* Increments the adsb.lol counter for a fallback fetch and writes the blob that
   must be committed before the request is sent. False when plan is not that fetch. */
bool flight_feed_reserve_metered(flight_feed *feed, flight_feed_plan *plan, flight_feed_quota *out);
/* Undoes flight_feed_reserve_metered when the commit did not land. */
void flight_feed_release_metered(flight_feed *feed, flight_feed_plan *plan);

const char *flight_provider_name(flight_provider_id provider);
const char *flight_provider_credit_url(const char *provider);
int64_t flight_feed_not_before_ms(const flight_feed *feed, flight_provider_id provider);
int flight_feed_requests_today(const flight_feed *feed, flight_provider_id provider);
int flight_feed_failures(const flight_feed *feed, flight_provider_id provider);
/* Clamp a viewport radius to the providers' 1..250 NM query window. */
unsigned flight_feed_query_radius_nm(unsigned viewport_nm);

void flight_feed_export_quota(const flight_feed *feed, flight_feed_quota *out);
/* Installs today's counts and any cooldown that is still in the future.
   device_now_s earlier than FLIGHT_FEED_MIN_TRUSTED_UTC leaves the feed
   unchanged and returns FLIGHT_FEED_QUOTA_UNSYNCED. mono_ms is the caller's
   monotonic clock, used to rebuild not_before_ms from an absolute cooldown. */
flight_feed_quota_result flight_feed_import_quota(flight_feed *feed, const flight_feed_quota *in,
                                                  int64_t device_now_s, int64_t mono_ms);
/* Unpacks a stored ac_quota blob. 20 bytes must be version 1. 40 bytes must be
   version 2. Any other size or version pair is rejected and leaves out unchanged. */
bool flight_feed_quota_decode(const void *bytes, size_t length, flight_feed_quota *out);

void flight_feed_fix_publish(flight_feed_fix *slot, int32_t lat_e6, int32_t lon_e6,
                             uint32_t generation, unsigned range_nm, bool located, bool online);
/* Invalidate a pending result on Follow start/switch/Stop without adding a poll. */
void flight_feed_fix_set_follow_id(flight_feed_fix *slot, const char *id);
void flight_feed_fix_read(const flight_feed_fix *slot, flight_feed_fix *out);
/* True only when both copies are the same published identity and the same
   coordinates, generation and range. */
bool flight_feed_fix_same(const flight_feed_fix *captured, const flight_feed_fix *now);

#endif
