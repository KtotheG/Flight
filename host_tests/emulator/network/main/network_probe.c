#include "network.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/inet.h"
#include "lwip/netdb.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define TAG "flight_net_probe"
#define DEADLINE_SECONDS 180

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

    ESP_ERROR_CHECK(esp_wifi_disconnect());
    const int64_t recovery_deadline = esp_timer_get_time() / 1000000 + 60;
    while (flight_wifi_online() && esp_timer_get_time() / 1000000 < recovery_deadline)
        vTaskDelay(pdMS_TO_TICKS(100));
    while (!flight_wifi_online() && esp_timer_get_time() / 1000000 < recovery_deadline)
        vTaskDelay(pdMS_TO_TICKS(250));
    if (!flight_wifi_online()) {
        ESP_LOGE(TAG, "FLIGHT_PRODUCTION_RECONNECT_FAIL");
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
