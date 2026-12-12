#pragma once
#include "esp_http_server.h"
#include <stdint.h>
typedef struct { int unused; } esp_netif_t;
typedef struct { struct { uint32_t addr; } ip; } esp_netif_ip_info_t;
#define IPSTR "%u.%u.%u.%u"
#define IP2STR(ip) (unsigned)((ip)->addr & 255), (unsigned)(((ip)->addr >> 8) & 255), \
                   (unsigned)(((ip)->addr >> 16) & 255), (unsigned)((ip)->addr >> 24)
esp_netif_t *esp_netif_get_handle_from_ifkey(const char *key);
esp_err_t esp_netif_get_ip_info(esp_netif_t *interface, esp_netif_ip_info_t *info);
