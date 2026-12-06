#ifndef AIR_LOCATION_BOOT_GUARD_H
#define AIR_LOCATION_BOOT_GUARD_H
#include "location_nvs.h"
/* Only EMPTY authorizes initial location acquisition. ERROR requires retry
 * or explicit recovery, never automatic erase or setup. */
typedef enum { AIR_BOOT_ERROR, AIR_BOOT_EMPTY, AIR_BOOT_READY } AirBoot;
static inline AirBoot air_location_boot(AirNvs *n, AirLocation *out){
 if(!n || !n->opened || !out)return AIR_BOOT_ERROR;
 const char *keys[]={"home0","home1"};
 unsigned missing=0;
 for(unsigned i=0;i<2;i++){
  size_t size=0;
  esp_err_t e=nvs_get_blob(n->handle,keys[i],NULL,&size);
  if(e==ESP_ERR_NVS_NOT_FOUND){missing++;continue;}
  if(e!=ESP_OK || size!=24)return AIR_BOOT_ERROR;
  uint8_t raw[24];size=24;
  e=nvs_get_blob(n->handle,keys[i],raw,&size);
  if(e!=ESP_OK || size!=24)return AIR_BOOT_ERROR;
 }
 if(missing==2)return AIR_BOOT_EMPTY;
 AirLocation candidate={0};
 if(!air_store_load(air_nvs_store(n),&candidate))return AIR_BOOT_ERROR;
 *out=candidate;return AIR_BOOT_READY;
}
#endif
