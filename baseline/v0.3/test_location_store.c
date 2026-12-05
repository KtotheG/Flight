#include "location_store.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {uint8_t data[2][24];bool present[2];unsigned cut,writes;} Fake;
static bool rd(void *p,unsigned s,uint8_t b[24]){Fake *f=p;if(!f->present[s])return false;memcpy(b,f->data[s],24);return true;}
static bool wr(void *p,unsigned s,const uint8_t b[24]){Fake *f=p;f->writes++;f->present[s]=true;memcpy(f->data[s],b,f->cut);return f->cut==24;}
int main(void){
 Fake base={.cut=24};AirStore io={&base,rd,wr};AirLocation a={0},b={0};
 assert(!air_store_load(io,&b));
 assert(!air_store_confirm(io,&a,(Geo){32,-111},false));
 assert(air_store_confirm(io,&a,(Geo){32,-111},true));
 assert(a.generation==1&&base.writes==1);
 assert(air_store_confirm(io,&a,a.home,true)&&base.writes==1);
 for(unsigned n=0;n<24;n++){
  Fake f=base;f.cut=n;io.ctx=&f;AirLocation x=a,y={0};
  assert(!air_store_confirm(io,&x,(Geo){33,-112},true));
  assert(x.generation==1&&air_store_load(io,&y)&&y.generation==1);
 }
 io.ctx=&base;assert(air_store_confirm(io,&a,(Geo){33,-112},true));
 assert(air_store_load(io,&b)&&b.generation==2&&b.home.lat==33);
 AirLocation stale={.home={32,-111},.confirmed=true,.generation=1};
 assert(!air_store_confirm(io,&stale,(Geo){34,-113},true));
 base.data[1][0]^=1;assert(air_store_load(io,&b)&&b.generation==1);
 puts("Dual-slot location store: 24 torn writes, reboot, stale writer, idempotence and corrupt newest recovery passed.");
}
