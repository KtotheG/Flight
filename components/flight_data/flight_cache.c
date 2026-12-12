#include "flight_cache.h"
#include <errno.h>
#include <string.h>

static flight_cache_status inspect(FILE *file, bool png)
{
    static const unsigned char png_start[] = {
        137, 80, 78, 71, 13, 10, 26, 10, 0, 0, 0, 13, 'I', 'H', 'D', 'R'
    };
    static const unsigned char png_end[] = {
        0, 0, 0, 0, 'I', 'E', 'N', 'D', 0xae, 0x42, 0x60, 0x82
    };
    unsigned char first[sizeof png_start], last[sizeof png_end];
    if (fseek(file, 0, SEEK_END)) return FLIGHT_CACHE_UNREADABLE;
    long length = ftell(file);
    if (length < 0) return FLIGHT_CACHE_UNREADABLE;
    if (length < (png ? 57 : 28) || length > (long)FLIGHT_IMAGE_LIMIT)
        return FLIGHT_CACHE_INVALID;
    if (fseek(file, 0, SEEK_SET) || fread(first, 1, sizeof first, file) != sizeof first ||
        fseek(file, length - (long)sizeof last, SEEK_SET) ||
        fread(last, 1, sizeof last, file) != sizeof last)
        return FLIGHT_CACHE_UNREADABLE;
    bool framed = png ? !memcmp(first, png_start, sizeof first) &&
                        !memcmp(last, png_end, sizeof last) :
                        first[0] == 0xff && first[1] == 0xd8 && first[2] == 0xff &&
                        last[sizeof last - 2] == 0xff && last[sizeof last - 1] == 0xd9;
    return framed ? FLIGHT_CACHE_FRAMED : FLIGHT_CACHE_INVALID;
}

flight_cache_status flight_cache_inspect(const char *path, bool png)
{
    if (!path) return FLIGHT_CACHE_UNREADABLE;
    FILE *file = fopen(path, "rb");
    if (!file) return errno == ENOENT ? FLIGHT_CACHE_MISSING : FLIGHT_CACHE_UNREADABLE;
    flight_cache_status status = inspect(file, png);
    return fclose(file) == 0 ? status : FLIGHT_CACHE_UNREADABLE;
}
