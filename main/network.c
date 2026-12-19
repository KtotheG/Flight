#include "network.h"
#include "flight_cache.h"
#include "flight_netdiag.h"
#include <errno.h>

#include "esp_crt_bundle.h"
#include "flight_http_headers.h"
#include "esp_event.h"
#include "esp_http_client.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_wifi.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MAX_TEXT (256U * 1024U)

static atomic_bool online, started;
static esp_netif_t *station;
static bool verify_link, check_pending, accepted, ip_seen, ap_unconfirmed;
/* All station transitions and RPC submission share wifi_lock. Only the
 * public online snapshot is read outside it. */
static bool retry_requested, associated, configured;
static unsigned generation;
static uint8_t target[32];
static size_t target_len;
static unsigned retry_delay_s, verify_delay_s;
static TaskHandle_t retry_task;
static SemaphoreHandle_t wifi_lock;

static void set_target(const wifi_config_t *config)
{
    memcpy(target, config->sta.ssid, sizeof target);
    target_len = strnlen((const char *)target, sizeof target);
    configured = true;
}

static void request_retry(void)
{
    if (!retry_requested) {
        retry_requested = true;
        xTaskNotifyGive(retry_task);
    }
}

/* Caller holds wifi_lock. A rejected request may never emit DISCONNECTED. */
static esp_err_t connect_station(void)
{
    /* After GOT_IP the first disconnect is serviced immediately. Failed
     * attempts then wait 1, 2, 4, 4... seconds, even under event storms. */
    unsigned delay = retry_delay_s;
    retry_delay_s = delay == 0 ? 1 : delay < 4 ? delay * 2 : 4;
    esp_err_t err = esp_wifi_connect();
    accepted = err == ESP_OK;
    if (!accepted) {
        flight_netdiag_record(FLIGHT_NETDIAG_CONNECT_REJECTED, err, FLIGHT_NETDIAG_NO_RSSI, NULL, 0);
        request_retry();
    }
    return err;
}

/* Same-SSID events carry no credential generation. Treat them as hints,
 * never as proof. Only the worker queries the companion, under wifi_lock.
 * A rejected connect cannot be rescued by a previous session's events. */
static void reconcile_link(void)
{
    wifi_ap_record_t ap = {0};
    esp_netif_ip_info_t info = {0};
    check_pending = false;
    const esp_err_t ap_err = accepted ? esp_wifi_sta_get_ap_info(&ap) : ESP_FAIL;
    bool have_ap = accepted && ap_err == ESP_OK;
    /* A hosted RPC failure is the earliest P4-side sign of C6 transport trouble. */
    if (accepted && ap_err != ESP_OK)
        flight_netdiag_record(FLIGHT_NETDIAG_HOSTED_READ_FAILED, ap_err, FLIGHT_NETDIAG_NO_RSSI, NULL, 0);
    /* One failed hosted read does not establish that a working station
     * dropped. Confirm once while the local interface still reports up. */
    if (!have_ap && accepted && (associated || ip_seen) && !ap_unconfirmed &&
        esp_netif_is_netif_up(station)) {
        atomic_store(&online, false);
        ap_unconfirmed = check_pending = true;
        return;
    }
    ap_unconfirmed = false;
    if (have_ap &&
        strnlen((const char *)ap.ssid, sizeof ap.ssid) == target_len &&
        !memcmp(ap.ssid, target, target_len)) {
        associated = true;
        retry_requested = false;
        bool ready = ip_seen && esp_netif_is_netif_up(station) &&
                     esp_netif_get_ip_info(station, &info) == ESP_OK && info.ip.addr;
        atomic_store(&online, ready);
        if (ready) retry_delay_s = 0;
        /* The GOT_IP notification may precede a readable netif snapshot.
         * Recheck without forcing a new association or waiting for another IP event. */
        else if (ip_seen) check_pending = true;
    } else {
        associated = ip_seen = false;
        atomic_store(&online, false);
        retry_requested = true;
    }
}

/* Keep potentially blocking hosted Wi-Fi RPCs out of timer/event callbacks.
 * Coalesce disconnect bursts, leaving DHCP and WAN recovery to their own layers. */
static void retry_wifi(void *arg)
{
    (void)arg;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        xSemaphoreTake(wifi_lock, portMAX_DELAY);
        if (check_pending) reconcile_link();
        bool recheck = check_pending;
        unsigned wait_s = verify_delay_s ? verify_delay_s : 1;
        verify_delay_s = recheck ? (wait_s < 4 ? wait_s * 2 : 4) : 0;
        bool pending = retry_requested;
        unsigned ticket = generation;
        unsigned delay = retry_delay_s;
        xSemaphoreGive(wifi_lock);
        if (recheck) {
            /* Never sleep under wifi_lock. A credential change clears
             * check_pending, so a late notification cannot revive old work. */
            vTaskDelay(pdMS_TO_TICKS(wait_s * 1000));
            xTaskNotifyGive(retry_task);
            continue;
        }
        if (!pending) continue;
        if (delay) vTaskDelay(pdMS_TO_TICKS(delay * 1000));
        /* Leave the request latched across backoff to coalesce bursts.
         * Consume only this generation, under the same lock as CONNECTED. */
        xSemaphoreTake(wifi_lock, portMAX_DELAY);
        if (ticket == generation && !check_pending && retry_requested && configured && !associated) {
            retry_requested = false;
            connect_station();
        }
        xSemaphoreGive(wifi_lock);
    }
}

static void wifi_event(void *context, esp_event_base_t event, int32_t id, void *data)
{
    (void)context;
    xSemaphoreTake(wifi_lock, portMAX_DELAY);
    if (!configured) goto done;
    if (verify_link) {
        if (event == IP_EVENT) ip_seen = id == IP_EVENT_STA_GOT_IP;
        if (!check_pending) {
            check_pending = true;
            xTaskNotifyGive(retry_task);
        }
        goto done;
    }
    if (event == IP_EVENT && id == IP_EVENT_STA_GOT_IP && associated) {
        atomic_store(&online, true);
        retry_delay_s = 0;
        flight_netdiag_record(FLIGHT_NETDIAG_GOT_IP, 0, FLIGHT_NETDIAG_NO_RSSI, NULL, 0);
    } else if (event == WIFI_EVENT && id == WIFI_EVENT_STA_CONNECTED) {
        const wifi_event_sta_connected_t *ev = data;
        if (ev && (ev->ssid_len != target_len || memcmp(ev->ssid, target, target_len)))
            goto done;
        ++generation;
        flight_netdiag_record(FLIGHT_NETDIAG_CONNECTED, 0, FLIGHT_NETDIAG_NO_RSSI,
                              ev ? ev->bssid : NULL, ev ? ev->channel : 0);
        associated = true;
        retry_requested = false;
    } else if (event == IP_EVENT && id == IP_EVENT_STA_LOST_IP) {
        atomic_store(&online, false);
        flight_netdiag_record(FLIGHT_NETDIAG_LOST_IP, 0, FLIGHT_NETDIAG_NO_RSSI, NULL, 0);
    } else if (event == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *ev = data;
        if (ev && ev->ssid_len &&
            (ev->ssid_len != target_len || memcmp(ev->ssid, target, target_len)))
            goto done;
        associated = false;
        atomic_store(&online, false);
        flight_netdiag_record(FLIGHT_NETDIAG_DISCONNECTED, ev ? ev->reason : -1,
                              ev ? ev->rssi : FLIGHT_NETDIAG_NO_RSSI, ev ? ev->bssid : NULL, 0);
        request_retry();
    }
done:
    xSemaphoreGive(wifi_lock);
}

esp_err_t flight_wifi_start(void)
{
    esp_err_t err = esp_netif_init();
    if (err != ESP_OK) return err;
    err = esp_event_loop_create_default();
    if (err != ESP_OK) return err;
    station = esp_netif_create_default_wifi_sta();
    if (!station) return ESP_FAIL;
    wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
    if ((err = esp_wifi_init(&config)) != ESP_OK) return err;
    wifi_lock = xSemaphoreCreateMutex();
    if (!wifi_lock) return ESP_ERR_NO_MEM;
    if ((err = esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_CONNECTED,
                                          wifi_event, NULL)) != ESP_OK ||
        (err = esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED,
                                          wifi_event, NULL)) != ESP_OK ||
        (err = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                          wifi_event, NULL)) != ESP_OK ||
        (err = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_LOST_IP,
                                          wifi_event, NULL)) != ESP_OK ||
        (err = esp_wifi_set_mode(WIFI_MODE_STA)) != ESP_OK ||
        (err = esp_wifi_start()) != ESP_OK)
        return err;
    if (xTaskCreate(retry_wifi, "wifi_retry", 4096, NULL, 3, &retry_task) != pdPASS) {
        /* Registered handlers still use the lock. No target is enabled. */
        return ESP_ERR_NO_MEM;
    }
    esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    if ((err = esp_netif_sntp_init(&sntp)) != ESP_OK) return err;
    wifi_config_t saved = {0};
    if (esp_wifi_get_config(WIFI_IF_STA, &saved) == ESP_OK && saved.sta.ssid[0]) {
        xSemaphoreTake(wifi_lock, portMAX_DELAY);
        set_target(&saved);
        connect_station();
        xSemaphoreGive(wifi_lock);
    }
    atomic_store(&started, true);
    return ESP_OK;
}

bool flight_wifi_online(void)
{
    return atomic_load(&online);
}

esp_err_t flight_wifi_connect(const char *ssid, const char *password)
{
    if (!atomic_load(&started) || !wifi_lock || !retry_task) return ESP_ERR_INVALID_STATE;
    wifi_config_t cfg = {0};
    size_t ssid_len = strlen(ssid), password_len = strlen(password);
    if (ssid_len == 0 || ssid_len > sizeof cfg.sta.ssid ||
        password_len > 63 || (password_len > 0 && password_len < 8))
        return ESP_ERR_INVALID_ARG;
    memcpy(cfg.sta.ssid, ssid, ssid_len);
    memcpy(cfg.sta.password, password, password_len);
    cfg.sta.threshold.authmode = password_len ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    xSemaphoreTake(wifi_lock, portMAX_DELAY);
    ++generation;
    verify_link = ssid_len == target_len && !memcmp(target, ssid, target_len);
    verify_delay_s = 0;
    ap_unconfirmed = check_pending = accepted = ip_seen = false;
    configured = associated = false;
    atomic_store(&online, false);
    esp_wifi_disconnect();
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &cfg);
    retry_requested = false;
    retry_delay_s = 0;
    if (err == ESP_OK) {
        set_target(&cfg);
        err = connect_station();
    }
    xSemaphoreGive(wifi_lock);
    return err;
}

static bool client_timed_out(esp_http_client_handle_t client, esp_err_t err)
{
    int saved = client ? esp_http_client_get_errno(client) : 0;
    return err == ESP_ERR_TIMEOUT || saved == ETIMEDOUT || saved == EAGAIN;
}

/* IDF 5.4.5 esp_http_client_get_header reads client->request headers only.
   Response Retry-After arrives as HTTP_EVENT_ON_HEADER inside fetch_headers. */
static esp_err_t on_http_event(esp_http_client_event_t *event)
{
    if (!event || event->event_id != HTTP_EVENT_ON_HEADER || !event->user_data ||
        !event->header_key || !event->header_value)
        return ESP_OK;
    flight_http_headers_add(event->user_data, event->header_key, strlen(event->header_key),
                            event->header_value, strlen(event->header_value));
    return ESP_OK;
}

static esp_http_client_handle_t open_client(const char *url, const char *payload, int timeout_ms,
                                           const char *user_agent, int *status, bool *timed_out,
                                           flight_http_headers *headers)
{
    *status = 0;
    if (timed_out) *timed_out = false;
    if (timeout_ms <= 0) timeout_ms = 7000;
    esp_http_client_config_t config = {
        .url = url, .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = timeout_ms, .disable_auto_redirect = true,
        .user_agent = user_agent ? user_agent : "AirspacePersonal/0.4",
        .event_handler = on_http_event, .user_data = headers
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    esp_err_t err;
    if (!client) return NULL;
    size_t size = payload ? strlen(payload) : 0;
    if (payload) {
        esp_http_client_set_method(client, HTTP_METHOD_POST);
        esp_http_client_set_header(client, "Content-Type", "application/json");
        esp_http_client_set_header(client, "Accept", "application/json, text/event-stream");
    }
    err = esp_http_client_open(client, size);
    if (err != ESP_OK ||
        (size && esp_http_client_write(client, payload, size) != (int)size) ||
        esp_http_client_fetch_headers(client) < 0) {
        if (timed_out && client_timed_out(client, err)) *timed_out = true;
        esp_http_client_cleanup(client);
        return NULL;
    }
    *status = esp_http_client_get_status_code(client);
    return client;
}

int flight_https_exchange(const char *url, const char *payload, int timeout_ms,
                          char **out, size_t *length, flight_http_result *info)
{
    return flight_https_exchange_as(url, payload, NULL, timeout_ms, out, length, info);
}

int flight_https_exchange_as(const char *url, const char *payload, const char *user_agent, int timeout_ms,
                        char **out, size_t *length, flight_http_result *info)
{
    flight_http_result local = {.retry_after_s = -1};
    flight_http_headers headers;
    int status = 0;
    bool timed_out = false;
    if (!info) info = &local;
    info->status = 0;
    info->retry_after_s = -1;
    info->timed_out = false;
    *out = NULL;
    *length = 0;
    flight_http_headers_init(&headers);
    esp_http_client_handle_t client = open_client(url, payload, timeout_ms, user_agent, &status, &timed_out, &headers);
    info->timed_out = timed_out;
    info->retry_after_s = headers.retry_after_s;
    if (!client) return 0;
    if (status == 200) {
        char *body = heap_caps_malloc(MAX_TEXT + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (body) {
            int count = esp_http_client_read_response(client, body, MAX_TEXT + 1);
            if (count > 0 && (size_t)count <= MAX_TEXT && esp_http_client_is_complete_data_received(client)) {
                body[count] = 0;
                *out = body;
                *length = count;
            } else {
                if (client_timed_out(client, ESP_OK)) info->timed_out = true;
                free(body);
            }
        }
        if (!*out) status = 0;
    }
    esp_http_client_cleanup(client);
    info->status = status;
    return status;
}

int flight_https_text(const char *url, const char *payload, char **out, size_t *length)
{
    return flight_https_exchange(url, payload, 7000, out, length, NULL);
}

bool flight_https_image(const char *url, const char *path, bool png)
{
    char temp[160];
    int length = snprintf(temp, sizeof temp, "%s.tmp", path);
    if (length < 0 || (size_t)length >= sizeof temp) return false;
    int status;
    esp_http_client_handle_t client = open_client(url, NULL, 7000, NULL, &status, NULL, NULL);
    if (!client) return false;
    bool ok = false;
    FILE *file = status == 200 ? fopen(temp, "wb") : NULL;
    if (file) {
        unsigned char buffer[2048];
        int count;
        size_t bytes = 0;
        while ((count = esp_http_client_read(client, (char *)buffer, sizeof buffer)) > 0) {
            bytes += count;
            if (bytes > FLIGHT_IMAGE_LIMIT || fwrite(buffer, 1, count, file) != (size_t)count) break;
        }
        ok = count == 0 && bytes > 0 && bytes <= FLIGHT_IMAGE_LIMIT &&
             esp_http_client_is_complete_data_received(client);
        bool durable = fflush(file) == 0 && fsync(fileno(file)) == 0;
        if (fclose(file) != 0 || !durable) ok = false;
        ok = ok && flight_cache_inspect(temp, png) == FLIGHT_CACHE_FRAMED;
        if (ok && rename(temp, path) != 0) {
            /* FatFS does not replace an existing destination. Only discard
             * known bad cache data after the replacement is durable. */
            ok = errno == EEXIST && flight_cache_inspect(path, png) == FLIGHT_CACHE_INVALID &&
                 unlink(path) == 0 && rename(temp, path) == 0;
        }
        if (!ok) unlink(temp);
    }
    esp_http_client_cleanup(client);
    return ok;
}

bool flight_wifi_ip(char *out, size_t capacity)
{
    esp_netif_ip_info_t info;
    if (!out || capacity < 16 || !station || !atomic_load(&online) ||
        esp_netif_get_ip_info(station, &info) != ESP_OK || !info.ip.addr)
        return false;
    const uint32_t a = info.ip.addr; /* lwIP stores network order; first octet is the low byte */
    snprintf(out, capacity, "%u.%u.%u.%u", (unsigned)(a & 255), (unsigned)(a >> 8 & 255),
             (unsigned)(a >> 16 & 255), (unsigned)(a >> 24 & 255));
    return true;
}

bool flight_wifi_saved(void)
{
    wifi_config_t saved = {0};
    return esp_wifi_get_config(WIFI_IF_STA, &saved) == ESP_OK && saved.sta.ssid[0];
}
