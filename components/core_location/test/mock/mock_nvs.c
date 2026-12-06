#include "nvs.h"
#include <string.h>

#define MAXKEYS 4
#define MAXLEN 64
mock_nvs_ctl_t mock_nvs;
static struct { char key[16]; unsigned char data[MAXLEN]; size_t len; int used; } flash[MAXKEYS];
static struct { char key[16]; unsigned char data[MAXLEN]; size_t len; int used; } staged;

void mock_nvs_reset(void) { memset(flash, 0, sizeof flash); memset(&staged, 0, sizeof staged); memset(&mock_nvs, 0, sizeof mock_nvs); }
static int find(const char *k) { for (int i = 0; i < MAXKEYS; i++) if (flash[i].used && !strcmp(flash[i].key, k)) return i; return -1; }
static int alloc_slot(const char *k) { int i = find(k); if (i >= 0) return i; for (i = 0; i < MAXKEYS; i++) if (!flash[i].used) return i; return -1; }
static void persist(void)
{
    int i = alloc_slot(staged.key);
    if (i < 0) return;
    strcpy(flash[i].key, staged.key); memcpy(flash[i].data, staged.data, staged.len); flash[i].len = staged.len; flash[i].used = 1;
}
void mock_nvs_poke(const char *key, const void *data, size_t len)
{
    int i = alloc_slot(key);
    if (i < 0 || len > MAXLEN) return;
    strcpy(flash[i].key, key); memcpy(flash[i].data, data, len); flash[i].len = len; flash[i].used = 1;
}
int mock_nvs_has(const char *key) { return find(key) >= 0; }

esp_err_t nvs_open(const char *ns, int mode, nvs_handle_t *h)
{
    if (mock_nvs.fail_open) return ESP_FAIL;
    if (!ns || strcmp(ns, "airspace") != 0 || mode != NVS_READWRITE || !h) return ESP_ERR_INVALID_ARG;
    *h = 1; return ESP_OK;
}
void nvs_close(nvs_handle_t h) { (void)h; memset(&staged, 0, sizeof staged); }
esp_err_t nvs_get_blob(nvs_handle_t h, const char *key, void *out, size_t *len)
{
    mock_nvs.get_blob_calls++;
    if (h != 1 || !key || !len) return ESP_ERR_INVALID_ARG;
    if (mock_nvs.fail_get) return ESP_FAIL;
    int i = find(key);
    if (i < 0) return ESP_ERR_NVS_NOT_FOUND;
    if (out) {
        if (*len < flash[i].len) return ESP_ERR_NVS_INVALID_LENGTH;
        memcpy(out, flash[i].data, flash[i].len);
    }
    *len = flash[i].len; return ESP_OK;
}
esp_err_t nvs_set_blob(nvs_handle_t h, const char *key, const void *val, size_t len)
{
    mock_nvs.set_blob_calls++;
    if (h != 1 || !key || !val || len > MAXLEN) return ESP_ERR_INVALID_ARG;
    if (mock_nvs.fail_set) return ESP_FAIL;
    memset(&staged, 0, sizeof staged);
    strncpy(staged.key, key, sizeof staged.key - 1); memcpy(staged.data, val, len); staged.len = len; staged.used = 1;
    return ESP_OK;
}
esp_err_t nvs_commit(nvs_handle_t h)
{
    mock_nvs.commit_calls++;
    if (h != 1) return ESP_ERR_INVALID_ARG;
    if (mock_nvs.fail_commit == 1) return ESP_FAIL;
    if (staged.used) persist();
    memset(&staged, 0, sizeof staged);
    return mock_nvs.fail_commit == 2 ? ESP_FAIL : ESP_OK;
}
