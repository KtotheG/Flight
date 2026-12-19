#include "phone.h"
#include "flight_data.h"
#include "flight_color.h"
#include "flight_geocode.h"
#include "flight_portal.h"

#include "esp_http_server.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define PHONE_PORT 8080
/* h= plus a 95-byte home location, every byte percent-encoded. */
#define PHONE_BODY_MAX (2 + 3 * (FLIGHT_GEOCODE_QUERY_MAX - 1) + 1)
static httpd_handle_t server;
static uint32_t paired_address;
static char path[24];
static flight_phone_submit enqueue;
/* Home location lookup status, written by the app task and read by the server task. */
static portMUX_TYPE status_lock = portMUX_INITIALIZER_UNLOCKED;
static char home_status[192];
static bool home_error, home_pending;
static unsigned home_version; /* bumped on every write, under status_lock */

void flight_phone_set_home_status(const char *text, bool error, bool pending)
{
    taskENTER_CRITICAL(&status_lock);
    snprintf(home_status, sizeof home_status, "%s", text ? text : "");
    home_error = error;
    home_pending = pending;
    ++home_version;
    taskEXIT_CRITICAL(&status_lock);
}

static size_t append(char *out, size_t capacity, size_t used, const char *text, bool escape)
{
    for (; text && *text && used + 7 < capacity; ++text) {
        const char *entity = !escape ? NULL : *text == '<' ? "&lt;" : *text == '>' ? "&gt;"
                           : *text == '&' ? "&amp;" : *text == '"' ? "&quot;" : *text == '\'' ? "&#39;" : NULL;
        if (entity) {
            size_t n = strlen(entity);
            memcpy(out + used, entity, n);
            used += n;
        } else {
            out[used++] = *text;
        }
    }
    out[used] = 0;
    return used;
}

static esp_err_t send_page(httpd_req_t *request)
{
    static const char head[] =
        "<!doctype html><html lang=en><meta charset=utf-8>"
        "<meta name=viewport content='width=device-width, initial-scale=1'>";
    static const char html[] =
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
        " pattern='[A-Za-z]{4}' required></label><button>Lookup</button></form>"
        "<form method=post><p>Home location</p><label>Address, ZIP, or lat, lon "
        "<input name=h maxlength=95 required autocomplete=street-address placeholder='123 Main St, Tucson, AZ'>"
        "</label><button>Set home</button></form>";
    /* One request at a time on the server task. */
    static char page[sizeof head + sizeof html + 6 * sizeof home_status + 128];
    char status[sizeof home_status];
    bool error, pending;
    taskENTER_CRITICAL(&status_lock);
    memcpy(status, home_status, sizeof status);
    error = home_error;
    pending = home_pending;
    taskEXIT_CRITICAL(&status_lock);
    size_t used = append(page, sizeof page, 0, head, false);
    /* Refresh while a lookup runs so the result appears without another tap. */
    if (pending) used = append(page, sizeof page, used, "<meta http-equiv=refresh content=4>", false);
    used = append(page, sizeof page, used, html, false);
    if (status[0]) {
        used = append(page, sizeof page, used, error ? "<p role=alert style='color:#b91c1c'>" : "<p role=status>", false);
        used = append(page, sizeof page, used, status, true);
        used = append(page, sizeof page, used, "</p>", false);
    }
    used = append(page, sizeof page, used, "</html>", false);
    httpd_resp_set_type(request, "text/html; charset=utf-8");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    httpd_resp_set_hdr(request, "Referrer-Policy", "no-referrer");
    return httpd_resp_sendstr(request, page);
}

/* h=<address, city/state, ZIP or lat, lon>. Coordinates apply directly; anything else is geocoded by the app task. */
static esp_err_t post_home(httpd_req_t *request, const char *value, size_t length)
{
    char decoded[FLIGHT_GEOCODE_QUERY_MAX * 2], query[FLIGHT_GEOCODE_QUERY_MAX], text[FLIGHT_GEOCODE_QUERY_MAX];
    double lat, lon;
    flight_location_kind kind = flight_form_decode(value, length, decoded, sizeof decoded)
                                    ? flight_location_classify(decoded, &lat, &lon, query, sizeof query)
                                    : FLIGHT_LOCATION_INVALID;
    if (kind == FLIGHT_LOCATION_COORDS) snprintf(text, sizeof text, "%.6f, %.6f", lat, lon);
    else if (kind == FLIGHT_LOCATION_QUERY) memcpy(text, query, sizeof text);
    else
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST,
                                   "Enter a street address, city and state, ZIP code, or latitude, longitude.");
    /* Publish "pending" before the app task can see the command, so its result always lands last. */
    char status[sizeof home_status], previous[sizeof home_status];
    bool previous_error, previous_pending;
    unsigned published;
    snprintf(status, sizeof status, "%s %s", kind == FLIGHT_LOCATION_QUERY ? "Looking up" : "Saving home", text);
    taskENTER_CRITICAL(&status_lock);
    memcpy(previous, home_status, sizeof previous);
    previous_error = home_error;
    previous_pending = home_pending;
    memcpy(home_status, status, sizeof home_status);
    home_error = false;
    home_pending = true;
    published = ++home_version;
    taskEXIT_CRITICAL(&status_lock);
    if (!enqueue(FLIGHT_PHONE_HOME, 0, text)) {
        /* Restore only if nobody wrote since: the app task may have just finished an earlier
           request, and its result must win over this rejected one. */
        taskENTER_CRITICAL(&status_lock);
        if (home_version == published) {
            memcpy(home_status, previous, sizeof home_status);
            home_error = previous_error;
            home_pending = previous_pending;
            ++home_version;
        }
        taskEXIT_CRITICAL(&status_lock);
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Busy. Please try again.");
    }
    httpd_resp_set_status(request, "303 See Other");
    httpd_resp_set_hdr(request, "Location", path);
    return httpd_resp_send(request, NULL, 0);
}

static esp_err_t post_control(httpd_req_t *request)
{
    static char body[PHONE_BODY_MAX + 1];
    size_t length = request->content_len;
    memset(body, 0, sizeof body);
    if (length < 3 || length > PHONE_BODY_MAX)
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Invalid control");
    for (size_t got = 0; got < length;) {
        int count = httpd_req_recv(request, body + got, length - got);
        if (count <= 0) return ESP_FAIL;
        got += count;
    }
    if (body[0] == 'h' && body[1] == '=' && !memchr(body, 0, length)) return post_home(request, body + 2, length - 2);
    /* Every other control is a short single field. */
    if (length >= 12) return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Invalid control");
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
