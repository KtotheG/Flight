"""Compile actual rain download logic with synthetic HTTPS. See run_rain_fixture.sh."""
from pathlib import Path
source = Path("main/rain_layer.c").read_text()
harness = r'''
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "lvgl.h"
#include "src/libs/lodepng/lodepng.h"
#include "flight_rain.h"
#include "flight_radar_pixels.h"
#define time(t) ((time_t)1800000000)
#define bsp_display_lock(t) true
#define bsp_display_unlock() ((void)0)
#define vTaskDelay(t) ((void)0)
#define heap_caps_malloc(n,flags) malloc(n)
static bool flight_wifi_online(void) {return true;}
typedef struct {int retry_after_s;} flight_http_result;
static int requests_sent, tile_error;
static unsigned char *png;
static size_t pnglen;
static int flight_https_exchange(const char *url, const char *payload, int timeout,
                                char **data, size_t *size, flight_http_result *info) {
    assert(!payload && timeout == 7000);
    ++requests_sent;
    info->retry_after_s=-1;
    if (strstr(url,"weather-maps")) {
        *data=malloc(512);
        *size=snprintf(*data,512,"{\"host\":\"https://tilecache.rainviewer.com\",\"radar\":{\"past\":[{\"time\":%ld,\"path\":\"/v2/radar/%ld\"}]}}",(long)time(NULL)-5,(long)time(NULL)-5);
        return 200;
    }
    assert(strstr(url,"https://tilecache.rainviewer.com/v2/radar/")==url);
    if (tile_error) {*data=NULL;*size=0;return tile_error;}
    *data=malloc(pnglen); memcpy(*data,png,pnglen); *size=pnglen;
    return 200;
}
''' + source[source.index('typedef struct {'):source.index('static QueueHandle_t')] + source[source.index('static uint8_t *buffers'):source.index('static void worker')] + r'''
int main(void) {
    lv_init();
    static unsigned char pixels[256*256*4];
    for(unsigned i=0;i<sizeof pixels;i+=4){pixels[i]=24;pixels[i+1]=19;pixels[i+2]=101;pixels[i+3]=129;}
    assert(!lodepng_encode32(&png,&pnglen,pixels,256,256));
    assert(rain_tile_header(png,pnglen));
    unsigned char depth=png[24];
    png[24]=16;
    assert(!rain_tile_header(png,pnglen));
    png[24]=depth;
    rain_job job={0};
    assert(flight_map_init(&job.map,40641300,-73778100,250));
    assert(download(&job));
    for(unsigned i=0;i<FLIGHT_RADAR_CANVAS_BYTES;i+=4) assert(!memcmp(buffers[0]+i,"\145\023\030\201",4));
    int before=requests_sent;
    job.cached=job.observed;
    assert(download(&job) && requests_sent==before+1);
    job.cached=0; job.index=1; tile_error=429;
    assert(!download(&job) && job.cooldown>=3600);
    tile_error=0; png[16]=1;
    assert(!download(&job));
    free(buffers[0]); free(buffers[1]); lv_free(png); lv_deinit();
    puts("PASS: production download with fixture HTTPS, 614400 BGRA pixels, cache, 429 and corrupt dimensions");
}
'''
print(harness)
