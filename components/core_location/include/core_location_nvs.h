/*
 * ESP-IDF NVS backend for core_location.
 *
 * Namespace "airspace", blob keys "home0"/"home1" — identical to the
 * baseline/v0.3 adapter, so existing records remain readable.
 *
 * Caller rules: call nvs_flash_init() itself and never erase automatically on
 * failure; serialize all access in one task; keep this context alive for as
 * long as the core_store_ops_t is used; preserve the NVS partition across OTA.
 */
#ifndef CORE_LOCATION_NVS_H
#define CORE_LOCATION_NVS_H

#include "core_location.h"
#include "nvs.h" /* ESP-IDF, or test/mock/nvs.h on host */

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    nvs_handle_t handle;
    bool opened;
    esp_err_t last_error;
} core_loc_nvs_t;

esp_err_t core_loc_nvs_open(core_loc_nvs_t *ctx);
void core_loc_nvs_close(core_loc_nvs_t *ctx);
core_store_ops_t core_loc_nvs_ops(core_loc_nvs_t *ctx);

#ifdef __cplusplus
}
#endif
#endif
