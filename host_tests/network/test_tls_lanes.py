from pathlib import Path
import subprocess
import tempfile
s=Path(__file__).resolve().parents[2].joinpath('main/network.c').read_text()
test=r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#define FLIGHT_FRAME_TRIAL 1
#define pdTRUE 1
#define pdMS_TO_TICKS(ms) (ms)
#define ESP_LOGI(tag, fmt, ok, elapsed) ((void)(elapsed))
static int64_t esp_timer_get_time(void) {return 0;}
typedef struct { int status, retry_after_s; bool timed_out; } flight_http_result;
typedef int SemaphoreHandle_t;
static int background_slot=1, traffic_slot=2, held[3];
static char idle_url[192];
static int xSemaphoreTake(int slot,int ms) {if(held[slot]) return 0; held[slot]=1;return 1;}
static void xSemaphoreGive(int slot) {assert(held[slot]);held[slot]=0;}
static int exchange_body(const char *url,const char *payload,int ms,char **out,size_t *len,flight_http_result *info) {return 200;}
static bool download_image(const char *url,const char *path,bool png) {return true;}
""" + s[s.index('static bool tile_query'):s.index('void flight_end_tiles')] + s[s.index('static bool reusable_query'):s.index('#endif',s.index('static bool reusable_query'))] + s[s.index('#ifdef FLIGHT_FRAME_TRIAL\nstatic bool take_tls_slot'):] + r"""
int main(void) {
    const char *air="https://opendata.adsb.fi/api/";
    const char *tile="https://tilecache.rainviewer.com/v2/radar/opaque/256/7/1/1/2/1_1.png";
    assert(tile_query(tile,NULL) && !tile_query(tile,"POST"));
    assert(!tile_query("https://tilecache.rainviewer.com.example/v2/radar/a",NULL));
    assert(!tile_query("https://tilecache.rainviewer.com/v2/radarX/a",NULL));
    assert(!tile_query(air,NULL));
    char *out=NULL;
    size_t len=0;
    flight_http_result info;
    for(int i=0;i<10000;i++){
        held[1]=1;
        assert(flight_https_exchange(air,NULL,7000,&out,&len,NULL)==200);
        assert(flight_https_exchange("https://api.adsb.lol/x",NULL,7000,&out,&len,NULL)==200);
        assert(!flight_https_exchange("https://api.adsb.lol.example/x",NULL,7000,&out,&len,&info));
        assert(info.timed_out && !len && !out);
        assert(!flight_https_exchange(air,"POST",7000,&out,&len,NULL));
        assert(!flight_https_image("tile","file",true));
        assert(held[1]&&!held[2]);
        held[1]=0;held[2]=1;
        assert(!flight_https_exchange(air,NULL,7000,&out,&len,NULL));
        assert(flight_https_image("tile","file",true));
        assert(flight_https_exchange("https://api.rainviewer.com/",NULL,7000,&out,&len,NULL)==200);
        assert(!held[1]&&held[2]);
        held[2]=0;
    }
}
"""
with tempfile.TemporaryDirectory() as d:
    exe=Path(d)/'test'
    subprocess.run(['cc','-std=c11','-Wall','-Werror','-fsanitize=address,undefined','-x','c','-','-o',exe],input=test,text=True,check=True)
    subprocess.run([exe],check=True)
print('10000 paired mock admission cycles passed')
