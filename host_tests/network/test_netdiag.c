/* Host test for D11a network diagnostics. No hardware, no ESP-IDF. */
#include "flight_netdiag.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static int64_t now;
static int64_t fake_clock(void) { return now; }
static char last[256];
static unsigned lines;
static void sink(const char *line) { snprintf(last, sizeof last, "%s", line); ++lines; }

int main(void)
{
    flight_netdiag_snapshot s;
    flight_netdiag_init(NULL, NULL);
    flight_netdiag_get(&s);
    assert(s.boot_reset_reason == -1 && s.last_reason == -1 && s.recent_count == 0);
    assert(s.last_rssi == FLIGHT_NETDIAG_NO_RSSI && s.last_disconnect_ms == -1);
    flight_netdiag_record(FLIGHT_NETDIAG_DISCONNECTED, 8, -60, NULL, 0); /* no sink, no clock */

    flight_netdiag_init(fake_clock, sink);
    const uint8_t ap[6] = {0xaa, 0xbb, 0xcc, 0x01, 0x02, 0x03};
    now = 5;
    flight_netdiag_record(FLIGHT_NETDIAG_BOOT_RESET, 3, FLIGHT_NETDIAG_NO_RSSI, NULL, 0);
    now = 1200;
    flight_netdiag_record(FLIGHT_NETDIAG_CONNECTED, 0, FLIGHT_NETDIAG_NO_RSSI, ap, 6);
    flight_netdiag_get(&s);
    assert(s.boot_reset_reason == 3 && s.reconnects == 0 && s.last_channel == 6);
    assert(s.last_connect_ms == 1200 && !memcmp(s.last_bssid, ap, 6));

    now = 90000; /* beacon timeout drop */
    flight_netdiag_record(FLIGHT_NETDIAG_DISCONNECTED, 200, -79, ap, 0);
    assert(strstr(last, "NETDIAG DISCONNECTED t_ms=90000 code=200 rssi=-79 bssid=aa:bb:cc:01:02:03"));
    assert(strstr(last, "disconnects=1 reconnects=0"));
    now = 90500;
    flight_netdiag_record(FLIGHT_NETDIAG_HOSTED_READ_FAILED, 0x107, FLIGHT_NETDIAG_NO_RSSI, NULL, 0);
    flight_netdiag_record(FLIGHT_NETDIAG_CONNECT_REJECTED, 0x3001, FLIGHT_NETDIAG_NO_RSSI, NULL, 0);
    /* Disconnect without RSSI keeps the last known value. */
    flight_netdiag_record(FLIGHT_NETDIAG_DISCONNECTED, 201, FLIGHT_NETDIAG_NO_RSSI, NULL, 0);
    now = 93000;
    flight_netdiag_record(FLIGHT_NETDIAG_CONNECTED, 0, FLIGHT_NETDIAG_NO_RSSI, ap, 11);
    flight_netdiag_get(&s);
    assert(s.disconnects == 2 && s.reconnects == 1 && s.last_reason == 201 && s.last_rssi == -79);
    assert(s.connect_rejects == 1 && s.hosted_read_failures == 1 && s.last_channel == 11);
    assert(s.last_disconnect_ms == 90500 && s.last_connect_ms == 93000);
    assert(s.recent_count == 7 && s.recent[0].kind == FLIGHT_NETDIAG_BOOT_RESET);
    assert(s.recent[6].kind == FLIGHT_NETDIAG_CONNECTED && s.recent[6].at_ms == 93000);
    assert(lines == 7);

    char buf[256];
    assert(flight_netdiag_format(&s, buf, sizeof buf) > 0);
    assert(!strcmp(buf, "reset=3 disc=2 reason=201 rssi=-79 bssid=aa:bb:cc:01:02:03 ch=11 "
                        "reconn=1 rejects=1 hosted_fail=1"));
    assert(flight_netdiag_format(&s, buf, 8) > 8 && strlen(buf) == 7); /* truncates safely */
    assert(flight_netdiag_format(NULL, buf, sizeof buf) == -1);

    /* Ring keeps the newest FLIGHT_NETDIAG_RECENT events, oldest first. */
    for (int i = 0; i < 20; ++i) {
        now = 100000 + i;
        flight_netdiag_record(FLIGHT_NETDIAG_LOST_IP, i, FLIGHT_NETDIAG_NO_RSSI, NULL, 0);
    }
    flight_netdiag_get(&s);
    assert(s.recent_count == FLIGHT_NETDIAG_RECENT);
    for (unsigned i = 0; i < FLIGHT_NETDIAG_RECENT; ++i)
        assert(s.recent[i].code == (int)(20 - FLIGHT_NETDIAG_RECENT + i));
    flight_netdiag_record(FLIGHT_NETDIAG_KIND_COUNT, 0, 0, NULL, 0); /* ignored */
    flight_netdiag_get(&s);
    assert(s.recent[FLIGHT_NETDIAG_RECENT - 1].code == 19);
    assert(!strcmp(flight_netdiag_kind_name(FLIGHT_NETDIAG_KIND_COUNT), "UNKNOWN"));
    puts("netdiag: PASS");
    return 0;
}
