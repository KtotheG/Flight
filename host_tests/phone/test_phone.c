#include "phone.h"
#include "esp_http_server.h"
#include "esp_netif.h"
#include "esp_random.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static esp_netif_t netif;
static uint32_t address;
static int64_t phone_expires;
static httpd_uri_t routes[2];
static unsigned stop_count;
static bool fail_registration;
static const char *body;
static size_t received;
static bool fail_receive;
static const char *location;
static const char *response;
static int status;
static unsigned calls;
static bool queue_available = true;
static bool finish_while_busy; /* simulate the app task publishing a result during a rejected post */
static flight_ui_action action;
static unsigned value;
static char station[5];
static char home_text[128];

esp_netif_t *esp_netif_get_handle_from_ifkey(const char *key)
{
    assert(strcmp(key, "WIFI_STA_DEF") == 0);
    return &netif;
}

esp_err_t esp_netif_get_ip_info(esp_netif_t *interface, esp_netif_ip_info_t *info)
{
    assert(interface == &netif);
    info->ip.addr = address;
    return ESP_OK;
}

uint32_t esp_random(void)
{
    static uint32_t counter;
    return ++counter;
}

esp_err_t httpd_start(httpd_handle_t *handle, const httpd_config_t *config)
{
    assert(config->server_port == 8080);
    *handle = &netif;
    return ESP_OK;
}

esp_err_t httpd_stop(httpd_handle_t handle)
{
    assert(handle == &netif);
    ++stop_count;
    memset(routes, 0, sizeof routes);
    return ESP_OK;
}

esp_err_t httpd_register_uri_handler(httpd_handle_t handle, const httpd_uri_t *uri)
{
    assert(handle == &netif && (uri->method == HTTP_GET || uri->method == HTTP_POST));
    if (fail_registration && uri->method == HTTP_POST) return ESP_FAIL;
    routes[uri->method] = *uri;
    return ESP_OK;
}

int httpd_req_recv(httpd_req_t *request, char *buffer, size_t length)
{
    if (fail_receive) return ESP_FAIL;
    size_t chunk = length < 2 ? length : 2;
    assert(received + chunk <= request->content_len);
    memcpy(buffer, body + received, chunk);
    received += chunk;
    return (int)chunk;
}

esp_err_t httpd_resp_set_type(httpd_req_t *request, const char *type)
{
    assert(request && strcmp(type, "text/html; charset=utf-8") == 0);
    return ESP_OK;
}

esp_err_t httpd_resp_set_hdr(httpd_req_t *request, const char *name, const char *text)
{
    assert(request);
    if (strcmp(name, "Location") == 0) location = text;
    return ESP_OK;
}

esp_err_t httpd_resp_set_status(httpd_req_t *request, const char *text)
{
    assert(request && strcmp(text, "303 See Other") == 0);
    status = 303;
    return ESP_OK;
}

esp_err_t httpd_resp_sendstr(httpd_req_t *request, const char *text)
{
    assert(request);
    response = text;
    return ESP_OK;
}

esp_err_t httpd_resp_send(httpd_req_t *request, const char *text, int length)
{
    assert(request && !text && length == 0);
    return ESP_OK;
}

esp_err_t httpd_resp_send_err(httpd_req_t *request, int code, const char *message)
{
    assert(request && message);
    status = code;
    return ESP_OK;
}

static bool enqueue(flight_ui_action next, unsigned number, const char *text)
{
    ++calls;
    action = next;
    value = number;
    if (next == FLIGHT_PHONE_HOME) {
        if (finish_while_busy) flight_phone_set_home_status("Home set to Tucson.", false, false);
        snprintf(home_text, sizeof home_text, "%s", text ? text : "");
        station[0] = 0;
    } else {
        snprintf(station, sizeof station, "%s", text ? text : "");
    }
    return queue_available;
}

static esp_err_t post(const char *text, size_t length)
{
    body = text;
    received = 0;
    location = NULL;
    status = 0;
    httpd_req_t request = {.content_len = length};
    return routes[HTTP_POST].handler(&request);
}

static bool flight_wifi_online(void)
{
    /* A DHCP renewal can replace the IP while the station stays online. */
    return true;
}

static void maintain_phone(int64_t monotonic)
{
#include "phone_expiry.inc"
}

static const char *page(void)
{
    httpd_req_t get = {0};
    assert(routes[HTTP_GET].handler(&get) == ESP_OK && response);
    return response;
}

/* Home location from the paired phone: address, city/state, ZIP or "lat, lon". */
static void test_home_location(void)
{
    char url[64];
    address = 0x0401a8c0;
    assert(flight_phone_start(enqueue, url, sizeof url));
    queue_available = true;
    unsigned before = calls;
    assert(strstr(page(), "name=h") && strstr(page(), "Set home") && strstr(page(), "Address, ZIP, or lat, lon"));
    assert(!strstr(page(), "http-equiv=refresh"));

    static const char address_body[] = "h=123+Main+St%2C++Tucson%2C+AZ";
    assert(post(address_body, strlen(address_body)) == ESP_OK && status == 303);
    assert(location && strcmp(location, routes[HTTP_GET].uri) == 0);
    assert(action == FLIGHT_PHONE_HOME && !strcmp(home_text, "123 Main St, Tucson, AZ") && calls == before + 1);
    assert(strstr(page(), "Looking up 123 Main St, Tucson, AZ") && strstr(page(), "http-equiv=refresh"));

    assert(post("h=85701", 7) == ESP_OK && status == 303 && !strcmp(home_text, "85701"));
    assert(post("h=Tucson%2C%20AZ", 16) == ESP_OK && status == 303 && !strcmp(home_text, "Tucson, AZ"));
    static const char coords[] = "h=32.2226%2C+-110.9747";
    assert(post(coords, strlen(coords)) == ESP_OK && status == 303);
    assert(!strcmp(home_text, "32.222600, -110.974700") && strstr(page(), "Saving home 32.222600, -110.974700"));
    assert(calls == before + 4);

    /* Rejected before the queue: invalid coordinates, unsafe or empty text, bad escapes. */
    const char *const invalid[] = {"h=91%2C0", "h=10,181", "h=nan,1", "h=%3Cscript%3E", "h=%zz", "h=a",
                                   "h=+++", "h=a%00b", "h=12"};
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; ++i) {
        assert(post(invalid[i], strlen(invalid[i])) == ESP_OK && status == 400);
        assert(calls == before + 4);
    }
    assert(post("h=", 2) == ESP_OK && status == 400 && calls == before + 4);

    /* Longest address fully escaped fits; one byte more is refused. */
    static char longest[2 + 3 * 96 + 1];
    strcpy(longest, "h=");
    for (int i = 0; i < 95; ++i) strcat(longest, "%61");
    assert(post(longest, strlen(longest)) == ESP_OK && status == 303 && strlen(home_text) == 95);
    strcat(longest, "%61");
    assert(post(longest, strlen(longest)) == ESP_OK && status == 400 && calls == before + 5);
    static char spaced[300];
    strcpy(spaced, "h=");
    for (int i = 0; i < 96; ++i) strcat(spaced, "b");
    assert(post(spaced, strlen(spaced)) == ESP_OK && status == 400 && calls == before + 5);
    /* Short controls keep their old size limit. */
    assert(post("s=ktusxxxxxxx", 13) == ESP_OK && status == 400 && calls == before + 5);
    /* A busy queue restores the previous status instead of leaving a stale "pending". */
    flight_phone_set_home_status("Home set to 1.00000, 2.00000.", false, false);
    queue_available = false;
    assert(post("h=85701", 7) == ESP_OK && status == 400 && calls == before + 6);
    assert(strstr(page(), "role=status>Home set to 1.00000") && !strstr(page(), "http-equiv=refresh"));
    /* ...but a result published meanwhile by the app task is kept. */
    flight_phone_set_home_status("Looking up Tucson", false, true);
    finish_while_busy = true;
    assert(post("h=85701", 7) == ESP_OK && status == 400 && calls == before + 7);
    finish_while_busy = false;
    assert(strstr(page(), "role=status>Home set to Tucson.") && !strstr(page(), "http-equiv=refresh"));
    queue_available = true;

    /* Results from the app task, escaped, with refresh only while a lookup is pending. */
    flight_phone_set_home_status("Address not found: \"<b>Nowhere</b>\".", true, false);
    assert(strstr(page(), "role=alert") && strstr(page(), "&quot;&lt;b&gt;Nowhere&lt;/b&gt;&quot;"));
    assert(!strstr(page(), "<b>Nowhere") && !strstr(page(), "http-equiv=refresh"));
    flight_phone_set_home_status("Home set to Tucson (32.22170, -110.92650).", false, false);
    assert(strstr(page(), "role=status>Home set to Tucson"));
    flight_phone_set_home_status(NULL, false, false);
    assert(!strstr(page(), "role=status") && !strstr(page(), "role=alert") && strstr(page(), "</html>"));
    char huge[400];
    memset(huge, '&', sizeof huge - 1);
    huge[sizeof huge - 1] = 0;
    flight_phone_set_home_status(huge, true, true);
    assert(strstr(page(), "</html>") && strstr(page(), "&amp;&amp;"));
    flight_phone_set_home_status("", false, false);
    flight_phone_stop();
}

static void test_dhcp_renewal(void)
{
    char old_url[64], new_url[64];
    address = 0x0801a8c0;
    assert(flight_phone_start(enqueue, old_url, sizeof old_url));
    phone_expires = 400;
    maintain_phone(100);
    assert(phone_expires == 400 && routes[HTTP_GET].handler);
    address = 0x0901a8c0;
    maintain_phone(101);
    assert(phone_expires == 0 && !routes[HTTP_GET].handler);

    assert(flight_phone_start(enqueue, new_url, sizeof new_url));
    assert(strncmp(new_url, "http://192.168.1.9:8080/", 24) == 0);
    assert(strcmp(new_url + 24, old_url + 24) != 0);
    phone_expires = 401;
    maintain_phone(400);
    assert(phone_expires == 401 && routes[HTTP_GET].handler);
    maintain_phone(401);
    assert(phone_expires == 0 && !routes[HTTP_GET].handler);
}

int main(void)
{
    char url[64], old_url[64];
    assert(!flight_phone_start(enqueue, url, sizeof url));
    address = 0x0201a8c0; /* 192.168.1.2 */
    assert(!flight_phone_start(enqueue, url, 8));
    fail_registration = true;
    assert(!flight_phone_start(enqueue, url, sizeof url));
    assert(stop_count == 1 && !routes[HTTP_GET].handler);
    fail_registration = false;
    assert(flight_phone_start(enqueue, url, sizeof url));
    assert(strncmp(url, "http://192.168.1.2:8080/", 24) == 0);
    snprintf(old_url, sizeof old_url, "%s", url);
    assert(!flight_phone_start(enqueue, url, sizeof url));
    assert(strcmp(routes[HTTP_GET].uri, routes[HTTP_POST].uri) == 0);

    httpd_req_t get = {0};
    assert(routes[HTTP_GET].handler(&get) == ESP_OK && strstr(response, "Airspace Personal"));
    assert(strstr(response, "1 NM") && strstr(response, "2.5 NM") && strstr(response, "5 NM") &&
           strstr(response, "10 NM") && strstr(response, "25 NM") && strstr(response, "30 NM") &&
           strstr(response, "40 NM") && strstr(response, "50 NM") && strstr(response, "100 NM"));
    const char *const controls[] = {"r=10", "r=25", "r=50", "r=100", "r=250", "r=300",
        "r=400", "r=500", "r=1000", "m=0", "m=1", "s=ktus"};
    const unsigned numbers[] = {10, 25, 50, 100, 250, 300, 400, 500, 1000, 0, 1, 0};
    for (unsigned i = 0; i < sizeof controls / sizeof *controls; ++i) {
        assert(post(controls[i], strlen(controls[i])) == ESP_OK && status == 303);
        assert(location && strcmp(location, routes[HTTP_GET].uri) == 0);
        assert(action == (i < 9 ? FLIGHT_UI_RANGE : i < 11 ? FLIGHT_UI_MODE : FLIGHT_UI_STATION));
        assert(value == numbers[i]);
    }
    assert(strcmp(station, "KTUS") == 0 && calls == 12);
    assert(post("r=75", 4) == ESP_OK && status == 400 && calls == 12);
    assert(post("s=K7US", 6) == ESP_OK && status == 400 && calls == 12);
    assert(post("r=25\0", 5) == ESP_OK && status == 400 && calls == 12);
    assert(post("r=", 2) == ESP_OK && status == 400 && calls == 12);
    fail_receive = true;
    assert(post("r=25", 4) == ESP_FAIL && status == 0 && calls == 12);
    fail_receive = false;
    queue_available = false;
    assert(post("r=25", 4) == ESP_OK && status == 400 && calls == 13);

    assert(post("c=3", 3) == ESP_OK && status == 400 && calls == 14);
    queue_available = true;
    const struct {
        const char *body, *button;
        flight_ui_action action;
        unsigned value;
    } settings[] = {
        {"t=0", "name=t value=0>Cool", FLIGHT_UI_THEME, 0},
        {"t=1", "name=t value=1>Warm", FLIGHT_UI_THEME, 1},
        {"c=0", "name=c value=0>White", FLIGHT_UI_RING_COLOR, FLIGHT_RING_WHITE},
        {"c=1", "name=c value=1>Cyan", FLIGHT_UI_RING_COLOR, FLIGHT_RING_CYAN},
        {"c=2", "name=c value=2>Green", FLIGHT_UI_RING_COLOR, FLIGHT_RING_GREEN},
        {"c=3", "name=c value=3>Amber", FLIGHT_UI_RING_COLOR, FLIGHT_RING_AMBER},
    };
    for (size_t i = 0; i < sizeof settings / sizeof *settings; ++i) {
        assert(strstr(response, settings[i].button));
        assert(post(settings[i].body, 3) == ESP_OK && status == 303);
        assert(location && strcmp(location, routes[HTTP_GET].uri) == 0);
        assert(action == settings[i].action && value == settings[i].value && !station[0]);
    }
    assert(calls == 20);
    const char *const invalid[] = {"c=4", "c=-1", "c=00", "c=3&t=0", "c=a", "t=2", "t=01", "t=1&r=50"};
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; ++i)
        assert(post(invalid[i], strlen(invalid[i])) == ESP_OK && status == 400 && calls == 20);
    /* D16 custom colour from the phone's native colour input (URL-encoded #). */
    assert(strstr(response, "type=color name=x"));
    assert(post("x=%23336699", 11) == ESP_OK && status == 303 && calls == 21);
    assert(action == FLIGHT_UI_RING_RGB && value == 0x336699 && !station[0]);
    assert(post("x=00FF80", 8) == ESP_OK && status == 303 && calls == 22 && value == 0x00ff80);
    const char *const bad_rgb[] = {"x=%2336699", "x=%23zz0000", "x=1234567", "x=%24123456", "x=", "x=#12"};
    for (size_t i = 0; i < sizeof bad_rgb / sizeof *bad_rgb; ++i)
        assert(post(bad_rgb[i], strlen(bad_rgb[i])) == ESP_OK && status == 400 && calls == 22);

    flight_phone_stop();
    address = 0x0301a8c0;
    assert(flight_phone_start(enqueue, url, sizeof url));
    assert(strncmp(url, "http://192.168.1.3:8080/", 24) == 0);
    assert(strcmp(url + 24, old_url + 24) != 0);
    flight_phone_stop();
    test_dhcp_renewal();
    test_home_location();
    puts("Production phone handlers passed with simulated HTTP and network interfaces");
}
