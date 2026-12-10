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
#define FLIGHT_FEED_QUOTA_VERSION 1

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
    FLIGHT_FEED_PARSE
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
    uint32_t rng;
    bool expedite;
    int last_status;
    flight_feed_class last_class;
    flight_provider_id last_provider;
} flight_feed;

typedef struct {
    flight_feed_action action;
    flight_provider_id provider;
    char url[192];
    int64_t ready_at_ms;
    int64_t started_ms;
    int timeout_ms;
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
} flight_http_response;

typedef int (*flight_http_fn)(const flight_http_request *request, flight_http_response *response,
                              void *context);

typedef struct {
    uint32_t magic;
    int32_t version;
    int32_t quota_day;
    int32_t requests[FLIGHT_PROV_COUNT];
} flight_feed_quota;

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

const char *flight_provider_name(flight_provider_id provider);
const char *flight_provider_credit_url(const char *provider);
int64_t flight_feed_not_before_ms(const flight_feed *feed, flight_provider_id provider);
int flight_feed_requests_today(const flight_feed *feed, flight_provider_id provider);
int flight_feed_failures(const flight_feed *feed, flight_provider_id provider);

void flight_feed_export_quota(const flight_feed *feed, flight_feed_quota *out);
/* Applies today's counts. A blob from another UTC day, or a bad magic, leaves
   the counter at zero for the current day. */
void flight_feed_import_quota(flight_feed *feed, const flight_feed_quota *in, int64_t device_now_s);

#endif
