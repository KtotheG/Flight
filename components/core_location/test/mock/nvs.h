/* Host-only stand-in for ESP-IDF nvs.h with fault injection and write counters. */
#ifndef MOCK_NVS_H
#define MOCK_NVS_H
#include <stddef.h>
#include <stdint.h>

typedef int esp_err_t;
typedef uint32_t nvs_handle_t;
#define ESP_OK 0
#define ESP_FAIL (-1)
#define ESP_ERR_INVALID_ARG 0x102
#define ESP_ERR_NVS_NOT_FOUND 0x1102
#define ESP_ERR_NVS_INVALID_LENGTH 0x110c
#define NVS_READONLY 0
#define NVS_READWRITE 1

esp_err_t nvs_open(const char *ns, int mode, nvs_handle_t *h);
void nvs_close(nvs_handle_t h);
esp_err_t nvs_get_blob(nvs_handle_t h, const char *key, void *out, size_t *len);
esp_err_t nvs_set_blob(nvs_handle_t h, const char *key, const void *val, size_t len);
esp_err_t nvs_commit(nvs_handle_t h);

/* ---- test controls (mock_nvs.c) ---- */
typedef struct {
    unsigned set_blob_calls;
    unsigned commit_calls;
    unsigned get_blob_calls;
    int fail_get;     /* 1: every get_blob returns ESP_FAIL */
    int fail_set;     /* 1: set_blob returns ESP_FAIL */
    int fail_commit;  /* 1: commit fails, data NOT persisted; 2: data persisted, error reported */
    int fail_open;
} mock_nvs_ctl_t;
extern mock_nvs_ctl_t mock_nvs;
void mock_nvs_reset(void);                    /* blank flash + clear controls/counters */
void mock_nvs_poke(const char *key, const void *data, size_t len); /* put raw blob (any length) */
int mock_nvs_has(const char *key);
#endif
