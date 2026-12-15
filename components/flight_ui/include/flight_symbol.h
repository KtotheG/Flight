#ifndef FLIGHT_SYMBOL_H
#define FLIGHT_SYMBOL_H
/* Aircraft symbol and alert helpers. Header-only, no LVGL or ESP-IDF, so the UI,
 * the application and host tests share one definition. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef enum {
    FLIGHT_SYMBOL_UNKNOWN, FLIGHT_SYMBOL_LIGHT, FLIGHT_SYMBOL_LARGE, FLIGHT_SYMBOL_HEAVY,
    FLIGHT_SYMBOL_FIGHTER, FLIGHT_SYMBOL_ROTOR, FLIGHT_SYMBOL_GLIDER, FLIGHT_SYMBOL_UAV,
    FLIGHT_SYMBOL_GROUND, FLIGHT_SYMBOL_OBSTACLE, FLIGHT_SYMBOL_COUNT
} flight_symbol;

/* ADS-B emitter category ("A0".."D7") to symbol. Unknown or absent keeps the
 * original airliner silhouette (FLIGHT_SYMBOL_UNKNOWN). */
static inline flight_symbol flight_symbol_for_category(const char *c)
{
    if (!c || !c[0] || !c[1] || c[2] || c[1] < '0' || c[1] > '7') return FLIGHT_SYMBOL_UNKNOWN;
    const int n = c[1] - '0';
    switch (c[0]) {
    case 'A':
        if (n == 1 || n == 2) return FLIGHT_SYMBOL_LIGHT;
        if (n == 0 || n == 3 || n == 4) return FLIGHT_SYMBOL_LARGE;
        if (n == 5) return FLIGHT_SYMBOL_HEAVY;
        if (n == 6) return FLIGHT_SYMBOL_FIGHTER;
        return FLIGHT_SYMBOL_ROTOR;
    case 'B':
        if (n >= 1 && n <= 4) return FLIGHT_SYMBOL_GLIDER;
        if (n == 6) return FLIGHT_SYMBOL_UAV;
        if (n == 7) return FLIGHT_SYMBOL_OBSTACLE;
        return FLIGHT_SYMBOL_UNKNOWN;
    case 'C':
        if (n <= 2) return FLIGHT_SYMBOL_GROUND;
        if (n == 3 || n == 4) return FLIGHT_SYMBOL_OBSTACLE;
        return FLIGHT_SYMBOL_UNKNOWN;
    default:
        return FLIGHT_SYMBOL_UNKNOWN;
    }
}

static inline const char *flight_symbol_name(flight_symbol s)
{
    static const char *const names[FLIGHT_SYMBOL_COUNT] = {
        "Unknown type", "Light (A1-A2)", "Large (A0, A3-A4)", "Heavy (A5)", "Fighter / high perf (A6)",
        "Rotorcraft (A7)", "Glider / balloon (B1-B4)", "UAV / drone (B6)", "Ground vehicle (C0-C2)",
        "Obstruction / space (C3-C4, B7)"
    };
    return (unsigned)s < FLIGHT_SYMBOL_COUNT ? names[s] : names[0];
}

/* 7500 hijack, 7600 radio failure, 7700 general emergency. */
static inline const char *flight_squawk_emergency(const char *squawk)
{
    if (!squawk) return NULL;
    if (!strcmp(squawk, "7500")) return "HIJACK";
    if (!strcmp(squawk, "7600")) return "RADIO FAILURE";
    if (!strcmp(squawk, "7700")) return "EMERGENCY";
    return NULL;
}

/* Visual alerts (no speaker). Bounded memory: FLIGHT_ALERT_SEEN hex IDs. */
#define FLIGHT_ALERT_SEEN 128
#define FLIGHT_ALERT_NEW_SHOW_S 10
enum { FLIGHT_ALERTS_NEW = 1, FLIGHT_ALERTS_EMERGENCY = 2, FLIGHT_ALERTS_DEFAULT = 3 };

typedef struct {
    const char *hex;      /* six characters */
    const char *label;    /* callsign or hex */
    const char *squawk;   /* "" when unknown */
    bool emergency_flag;  /* provider emergency field set and not "none" */
    bool eligible;        /* flight_aircraft_alert_eligible(): fresh position only */
} flight_alert_input;

typedef struct {
    char seen[FLIGHT_ALERT_SEEN][7];
    unsigned next, used;
    bool primed;
    int64_t new_until;
    char new_text[40];
    char new_hex[7];      /* aircraft that raised new_text; the notice ends when it is no longer fresh */
} flight_alert_state;

static inline bool flight_alert_seen(flight_alert_state *s, const char *hex, bool remember)
{
    for (unsigned i = 0; i < s->used; ++i)
        if (!strcmp(s->seen[i], hex)) return true;
    if (remember) {
        snprintf(s->seen[s->next], sizeof s->seen[0], "%.6s", hex);
        s->next = (s->next + 1) % FLIGHT_ALERT_SEEN;
        if (s->used < FLIGHT_ALERT_SEEN) ++s->used;
    }
    return false;
}

/* Returns the banner text for this frame, or NULL. *emergency tells the UI to
 * draw it red. The first scan after boot primes the seen list silently so a
 * restart does not flood "new aircraft" notices. Emergencies win. */
static inline const char *flight_alert_scan(flight_alert_state *s, const flight_alert_input *in,
                                            size_t count, int64_t now, char *out, size_t cap,
                                            bool *emergency, unsigned enabled)
{
    *emergency = false;
    const char *result = NULL;
    bool new_still_fresh = false;
    for (size_t i = 0; i < count; ++i) {
        const flight_alert_input *a = &in[i];
        if (!a->hex || strlen(a->hex) != 6) continue;
        const char *code = flight_squawk_emergency(a->squawk);
        if ((enabled & FLIGHT_ALERTS_EMERGENCY) && a->eligible && (code || a->emergency_flag) && !*emergency) {
            snprintf(out, cap, "%s  %s  SQUAWK %s", code ? code : "EMERGENCY",
                     a->label ? a->label : a->hex, a->squawk && a->squawk[0] ? a->squawk : "----");
            *emergency = true;
            result = out;
        }
        if (!flight_alert_seen(s, a->hex, a->eligible) && a->eligible && s->primed) {
            snprintf(s->new_text, sizeof s->new_text, "NEW AIRCRAFT  %.16s", a->label ? a->label : a->hex);
            s->new_until = now + FLIGHT_ALERT_NEW_SHOW_S;
            snprintf(s->new_hex, sizeof s->new_hex, "%.6s", a->hex);
        }
        if (a->eligible && !strcmp(a->hex, s->new_hex)) new_still_fresh = true;
    }
    s->primed = true;
    if (result) return result;
    /* A disabled or stale-source notice never masks, and an emergency never hides, the other kind. */
    if (!new_still_fresh) s->new_until = 0;
    if ((enabled & FLIGHT_ALERTS_NEW) && s->new_text[0] && now < s->new_until) {
        snprintf(out, cap, "%s", s->new_text);
        return out;
    }
    return NULL;
}
#endif
