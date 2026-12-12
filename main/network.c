#include "network.h"
#include "flight_cache.h"
#include <errno.h>

#include "esp_crt_bundle.h"
#include "flight_http_headers.h"
#include "esp_event.h"
#include "esp_http_client.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_wifi.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#include <errno.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifdef FLIGHT_FRAME_TRIAL
#include "freertos/semphr.h"
static SemaphoreHandle_t background_slot, traffic_slot;
#endif

#define MAX_TEXT (256U * 1024U)

static atomic_bool online;
static atomic_bool configured;

static void wifi_event(void *context, esp_event_base_t event, int32_t id, void *data)
{
    (void)context;
    (void)data;
    if (event == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        atomic_store(&online, true);
    } else if (event == IP_EVENT && id == IP_EVENT_STA_LOST_IP) {
        atomic_store(&online, false);
    } else if (event == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        atomic_store(&online, false);
        if (atomic_load(&configured)) esp_wifi_connect();
    }
}

esp_err_t flight_wifi_start(void)
{
#ifdef FLIGHT_FRAME_TRIAL
    if (!background_slot) background_slot = xSemaphoreCreateMutex();
    if (!traffic_slot) traffic_slot = xSemaphoreCreateMutex();
    if (!background_slot || !traffic_slot) return ESP_ERR_NO_MEM;
#endif
    esp_err_t err = esp_netif_init();
    if (err != ESP_OK) return err;
    err = esp_event_loop_create_default();
    if (err != ESP_OK) return err;
    if (!esp_netif_create_default_wifi_sta()) return ESP_FAIL;
    wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
    int64_t started = esp_timer_get_time();
    err = esp_wifi_init(&config);
    if (err == ESP_FAIL && esp_timer_get_time() - started >= 4900000) {
        /* A late WifiInit reply can leave the C6 fully initialized. Replaying
         * init blindly would register duplicate callbacks on the slave. */
        for (unsigned attempt = 0; attempt < 3; ++attempt) {
            vTaskDelay(pdMS_TO_TICKS(2000));
            wifi_mode_t mode;
            esp_err_t probe = esp_wifi_get_mode(&mode);
            ESP_LOGW("flight", "Checking late C6 initialization: %s", esp_err_to_name(probe));
            if (probe == ESP_OK) {
                err = ESP_OK;
                break;
            }
            if (probe == ESP_ERR_WIFI_NOT_INIT) {
                err = esp_wifi_init(&config);
                break;
            }
        }
    }
    if (err != ESP_OK ||
        (err = esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED,
                                          wifi_event, NULL)) != ESP_OK ||
        (err = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                          wifi_event, NULL)) != ESP_OK ||
        (err = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_LOST_IP,
                                          wifi_event, NULL)) != ESP_OK ||
        (err = esp_wifi_set_mode(WIFI_MODE_STA)) != ESP_OK ||
        (err = esp_wifi_start()) != ESP_OK)
        return err;
    esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    err = esp_netif_sntp_init(&sntp);
    wifi_config_t saved = {0};
    if (esp_wifi_get_config(WIFI_IF_STA, &saved) == ESP_OK && saved.sta.ssid[0]) {
        atomic_store(&configured, true);
        esp_wifi_connect();
    }
    return err;
}

bool flight_wifi_online(void)
{
    return atomic_load(&online);
}

esp_err_t flight_wifi_connect(const char *ssid, const char *password)
{
    wifi_config_t cfg = {0};
    size_t ssid_len = strlen(ssid), password_len = strlen(password);
    if (ssid_len == 0 || ssid_len > sizeof cfg.sta.ssid ||
        password_len > 63 || (password_len > 0 && password_len < 8))
        return ESP_ERR_INVALID_ARG;
    memcpy(cfg.sta.ssid, ssid, ssid_len);
    memcpy(cfg.sta.password, password, password_len);
    cfg.sta.threshold.authmode = password_len ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    atomic_store(&configured, false);
    atomic_store(&online, false);
    esp_wifi_disconnect();
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &cfg);
    if (err != ESP_OK) return err;
    atomic_store(&configured, true);
    return esp_wifi_connect();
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

#ifdef FLIGHT_FRAME_TRIAL
/* Only the trial traffic_task requests these URLs. Never retain credentials,
 * callbacks into a finished stack frame, or clients across a query change. */
static esp_http_client_handle_t idle;
static char idle_url[192];
static int64_t idle_since;
/* Only the single rain worker requests these fixed-origin tiles. Release
 * the client after each batch, including partial download/decode failure. */
static esp_http_client_handle_t tile_idle;
static bool tile_query(const char *url, const char *payload)
{
    const char prefix[] = "https://tilecache.rainviewer.com/v2/radar/";
    return !payload && !strncmp(url, prefix, sizeof prefix - 1);
}

void flight_end_tiles(void)
{
    if (tile_idle) esp_http_client_cleanup(tile_idle);
    tile_idle = NULL;
}

static bool reusable_query(const char *url, const char *payload)
{
    return !payload && strlen(url) < sizeof idle_url &&
           (strstr(url, "https://opendata.adsb.fi/") == url ||
            strstr(url, "https://api.adsb.lol/") == url);
}
#endif

static esp_http_client_handle_t open_client(const char *url, const char *payload, int timeout_ms,
                                           int *status, bool *timed_out, flight_http_headers *headers)
{
    *status = 0;
    if (timed_out) *timed_out = false;
    if (timeout_ms <= 0) timeout_ms = 7000;
    esp_http_client_config_t config = {
        .url = url, .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = timeout_ms, .disable_auto_redirect = true,
        .user_agent = "AirspacePersonal/0.4",
        .event_handler = on_http_event, .user_data = headers
    };
    esp_http_client_handle_t client = NULL;
#ifdef FLIGHT_FRAME_TRIAL
    bool aircraft = reusable_query(url, payload);
    /* Idle traffic TLS state belongs exclusively to the traffic slot. */
    if (aircraft && idle) {
        if (!strcmp(idle_url, url) && esp_timer_get_time() - idle_since < 6000000 &&
            esp_http_client_set_user_data(idle, headers) == ESP_OK)
            client = idle;
        else
            esp_http_client_cleanup(idle);
        idle = NULL;
    }
    if (tile_query(url, payload)) {
        if (tile_idle && esp_http_client_set_url(tile_idle, url) == ESP_OK &&
            esp_http_client_set_user_data(tile_idle, headers) == ESP_OK) {
            client = tile_idle;
            tile_idle = NULL;
        } else {
            flight_end_tiles();
        }
        ESP_LOGI("trial", "TILE_OPEN reused=%d", client != NULL);
    }
    if (aircraft) ESP_LOGI("trial", "OPEN reused=%d", client != NULL);
#endif
    if (!client) client = esp_http_client_init(&config);
    esp_err_t err;
    if (!client) return NULL;
    size_t size = payload ? strlen(payload) : 0;
    if (payload) {
        esp_http_client_set_method(client, HTTP_METHOD_POST);
        esp_http_client_set_header(client, "Content-Type", "application/json");
        esp_http_client_set_header(client, "Accept", "application/json, text/event-stream");
    }
    err = esp_http_client_open(client, size);
#ifdef FLIGHT_FRAME_TRIAL
    if (aircraft && err == ESP_OK) ESP_LOGI("trial", "CONNECTED");
#endif
    if (err != ESP_OK ||
        (size && esp_http_client_write(client, payload, size) != (int)size) ||
        esp_http_client_fetch_headers(client) < 0) {
        if (timed_out && client_timed_out(client, err)) *timed_out = true;
        esp_http_client_cleanup(client);
        return NULL;
    }
#ifdef FLIGHT_FRAME_TRIAL
    if (aircraft) ESP_LOGI("trial", "HEADERS");
#endif
    *status = esp_http_client_get_status_code(client);
    return client;
}

static int exchange_body(const char *url, const char *payload, int timeout_ms,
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
    esp_http_client_handle_t client = open_client(url, payload, timeout_ms, &status, &timed_out, &headers);
    info->timed_out = timed_out;
    info->retry_after_s = headers.retry_after_s;
    if (!client) return 0;
    if (status == 200) {
        char *body = heap_caps_malloc(MAX_TEXT + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (body) {
            int count = esp_http_client_read_response(client, body, MAX_TEXT + 1);
            if (count > 0 && count <= MAX_TEXT && esp_http_client_is_complete_data_received(client)) {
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
#ifdef FLIGHT_FRAME_TRIAL
    if (status == 200 && tile_query(url, payload) &&
        esp_http_client_is_persistent_connection(client) &&
        esp_http_client_set_user_data(client, NULL) == ESP_OK) {
        tile_idle = client;
    } else if (status == 200 && reusable_query(url, payload) &&
        esp_http_client_is_persistent_connection(client) &&
        esp_http_client_set_user_data(client, NULL) == ESP_OK) {
        strcpy(idle_url, url);
        idle_since = esp_timer_get_time();
        idle = client;
    } else
#endif
    {
        esp_http_client_cleanup(client);
    }
    info->status = status;
    return status;
}

int flight_https_text(const char *url, const char *payload, char **out, size_t *length)
{
    return flight_https_exchange(url, payload, 7000, out, length, NULL);
}

static bool download_image(const char *url, const char *path, bool png)
{
    char temp[160];
    if (snprintf(temp, sizeof temp, "%s.tmp", path) >= sizeof temp) return false;
    int status;
    esp_http_client_handle_t client = open_client(url, NULL, 7000, &status, NULL, NULL);
    if (!client) return false;
    bool ok = false;
    FILE *file = status == 200 ? fopen(temp, "wb") : NULL;
    if (file) {
        unsigned char buffer[2048];
        int count;
        size_t bytes = 0;
        while ((count = esp_http_client_read(client, (char *)buffer, sizeof buffer)) > 0) {
            bytes += count;
            if (bytes > FLIGHT_IMAGE_LIMIT || fwrite(buffer, 1, count, file) != count) break;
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

#ifdef FLIGHT_FRAME_TRIAL
static bool take_tls_slot(SemaphoreHandle_t tls_slot, int timeout_ms)
{
    int64_t start = esp_timer_get_time();
    bool acquired = tls_slot &&
        xSemaphoreTake(tls_slot, pdMS_TO_TICKS(timeout_ms > 0 ? timeout_ms : 7000)) == pdTRUE;
    ESP_LOGI("trial", "TLS_SLOT acquired=%d wait_ms=%lld", acquired,
             (long long)((esp_timer_get_time() - start) / 1000));
    return acquired;
}
#endif

int flight_https_exchange(const char *url, const char *payload, int timeout_ms,
                          char **out, size_t *length, flight_http_result *info)
{
#ifdef FLIGHT_FRAME_TRIAL
    SemaphoreHandle_t tls_slot = reusable_query(url, payload) ? traffic_slot : background_slot;
    if (!take_tls_slot(tls_slot, timeout_ms)) {
        *out = NULL;
        *length = 0;
        if (info) *info = (flight_http_result){.retry_after_s = -1, .timed_out = true};
        return 0;
    }
#endif
    int status = exchange_body(url, payload, timeout_ms, out, length, info);
#ifdef FLIGHT_FRAME_TRIAL
    xSemaphoreGive(tls_slot);
#endif
    return status;
}

bool flight_https_image(const char *url, const char *path, bool png)
{
#ifdef FLIGHT_FRAME_TRIAL
    SemaphoreHandle_t tls_slot = background_slot;
    if (!take_tls_slot(tls_slot, 7000)) return false;
#endif
    bool ok = download_image(url, path, png);
#ifdef FLIGHT_FRAME_TRIAL
    xSemaphoreGive(tls_slot);
#endif
    return ok;
}
