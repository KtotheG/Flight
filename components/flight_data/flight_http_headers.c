#include "flight_http_headers.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void flight_http_headers_init(flight_http_headers *headers)
{
    if (headers) headers->retry_after_s = -1;
}

static bool same_token(const char *text, size_t length, const char *literal)
{
    size_t i;
    for (i = 0; literal[i]; ++i) {
        char ch;
        if (i >= length) return false;
        ch = text[i];
        if (ch >= 'A' && ch <= 'Z') ch = (char)(ch - 'A' + 'a');
        if (ch != literal[i]) return false;
    }
    return i == length;
}

void flight_http_headers_add(flight_http_headers *headers, const char *key, size_t key_len,
                             const char *value, size_t value_len)
{
    uint32_t parsed;
    size_t i;
    if (!headers || !key || !value) return;
    while (key_len && (key[0] == ' ' || key[0] == '\t')) {
        ++key;
        --key_len;
    }
    while (value_len && (value[0] == ' ' || value[0] == '\t')) {
        ++value;
        --value_len;
    }
    while (value_len && (value[value_len - 1] == ' ' || value[value_len - 1] == '\t' ||
                         value[value_len - 1] == '\r'))
        --value_len;
    if (!same_token(key, key_len, "retry-after")) return;
    if (value_len == 0 || value_len > 8) return;
    parsed = 0;
    for (i = 0; i < value_len; ++i) {
        if (value[i] < '0' || value[i] > '9') return;
        parsed = parsed * 10u + (uint32_t)(value[i] - '0');
        if (parsed > FLIGHT_HTTP_RETRY_AFTER_MAX_S) return;
    }
    headers->retry_after_s = (int)parsed;
}
