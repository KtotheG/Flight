#include "flight_netdiag.h"
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

static atomic_flag guard = ATOMIC_FLAG_INIT;
static flight_netdiag_snapshot state;
static unsigned head; /* next slot in the recent ring */
static bool seen_disconnect;
static flight_netdiag_clock clock_fn;
static flight_netdiag_sink sink_fn;

static void lock(void) { while (atomic_flag_test_and_set_explicit(&guard, memory_order_acquire)) {} }
static void unlock(void) { atomic_flag_clear_explicit(&guard, memory_order_release); }

static void reset_state(void)
{
    memset(&state, 0, sizeof state);
    state.boot_reset_reason = state.last_reason = -1;
    state.last_rssi = FLIGHT_NETDIAG_NO_RSSI;
    state.last_disconnect_ms = state.last_connect_ms = -1;
    head = 0;
    seen_disconnect = false;
}

void flight_netdiag_init(flight_netdiag_clock clock, flight_netdiag_sink sink)
{
    lock();
    clock_fn = clock;
    sink_fn = sink;
    reset_state();
    unlock();
}

const char *flight_netdiag_kind_name(flight_netdiag_kind kind)
{
    static const char *const names[FLIGHT_NETDIAG_KIND_COUNT] = {
        "BOOT_RESET", "CONNECTED", "GOT_IP", "LOST_IP", "DISCONNECTED",
        "CONNECT_REJECTED", "HOSTED_READ_FAILED"};
    return (unsigned)kind < FLIGHT_NETDIAG_KIND_COUNT ? names[kind] : "UNKNOWN";
}

void flight_netdiag_record(flight_netdiag_kind kind, int code, int rssi,
                           const uint8_t bssid[6], uint8_t channel)
{
    if ((unsigned)kind >= FLIGHT_NETDIAG_KIND_COUNT) return;
    flight_netdiag_clock clock = clock_fn;
    flight_netdiag_event ev = {.kind = kind, .at_ms = clock ? clock() : 0, .code = code,
                               .rssi = rssi, .channel = channel};
    if (bssid) memcpy(ev.bssid, bssid, sizeof ev.bssid);
    lock();
    switch (kind) {
    case FLIGHT_NETDIAG_BOOT_RESET: state.boot_reset_reason = code; break;
    case FLIGHT_NETDIAG_CONNECTED:
        if (seen_disconnect) ++state.reconnects;
        state.last_connect_ms = ev.at_ms;
        if (bssid) memcpy(state.last_bssid, bssid, sizeof state.last_bssid);
        if (channel) state.last_channel = channel;
        break;
    case FLIGHT_NETDIAG_DISCONNECTED:
        ++state.disconnects;
        seen_disconnect = true;
        state.last_reason = code;
        state.last_disconnect_ms = ev.at_ms;
        if (rssi != FLIGHT_NETDIAG_NO_RSSI) state.last_rssi = rssi;
        if (bssid) memcpy(state.last_bssid, bssid, sizeof state.last_bssid);
        break;
    case FLIGHT_NETDIAG_CONNECT_REJECTED: ++state.connect_rejects; break;
    case FLIGHT_NETDIAG_HOSTED_READ_FAILED: ++state.hosted_read_failures; break;
    default: break;
    }
    state.recent[head] = ev;
    head = (head + 1) % FLIGHT_NETDIAG_RECENT;
    if (state.recent_count < FLIGHT_NETDIAG_RECENT) ++state.recent_count;
    const unsigned disconnects = state.disconnects, reconnects = state.reconnects;
    flight_netdiag_sink sink = sink_fn;
    unlock();
    if (!sink) return;
    char line[192];
    snprintf(line, sizeof line,
             "NETDIAG %s t_ms=%lld code=%d rssi=%d bssid=%02x:%02x:%02x:%02x:%02x:%02x ch=%u "
             "disconnects=%u reconnects=%u",
             flight_netdiag_kind_name(kind), (long long)ev.at_ms, code, rssi,
             ev.bssid[0], ev.bssid[1], ev.bssid[2], ev.bssid[3], ev.bssid[4], ev.bssid[5],
             (unsigned)channel, disconnects, reconnects);
    sink(line);
}

void flight_netdiag_get(flight_netdiag_snapshot *out)
{
    if (!out) return;
    lock();
    *out = state;
    /* Present the ring oldest first. */
    const unsigned n = state.recent_count;
    const unsigned start = n < FLIGHT_NETDIAG_RECENT ? 0 : head;
    for (unsigned i = 0; i < n; ++i)
        out->recent[i] = state.recent[(start + i) % FLIGHT_NETDIAG_RECENT];
    unlock();
}

int flight_netdiag_format(const flight_netdiag_snapshot *s, char *buf, size_t size)
{
    if (!s || !buf || !size) return -1;
    return snprintf(buf, size,
                    "reset=%d disc=%u reason=%d rssi=%d bssid=%02x:%02x:%02x:%02x:%02x:%02x ch=%u "
                    "reconn=%u rejects=%u hosted_fail=%u",
                    s->boot_reset_reason, s->disconnects, s->last_reason, s->last_rssi,
                    s->last_bssid[0], s->last_bssid[1], s->last_bssid[2], s->last_bssid[3],
                    s->last_bssid[4], s->last_bssid[5], (unsigned)s->last_channel,
                    s->reconnects, s->connect_rejects, s->hosted_read_failures);
}
