#include "phone.h"
#include "flight_data.h"
#include "flight_color.h"

#include "esp_http_server.h"
#include "esp_netif.h"
#include "esp_random.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define PHONE_PORT 8080
static httpd_handle_t server;
static uint32_t paired_address;
static char path[24];
static flight_phone_submit enqueue;

static esp_err_t send_page(httpd_req_t *request)
{
    static const char html[] =
        "<!doctype html><html lang=en><meta charset=utf-8>"
        "<meta name=viewport content='width=device-width, initial-scale=1'>"
        "<title>Airspace Personal</title>"
        "<style>body{font:18px system-ui;max-width:35rem;margin:2rem auto;padding:0 1rem}"
        "button,input{font:inherit;padding:.6rem;margin:.15rem}</style>"
        "<h1>Airspace Personal</h1><form method=post>"
        "<p>Range</p><button name=r value=10>1 NM</button><button name=r value=25>2.5 NM</button>"
        "<button name=r value=50>5 NM</button><button name=r value=100>10 NM</button>"
        "<button name=r value=250>25 NM</button><button name=r value=300>30 NM</button>"
        "<button name=r value=400>40 NM</button><button name=r value=500>50 NM</button>"
        "<button name=r value=1000>100 NM</button>"
        "<p>Display</p><button name=m value=0>Radar</button><button name=m value=1>Photo</button>"
        "<p>Radar background</p><button name=t value=0>Cool</button><button name=t value=1>Warm</button>"
        "<p>Ring color</p><button name=c value=0>White</button><button name=c value=1>Cyan</button>"
        "<button name=c value=2>Green</button><button name=c value=3>Amber</button>"
        "</form><form method=post><label>Custom color <input type=color name=x value='#ffffff'></label>"
        "<button>Set color</button></form><form method=post><label>Airport ICAO <input name=s minlength=4 maxlength=4"
        " pattern='[A-Za-z]{4}' required></label><button>Lookup</button></form></html>";
    httpd_resp_set_type(request, "text/html; charset=utf-8");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    httpd_resp_set_hdr(request, "Referrer-Policy", "no-referrer");
    return httpd_resp_sendstr(request, html);
}

static esp_err_t post_control(httpd_req_t *request)
{
    char body[12] = {0};
    size_t length = request->content_len;
    if (length < 3 || length >= sizeof body)
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Invalid control");
    for (size_t got = 0; got < length;) {
        int count = httpd_req_recv(request, body + got, length - got);
        if (count <= 0) return ESP_FAIL;
        got += count;
    }
    bool accepted = false;
    const char *value = body + 2;
    if (body[1] == '=' && !memchr(body, 0, length)) {
        if (body[0] == 'r') {
            const char *const labels[] = {"10", "25", "50", "100", "250", "300", "400", "500", "1000"};
            const unsigned ranges[] = {10, 25, 50, 100, 250, 300, 400, 500, 1000};
            for (size_t i = 0; i < sizeof ranges / sizeof *ranges; ++i) {
                if (strcmp(value, labels[i]) == 0)
                    accepted = enqueue(FLIGHT_UI_RANGE, ranges[i], NULL);
            }
        } else if (body[0] == 'm' && (strcmp(value, "0") == 0 || strcmp(value, "1") == 0)) {
            accepted = enqueue(FLIGHT_UI_MODE, value[0] == '1', NULL);
        } else if (body[0] == 't' && length == 3 && (value[0] == '0' || value[0] == '1')) {
            accepted = enqueue(FLIGHT_UI_THEME, value[0] == '1', NULL);
        } else if (body[0] == 'c' && length == 3 && value[0] >= '0' && value[0] <= '3') {
            static const unsigned colors[] = {
                FLIGHT_RING_WHITE, FLIGHT_RING_CYAN, FLIGHT_RING_GREEN, FLIGHT_RING_AMBER
            };
            accepted = enqueue(FLIGHT_UI_RING_COLOR, colors[value[0] - '0'], NULL);
        } else if (body[0] == 'x') {
            uint32_t rgb;
            if (flight_color_parse_hex(value, &rgb)) accepted = enqueue(FLIGHT_UI_RING_RGB, rgb, NULL);
        } else if (body[0] == 's') {
            char station[5];
            if (flight_icao_parse(value, station)) accepted = enqueue(FLIGHT_UI_STATION, 0, station);
        }
    }
    if (!accepted) return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Control unavailable");
    httpd_resp_set_status(request, "303 See Other");
    httpd_resp_set_hdr(request, "Location", path);
    return httpd_resp_send(request, NULL, 0);
}

static bool station_ip_info(esp_netif_ip_info_t *ip)
{
    esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    return netif && esp_netif_get_ip_info(netif, ip) == ESP_OK && ip->ip.addr;
}

bool flight_phone_address_current(void)
{
    esp_netif_ip_info_t ip;
    return server && station_ip_info(&ip) && ip.ip.addr == paired_address;
}

bool flight_phone_start(flight_phone_submit submit, char *url, size_t capacity)
{
    esp_netif_ip_info_t ip;
    if (server || !station_ip_info(&ip)) return false;
    snprintf(path, sizeof path, "/%08lx%04lx", (unsigned long)esp_random(),
             (unsigned long)(esp_random() & 0xffff));
    int length = snprintf(url, capacity, "http://" IPSTR ":%d%s", IP2STR(&ip.ip), PHONE_PORT, path);
    if (length < 0 || (size_t)length >= capacity) return false;
    enqueue = submit;
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = PHONE_PORT;
    cfg.max_open_sockets = 3;
    cfg.recv_wait_timeout = 2;
    cfg.send_wait_timeout = 2;
    if (httpd_start(&server, &cfg) != ESP_OK) return false;
    const httpd_uri_t get = {.uri = path, .method = HTTP_GET, .handler = send_page};
    const httpd_uri_t post = {.uri = path, .method = HTTP_POST, .handler = post_control};
    if (httpd_register_uri_handler(server, &get) == ESP_OK &&
        httpd_register_uri_handler(server, &post) == ESP_OK) {
        paired_address = ip.ip.addr;
        return true;
    }
    flight_phone_stop();
    return false;
}

void flight_phone_stop(void)
{
    if (!server) return;
    httpd_stop(server);
    server = NULL;
    paired_address = 0;
}
