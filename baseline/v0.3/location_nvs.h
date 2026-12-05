#ifndef AIR_LOCATION_NVS_H
#define AIR_LOCATION_NVS_H
#include "location_store.h"
#include "nvs.h"
/* Caller initializes NVS without automatic erase on failure, serializes access,
 * and retains this context until all AirStore operations finish. */
typedef struct { nvs_handle_t handle; bool opened; esp_err_t last_error; } AirNvs;
esp_err_t air_nvs_open(AirNvs *ctx);
void air_nvs_close(AirNvs *ctx);
AirStore air_nvs_store(AirNvs *ctx);
#endif
