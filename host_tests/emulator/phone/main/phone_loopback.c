#include "phone.h"

#include "esp_event.h"
#include "esp_http_client.h"
#include "esp_netif.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    flight_ui_action action;
    unsigned value;
    char station[5];
} phone_command;

static QueueHandle_t received;

static bool enqueue(flight_ui_action action, unsigned value, const char *text)
{
    phone_command command = {.action = action, .value = value};
    if (text) snprintf(command.station, sizeof command.station, "%s", text);
    return xQueueSend(received, &command, 0) == pdPASS;
}

static void request(const char *url, const char *body, int expected_status)
{
    const esp_http_client_config_t config = {
        .url = url,
        .timeout_ms = 2000,
        .disable_auto_redirect = true,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    assert(client);
    if (body) {
        ESP_ERROR_CHECK(esp_http_client_set_method(client, HTTP_METHOD_POST));
        ESP_ERROR_CHECK(esp_http_client_set_header(client, "Content-Type", "application/x-www-form-urlencoded"));
        ESP_ERROR_CHECK(esp_http_client_set_post_field(client, body, strlen(body)));
    }
    ESP_ERROR_CHECK(esp_http_client_perform(client));
    assert(esp_http_client_get_status_code(client) == expected_status);
    ESP_ERROR_CHECK(esp_http_client_cleanup(client));
}

static void expect_command(flight_ui_action action, unsigned value, const char *station)
{
    phone_command command;
    assert(xQueueReceive(received, &command, 0) == pdPASS);
    assert(command.action == action && command.value == value);
    assert(strcmp(command.station, station) == 0);
}

void app_main(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    received = xQueueCreate(4, sizeof(phone_command));
    assert(received);

    /* Supply a station identity without the radio. The actual HTTP requests
       use lwIP's separate loopback interface and the production HTTP server. */
    esp_netif_inherent_config_t station = ESP_NETIF_INHERENT_DEFAULT_WIFI_STA();
    station.flags = 0;
    esp_netif_ip_info_t fixture = {0};
    fixture.ip.addr = ESP_IP4TOADDR(192, 0, 2, 2);
    station.ip_info = &fixture;
    const esp_netif_config_t config = {
        .base = &station,
        .stack = ESP_NETIF_NETSTACK_DEFAULT_WIFI_STA,
    };
    assert(esp_netif_new(&config));

    char advertised[64];
    assert(flight_phone_start(enqueue, advertised, sizeof advertised));
    const char *path = strrchr(advertised, '/');
    assert(path);
    char loopback[64];
    int length = snprintf(loopback, sizeof loopback, "http://127.0.0.1:8080%s", path);
    assert(length > 0 && (size_t)length < sizeof loopback);

    request(loopback, NULL, 200);
    request("http://127.0.0.1:8080/", NULL, 404);
    request(loopback, "r=50", 303);
    expect_command(FLIGHT_UI_RANGE, 50, "");
    request(loopback, "m=0", 303);
    expect_command(FLIGHT_UI_MODE, 0, "");
    request(loopback, "t=1", 303);
    expect_command(FLIGHT_UI_THEME, 1, "");
    request(loopback, "c=3", 303);
    expect_command(FLIGHT_UI_RING_COLOR, FLIGHT_RING_AMBER, "");
    request(loopback, "s=ktus", 303);
    expect_command(FLIGHT_UI_STATION, 0, "KTUS");
    request(loopback, "r=75", 400);
    request(loopback, "c=4", 400);
    request(loopback, "t=0&c=1", 400);
    assert(uxQueueMessagesWaiting(received) == 0);
    flight_phone_stop();
    assert(flight_phone_start(enqueue, advertised, sizeof advertised));
    request(loopback, NULL, 404);
    path = strrchr(advertised, '/');
    assert(path);
    length = snprintf(loopback, sizeof loopback, "http://127.0.0.1:8080%s", path);
    assert(length > 0 && (size_t)length < sizeof loopback);
    request(loopback, NULL, 200);
    flight_phone_stop();
    puts("FLIGHT_PHONE_LOOPBACK_PASS");
}
