#include "location_store.h"
#include <string.h>
static bool load(AirStore io, AirLocation *out, unsigned *slot){
 uint8_t raw[24]; AirLocation a[2]; bool ok[2]={false,false};
 if(!io.read||!out||!slot)return false;
 for(unsigned i=0;i<2;i++)ok[i]=io.read(io.ctx,i,raw)&&air_location_decode(&a[i],raw);
 if(!ok[0]&&!ok[1])return false;
 if(ok[0]&&ok[1]&&a[0].generation==a[1].generation &&
    (a[0].home.lat!=a[1].home.lat||a[0].home.lon!=a[1].home.lon))return false;
 *slot=ok[1]&&(!ok[0]||a[1].generation>a[0].generation)?1:0;
 *out=a[*slot];return true;
}
bool air_store_load(AirStore io, AirLocation *out){unsigned slot;return load(io,out,&slot);}
bool air_store_confirm(AirStore io, AirLocation *current, Geo g, bool confirmed){
 if(!current||!confirmed||!io.read||!io.write)return false;
 AirLocation disk={0}; unsigned slot=1; bool exists=load(io,&disk,&slot);
 if(exists!=current->confirmed)return false;
 if(exists&&(disk.generation!=current->generation||disk.home.lat!=current->home.lat||disk.home.lon!=current->home.lon))return false;
 if(!exists){uint8_t raw[24];if(io.read(io.ctx,0,raw)||io.read(io.ctx,1,raw))return false;}
 AirLocation next=*current;
 if(!air_location_confirm(&next,g,true))return false;
 if(exists&&next.generation==current->generation)return true;
 uint8_t raw[24],check[24];
 if(!air_location_encode(&next,raw)||!io.write(io.ctx,slot^1u,raw))return false;
 if(!io.read(io.ctx,slot^1u,check)||memcmp(raw,check,24))return false;
 *current=next;return true;
}
