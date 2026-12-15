#include "flight_portal.h"

#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int hex_value(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Decode [src, src+n) into out (capacity cap incl. NUL). False on overflow, bad escape or NUL. */
static bool url_decode(const char *src, size_t n, char *out, size_t cap)
{
    size_t used = 0;
    for (size_t i = 0; i < n; ++i) {
        char c = src[i];
        if (c == '+') c = ' ';
        else if (c == '%') {
            if (i + 2 >= n) return false;
            int hi = hex_value(src[i + 1]), lo = hex_value(src[i + 2]);
            if (hi < 0 || lo < 0) return false;
            c = (char)(hi << 4 | lo);
            i += 2;
            if (!c) return false;
        }
        if (used + 1 >= cap) return false;
        out[used++] = c;
    }
    out[used] = 0;
    return true;
}

static bool parse_location(const char *text, double *lat, double *lon)
{
    char *end;
    while (isspace((unsigned char)*text)) ++text;
    *lat = strtod(text, &end);
    if (end == text) return false;
    text = end;
    while (isspace((unsigned char)*text)) ++text;
    if (*text == ',' || *text == ';') ++text;
    while (isspace((unsigned char)*text)) ++text;
    *lon = strtod(text, &end);
    if (end == text) return false;
    while (isspace((unsigned char)*end)) ++end;
    return !*end && isfinite(*lat) && isfinite(*lon) && fabs(*lat) <= 90.0 && fabs(*lon) <= 180.0;
}

flight_portal_result flight_portal_parse(const char *body, size_t length, flight_portal_form *out)
{
    if (!body || !out || length == 0 || length > FLIGHT_PORTAL_BODY_MAX || memchr(body, 0, length))
        return FLIGHT_PORTAL_BAD_FORM;
    memset(out, 0, sizeof *out);
    char loc[96] = "";
    bool have_s = false, have_p = false, have_loc = false;
    for (size_t start = 0; start < length;) {
        const char *field = body + start;
        const char *amp = memchr(field, '&', length - start);
        size_t n = amp ? (size_t)(amp - field) : length - start;
        const char *eq = memchr(field, '=', n);
        if (eq) {
            size_t key = (size_t)(eq - field), vn = n - key - 1;
            const char *value = eq + 1;
            if (key == 1 && field[0] == 's') {
                if (!url_decode(value, vn, out->ssid, sizeof out->ssid)) return FLIGHT_PORTAL_BAD_SSID;
                have_s = true;
            } else if (key == 1 && field[0] == 'p') {
                if (!url_decode(value, vn, out->password, sizeof out->password)) return FLIGHT_PORTAL_BAD_PASSWORD;
                have_p = true;
            } else if (key == 3 && !memcmp(field, "loc", 3)) {
                if (!url_decode(value, vn, loc, sizeof loc)) return FLIGHT_PORTAL_BAD_LOCATION;
                have_loc = true;
            }
        }
        start += n + 1;
    }
    if (!have_s || !have_p || !have_loc) return FLIGHT_PORTAL_BAD_FORM;
    const size_t ssid = strlen(out->ssid), pass = strlen(out->password);
    if (ssid == 0 || ssid > 32) return FLIGHT_PORTAL_BAD_SSID;
    if (pass != 0 && (pass < 8 || pass > 63)) return FLIGHT_PORTAL_BAD_PASSWORD;
    if (!parse_location(loc, &out->latitude, &out->longitude)) return FLIGHT_PORTAL_BAD_LOCATION;
    return FLIGHT_PORTAL_OK;
}

const char *flight_portal_result_text(flight_portal_result result)
{
    switch (result) {
    case FLIGHT_PORTAL_OK: return "Saved";
    case FLIGHT_PORTAL_BAD_SSID: return "Enter the Wi-Fi network name (1 to 32 characters).";
    case FLIGHT_PORTAL_BAD_PASSWORD: return "The Wi-Fi password must be empty (open network) or 8 to 63 characters.";
    case FLIGHT_PORTAL_BAD_LOCATION: return "Enter your home as latitude, longitude, for example 32.2226, -110.9747.";
    default: return "Please fill in every field.";
    }
}

typedef struct { char *out; size_t cap, used; bool overflow; } sink;

static void put(sink *s, const char *text)
{
    size_t n = strlen(text);
    if (s->overflow || s->used + n >= s->cap) { s->overflow = true; return; }
    memcpy(s->out + s->used, text, n);
    s->used += n;
    s->out[s->used] = 0;
}

static void put_escaped(sink *s, const char *text)
{
    for (; text && *text; ++text) {
        char one[2] = {*text, 0};
        switch (*text) {
        case '<': put(s, "&lt;"); break;
        case '>': put(s, "&gt;"); break;
        case '&': put(s, "&amp;"); break;
        case '"': put(s, "&quot;"); break;
        case '\'': put(s, "&#39;"); break;
        default: put(s, one);
        }
    }
}

static const char style[] =
    "<style>body{margin:0;background:#0a1628;color:#d8f3ff;font:17px system-ui,sans-serif}"
    "main{max-width:34rem;margin:0 auto;padding:1.2rem}"
    "h1{color:#22d3ee;font-size:1.15rem;letter-spacing:.15em;font-weight:600;margin:.2rem 0 1rem}"
    "label{display:block;margin:.9rem 0 .3rem;color:#8fb3c4;font-size:.9rem}"
    "input{box-sizing:border-box;width:100%;padding:.7rem;font:inherit;color:#d8f3ff;background:#10233a;"
    "border:1px solid #22d3ee;border-radius:6px}"
    "button{margin-top:1.3rem;width:100%;padding:.8rem;font:inherit;font-weight:600;color:#fff;"
    "background:#0e7490;border:1px solid #22d3ee;border-radius:6px}"
    ".card{border:1px solid #22d3ee;border-radius:8px;padding:1rem 1.1rem;background:#0d1d33}"
    ".hint{font-size:.82rem;color:#8fb3c4;margin:.35rem 0 0}.err{background:#e02424;color:#fff;padding:.6rem;"
    "border-radius:6px;margin-bottom:.8rem}.ok{color:#22d3ee}</style>";

size_t flight_portal_page(char *out, size_t capacity, const char *ap_name, const char *message, bool error)
{
    if (!out || !capacity) return 0;
    sink s = {out, capacity, 0, false};
    out[0] = 0;
    put(&s, "<!doctype html><html lang=en><meta charset=utf-8>"
            "<meta name=viewport content='width=device-width, initial-scale=1'><title>Airspace Personal setup</title>");
    put(&s, style);
    put(&s, "<main><h1>AIRSPACE PERSONAL &middot; SETUP</h1><div class=card>");
    if (message && *message) {
        put(&s, error ? "<div class=err>" : "<div class=ok>");
        put_escaped(&s, message);
        put(&s, "</div>");
    }
    put(&s, "<form method=post action=/save>"
            "<label for=s>Home Wi-Fi network name</label><input id=s name=s maxlength=32 required autocapitalize=off>"
            "<label for=p>Wi-Fi password</label><input id=p name=p type=password maxlength=63 autocomplete=off>"
            "<p class=hint>Leave empty only for an open network.</p>"
            "<label for=loc>Home location (latitude, longitude)</label>"
            "<input id=loc name=loc required inputmode=decimal placeholder='32.2226, -110.9747'>"
            "<p class=hint>In your map app, press and hold your home, then copy the coordinates.</p>"
            "<button>Save and restart</button></form></div>"
            "<p class=hint>Connected to setup network ");
    put_escaped(&s, ap_name ? ap_name : "Airspace-Setup");
    put(&s, ". Settings are stored on the device only.</p></main></html>");
    return s.overflow ? 0 : s.used;
}

size_t flight_portal_done_page(char *out, size_t capacity)
{
    if (!out || !capacity) return 0;
    sink s = {out, capacity, 0, false};
    out[0] = 0;
    put(&s, "<!doctype html><html lang=en><meta charset=utf-8>"
            "<meta name=viewport content='width=device-width, initial-scale=1'><title>Saved</title>");
    put(&s, style);
    put(&s, "<main><h1>AIRSPACE PERSONAL &middot; SETUP</h1><div class=card><p class=ok>Saved.</p>"
            "<p>The display restarts and joins your Wi-Fi. You can reconnect your phone to your usual network.</p>"
            "</div></main></html>");
    return s.overflow ? 0 : s.used;
}

size_t flight_portal_dns_reply(const uint8_t *q, size_t length, uint8_t *out, size_t capacity, const uint8_t ip[4])
{
    if (!q || !out || !ip || length < 12 + 5 || length > 512) return 0;
    if (q[2] & 0x80) return 0;                 /* a response, not a query */
    if (((q[2] >> 3) & 0x0f) != 0) return 0;   /* standard query only */
    if (q[4] != 0 || q[5] != 1) return 0;      /* exactly one question */
    size_t i = 12;
    while (i < length && q[i]) {
        if (q[i] & 0xc0) return 0;             /* no compression in a question */
        if (q[i] > 63) return 0;
        i += (size_t)q[i] + 1;
    }
    if (i >= length || i - 12 > 255) return 0;
    const size_t question_end = i + 1 + 4;     /* zero label + qtype + qclass */
    if (question_end > length) return 0;
    const unsigned qtype = (unsigned)q[i + 1] << 8 | q[i + 2];
    const bool answer = qtype == 1;
    const size_t total = question_end + (answer ? 16 : 0);
    if (total > capacity) return 0;
    memcpy(out, q, question_end);
    out[2] = 0x84 | (q[2] & 0x01);             /* QR, AA, keep RD */
    out[3] = 0x00;                             /* NOERROR, RA clear */
    out[6] = 0; out[7] = answer ? 1 : 0;       /* ANCOUNT */
    out[8] = out[9] = out[10] = out[11] = 0;   /* NSCOUNT, ARCOUNT */
    if (answer) {
        static const uint8_t rr[12] = {0xc0, 0x0c, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4};
        memcpy(out + question_end, rr, sizeof rr);
        memcpy(out + question_end + 12, ip, 4);
    }
    return total;
}
