#include "location_nvs.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
static unsigned char disk[2][24], pending[24];
static size_t lengths[2];
static int staged=-1, fail_commit, fail_read, fail_set, writes;
static unsigned slot(const char *k){assert(!strcmp(k,"home0")||!strcmp(k,"home1"));return k[4]-'0';}
esp_err_t nvs_open(const char *ns,int mode,nvs_handle_t *h){assert(!strcmp(ns,"airspace")&&mode==NVS_READWRITE);*h=1;return ESP_OK;}
void nvs_close(nvs_handle_t h){assert(h==1);staged=-1;}
esp_err_t nvs_get_blob(nvs_handle_t h,const char *k,void *p,size_t *n){assert(h==1);unsigned i=slot(k);if(fail_read)return ESP_FAIL;if(!lengths[i])return ESP_ERR_NVS_NOT_FOUND;if(p&&*n<lengths[i])return ESP_ERR_INVALID_SIZE;if(p)memcpy(p,disk[i],lengths[i]);*n=lengths[i];return ESP_OK;}
esp_err_t nvs_set_blob(nvs_handle_t h,const char *k,const void *p,size_t n){assert(h==1&&n==24);if(fail_set)return ESP_FAIL;staged=(int)slot(k);memcpy(pending,p,n);writes++;return ESP_OK;}
esp_err_t nvs_commit(nvs_handle_t h){assert(h==1&&staged>=0);if(fail_commit==1)return ESP_FAIL;memcpy(disk[staged],pending,24);lengths[staged]=24;staged=-1;return fail_commit==2?ESP_FAIL:ESP_OK;}
int main(void){AirNvs n={0};AirLocation a={0},b={0};assert(air_nvs_open(&n)==ESP_OK);AirStore s=air_nvs_store(&n);assert(!air_store_load(s,&a));fail_read=1;assert(!air_store_confirm(s,&a,(Geo){32,-111},true)&&writes==0);fail_read=0;assert(air_store_confirm(s,&a,(Geo){32,-111},true));assert(a.generation==1);assert(air_store_confirm(s,&a,a.home,true)&&writes==1);fail_set=1;assert(!air_store_confirm(s,&a,(Geo){33,-111},true)&&a.generation==1);fail_set=0;fail_commit=1;assert(!air_store_confirm(s,&a,(Geo){33,-111},true));air_nvs_close(&n);assert(air_nvs_open(&n)==ESP_OK);assert(air_store_load(s,&b)&&b.generation==1);fail_commit=2;assert(!air_store_confirm(s,&a,(Geo){34,-111},true));air_nvs_close(&n);assert(air_nvs_open(&n)==ESP_OK);fail_commit=0;assert(air_store_load(s,&b)&&b.generation==2&&b.home.lat==34);assert(!air_store_confirm(s,&a,(Geo){35,-111},true));lengths[0]=23;assert(!air_store_confirm(s,&b,(Geo){35,-111},true));air_nvs_close(&n);puts("Mock NVS: read/set/commit faults, uncertain commit recovery, stale writer, malformed length and idempotence passed");}
