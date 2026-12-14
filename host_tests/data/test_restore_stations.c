#include "flight_data.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define ESP_OK 0
static int settings;
static char station[5], favorites[3][5];
static const char *saved;
static char slots[3][5];
static size_t bytes;

static int nvs_get_str(int handle, const char *key, char *out, size_t *size)
{
    assert(handle == settings && !strcmp(key, "station"));
    if (!saved || strlen(saved) >= *size) return -1;
    *size = strlen(saved) + 1;
    memcpy(out, saved, *size);
    return ESP_OK;
}

static int nvs_get_blob(int handle, const char *key, void *out, size_t *size)
{
    assert(handle == settings && !strcmp(key, "favorites"));
    if (bytes > *size) return -1;
    memcpy(out, slots, bytes);
    *size = bytes;
    return ESP_OK;
}

#include "restore_stations.inc"

int main(void)
{
    saved = "K?FK";
    memcpy(slots[0], "KJFKA", 5);
    memcpy(slots[1], "klax", 5);
    memcpy(slots[2], "KSEA", 5);
    bytes = sizeof slots;
    restore_stations();
    assert(!station[0]);
    assert(!strcmp(favorites[0], "KLAX"));
    assert(!strcmp(favorites[1], "KSEA"));
    assert(!favorites[2][0]);

    saved = "kjfk";
    bytes--;
    restore_stations();
    assert(!strcmp(station, "KJFK"));
    assert(!favorites[0][0] && !favorites[1][0] && !favorites[2][0]);

    saved = NULL;
    bytes = sizeof slots;
    memcpy(slots[0], "KLAX", 5);
    restore_stations();
    assert(!station[0]);
    assert(!strcmp(favorites[0], "KLAX"));
    assert(!strcmp(favorites[1], "KSEA"));
    assert(!favorites[2][0]);
    saved = "KSEA";
    memcpy(slots[1], "KJFK", 5);
    restore_stations();
    assert(!strcmp(station, "KSEA"));
    assert(!strcmp(favorites[0], "KLAX"));
    assert(!strcmp(favorites[1], "KJFK"));
    assert(!strcmp(favorites[2], "KSEA"));
    puts("Weather station and favorites restore passed");
}
