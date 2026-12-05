#include "location.h"
#include <math.h>
#include <string.h>
static void put(uint8_t *p,uint32_t v){for(int i=0;i<4;i++)p[i]=(uint8_t)(v>>(8*i));}
static uint32_t get(const uint8_t *p){uint32_t v=0;for(int i=0;i<4;i++)v|=(uint32_t)p[i]<<(8*i);return v;}
static uint32_t crc(const uint8_t *p,size_t n){uint32_t c=~0u;while(n--){c^=*p++;for(int j=0;j<8;j++)c=(c>>1)^((c&1)?0xedb88320u:0);}return ~c;}
static bool valid(Geo g){return isfinite(g.lat)&&isfinite(g.lon)&&fabs(g.lat)<=90&&fabs(g.lon)<=180;}
bool air_location_confirm(AirLocation *s,Geo g,bool confirm){if(!s||!confirm||!valid(g))return false;g.lat=round(g.lat*1e6)/1e6;g.lon=round(g.lon*1e6)/1e6;if(s->confirmed&&s->home.lat==g.lat&&s->home.lon==g.lon)return true;if(s->generation==UINT32_MAX)return false;s->home=g;s->confirmed=true;s->generation++;return true;}
bool air_location_encode(const AirLocation *s,uint8_t out[24]){if(!s||!out||!s->confirmed||!s->generation||!valid(s->home))return false;memset(out,0,24);memcpy(out,"AIR1",4);put(out+4,(uint32_t)(int32_t)llround(s->home.lat*1e6));put(out+8,(uint32_t)(int32_t)llround(s->home.lon*1e6));put(out+12,s->generation);put(out+20,crc(out,20));return true;}
static double coord(uint32_t v){return (v<=INT32_MAX?(double)v:(double)v-4294967296.0)/1e6;}
bool air_location_decode(AirLocation *s,const uint8_t in[24]){if(!s||!in||memcmp(in,"AIR1",4)||get(in+20)!=crc(in,20)||get(in+16)!=0)return false;AirLocation x={{coord(get(in+4)),coord(get(in+8))},true,get(in+12)};if(!valid(x.home)||!x.generation)return false;*s=x;return true;}
