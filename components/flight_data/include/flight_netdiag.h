#ifndef FLIGHT_NETDIAG_H
#define FLIGHT_NETDIAG_H
/* D11a: Wi-Fi and ESP32-C6 hosted-transport diagnostics.
 * Pure C so it runs on host; the firmware installs a monotonic clock and a
 * log sink. All recorders are safe to call from any task. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    FLIGHT_NETDIAG_BOOT_RESET,       /* code = esp_reset_reason() of this boot */
    FLIGHT_NETDIAG_CONNECTED,        /* bssid, channel of the joined AP */
    FLIGHT_NETDIAG_GOT_IP,
    FLIGHT_NETDIAG_LOST_IP,
    FLIGHT_NETDIAG_DISCONNECTED,     /* code = wifi_err_reason_t, rssi, bssid */
    FLIGHT_NETDIAG_CONNECT_REJECTED, /* code = esp_err_t from the hosted connect RPC */
    FLIGHT_NETDIAG_HOSTED_READ_FAILED, /* code = esp_err_t from a hosted AP-info RPC */
    FLIGHT_NETDIAG_KIND_COUNT
} flight_netdiag_kind;

#define FLIGHT_NETDIAG_RECENT 8
#define FLIGHT_NETDIAG_NO_RSSI (-128)

typedef struct {
    flight_netdiag_kind kind;
    int64_t at_ms;
    int code;
    int rssi;
    uint8_t bssid[6];
    uint8_t channel;
} flight_netdiag_event;

typedef struct {
    unsigned disconnects, reconnects, connect_rejects, hosted_read_failures;
    int boot_reset_reason;          /* -1 until recorded */
    int last_reason;                /* -1 until the first disconnect */
    int last_rssi;                  /* FLIGHT_NETDIAG_NO_RSSI until known */
    uint8_t last_bssid[6];
    uint8_t last_channel;           /* 0 until known */
    int64_t last_disconnect_ms, last_connect_ms; /* -1 until known */
    unsigned recent_count;          /* entries valid in recent, oldest first */
    flight_netdiag_event recent[FLIGHT_NETDIAG_RECENT];
} flight_netdiag_snapshot;

typedef int64_t (*flight_netdiag_clock)(void);
typedef void (*flight_netdiag_sink)(const char *line);

/* Clears all state. Either callback may be NULL (clock reads 0, no logging). */
void flight_netdiag_init(flight_netdiag_clock clock, flight_netdiag_sink sink);
void flight_netdiag_record(flight_netdiag_kind kind, int code, int rssi,
                           const uint8_t bssid[6], uint8_t channel);
void flight_netdiag_get(flight_netdiag_snapshot *out);
const char *flight_netdiag_kind_name(flight_netdiag_kind kind);
/* One-line summary for status surfaces. Returns snprintf semantics. */
int flight_netdiag_format(const flight_netdiag_snapshot *s, char *buf, size_t size);
#endif
