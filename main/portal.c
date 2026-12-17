#include "portal.h"

#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

/* First-boot SoftAP captive portal (feature 5). Portable parsing, page and DNS
 * logic live in components/flight_data/flight_portal.c and are host-tested. */

static const char *TAG = "flight_setup";
static httpd_handle_t server;
static flight_setup_submit on_submit;
static char ap_ssid[33];
static atomic_bool dns_run;
static TaskHandle_t dns_task_handle;
static esp_netif_t *ap_netif;
/* Home lookup progress from the app task, shown on the setup page (HTML-escaped there). */
static portMUX_TYPE message_lock = portMUX_INITIALIZER_UNLOCKED;
static char status_message[192];
static bool status_error;

void flight_setup_portal_set_message(const char *message, bool error)
{
    taskENTER_CRITICAL(&message_lock);
    snprintf(status_message, sizeof status_message, "%s", message ? message : "");
    status_error = error;
    taskEXIT_CRITICAL(&message_lock);
}

static esp_err_t send_html(httpd_req_t *req, const char *status, const char *message, bool error, bool done)
{
    static char page[6144];
    size_t n = done ? flight_portal_done_page(page, sizeof page)
                    : flight_portal_page(page, sizeof page, ap_ssid, message, error);
    if (!n) return httpd_resp_send_500(req);
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, page, (ssize_t)n);
}

/* Only phones joined to the setup SoftAP may use the portal. The server also listens on the
 * station interface while Wi-Fi is up, so refuse any request whose local address is not the AP's. */
static bool request_on_ap(httpd_req_t *req)
{
    struct sockaddr_in local;
    socklen_t len = sizeof local;
    esp_netif_ip_info_t info;
    int fd = httpd_req_to_sockfd(req);
    return ap_netif && fd >= 0 && getsockname(fd, (struct sockaddr *)&local, &len) == 0 &&
           esp_netif_get_ip_info(ap_netif, &info) == ESP_OK && info.ip.addr &&
           local.sin_addr.s_addr == info.ip.addr;
}

/* A form on some other web page already open in the phone's browser must not be able to post to
 * the portal: when the browser sends Origin, its host must be the Host this request was sent to. */
static bool same_origin(httpd_req_t *req)
{
    char origin[96], host[64];
    if (httpd_req_get_hdr_value_len(req, "Origin") == 0) return true;
    if (httpd_req_get_hdr_value_str(req, "Origin", origin, sizeof origin) != ESP_OK ||
        httpd_req_get_hdr_value_str(req, "Host", host, sizeof host) != ESP_OK)
        return false;
    const char *name = strncmp(origin, "http://", 7) == 0 ? origin + 7 : NULL;
    return name && strcasecmp(name, host) == 0;
}

static esp_err_t get_page(httpd_req_t *req)
{
    if (!request_on_ap(req)) return httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Setup is only available on the setup Wi-Fi");
    /* Every path, including OS connectivity probes, gets the setup page so the
       phone shows its captive-portal sheet. */
    char message[sizeof status_message];
    bool error;
    taskENTER_CRITICAL(&message_lock);
    memcpy(message, status_message, sizeof message);
    error = status_error;
    taskEXIT_CRITICAL(&message_lock);
    return send_html(req, "200 OK", message, error, false);
}

static esp_err_t post_save(httpd_req_t *req)
{
    if (!request_on_ap(req) || !same_origin(req))
        return httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Setup is only available on the setup Wi-Fi");
    /* Handlers run one at a time on the server task; keep the 1 KiB body off its stack. */
    static char body[FLIGHT_PORTAL_BODY_MAX + 1];
    if (req->content_len == 0 || req->content_len > FLIGHT_PORTAL_BODY_MAX)
        return send_html(req, "400 Bad Request", "Please fill in every field.", true, false);
    size_t got = 0;
    while (got < req->content_len) {
        int n = httpd_req_recv(req, body + got, req->content_len - got);
        if (n <= 0) return ESP_FAIL;
        got += (size_t)n;
    }
    body[got] = 0;
    flight_portal_form form;
    flight_portal_result result = flight_portal_parse(body, got, &form);
    memset(body, 0, sizeof body);
    if (result != FLIGHT_PORTAL_OK)
        return send_html(req, "400 Bad Request", flight_portal_result_text(result), true, false);
    bool accepted = on_submit && on_submit(&form);
    memset(&form, 0, sizeof form);
    if (!accepted) return send_html(req, "503 Service Unavailable", "Busy. Please try again.", true, false);
    return send_html(req, "200 OK", NULL, false, true);
}

static void dns_task(void *arg)
{
    (void)arg;
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    struct sockaddr_in addr = {.sin_family = AF_INET, .sin_port = htons(53), .sin_addr.s_addr = htonl(INADDR_ANY)};
    struct timeval timeout = {.tv_sec = 1};
    if (sock < 0 || bind(sock, (struct sockaddr *)&addr, sizeof addr) != 0 ||
        setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout) != 0) {
        ESP_LOGW(TAG, "captive DNS unavailable");
        if (sock >= 0) close(sock);
        dns_task_handle = NULL;
        vTaskDelete(NULL);
        return;
    }
    static const uint8_t ip[4] = {192, 168, 4, 1};
    uint8_t query[512], reply[528];
    while (atomic_load(&dns_run)) {
        struct sockaddr_in from;
        socklen_t from_len = sizeof from;
        int n = recvfrom(sock, query, sizeof query, 0, (struct sockaddr *)&from, &from_len);
        if (n <= 0) continue;
        size_t r = flight_portal_dns_reply(query, (size_t)n, reply, sizeof reply, ip);
        if (r) sendto(sock, reply, r, 0, (struct sockaddr *)&from, from_len);
    }
    close(sock);
    dns_task_handle = NULL;
    vTaskDelete(NULL);
}

bool flight_setup_portal_start(flight_setup_submit submit, char *ap_name, size_t ap_capacity,
                               char *password, size_t password_capacity)
{
    if (server || !submit || !ap_name || !password || ap_capacity < 20 || password_capacity < 9) return false;
    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    snprintf(ap_ssid, sizeof ap_ssid, "Airspace-Setup-%02X%02X", mac[4], mac[5]);
    snprintf(password, password_capacity, "%08lu", (unsigned long)(esp_random() % 100000000UL));
    if (!ap_netif) ap_netif = esp_netif_create_default_wifi_ap();
    wifi_config_t ap = {0};
    memcpy(ap.ap.ssid, ap_ssid, strlen(ap_ssid));
    ap.ap.ssid_len = (uint8_t)strlen(ap_ssid);
    memcpy(ap.ap.password, password, 8);
    ap.ap.channel = 6;
    ap.ap.max_connection = 2;
    ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
    if (!ap_netif || esp_wifi_set_mode(WIFI_MODE_APSTA) != ESP_OK ||
        esp_wifi_set_config(WIFI_IF_AP, &ap) != ESP_OK) {
        ESP_LOGW(TAG, "SoftAP start failed");
        return false;
    }
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = 80;
    config.ctrl_port = 32769;
    config.uri_match_fn = httpd_uri_match_wildcard;
    config.max_open_sockets = 4;
    config.lru_purge_enable = true;
    if (httpd_start(&server, &config) != ESP_OK) {
        server = NULL;
        esp_wifi_set_mode(WIFI_MODE_STA);
        return false;
    }
    const httpd_uri_t save = {.uri = "/save", .method = HTTP_POST, .handler = post_save};
    const httpd_uri_t any = {.uri = "/*", .method = HTTP_GET, .handler = get_page};
    httpd_register_uri_handler(server, &save);
    httpd_register_uri_handler(server, &any);
    on_submit = submit;
    atomic_store(&dns_run, true);
    if (xTaskCreate(dns_task, "setup_dns", 4096, NULL, 3, &dns_task_handle) != pdPASS)
        atomic_store(&dns_run, false);
    snprintf(ap_name, ap_capacity, "%s", ap_ssid);
    ESP_LOGI(TAG, "setup network %s started", ap_ssid);
    return true;
}

void flight_setup_portal_stop(void)
{
    atomic_store(&dns_run, false);
    if (server) httpd_stop(server);
    server = NULL;
    on_submit = NULL;
    esp_wifi_set_mode(WIFI_MODE_STA);
}
