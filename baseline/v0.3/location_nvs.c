#include "location_nvs.h"
static const char *const keys[]={"home0","home1"};
esp_err_t air_nvs_open(AirNvs *c){
 if(!c||c->opened)return ESP_ERR_INVALID_ARG;
 c->last_error=nvs_open("airspace",NVS_READWRITE,&c->handle);
 c->opened=c->last_error==ESP_OK;return c->last_error;
}
void air_nvs_close(AirNvs *c){if(c&&c->opened){nvs_close(c->handle);c->opened=false;}}
static bool rd(void *p,unsigned s,uint8_t b[24]){
 AirNvs *c=p;if(!c||!c->opened||s>1||!b)return false;
 size_t n=24;c->last_error=nvs_get_blob(c->handle,keys[s],b,&n);
 return c->last_error==ESP_OK&&n==24;
}
static bool wr(void *p,unsigned s,const uint8_t b[24]){
 AirNvs *c=p;if(!c||!c->opened||s>1||!b)return false;
 /* Fail closed if either slot cannot be inspected. Missing keys are normal;
  * malformed lengths or other read errors are not a blank installation. */
 for(unsigned i=0;i<2;i++){
  size_t n=0;esp_err_t e=nvs_get_blob(c->handle,keys[i],NULL,&n);
  if(e!=ESP_ERR_NVS_NOT_FOUND&&(e!=ESP_OK||n!=24)){
   c->last_error=e==ESP_OK?ESP_ERR_INVALID_SIZE:e;return false;
  }
 }
 c->last_error=nvs_set_blob(c->handle,keys[s],b,24);
 if(c->last_error==ESP_OK)c->last_error=nvs_commit(c->handle);
 return c->last_error==ESP_OK;
}
AirStore air_nvs_store(AirNvs *c){return (AirStore){c,rd,wr};}
