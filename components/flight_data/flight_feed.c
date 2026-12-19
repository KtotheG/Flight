#include "flight_feed.h"
#include "flight_http_headers.h"

#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void note_day(flight_feed *feed, int64_t device_now_s)
{
    int64_t day;
    /* An unsynced clock must not open a new quota day or wipe a restored count. */
    if (!feed || device_now_s < FLIGHT_FEED_MIN_TRUSTED_UTC) return;
    day = device_now_s / 86400;
    if (day == feed->quota_day) return;
    feed->quota_day = day;
    feed->requests_today[FLIGHT_PROV_ADSB_FI] = 0;
    feed->requests_today[FLIGHT_PROV_ADSB_LOL] = 0;
}

static int daily_cap(flight_provider_id provider)
{
    return provider == FLIGHT_PROV_ADSB_LOL ? FLIGHT_ADSB_LOL_DAILY_CAP : 0;
}

static bool coordinates_ok(double latitude, double longitude, unsigned range_nm)
{
    return range_nm >= 1 && range_nm <= 250 &&
           latitude >= -90.0 && latitude <= 90.0 &&
           longitude >= -180.0 && longitude <= 180.0;
}

static bool provider_ready(const flight_feed *feed, flight_provider_id provider, int64_t mono_ms)
{
    int cap = daily_cap(provider);
    int64_t earliest = feed->last_start_ms[provider] + FLIGHT_FEED_MIN_GAP_MS;
    if (cap > 0 && feed->requests_today[provider] >= cap) return false;
    if (mono_ms < earliest) return false;
    if (mono_ms < feed->not_before_ms[provider])
        return feed->expedite && provider == FLIGHT_PROV_ADSB_FI && feed->failures[provider] == 0;
    return true;
}

static int64_t next_ready_ms(const flight_feed *feed, flight_provider_id provider, int64_t mono_ms)
{
    int64_t when, earliest;
    int cap = daily_cap(provider);
    if (cap > 0 && feed->requests_today[provider] >= cap) return INT64_MAX;
    when = feed->not_before_ms[provider];
    earliest = feed->last_start_ms[provider] + FLIGHT_FEED_MIN_GAP_MS;
    if (when < earliest) when = earliest;
    if (when < mono_ms) when = mono_ms;
    return when;
}

/* Locale-independent. snprintf %f follows LC_NUMERIC and would emit a comma. */
static int write_coord(char *dst, size_t cap, double value)
{
    int negative = value < 0;
    double magnitude = negative ? -value : value;
    long scaled = (long)llround(magnitude * 100000.0);
    if (scaled < 0) return -1;
    return snprintf(dst, cap, "%s%ld.%05ld", negative ? "-" : "", scaled / 100000, scaled % 100000);
}

static bool write_url(flight_feed_plan *plan, flight_provider_id provider,
                      double latitude, double longitude, unsigned range_nm)
{
    char lat[24], lon[24];
    int wrote, lat_wrote, lon_wrote;
    lat_wrote = write_coord(lat, sizeof lat, latitude);
    lon_wrote = write_coord(lon, sizeof lon, longitude);
    if (lat_wrote < 0 || lon_wrote < 0 || (size_t)lat_wrote >= sizeof lat ||
        (size_t)lon_wrote >= sizeof lon)
        return false;
    if (provider == FLIGHT_PROV_ADSB_FI)
        wrote = snprintf(plan->url, sizeof plan->url,
                         "https://opendata.adsb.fi/api/v3/lat/%s/lon/%s/dist/%u",
                         lat, lon, range_nm);
    else
        wrote = snprintf(plan->url, sizeof plan->url,
                         "https://api.adsb.lol/v2/point/%s/%s/%u", lat, lon, range_nm);
    return wrote > 0 && (size_t)wrote < sizeof plan->url;
}

static int64_t apply_jitter(flight_feed *feed, int64_t delay)
{
    uint32_t mixed;
    int64_t span, offset, result;
    if (!feed || feed->rng == 0 || delay <= 0) return delay;
    mixed = feed->rng;
    mixed ^= mixed << 13;
    mixed ^= mixed >> 17;
    mixed ^= mixed << 5;
    if (mixed == 0) mixed = 1;
    feed->rng = mixed;
    span = delay / 10;
    if (span <= 0) return delay;
    offset = (int64_t)(mixed % (uint32_t)(span * 2 + 1)) - span;
    result = delay + offset;
    if (result < FLIGHT_FEED_MIN_GAP_MS) result = FLIGHT_FEED_MIN_GAP_MS;
    return result;
}

static int64_t failure_backoff_ms(flight_feed *feed, int failures)
{
    int64_t delay;
    if (failures < 1) failures = 1;
    if (failures > 8) failures = 8;
    delay = (int64_t)FLIGHT_FEED_INTERVAL_MS << failures;
    if (delay > FLIGHT_FEED_BACKOFF_CAP_MS || delay <= 0) delay = FLIGHT_FEED_BACKOFF_CAP_MS;
    return apply_jitter(feed, delay);
}

static int64_t retry_after_ms(int retry_after_s)
{
    if (retry_after_s < 0) retry_after_s = FLIGHT_FEED_RETRY_AFTER_DEFAULT_S;
    if (retry_after_s < 1) retry_after_s = 1;
    if (retry_after_s > FLIGHT_HTTP_RETRY_AFTER_MAX_S)
        retry_after_s = FLIGHT_HTTP_RETRY_AFTER_MAX_S;
    return (int64_t)retry_after_s * 1000;
}

static bool known_provider(flight_provider_id provider)
{
    return provider == FLIGHT_PROV_ADSB_FI || provider == FLIGHT_PROV_ADSB_LOL;
}

void flight_feed_init(flight_feed *feed)
{
    if (!feed) return;
    memset(feed, 0, sizeof *feed);
    feed->quota_day = -1;
    feed->last_start_ms[FLIGHT_PROV_ADSB_FI] = INT64_MIN / 4;
    feed->last_start_ms[FLIGHT_PROV_ADSB_LOL] = INT64_MIN / 4;
}

void flight_feed_seed(flight_feed *feed, uint32_t seed)
{
    if (!feed) return;
    feed->rng = seed ? seed : 1u;
}

void flight_feed_expedite(flight_feed *feed)
{
    if (feed) feed->expedite = true;
}

const char *flight_provider_name(flight_provider_id provider)
{
    if (provider == FLIGHT_PROV_ADSB_FI) return "adsb.fi";
    if (provider == FLIGHT_PROV_ADSB_LOL) return "adsb.lol";
    return "";
}

const char *flight_provider_credit_url(const char *provider)
{
    if (provider && strcmp(provider, "adsb.fi") == 0) return "https://adsb.fi";
    if (provider && strcmp(provider, "adsb.lol") == 0) return "https://www.adsb.lol";
    return "";
}

int64_t flight_feed_not_before_ms(const flight_feed *feed, flight_provider_id provider)
{
    if (!feed || !known_provider(provider)) return 0;
    return feed->not_before_ms[provider];
}

int flight_feed_requests_today(const flight_feed *feed, flight_provider_id provider)
{
    if (!feed || !known_provider(provider)) return 0;
    return feed->requests_today[provider];
}

int flight_feed_failures(const flight_feed *feed, flight_provider_id provider)
{
    if (!feed || !known_provider(provider)) return 0;
    return feed->failures[provider];
}

unsigned flight_feed_query_radius_nm(unsigned viewport_nm)
{
    if (viewport_nm < 1) return 1;
    if (viewport_nm > 250) return 250;
    return viewport_nm;
}

void flight_feed_export_quota(const flight_feed *feed, flight_feed_quota *out)
{
    if (!out) return;
    memset(out, 0, sizeof *out);
    if (!feed) return;
    out->magic = FLIGHT_FEED_QUOTA_MAGIC;
    out->version = FLIGHT_FEED_QUOTA_VERSION;
    out->quota_day = (int32_t)feed->quota_day;
    out->requests[FLIGHT_PROV_ADSB_FI] = feed->requests_today[FLIGHT_PROV_ADSB_FI];
    out->requests[FLIGHT_PROV_ADSB_LOL] = feed->requests_today[FLIGHT_PROV_ADSB_LOL];
    out->cooldown_until_s[FLIGHT_PROV_ADSB_FI] = feed->cooldown_until_s[FLIGHT_PROV_ADSB_FI];
    out->cooldown_until_s[FLIGHT_PROV_ADSB_LOL] = feed->cooldown_until_s[FLIGHT_PROV_ADSB_LOL];
}

flight_feed_quota_result flight_feed_import_quota(flight_feed *feed, const flight_feed_quota *in,
                                                  int64_t device_now_s, int64_t mono_ms)
{
    int64_t day;
    int provider;
    if (!feed || !in) return FLIGHT_FEED_QUOTA_IGNORED;
    if (device_now_s < FLIGHT_FEED_MIN_TRUSTED_UTC) return FLIGHT_FEED_QUOTA_UNSYNCED;
    if (in->magic != FLIGHT_FEED_QUOTA_MAGIC || (in->version != 1 && in->version != 2))
        return FLIGHT_FEED_QUOTA_IGNORED;
    day = device_now_s / 86400;
    feed->quota_day = day;
    feed->requests_today[FLIGHT_PROV_ADSB_FI] = 0;
    feed->requests_today[FLIGHT_PROV_ADSB_LOL] = 0;
    if ((int64_t)in->quota_day == day) {
        if (in->requests[FLIGHT_PROV_ADSB_FI] > 0)
            feed->requests_today[FLIGHT_PROV_ADSB_FI] = in->requests[FLIGHT_PROV_ADSB_FI];
        if (in->requests[FLIGHT_PROV_ADSB_LOL] > 0)
            feed->requests_today[FLIGHT_PROV_ADSB_LOL] = in->requests[FLIGHT_PROV_ADSB_LOL];
    }
    for (provider = 0; provider < FLIGHT_PROV_COUNT; ++provider) {
        int64_t until = in->version >= 2 ? in->cooldown_until_s[provider] : 0;
        int64_t remain_s;
        feed->failures[provider] = 0;
        feed->not_before_ms[provider] = 0;
        feed->cooldown_until_s[provider] = 0;
        if (until <= device_now_s) continue;
        remain_s = until - device_now_s;
        if (remain_s > 86400) remain_s = 86400;
        feed->cooldown_until_s[provider] = device_now_s + remain_s;
        feed->not_before_ms[provider] = mono_ms + remain_s * 1000;
        feed->failures[provider] = 1;
    }
    return FLIGHT_FEED_QUOTA_APPLIED;
}

_Static_assert(sizeof(flight_feed_quota) == FLIGHT_FEED_QUOTA_V2_BYTES,
               "v2 ac_quota blob must stay 40 bytes");
_Static_assert(offsetof(flight_feed_quota, cooldown_until_s) == FLIGHT_FEED_QUOTA_V1_BYTES + 4,
               "v1 record is the first 20 bytes; int64 alignment inserts 4 bytes of padding");

static uint32_t read_le32(const unsigned char *bytes)
{
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) | ((uint32_t)bytes[2] << 16) |
           ((uint32_t)bytes[3] << 24);
}

static int64_t read_le64(const unsigned char *bytes)
{
    uint64_t value = (uint64_t)read_le32(bytes) | ((uint64_t)read_le32(bytes + 4) << 32);
    return (int64_t)value;
}

bool flight_feed_quota_decode(const void *bytes, size_t length, flight_feed_quota *out)
{
    const unsigned char *raw = bytes;
    uint32_t magic;
    int32_t version;
    flight_feed_quota decoded;
    if (!raw || !out) return false;
    if (length != FLIGHT_FEED_QUOTA_V1_BYTES && length != FLIGHT_FEED_QUOTA_V2_BYTES) return false;
    magic = read_le32(raw);
    version = (int32_t)read_le32(raw + 4);
    if (magic != FLIGHT_FEED_QUOTA_MAGIC) return false;
    if (length == FLIGHT_FEED_QUOTA_V1_BYTES && version != 1) return false;
    if (length == FLIGHT_FEED_QUOTA_V2_BYTES && version != FLIGHT_FEED_QUOTA_VERSION) return false;
    memset(&decoded, 0, sizeof decoded);
    decoded.magic = magic;
    decoded.version = version;
    decoded.quota_day = (int32_t)read_le32(raw + 8);
    decoded.requests[FLIGHT_PROV_ADSB_FI] = (int32_t)read_le32(raw + 12);
    decoded.requests[FLIGHT_PROV_ADSB_LOL] = (int32_t)read_le32(raw + 16);
    if (length == FLIGHT_FEED_QUOTA_V2_BYTES) {
        decoded.cooldown_until_s[FLIGHT_PROV_ADSB_FI] = read_le64(raw + 24);
        decoded.cooldown_until_s[FLIGHT_PROV_ADSB_LOL] = read_le64(raw + 32);
    }
    *out = decoded;
    return true;
}

void flight_feed_fix_publish(flight_feed_fix *slot, int32_t lat_e6, int32_t lon_e6,
                             uint32_t generation, unsigned range_nm, bool located, bool online)
{
    bool moved;
    uint32_t identity;
    bool expedite;
    if (!slot) return;
    moved = slot->identity == 0 || slot->lat_e6 != lat_e6 || slot->lon_e6 != lon_e6 ||
            slot->generation != generation || slot->range_nm != range_nm || slot->located != located;
    identity = slot->identity + (moved ? 1u : 0u);
    expedite = slot->expedite;
    char follow_id[sizeof slot->follow_id];
    memcpy(follow_id, slot->follow_id, sizeof follow_id);
    *slot = (flight_feed_fix){
        .identity = identity, .lat_e6 = lat_e6, .lon_e6 = lon_e6, .generation = generation,
        .range_nm = range_nm, .located = located, .online = online, .expedite = expedite
    };
    memcpy(slot->follow_id, follow_id, sizeof follow_id);
}

void flight_feed_fix_set_follow_id(flight_feed_fix *slot, const char *id)
{
    if (!slot) return;
    const char *desired = id && strlen(id) == 6 ? id : "";
    if (!strcmp(slot->follow_id, desired)) return;
    memset(slot->follow_id, 0, sizeof slot->follow_id);
    if (*desired) memcpy(slot->follow_id, desired, sizeof slot->follow_id);
    if (++slot->identity == 0) slot->identity = 1;
}

void flight_feed_fix_read(const flight_feed_fix *slot, flight_feed_fix *out)
{
    if (!out) return;
    if (!slot) {
        memset(out, 0, sizeof *out);
        return;
    }
    *out = *slot;
}

bool flight_feed_fix_same(const flight_feed_fix *captured, const flight_feed_fix *now)
{
    if (!captured || !now || captured->identity == 0 || captured->identity != now->identity)
        return false;
    return captured->lat_e6 == now->lat_e6 && captured->lon_e6 == now->lon_e6 &&
           captured->generation == now->generation && captured->range_nm == now->range_nm &&
           captured->query_nm == now->query_nm &&
           !strcmp(captured->follow_id, now->follow_id) && captured->located == now->located;
}

void flight_feed_begin(flight_feed *feed, int64_t mono_ms, int64_t device_now_s,
                       double latitude, double longitude, unsigned range_nm,
                       flight_feed_plan *plan)
{
    flight_provider_id chosen;
    int64_t soon;
    if (!plan) return;
    memset(plan, 0, sizeof *plan);
    plan->action = FLIGHT_FEED_PLAN_WAIT;
    plan->timeout_ms = FLIGHT_FEED_HTTP_TIMEOUT_MS;
    plan->ready_at_ms = mono_ms + FLIGHT_FEED_MIN_GAP_MS;
    if (!feed) return;
    note_day(feed, device_now_s);
    if (!coordinates_ok(latitude, longitude, range_nm)) return;

    /* adsb.lol is only a failover. A healthy 4 s gap on adsb.fi is not an outage. */
    if (provider_ready(feed, FLIGHT_PROV_ADSB_FI, mono_ms))
        chosen = FLIGHT_PROV_ADSB_FI;
    else if (feed->failures[FLIGHT_PROV_ADSB_FI] > 0 &&
             provider_ready(feed, FLIGHT_PROV_ADSB_LOL, mono_ms))
        chosen = FLIGHT_PROV_ADSB_LOL;
    else
        chosen = FLIGHT_PROV_COUNT;

    if (chosen == FLIGHT_PROV_COUNT) {
        soon = next_ready_ms(feed, FLIGHT_PROV_ADSB_FI, mono_ms);
        if (feed->failures[FLIGHT_PROV_ADSB_FI] > 0 &&
            next_ready_ms(feed, FLIGHT_PROV_ADSB_LOL, mono_ms) < soon)
            soon = next_ready_ms(feed, FLIGHT_PROV_ADSB_LOL, mono_ms);
        if (soon == INT64_MAX) soon = mono_ms + FLIGHT_FEED_MIN_GAP_MS;
        plan->ready_at_ms = soon;
        return;
    }
    if (!write_url(plan, chosen, latitude, longitude, range_nm)) return;
    feed->expedite = false;
    feed->last_start_ms[chosen] = mono_ms;
    feed->not_before_ms[chosen] = mono_ms + FLIGHT_FEED_INTERVAL_MS;
    plan->action = FLIGHT_FEED_PLAN_FETCH;
    plan->provider = chosen;
    plan->started_ms = mono_ms;
    plan->ready_at_ms = mono_ms;
}

flight_feed_class flight_feed_observe(flight_feed *feed, const flight_feed_plan *plan,
                                      const flight_feed_response *response, int64_t mono_ms,
                                      flight_traffic *out)
{
    flight_provider_id provider;
    flight_feed_class class;
    flight_traffic_query query;
    flight_parse_result parsed;
    int64_t delay;
    if (!feed || !plan || !response || plan->action != FLIGHT_FEED_PLAN_FETCH ||
        !known_provider(plan->provider))
        return FLIGHT_FEED_TRANSPORT;
    provider = plan->provider;
    note_day(feed, response->device_now_s);
    if (!plan->metered_reserved && feed->requests_today[provider] < 1000000000)
        feed->requests_today[provider]++;

    if (response->timed_out)
        class = FLIGHT_FEED_TIMEOUT;
    else if (response->status == 429)
        class = FLIGHT_FEED_HTTP_429;
    else if (response->status >= 500 && response->status <= 599)
        class = FLIGHT_FEED_HTTP_5XX;
    else if (response->status == 200) {
        query = (flight_traffic_query){
            .fetched_at = response->device_now_s,
            .home_lat = response->home_lat,
            .home_lon = response->home_lon,
            .follow_id = response->follow_id
        };
        parsed = out ? flight_traffic_parse_near(out, response->body, response->length, &query)
                     : FLIGHT_PARSE_INVALID;
        if (parsed == FLIGHT_PARSE_INVALID)
            class = FLIGHT_FEED_PARSE;
        else {
            class = FLIGHT_FEED_OK;
            if (out) {
                out->received_mono_ms = mono_ms;
                out->has_mono_clock = mono_ms >= 0;
                snprintf(out->provider, sizeof out->provider, "%s", flight_provider_name(provider));
            }
        }
    } else if (response->status == 0)
        class = FLIGHT_FEED_TRANSPORT;
    else
        class = FLIGHT_FEED_HTTP_OTHER;

    if (class == FLIGHT_FEED_OK) {
        int64_t next = plan->started_ms + FLIGHT_FEED_INTERVAL_MS;
        if (next < plan->started_ms + FLIGHT_FEED_MIN_GAP_MS)
            next = plan->started_ms + FLIGHT_FEED_MIN_GAP_MS;
        if (next < mono_ms) next = mono_ms;
        feed->not_before_ms[provider] = next;
        feed->failures[provider] = 0;
        feed->cooldown_until_s[provider] = 0;
    } else {
        if (feed->failures[provider] < 1000) feed->failures[provider]++;
        delay = class == FLIGHT_FEED_HTTP_429 ? retry_after_ms(response->retry_after_s)
                                             : failure_backoff_ms(feed, feed->failures[provider]);
        if (response->status == 503 && response->retry_after_s >= 0) {
            int64_t minimum = retry_after_ms(response->retry_after_s);
            if (delay < minimum) delay = minimum;
        }
        /* mono_ms is completion time, even for slow 429 and 503 responses. */
        feed->not_before_ms[provider] = mono_ms + delay;
        if (response->device_now_s >= FLIGHT_FEED_MIN_TRUSTED_UTC) {
            int64_t delay_s = (delay + 999) / 1000;
            /* time(NULL) truncates the completion instant. Round its upper
               bound up for reboot only. Keep the live monotonic deadline exact. */
            feed->cooldown_until_s[provider] = response->device_now_s > INT64_MAX - delay_s - 1
                                                   ? INT64_MAX : response->device_now_s + delay_s + 1;
        }
    }
    feed->last_status = response->status;
    feed->last_class = class;
    feed->last_provider = provider;
    return class;
}

static void remember_commit(flight_feed *feed, const flight_feed_quota *blob)
{
    feed->have_committed = true;
    feed->durable_pending = false;
    feed->committed_lol_requests = blob->requests[FLIGHT_PROV_ADSB_LOL];
    feed->committed_quota_day = blob->quota_day;
    feed->committed_cooldown_s[FLIGHT_PROV_ADSB_FI] = blob->cooldown_until_s[FLIGHT_PROV_ADSB_FI];
    feed->committed_cooldown_s[FLIGHT_PROV_ADSB_LOL] = blob->cooldown_until_s[FLIGHT_PROV_ADSB_LOL];
}

static bool quota_commit_changed(const flight_feed *feed, const flight_feed_quota *blob)
{
    if (blob->requests[FLIGHT_PROV_ADSB_LOL] != feed->committed_lol_requests) return true;
    if (blob->cooldown_until_s[FLIGHT_PROV_ADSB_FI] != feed->committed_cooldown_s[FLIGHT_PROV_ADSB_FI])
        return true;
    if (blob->cooldown_until_s[FLIGHT_PROV_ADSB_LOL] != feed->committed_cooldown_s[FLIGHT_PROV_ADSB_LOL])
        return true;
    return feed->have_committed && blob->quota_day != feed->committed_quota_day;
}

bool flight_feed_reserve_metered(flight_feed *feed, flight_feed_plan *plan, flight_feed_quota *out)
{
    if (!feed || !plan || !out || plan->action != FLIGHT_FEED_PLAN_FETCH ||
        plan->provider != FLIGHT_PROV_ADSB_LOL)
        return false;
    if (feed->requests_today[FLIGHT_PROV_ADSB_LOL] < 1000000000)
        feed->requests_today[FLIGHT_PROV_ADSB_LOL]++;
    plan->metered_reserved = true;
    flight_feed_export_quota(feed, out);
    return true;
}

void flight_feed_release_metered(flight_feed *feed, flight_feed_plan *plan)
{
    if (!feed || !plan || !plan->metered_reserved) return;
    if (feed->requests_today[FLIGHT_PROV_ADSB_LOL] > 0)
        feed->requests_today[FLIGHT_PROV_ADSB_LOL]--;
    plan->metered_reserved = false;
}

static flight_feed_class poll_committed(flight_feed *feed, int64_t mono_ms, int64_t device_now_s,
                                         double latitude, double longitude, unsigned range_nm,
                                         const char *follow_id,
                                             flight_http_fn http, void *http_context,
                                             flight_feed_commit_fn commit, void *commit_context,
                                             flight_feed_plan *plan, flight_traffic *out)
{
    flight_feed_plan local;
    flight_http_request request;
    flight_http_response response;
    flight_feed_response outcome;
    flight_feed_quota blob;
    flight_feed_class class;
    if (!plan) plan = &local;
    memset(plan, 0, sizeof *plan);
    plan->ready_at_ms = mono_ms + 200;
    if (commit && feed && feed->durable_pending) {
        flight_feed_export_quota(feed, &blob);
        if (!commit(&blob, commit_context)) return FLIGHT_FEED_COMMIT_FAILED;
        remember_commit(feed, &blob);
    }
    flight_feed_begin(feed, mono_ms, device_now_s, latitude, longitude, range_nm, plan);
    if (plan->action != FLIGHT_FEED_PLAN_FETCH) return FLIGHT_FEED_WAIT;
    if (commit && flight_feed_reserve_metered(feed, plan, &blob)) {
        if (!commit(&blob, commit_context)) {
            flight_feed_release_metered(feed, plan);
            return FLIGHT_FEED_COMMIT_FAILED;
        }
        remember_commit(feed, &blob);
    }
    memset(&response, 0, sizeof response);
    response.retry_after_s = -1;
    request.url = plan->url;
    request.timeout_ms = plan->timeout_ms;
    if (http) http(&request, &response, http_context);
    {
        int64_t elapsed = response.elapsed_ms > 0 ? response.elapsed_ms : 0;
        int64_t finished_ms = mono_ms + elapsed;
        /* A quota commit can block between planning and transport start.
           Never subtract that interval from a provider cooldown. */
        if (response.completed_mono_ms > finished_ms)
            finished_ms = response.completed_mono_ms;
        /* Completion UTC is the clock sample after the response, not elapsed rounded up.
           Rounding a 100 ms request up to 1 s stamps fetched_at in the future and the
           UI treats the snapshot as stale in the same second. */
        int64_t finished_unix = response.completed_unix_s >= FLIGHT_FEED_MIN_TRUSTED_UTC
                                    ? response.completed_unix_s : device_now_s;
        outcome = (flight_feed_response){
            .status = response.status,
            .timed_out = response.timed_out,
            .retry_after_s = response.retry_after_s,
            .body = response.body,
            .length = response.length ? response.length : (response.body ? strlen(response.body) : 0),
            .device_now_s = finished_unix,
            .home_lat = latitude,
            .home_lon = longitude,
            .follow_id = follow_id
        };
        class = flight_feed_observe(feed, plan, &outcome, finished_ms, out);
    }
    if (response.owns_body) free(response.body);
    if (commit && feed) {
        flight_feed_export_quota(feed, &blob);
        if (quota_commit_changed(feed, &blob)) {
            if (!commit(&blob, commit_context))
                feed->durable_pending = true;
            else
                remember_commit(feed, &blob);
        }
    }
    return class;
}

flight_feed_class flight_feed_poll_committed(flight_feed *feed, int64_t mono_ms, int64_t device_now_s,
                                             double latitude, double longitude, unsigned range_nm,
                                             flight_http_fn http, void *http_context,
                                             flight_feed_commit_fn commit, void *commit_context,
                                             flight_feed_plan *plan, flight_traffic *out)
{
    return poll_committed(feed, mono_ms, device_now_s, latitude, longitude, range_nm, NULL,
                          http, http_context, commit, commit_context, plan, out);
}

flight_feed_class flight_feed_poll_fix_committed(flight_feed *feed, int64_t mono_ms, int64_t device_now_s,
                                                 const flight_feed_fix *fix,
                                                 flight_http_fn http, void *http_context,
                                                 flight_feed_commit_fn commit, void *commit_context,
                                                 flight_feed_plan *plan, flight_traffic *out)
{
    if (!fix) return FLIGHT_FEED_WAIT;
    return poll_committed(feed, mono_ms, device_now_s, fix->lat_e6 / 1e6, fix->lon_e6 / 1e6,
                          fix->query_nm, fix->follow_id, http, http_context, commit, commit_context, plan, out);
}

flight_feed_class flight_feed_poll(flight_feed *feed, int64_t mono_ms, int64_t device_now_s,
                                   double latitude, double longitude, unsigned range_nm,
                                   flight_http_fn http, void *context, flight_feed_plan *plan,
                                   flight_traffic *out)
{
    return flight_feed_poll_committed(feed, mono_ms, device_now_s, latitude, longitude, range_nm,
                                      http, context, NULL, NULL, plan, out);
}
