#define _POSIX_C_SOURCE 200809L
#include "flight_cache.h"
#include <assert.h>
#include <stdlib.h>
#include <unistd.h>

static void save(const char *path, const unsigned char *bytes, size_t len)
{
    FILE *file = fopen(path, "wb");
    assert(file && fwrite(bytes, 1, len, file) == len);
    assert(fclose(file) == 0);
}

int main(void)
{
    /* Framing fixtures deliberately omit actual pixel data. */
    const unsigned char png[80] = {
        137,80,78,71,13,10,26,10,0,0,0,13,'I','H','D','R',
        [72]='I','E','N','D',0xae,0x42,0x60,0x82
    };
    const unsigned char jpeg[40] = {0xff,0xd8,0xff,0xe0,[38]=0xff,0xd9};
    char path[] = "/tmp/flight-cache-XXXXXX";
    int fd = mkstemp(path);
    assert(fd >= 0 && close(fd) == 0);
    assert(flight_cache_inspect(NULL, true) == FLIGHT_CACHE_UNREADABLE);
    assert(flight_cache_inspect(path, false) == FLIGHT_CACHE_INVALID);
    for (int layer = 0; layer < 2; ++layer) {
        const unsigned char *bytes = layer ? png : jpeg;
        size_t len = layer ? sizeof png : sizeof jpeg;
        save(path, bytes, len);
        assert(flight_cache_inspect(path, layer) == FLIGHT_CACHE_FRAMED);
        assert(flight_cache_inspect(path, !layer) == FLIGHT_CACHE_INVALID);
        for (size_t n = 1; n < len; ++n) {
            save(path, bytes, n);
            assert(flight_cache_inspect(path, layer) == FLIGHT_CACHE_INVALID);
        }
    }
    assert(truncate(path, FLIGHT_IMAGE_LIMIT + 1) == 0);
    assert(flight_cache_inspect(path, true) == FLIGHT_CACHE_INVALID);
    assert(unlink(path) == 0);
    assert(flight_cache_inspect(path, true) == FLIGHT_CACHE_MISSING);
    puts("Map cache framing and truncation checks passed");
}
