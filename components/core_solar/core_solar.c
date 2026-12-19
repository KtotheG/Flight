#include "core_solar.h"

#include <math.h>

#define PI_ 3.14159265358979323846
#define D2R (PI_ / 180.0)
#define R2D (180.0 / PI_)

static double clamp(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }

/* NOAA approximate atmospheric refraction, degrees, for true elevation e. */
static double refraction_deg(double e)
{
    if (e > 85.0) return 0.0;
    double te = tan(e * D2R), r;
    if (e > 5.0) {
        r = 58.1 / te - 0.07 / (te * te * te) + 0.000086 / (te * te * te * te * te);
    } else if (e > -0.575) {
        r = 1735.0 + e * (-518.2 + e * (103.4 + e * (-12.79 + e * 0.711)));
    } else {
        r = -20.772 / te;
    }
    return r / 3600.0;
}

bool core_solar_position(double lat, double lon, int64_t t, core_solar_pos_t *out)
{
    if (!out || !isfinite(lat) || !isfinite(lon) || fabs(lat) > 90.0 || fabs(lon) > 180.0) return false;
    if (t < CORE_SOLAR_MIN_UTC || t >= CORE_SOLAR_MAX_UTC) return false;

    double jd = (double)t / 86400.0 + 2440587.5;
    double jc = (jd - 2451545.0) / 36525.0;

    double L0 = fmod(280.46646 + jc * (36000.76983 + jc * 0.0003032), 360.0);
    if (L0 < 0) L0 += 360.0;
    double M = (357.52911 + jc * (35999.05029 - 0.0001537 * jc)) * D2R;
    double ecc = 0.016708634 - jc * (0.000042037 + 0.0000001267 * jc);
    double C = sin(M) * (1.914602 - jc * (0.004817 + 0.000014 * jc)) +
               sin(2 * M) * (0.019993 - 0.000101 * jc) + sin(3 * M) * 0.000289;
    double omega = (125.04 - 1934.136 * jc) * D2R;
    double app_long = (L0 + C - 0.00569 - 0.00478 * sin(omega)) * D2R;
    double obliq_mean = 23.0 + (26.0 + (21.448 - jc * (46.815 + jc * (0.00059 - jc * 0.001813))) / 60.0) / 60.0;
    double obliq = (obliq_mean + 0.00256 * cos(omega)) * D2R;
    double dec = asin(sin(obliq) * sin(app_long));

    double y = tan(obliq / 2.0);
    y *= y;
    double l0 = L0 * D2R;
    double eqt = 4.0 * R2D *
                 (y * sin(2 * l0) - 2 * ecc * sin(M) + 4 * ecc * y * sin(M) * cos(2 * l0) -
                  0.5 * y * y * sin(4 * l0) - 1.25 * ecc * ecc * sin(2 * M));

    /* UTC minutes into the day, exact for negative times too. */
    int64_t day_s = t % 86400;
    if (day_s < 0) day_s += 86400;
    double minutes = (double)day_s / 60.0;
    double tst = fmod(minutes + eqt + 4.0 * lon, 1440.0);
    if (tst < 0) tst += 1440.0;
    double ha = (tst / 4.0 - 180.0) * D2R;

    double sin_e = sin(lat * D2R) * sin(dec) + cos(lat * D2R) * cos(dec) * cos(ha);
    double elev = asin(clamp(sin_e, -1.0, 1.0)) * R2D;

    out->elevation_deg = elev;
    out->apparent_elevation_deg = elev + refraction_deg(elev);
    out->declination_deg = dec * R2D;
    out->equation_of_time_min = eqt;
    return true;
}

core_light_state_t core_solar_classify(double e)
{
    if (!isfinite(e)) return CORE_LIGHT_UNKNOWN;
    if (e >= CORE_SOLAR_DAY_ELEV_DEG) return CORE_LIGHT_DAY;
    if (e >= CORE_SOLAR_CIVIL_ELEV_DEG) return CORE_LIGHT_CIVIL_TWILIGHT;
    if (e >= CORE_SOLAR_NAUTICAL_ELEV_DEG) return CORE_LIGHT_NAUTICAL_TWILIGHT;
    if (e >= CORE_SOLAR_ASTRO_ELEV_DEG) return CORE_LIGHT_ASTRONOMICAL_TWILIGHT;
    return CORE_LIGHT_NIGHT;
}

static double smooth(double x)
{
    x = clamp(x, 0.0, 1.0);
    return x * x * (3.0 - 2.0 * x);
}

core_lighting_t core_solar_lighting(double e)
{
    core_lighting_t l;
    if (!isfinite(e)) {
        l.day = 1.0;
        l.lights = 0.0;
        return l;
    }
    l.day = 0.07 + 0.93 * smooth((e + 12.0) / 18.0);
    l.lights = smooth((-e + 2.0) / 14.0);
    return l;
}

const char *core_light_state_name(core_light_state_t s)
{
    switch (s) {
    case CORE_LIGHT_UNKNOWN: return "unknown";
    case CORE_LIGHT_DAY: return "day";
    case CORE_LIGHT_CIVIL_TWILIGHT: return "civil";
    case CORE_LIGHT_NAUTICAL_TWILIGHT: return "nautical";
    case CORE_LIGHT_ASTRONOMICAL_TWILIGHT: return "astronomical";
    case CORE_LIGHT_NIGHT: return "night";
    }
    return "?";
}

bool core_solar_for_home(const core_loc_t *loc, int64_t utc_s, core_solar_result_t *out)
{
    if (!out) return false;
    out->state = CORE_LIGHT_UNKNOWN;
    out->lighting = (core_lighting_t){ 1.0, 0.0 };
    out->pos = (core_solar_pos_t){ NAN, NAN, NAN, NAN };
    core_geo_t home;
    if (!loc || !core_loc_get_home(loc, &home, NULL)) return false;
    if (utc_s < CORE_SOLAR_MIN_SYNCED_UTC) return false;
    if (!core_solar_position(home.lat, home.lon, utc_s, &out->pos)) return false;
    out->state = core_solar_classify(out->pos.elevation_deg);
    out->lighting = core_solar_lighting(out->pos.elevation_deg);
    return true;
}
