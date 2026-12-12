#include "flight_rain.h"
#include "cJSON.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#define RAIN_HOST "https://tilecache.rainviewer.com"
#define RAIN_PATH "/v2/radar/%" PRId64

/* cJSON accepts control bytes as whitespace, embedded NUL escapes in strings
 * and some non-JSON decimal formats. Bound recursion before allocating a tree. */
static bool sane_json(const char *s, size_t n)
{
    unsigned depth = 0;
    bool quoted = false;
    for (size_t i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c < 32 && (quoted || (c != '\t' && c != '\r' && c != '\n'))) return false;
        if (c == '"') quoted = !quoted;
        else if (quoted) {
            if (c != '\\') continue;
            if (++i >= n || (unsigned char)s[i] < 32) return false;
            if (n - i >= 5 && memcmp(s + i, "u0000", 5) == 0) return false;
        } else if (c == '[' || c == '{') {
            if (++depth > 8) return false;
        } else if (c == ']' || c == '}') {
            if (!depth) return false;
            --depth;
        } else if (c == '-' || (c >= '0' && c <= '9')) {
            /* Metadata numbers are non-negative integers (Unix seconds). */
            if (c == '-') return false;
            size_t start = i;
            while (i + 1 < n && s[i + 1] >= '0' && s[i + 1] <= '9') ++i;
            if (i != start && c == '0') return false;
            if (i + 1 < n && strchr(".eE", s[i + 1])) return false;
        }
    }
    return !quoted && depth == 0;
}

/* Reject ambiguous duplicate keys instead of taking the first value. */
static const cJSON *unique(const cJSON *object, const char *name)
{
    if (!cJSON_IsObject(object)) return NULL;
    const cJSON *found = NULL;
    const cJSON *field;
    cJSON_ArrayForEach(field, object) {
        if (strcmp(field->string, name)) continue;
        if (found) return NULL;
        found = field;
    }
    return found;
}

int64_t flight_rain_latest(const char *body, size_t len, int64_t now)
{
    const char *reason;
    return flight_rain_inspect(body, len, now, &reason);
}

int64_t flight_rain_inspect(const char *body, size_t len, int64_t now, const char **reason)
{
    return flight_rain_frame(body, len, now, reason, NULL);
}

#define PREFIX "/v2/radar/"

/* Preserve the strict timestamp check for numeric names. The optional
 * trial path accepts only a single URL-safe opaque identifier. */
static bool allowed(const char *path, int64_t stamp, bool opaque)
{
    char expected[32];
    snprintf(expected, sizeof expected, RAIN_PATH, stamp);
    if (!strcmp(path, expected)) return true;
    if (!opaque || strncmp(path, PREFIX, sizeof PREFIX - 1)) return false;
    const char *id = path + sizeof PREFIX - 1;
    size_t n = strlen(id);
    if (n < 12 || n > 64 || strspn(id, "0123456789") == n) return false;
    if (strspn(id, "0123456789") == 10 && strncmp(path, expected, strlen(expected))) return false;
    return strspn(id, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == n;
}

int64_t flight_rain_frame(const char *body, size_t len, int64_t now, const char **reason,
                          char selected[FLIGHT_RAIN_PATH])
{
    if (selected) selected[0] = 0;
    if (!reason) return 0;
    *reason = "input";
    if (!body || !len || len > 32768 || now <= 0 || !sane_json(body, len)) return 0;
    *reason = "parse";
    const char *end = NULL;
    cJSON *root = cJSON_ParseWithLengthOpts(body, len, &end, false);
    if (!root) return 0;
    int64_t best = 0;
    const char *chosen = NULL;
    while (end < body + len && strchr(" \t\r\n", *end)) ++end;
    const cJSON *host = unique(root, "host");
    const cJSON *past = unique(unique(root, "radar"), "past");
    *reason = "trailing";
    if (end != body + len) goto done;
    *reason = "host";
    if (!cJSON_IsString(host) || strcmp(host->valuestring, RAIN_HOST)) goto done;
    *reason = "past";
    if (!cJSON_IsArray(past)) goto done;
    bool expired = false, future = false;

    const cJSON *item;
    cJSON_ArrayForEach(item, past) {
        const cJSON *stamp = unique(item, "time");
        const cJSON *path = unique(item, "path");
        *reason = "frame";
        if (!cJSON_IsNumber(stamp) || !cJSON_IsString(path) ||
            !(stamp->valuedouble >= 1 && stamp->valuedouble <= 9999999999.0)) goto done;
        int64_t t = (int64_t)stamp->valuedouble;
        *reason = "path";
        if (!allowed(path->valuestring, t, selected != NULL)) {
            if (selected) {
                const char *v = path->valuestring;
                if (strncmp(v, PREFIX, sizeof PREFIX - 1)) *reason = "prefix";
                else {
                    v += sizeof PREFIX - 1;
                    *reason = strchr(v, '/') ? "nested" :
                              strspn(v, "0123456789") == strlen(v) ? "numeric-mismatch" :
                              "invalid-token";
                }
            }
            goto done;
        }
        if (t > now) future = true;
        else if (now - t >= 1800) expired = true;
        else if (t > best) {
            best = t;
            chosen = path->valuestring;
        }
    }
    if (chosen && selected) strcpy(selected, chosen);
    *reason = best ? "selected" : expired && future ? "outside-window" :
              expired ? "expired" : future ? "future" : "empty";
    cJSON_Delete(root);
    return best;
done:
    cJSON_Delete(root);
    return 0;
}

bool flight_rain_url(char *out, size_t size, int64_t observed, unsigned z, unsigned x, unsigned y)
{
    if (!out || !size) return false;
    out[0] = 0;
    if (observed <= 0 || observed > INT64_C(9999999999) ||
        z > 7 || x >= (1u << z) || y >= (1u << z)) return false;
    int length = snprintf(out, size, RAIN_HOST RAIN_PATH "/256/%u/%u/%u/2/1_1.png",
                          observed, z, x, y);
    if (length > 0 && (size_t)length < size) return true;
    out[0] = 0;
    return false;
}

bool flight_rain_frame_url(char *out, size_t size, const char *path, int64_t observed,
                           unsigned z, unsigned x, unsigned y)
{
    if (!out || !size) return false;
    out[0] = 0;
    if (!path || observed <= 0 || observed > INT64_C(9999999999) ||
        z > 7 || x >= (1u << z) || y >= (1u << z) || !allowed(path, observed, true)) return false;
    int n = snprintf(out, size, RAIN_HOST "%s/256/%u/%u/%u/2/1_1.png", path, z, x, y);
    if (n > 0 && (size_t)n < size) return true;
    out[0] = 0;
    return false;
}
