#include "network.h"
#include "flight_data.h"
#include "flight_map.h"
#include <inttypes.h>
#include <string.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/inet.h"
#include "lwip/netdb.h"
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define TAG "flight_net_probe"
#define DEADLINE_SECONDS 180

enum reconnect_state { WAITING_FOR_DROP, WAITING_FOR_IP, RECONNECTED };
static atomic_int reconnect_state = WAITING_FOR_DROP;

static void observe_reconnect(void *context, esp_event_base_t event, int32_t id, void *data)
{
    (void)context;
    (void)data;
    /* These observers run after the registered production handlers. */
    if (event == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED &&
        atomic_load(&reconnect_state) == WAITING_FOR_DROP && !flight_wifi_online()) {
        atomic_store(&reconnect_state, WAITING_FOR_IP);
    } else if (event == IP_EVENT && id == IP_EVENT_STA_GOT_IP &&
               atomic_load(&reconnect_state) == WAITING_FOR_IP && flight_wifi_online()) {
        atomic_store(&reconnect_state, RECONNECTED);
    }
}

/* Never log raw provider payloads or aircraft identifiers. An empty
 * response is a transport result, not evidence of a displayed position. */
static bool check_content(const char *name, const char *body, size_t length)
{
    const int64_t now = time(NULL);
    if (strcmp(name, "AWC") == 0) {
        static flight_weather report;
        flight_parse_result result = flight_weather_parse(&report, FLIGHT_METAR, "KTUS",
                                                          body, length, now);
        if (result == FLIGHT_PARSE_INVALID) return false;
        if (result == FLIGHT_PARSE_EMPTY) {
            ESP_LOGW(TAG, "FLIGHT_METAR_EMPTY");
            return true;
        }
        ESP_LOGI(TAG, "FLIGHT_METAR station=KTUS current=%d reported_at=%" PRId64,
                 flight_weather_status(&report, "KTUS", FLIGHT_METAR, now) == FLIGHT_CURRENT,
                 report.reported_at);
        return true;
    }
    if (strcmp(name, "ADSB") != 0) return true;
    static flight_traffic traffic;
    const flight_traffic_query query = {.home_lat = 32.2, .home_lon = -110.9, .fetched_at = now};
    flight_parse_result result = flight_traffic_parse_near(&traffic, body, length, &query);
    if (result == FLIGHT_PARSE_INVALID) return false;
    if (!traffic.count) {
        ESP_LOGW(TAG, "FLIGHT_NO_USABLE_POSITIONS");
        return true;
    }
    flight_map map;
    if (!flight_map_init(&map, 32200000, -110900000, 250)) return false;
    const flight_aircraft *first = &traffic.aircraft[0];
    float east, north;
    char detail[170];
    if (!flight_map_project(&map, first->latitude, first->longitude, &east, &north) ||
        !flight_aircraft_detail(detail, sizeof detail, &traffic, first, now)) return false;
    ESP_LOGI(TAG, "FLIGHT_TRACKS count=%u nearest_age_ms=%u provider_time=%d skew_ms=%" PRId64
             " inside_ring=%d detail_ready=1", (unsigned)traffic.count,
             (unsigned)(flight_aircraft_position_age_s(&traffic, first, now) * 1000),
             traffic.provider_time_known, traffic.provider_skew_ms, east * east + north * north <= 1);
    flight_traffic_expire(&traffic, now + FLIGHT_POSITION_STALE_S + 1, FLIGHT_POSITION_STALE_S);
    if (traffic.count) return false;
    ESP_LOGI(TAG, "FLIGHT_SIMULATED_EXPIRY_PASS");
    return true;
}

void app_main(void)
{
    ESP_ERROR_CHECK(flight_wifi_start());
    ESP_ERROR_CHECK(flight_wifi_connect("myssid", "mypassword"));

    const int64_t deadline = esp_timer_get_time() / 1000000 + DEADLINE_SECONDS;
    while (!flight_wifi_online() && esp_timer_get_time() / 1000000 < deadline)
        vTaskDelay(pdMS_TO_TICKS(250));
    if (!flight_wifi_online()) {
        ESP_LOGE(TAG, "FLIGHT_PRODUCTION_DHCP_FAIL");
        abort();
    }
    ESP_LOGI(TAG, "FLIGHT_PRODUCTION_DHCP_PASS");

    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED,
                                               observe_reconnect, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                               observe_reconnect, NULL));
    ESP_ERROR_CHECK(esp_wifi_disconnect());
    const int64_t recovery_deadline = esp_timer_get_time() / 1000000 + 60;
    while (atomic_load(&reconnect_state) != RECONNECTED &&
           esp_timer_get_time() / 1000000 < recovery_deadline)
        vTaskDelay(pdMS_TO_TICKS(100));
    const int recovery = atomic_load(&reconnect_state);
    if (recovery != RECONNECTED || !flight_wifi_online()) {
        ESP_LOGE(TAG, "FLIGHT_PRODUCTION_RECONNECT_FAIL drop_seen=%d ip_seen=%d",
                 recovery != WAITING_FOR_DROP, recovery == RECONNECTED);
        abort();
    }
    ESP_LOGI(TAG, "FLIGHT_PRODUCTION_RECONNECT_PASS");

    struct addrinfo hints = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM};
    struct addrinfo *result = NULL;
    if (getaddrinfo("example.com", NULL, &hints, &result) != 0 || !result) {
        ESP_LOGE(TAG, "FLIGHT_PRODUCTION_DNS_FAIL");
        abort();
    }
    char address[INET_ADDRSTRLEN];
    const struct sockaddr_in *ipv4 = (const struct sockaddr_in *)result->ai_addr;
    if (!inet_ntop(AF_INET, &ipv4->sin_addr, address, sizeof address)) abort();
    freeaddrinfo(result);
    ESP_LOGI(TAG, "FLIGHT_PRODUCTION_DNS_PASS %s", address);

    const int64_t sync_deadline = esp_timer_get_time() / 1000000 + DEADLINE_SECONDS;
    while (time(NULL) < 1700000000 && esp_timer_get_time() / 1000000 < sync_deadline)
        vTaskDelay(pdMS_TO_TICKS(250));
    if (time(NULL) < 1700000000) {
        ESP_LOGE(TAG, "FLIGHT_PRODUCTION_SNTP_FAIL");
        abort();
    }
    ESP_LOGI(TAG, "FLIGHT_PRODUCTION_SNTP_PASS epoch=%lld", (long long)time(NULL));

    const struct {
        const char *name;
        const char *url;
    } endpoints[] = {
        {"AWC", "https://aviationweather.gov/api/data/metar?ids=KTUS&format=json"},
        {"IEM", "https://mesonet.agron.iastate.edu/cgi-bin/request/asos.py?station=TUS"
                "&data=metar&hours=1&tz=Etc%2FUTC&format=onlycomma&latlon=no&elev=no"
                "&missing=empty&trace=empty&direct=no&report_type=1"},
        {"ADSB", "https://api.adsb.lol/v2/point/32.2/-110.9/25"},
    };
    bool providers_ok = true;
    for (size_t i = 0; i < sizeof endpoints / sizeof endpoints[0]; ++i) {
        char *body = NULL;
        size_t length = 0;
        const int status = flight_https_text(endpoints[i].url, NULL, &body, &length);
        const bool okay = (status == 200 && body && length) || status == 204;
        if (okay && status == 200 && !check_content(endpoints[i].name, body, length)) {
            providers_ok = false;
            ESP_LOGE(TAG, "FLIGHT_CONTENT_FAIL name=%s", endpoints[i].name);
        }
        if (okay)
            ESP_LOGI(TAG, "FLIGHT_PRODUCTION_PROVIDER_PASS name=%s status=%d bytes=%u",
                     endpoints[i].name, status, (unsigned)length);
        else {
            providers_ok = false;
            ESP_LOGE(TAG, "FLIGHT_PRODUCTION_PROVIDER_FAIL name=%s status=%d bytes=%u",
                     endpoints[i].name, status, (unsigned)length);
        }
        free(body);
    }
    if (!providers_ok) abort();
    ESP_LOGI(TAG, "FLIGHT_PRODUCTION_HTTPS_PASS");
    ESP_LOGI(TAG, "FLIGHT_PRODUCTION_NETWORK_PASS");
    for (;;) vTaskDelay(portMAX_DELAY);
}
