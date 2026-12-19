/* Exercise the production refresh function with simulated storage and HTTP. */
#include "flight_cache.h"
#include "flight_map.h"
#include <assert.h>
#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>

#define CACHE_DIR "/mapcache"
#define IMG_RETRY_INTERVAL 300
static bool photo, cache_ready, cached;
static bool signaled, inject_wake;
static bool *display_wake = &signaled;
#define uxQueueMessagesWaiting(queue) 0
#define uxSemaphoreGetCount(signal) (*(signal))
static int64_t next_map[2];
static char image_sources[2][128];
static unsigned requests, lookups, inspections;

static int cache_stat(const char *path, struct stat *info)
{
    assert(path && info);
    ++lookups;
    if (inject_wake) signaled = true;
    if (!cached) { errno = ENOENT; return -1; }
    *info = (struct stat){.st_size = 128, .st_mtime = 123};
    return 0;
}

flight_cache_status flight_cache_inspect(const char *path, bool png)
{
    assert(strstr(path, png ? ".png" : ".jpg"));
    ++inspections;
    return FLIGHT_CACHE_FRAMED;
}

bool flight_cache_reserve(const char *dir, const char *a, const char *b)
{
    assert(!strcmp(dir, CACHE_DIR) && strstr(a, ".jpg") && strstr(b, ".png"));
    return true;
}

static bool flight_https_image(const char *url, const char *path, bool png)
{
    assert(strncmp(url, "https://", 8) == 0 && strstr(path, png ? ".png" : ".jpg"));
    ++requests;
    return false;
}

#define stat(path, info) cache_stat(path, info)
#include "refresh_map.inc"

int main(void)
{
    flight_map map;
    assert(flight_map_init(&map, 33448400, -112074000, 25));
    cache_ready = true;
    photo = false;
    for (int i = 1; i <= 600; ++i) refresh_map(&map, i, true);
    printf("Radar view: %u lookups, %u requests\n", lookups, requests);
    fflush(stdout);
    assert(!lookups && !requests && !next_map[0] && !next_map[1]);
    photo = true;
    assert(refresh_map(&map, 601, true));
    assert(requests == 1 && next_map[0] == 901 && !next_map[1]);
    photo = false;
    assert(!refresh_map(&map, 602, true));
    photo = true;
    assert(refresh_map(&map, 603, true));
    assert(requests == 2 && next_map[0] == 901 && next_map[1] == 903);
    assert(!refresh_map(&map, 604, true));
    cached = true;
    refresh_map(&map, 604, false);
    assert(inspections == 2 && image_sources[0][0] && image_sources[1][0]);
    photo = false;
    refresh_map(&map, 605, true);
    assert(!image_sources[0][0] && !image_sources[1][0]);
    photo = true;
    refresh_map(&map, 606, false);
    assert(requests == 2 && inspections == 4 && image_sources[0][0] && image_sources[1][0]);
    cached = false;
    assert(!refresh_map(&map, 900, true));
    assert(refresh_map(&map, 901, true));
    assert(requests == 3 && next_map[0] == 1201 && next_map[1] == 903);
    assert(!refresh_map(&map, 902, true));
    assert(refresh_map(&map, 903, true));
    assert(requests == 4 && next_map[1] == 1203);
    inject_wake = true;
    assert(!refresh_map(&map, 1203, true));
    assert(signaled && requests == 4 && next_map[0] == 1201 && next_map[1] == 1203);
    inject_wake = signaled = false;
    display_wake = NULL;
    assert(refresh_map(&map, 1203, true) && requests == 5);
    puts("Photo cache revalidation, offline reuse and retry deadline passed");
}
