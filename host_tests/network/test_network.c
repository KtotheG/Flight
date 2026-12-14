#include <assert.h>
#include <setjmp.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef int esp_err_t;
enum { ESP_OK, ESP_FAIL, ESP_ERR_TIMEOUT, ESP_ERR_INVALID_ARG, ESP_ERR_NO_MEM, ESP_ERR_INVALID_STATE };
typedef const char *esp_event_base_t;
static const char ip[] = "IP", wifi[] = "WIFI";
#define IP_EVENT ip
#define WIFI_EVENT wifi
enum { IP_EVENT_STA_GOT_IP, IP_EVENT_STA_LOST_IP, WIFI_EVENT_STA_DISCONNECTED,
       WIFI_EVENT_STA_CONNECTED, EVENT_COUNT };
typedef void (*handler_t)(void *, esp_event_base_t, int32_t, void *);
static handler_t handlers[EVENT_COUNT];
static int esp_event_handler_register(esp_event_base_t base, int id, handler_t handler, void *ctx)
{
    assert(base == (id <= IP_EVENT_STA_LOST_IP ? ip : wifi));
    assert(!ctx && !handlers[id]);
    handlers[id] = handler;
    return ESP_OK;
}

static void emit(int id)
{
    assert(handlers[id]);
    handlers[id](NULL, id <= IP_EVENT_STA_LOST_IP ? ip : wifi, id, NULL);
}

/* Simulated task blocks at the next notification wait. No wall clock sleeps. */
typedef int TaskHandle_t;
typedef bool *SemaphoreHandle_t;
enum { pdPASS = 1, pdTRUE = 1, portMAX_DELAY = -1 };
static void (*worker)(void *);
/* Field names match ESP-IDF 5.4 wifi_event_sta_{connected,disconnected}_t. */
typedef struct { uint8_t ssid[32], ssid_len, bssid[6], channel, reason; int8_t rssi; } wifi_event_sta_connected_t;
typedef wifi_event_sta_connected_t wifi_event_sta_disconnected_t;
static bool locked, notified;
static void (*after_unlock)(void);
static void unlock(void)
{
    assert(locked);
    locked = false;
    void (*hook)(void) = after_unlock;
    after_unlock = NULL;
    if (hook) hook();
}
static unsigned now_ms;
static jmp_buf step;
static bool no_mutex, no_worker, no_sntp;
#define xSemaphoreCreateMutex() (no_mutex ? NULL : &locked)
#define vSemaphoreDelete(lock) assert(lock)
#define xSemaphoreTake(lock, wait) do { assert((lock) && !locked); locked = true; } while (0)
#define xSemaphoreGive(lock) do { assert(lock); unlock(); } while (0)
#define xTaskCreate(fn, name, size, arg, priority, handle) (no_worker ? 0 : (worker = fn, *(handle) = 1, pdPASS))
#define xTaskNotifyGive(task) do { assert(task); notified = true; } while (0)
#define pdMS_TO_TICKS(ms) (ms)
#define vTaskDelay(ticks) (now_ms += (ticks))
static bool running;
static void ulTaskNotifyTake(int clear, int timeout)
{
    assert(clear && timeout == portMAX_DELAY && !locked);
    if (running || !notified) longjmp(step, 1);
    notified = false;
    running = true;
}
static void run_worker(void)
{
    running = false;
    if (setjmp(step) == 0) worker(NULL);
}

typedef int wifi_init_config_t, esp_sntp_config_t;
typedef struct {
    struct { unsigned char ssid[32], password[64]; struct { int authmode; } threshold; } sta;
} wifi_config_t;
enum { WIFI_AUTH_WPA2_PSK, WIFI_AUTH_OPEN };
#define esp_netif_init() ESP_OK
#define esp_event_loop_create_default() ESP_OK
typedef int esp_netif_t;
typedef struct { struct { unsigned addr; } ip; } esp_netif_ip_info_t;
typedef struct { uint8_t ssid[33]; } wifi_ap_record_t;
static int netif;
static bool ap_up, address, fail_ip, fail_ap;
#define esp_netif_create_default_wifi_sta() (&netif)
#define esp_netif_is_netif_up(n) ((n) == &netif && ap_up)
#define esp_netif_get_ip_info(n, out) ((out)->ip.addr = address, fail_ip ? ESP_FAIL : ESP_OK)
static esp_err_t esp_wifi_sta_get_ap_info(wifi_ap_record_t *ap)
{
    assert(locked && running);
    memcpy(ap->ssid, "new", 4);
    return ap_up && !fail_ap ? ESP_OK : ESP_FAIL;
}
#define WIFI_INIT_CONFIG_DEFAULT() 0
#define esp_wifi_init(cfg) (*(cfg))
#define esp_wifi_set_mode(mode) ESP_OK
#define esp_wifi_start() ESP_OK
#define ESP_NETIF_SNTP_DEFAULT_CONFIG(server) 0
#define esp_netif_sntp_init(cfg) (no_sntp ? ESP_FAIL : *(cfg))
#define esp_wifi_get_config(iface, cfg) ((cfg)->sta.ssid[0] = 'a', ESP_OK)
static int config_result, connect_result, connects, disconnects;
#define esp_wifi_set_config(iface, cfg) config_result
static int esp_wifi_disconnect(void)
{
    assert(locked);
    ++disconnects;
    return ESP_OK;
}
static int esp_wifi_connect(void)
{
    assert(locked);
    ++connects;
    return connect_result;
}

typedef int *esp_http_client_handle_t;
typedef struct { int event_id; void *user_data; char *header_key, *header_value; } esp_http_client_event_t;
typedef struct {
    const char *url, *user_agent;
    int timeout_ms, disable_auto_redirect, crt_bundle_attach;
    int (*event_handler)(esp_http_client_event_t *);
    void *user_data;
} esp_http_client_config_t;
enum { HTTP_EVENT_ON_HEADER, esp_crt_bundle_attach };
static unsigned wan_restore_ms;
static int clients;
#define esp_http_client_init(cfg) (assert((cfg)->url), ++clients, &clients)
#define esp_http_client_cleanup(client) (--clients)
#define esp_http_client_open(client, len) (now_ms < wan_restore_ms ? ESP_ERR_TIMEOUT : ESP_OK)
#define esp_http_client_get_errno(client) 0
#define esp_http_client_set_method(client, method) ((void)0)
#define esp_http_client_set_header(client, name, value) ((void)0)
#define esp_http_client_write(client, data, size) ((int)(size))
#define esp_http_client_fetch_headers(client) 0
#define esp_http_client_get_status_code(client) 200
#define esp_http_client_read_response(client, body, size) (memcpy(body, "ok", 2), 2)
#define esp_http_client_is_complete_data_received(client) true
#define esp_http_client_read(client, data, size) 0
#define heap_caps_malloc(size, caps) malloc(size)

#include "network.c"

static void wan_outage(unsigned seconds)
{
    int before = connects, drops = disconnects;
    wan_restore_ms = now_ms + seconds * 1000;
    for (unsigned i = 0; i <= seconds; ++i) {
        char *body;
        size_t length;
        flight_http_result result;
        int status = flight_https_exchange("https://example.invalid", NULL, 7000,
                                           &body, &length, &result);
        if (i < seconds) {
            assert(!status && result.timed_out && !body && !length);
        } else {
            assert(status == 200 && !result.timed_out && length == 2 && !strcmp(body, "ok"));
            free(body);
        }
        assert(!clients && flight_wifi_online() && !notified);
        assert(connects == before && disconnects == drops);
        now_ms += 1000;
    }
    printf("PASS: %us simulated WAN timeout, IP retained, no Wi-Fi calls, next HTTP succeeds\n", seconds);
}

static void associate(void) { emit(WIFI_EVENT_STA_CONNECTED); }

static void change_target(void)
{
    connect_result = ESP_FAIL;
    assert(flight_wifi_connect("new", "") == ESP_FAIL);
    connect_result = ESP_OK;
    wifi_event_sta_connected_t old = {.ssid = "other", .ssid_len = 5};
    wifi_event(NULL, WIFI_EVENT, WIFI_EVENT_STA_CONNECTED, &old);
    emit(IP_EVENT_STA_GOT_IP);
    assert(!flight_wifi_online());
}

int main(int argc, char **argv)
{
    if (argc > 1) {
        no_mutex = !strcmp(argv[1], "mutex");
        no_worker = !strcmp(argv[1], "worker");
        no_sntp = !strcmp(argv[1], "sntp");
        assert(flight_wifi_start() != ESP_OK);
        connect_result = ESP_FAIL;
        assert(flight_wifi_connect("new", "password") != ESP_OK);
        assert(!connects && !disconnects && !notified && !flight_wifi_online());
        printf("PASS: failed %s initialization blocks connect and retry\n", argv[1]);
        return 0;
    }
    connect_result = ESP_FAIL;
    assert(flight_wifi_start() == ESP_OK);
    assert(!flight_wifi_online() && connects == 1 && notified);
    run_worker();
    assert(now_ms == 1000 && connects == 2 && notified);
    connect_result = ESP_OK;
    run_worker();
    assert(now_ms == 3000 && connects == 3 && !notified);
    associate();
    emit(IP_EVENT_STA_GOT_IP);
    assert(flight_wifi_online());
    for (int i = 0; i < 2; ++i) {
        emit(IP_EVENT_STA_LOST_IP);
        assert(!flight_wifi_online() && !notified && connects == 3);
    }
    emit(IP_EVENT_STA_GOT_IP);
    assert(flight_wifi_online());
    unsigned expected_ms = now_ms;
    for (int round = 0; round < 26; ++round) {
        for (int i = 0; i < 100; ++i) emit(WIFI_EVENT_STA_DISCONNECTED);
        assert(!flight_wifi_online() && connects == 3 + round && notified);
        run_worker();
        if (round) expected_ms += round == 1 ? 1000 : round == 2 ? 2000 : 4000;
        assert(now_ms == expected_ms && connects == 4 + round && !notified);
    }
    emit(WIFI_EVENT_STA_DISCONNECTED);
    emit(WIFI_EVENT_STA_CONNECTED);
    run_worker();
    assert(connects == 29 && !flight_wifi_online());
    emit(WIFI_EVENT_STA_DISCONNECTED);
    emit(IP_EVENT_STA_GOT_IP); /* late DHCP cannot cancel the drop */
    assert(!flight_wifi_online());
    associate();
    emit(IP_EVENT_STA_GOT_IP);
    run_worker();
    assert(connects == 29 && flight_wifi_online() && disconnects == 0);
    puts("PASS: saved Wi-Fi rejection, IP loss/reacquisition, 2600 disconnects (immediate, 1/2/4s capped), pending retry cancellation");

    config_result = ESP_FAIL;
    assert(flight_wifi_connect("other", "") == ESP_FAIL);
    emit(WIFI_EVENT_STA_DISCONNECTED);
    run_worker();
    assert(!flight_wifi_online() && connects == 29 && !notified);
    config_result = ESP_OK;
    connect_result = ESP_FAIL;
    assert(flight_wifi_connect("other", "") == ESP_FAIL && connects == 30);
    connect_result = ESP_OK;
    run_worker();
    assert(connects == 31 && !notified);
    associate();
    emit(IP_EVENT_STA_GOT_IP);
    puts("PASS: unconfigured disconnect and manual synchronous rejection recovery");
    /* As in the production emulator probe, observe offline in the drop
     * handler and online only after the subsequent IP event. */
    unsigned drop_ms = now_ms;
    emit(WIFI_EVENT_STA_DISCONNECTED);
    assert(!flight_wifi_online());
    connect_result = ESP_FAIL;
    run_worker();
    assert(now_ms == drop_ms && connects == 32 && notified);
    connect_result = ESP_OK;
    run_worker();
    assert(now_ms == drop_ms + 1000 && connects == 33 && !notified);
    emit(WIFI_EVENT_STA_CONNECTED);
    assert(!flight_wifi_online());
    emit(IP_EVENT_STA_GOT_IP);
    assert(flight_wifi_online());
    puts("PASS: immediate reconnect after drop, rejected call retried without another event");
    wan_outage(5);
    wan_outage(41);
    wan_outage(90);

    /* First unlock is after the worker takes its ticket, before the RPC. */
    emit(WIFI_EVENT_STA_DISCONNECTED);
    after_unlock = associate;
    run_worker();
    assert(!after_unlock && connects == 33 && !flight_wifi_online());
    emit(IP_EVENT_STA_GOT_IP);
    assert(flight_wifi_online());
    emit(WIFI_EVENT_STA_DISCONNECTED);
    after_unlock = change_target;
    run_worker();
    assert(!after_unlock && connects == 34 && notified && !flight_wifi_online());
    run_worker();
    assert(connects == 35 && !notified);
    associate();
    emit(IP_EVENT_STA_GOT_IP);
    wifi_event_sta_disconnected_t old = {.ssid = "other", .ssid_len = 5};
    wifi_event(NULL, WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, &old);
    assert(flight_wifi_online() && !notified);
    puts("PASS: association and credential switch inside retry window, stale SSID events, late DHCP");

    /* New password, identical SSID. The prior association and IP can be
     * delivered late even after the replacement RPC failed synchronously. */
    connect_result = ESP_FAIL;
    assert(flight_wifi_connect("new", "replacement") == ESP_FAIL);
    wifi_event_sta_connected_t same = {.ssid = "new", .ssid_len = 3};
    wifi_event(NULL, WIFI_EVENT, WIFI_EVENT_STA_CONNECTED, &same);
    emit(IP_EVENT_STA_GOT_IP);
    assert(!flight_wifi_online());
    connect_result = ESP_OK;
    run_worker();
    assert(!flight_wifi_online() && connects == 37);
    ap_up = true;
    associate();
    run_worker();
    assert(!flight_wifi_online() && connects == 37);
    address = true;
    emit(IP_EVENT_STA_GOT_IP);
    run_worker();
    assert(flight_wifi_online());
    wifi_event_sta_disconnected_t drop = {.ssid = "new", .ssid_len = 3};
    wifi_event(NULL, WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, &drop);
    run_worker();
    assert(flight_wifi_online() && connects == 37);
    ap_up = address = false;
    emit(WIFI_EVENT_STA_DISCONNECTED);
    run_worker();
    assert(!flight_wifi_online() && connects == 38);
    /* Even when the replacement RPC was accepted, a queued GOT_IP is
     * insufficient while the companion has no association. */
    assert(flight_wifi_connect("new", "another-password") == ESP_OK);
    wifi_event(NULL, WIFI_EVENT, WIFI_EVENT_STA_CONNECTED, &same);
    emit(IP_EVENT_STA_GOT_IP);
    assert(!flight_wifi_online());
    run_worker();
    assert(!flight_wifi_online() && connects == 40);
    ap_up = address = true;
    /* CONNECTED and GOT_IP can both precede the first AP snapshot. */
    fail_ap = true;
    associate();
    emit(IP_EVENT_STA_GOT_IP);
    run_worker();
    assert(!flight_wifi_online() && notified && connects == 40);
    fail_ap = false;
    run_worker();
    assert(flight_wifi_online() && connects == 40);
    fail_ip = true;
    emit(IP_EVENT_STA_GOT_IP);
    run_worker();
    assert(!flight_wifi_online() && notified && connects == 40);
    fail_ip = false;
    run_worker();
    assert(flight_wifi_online() && !notified && connects == 40);
    fail_ap = true;
    emit(WIFI_EVENT_STA_DISCONNECTED);
    run_worker();
    assert(!flight_wifi_online() && notified && connects == 40);
    fail_ap = false;
    run_worker();
    assert(flight_wifi_online() && !notified && connects == 40);
    unsigned start = now_ms;
    fail_ip = true;
    emit(IP_EVENT_STA_GOT_IP);
    for (int i = 0; i < 4; ++i) run_worker();
    assert(now_ms == start + 11000 && connects == 40 && notified);
    fail_ip = false;
    assert(flight_wifi_connect("third", "password") == ESP_OK);
    run_worker();
    assert(!flight_wifi_online() && !notified && connects == 41);
    associate();
    emit(IP_EVENT_STA_GOT_IP);
    assert(flight_wifi_online());
    flight_netdiag_snapshot diag;
    flight_netdiag_get(&diag);
    assert(diag.disconnects >= 1 && diag.hosted_read_failures >= 1 && diag.connect_rejects >= 2);
    assert(diag.recent_count && diag.recent[diag.recent_count - 1].kind == FLIGHT_NETDIAG_GOT_IP);
    wifi_event_sta_disconnected_t drop_diag = {.ssid = "third", .ssid_len = 5, .bssid = {1, 2, 3, 4, 5, 6}, .reason = 200, .rssi = -77};
    wifi_event(NULL, WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, &drop_diag);
    flight_netdiag_get(&diag);
    assert(diag.last_reason == 200 && diag.last_rssi == -77 && diag.last_bssid[5] == 6);
    puts("PASS: D11a diagnostics record disconnect reason, RSSI, BSSID, rejects and hosted RPC failures");
    puts("PASS: repeated IP failures back off 1/2/4/4s and credential switch cancels recheck");
    puts("PASS: transient IP and AP query failures recover without reconnect or new event");
    puts("PASS: same SSID late association/IP and stale versus genuine disconnect");
}
