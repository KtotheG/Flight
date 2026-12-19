#pragma once
#include <stddef.h>
typedef int esp_err_t;
enum { ESP_OK, ESP_FAIL = -1, HTTPD_400_BAD_REQUEST = 400 };
typedef void *httpd_handle_t;
typedef struct {
    size_t content_len;
} httpd_req_t;
typedef struct {
    const char *uri;
    int method;
    esp_err_t (*handler)(httpd_req_t *);
} httpd_uri_t;
typedef struct {
    int server_port;
    int max_open_sockets;
    int recv_wait_timeout;
    int send_wait_timeout;
} httpd_config_t;
enum { HTTP_GET, HTTP_POST };
#define HTTPD_DEFAULT_CONFIG() ((httpd_config_t){0})
esp_err_t httpd_start(httpd_handle_t *handle, const httpd_config_t *config);
esp_err_t httpd_stop(httpd_handle_t handle);
esp_err_t httpd_register_uri_handler(httpd_handle_t handle, const httpd_uri_t *uri);
int httpd_req_recv(httpd_req_t *request, char *buffer, size_t length);
esp_err_t httpd_resp_set_type(httpd_req_t *request, const char *type);
esp_err_t httpd_resp_set_hdr(httpd_req_t *request, const char *name, const char *value);
esp_err_t httpd_resp_set_status(httpd_req_t *request, const char *status);
esp_err_t httpd_resp_sendstr(httpd_req_t *request, const char *body);
esp_err_t httpd_resp_send(httpd_req_t *request, const char *body, int length);
esp_err_t httpd_resp_send_err(httpd_req_t *request, int code, const char *message);
