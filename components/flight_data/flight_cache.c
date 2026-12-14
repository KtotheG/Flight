#include "flight_cache.h"
#include <errno.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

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

/* Reserve space for one complete replacement before fetching it. Only
 * recognized cache names can be removed; current aerial and lights survive. */
static bool cache_name(const char *name)
{
    if (strncmp(name, "v4_", 3)) return false;
    const char *p = name + 3;
    for (unsigned field = 0; field < 3; ++field) {
        if (field < 2 && *p == '-') ++p;
        const char *start = p;
        while (*p >= '0' && *p <= '9') ++p;
        if (p == start || p - start > 10) return false;
        if (field < 2 && *p++ != '_') return false;
    }
    return !strcmp(p, ".jpg") || !strcmp(p, ".png") ||
           !strcmp(p, ".jpg.tmp") || !strcmp(p, ".png.tmp");
}

bool flight_cache_reserve(const char *dir, const char *keep_a, const char *keep_b)
{
    if (!dir || !keep_a || !keep_b) return false;
    /* 12 MiB payload budget inside the 16 MiB wear-levelled FAT partition.
     * A 2 MiB download, FAT metadata and allocation slack must fit. */
    for (unsigned pass = 0; pass < 256; ++pass) {
        DIR *d = opendir(dir);
        if (!d) return false;
        unsigned long long used = 0;
        char oldest[160] = {0};
        time_t oldest_time = 0;
        bool ok = true;
        struct dirent *entry;
        for (;;) {
            errno = 0;
            entry = readdir(d);
            if (!entry) { if (errno) ok = false; break; }
            if (!cache_name(entry->d_name)) continue;
            char path[160];
            int n = snprintf(path, sizeof path, "%s/%s", dir, entry->d_name);
            struct stat st;
            if (n < 0 || (size_t)n >= sizeof path || stat(path, &st)) {
                ok = false; break;
            }
            if (!S_ISREG(st.st_mode) || st.st_size < 0) continue;
            used += ((unsigned long long)st.st_size + 4095ULL) & ~4095ULL;
            if (!strcmp(entry->d_name, keep_a) || !strcmp(entry->d_name, keep_b))
                continue;
            if (!oldest[0] || st.st_mtime < oldest_time ||
                (st.st_mtime == oldest_time && strcmp(path, oldest) < 0)) {
                strcpy(oldest, path);
                oldest_time = st.st_mtime;
            }
        }
        if (closedir(d)) ok = false;
        if (!ok) return false;
        if (used <= 12ULL * 1024 * 1024 - FLIGHT_IMAGE_LIMIT) return true;
        if (!oldest[0] || unlink(oldest)) return false;
    }
    return false;
}
