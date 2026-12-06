#include "core_location_nvs.h"

static const char *const k_keys[CORE_LOC_SLOTS] = { "home0", "home1" };

esp_err_t core_loc_nvs_open(core_loc_nvs_t *c)
{
    if (!c || c->opened) return ESP_ERR_INVALID_ARG;
    c->last_error = nvs_open("airspace", NVS_READWRITE, &c->handle);
    c->opened = (c->last_error == ESP_OK);
    return c->last_error;
}

void core_loc_nvs_close(core_loc_nvs_t *c)
{
    if (c && c->opened) {
        nvs_close(c->handle);
        c->opened = false;
    }
}

static core_store_rc_t nvs_rd(void *p, unsigned slot, uint8_t buf[CORE_LOC_RECORD_SIZE])
{
    core_loc_nvs_t *c = (core_loc_nvs_t *)p;
    if (!c || !c->opened || slot >= CORE_LOC_SLOTS || !buf) return CORE_STORE_IO_ERROR;
    size_t n = 0;
    c->last_error = nvs_get_blob(c->handle, k_keys[slot], NULL, &n);
    if (c->last_error == ESP_ERR_NVS_NOT_FOUND) return CORE_STORE_NOT_FOUND;
    if (c->last_error != ESP_OK) return CORE_STORE_IO_ERROR;
    if (n != CORE_LOC_RECORD_SIZE) return CORE_STORE_BAD_SIZE;
    n = CORE_LOC_RECORD_SIZE;
    c->last_error = nvs_get_blob(c->handle, k_keys[slot], buf, &n);
    if (c->last_error != ESP_OK || n != CORE_LOC_RECORD_SIZE) return CORE_STORE_IO_ERROR;
    return CORE_STORE_OK;
}

static bool nvs_wr(void *p, unsigned slot, const uint8_t buf[CORE_LOC_RECORD_SIZE])
{
    core_loc_nvs_t *c = (core_loc_nvs_t *)p;
    if (!c || !c->opened || slot >= CORE_LOC_SLOTS || !buf) return false;
    c->last_error = nvs_set_blob(c->handle, k_keys[slot], buf, CORE_LOC_RECORD_SIZE);
    if (c->last_error == ESP_OK) c->last_error = nvs_commit(c->handle);
    return c->last_error == ESP_OK;
}

core_store_ops_t core_loc_nvs_ops(core_loc_nvs_t *c)
{
    core_store_ops_t ops = { c, nvs_rd, nvs_wr };
    return ops;
}
