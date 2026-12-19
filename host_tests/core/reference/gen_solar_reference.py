#!/usr/bin/env python3
"""Generate solar-elevation reference values from an INDEPENDENT source
(Skyfield + JPL DE421 ephemeris). Geometric topocentric altitude, no refraction.
Output is pasted into test_solar.c (table `k_ref`). Dev-time tool only; the C
tests do not need Python/Skyfield.

  pip install skyfield
  python3 gen_solar_reference.py
"""
from datetime import datetime, timezone
from skyfield.api import load, wgs84

CASES = [
    # name, lat, lon, ISO UTC
    ("Phoenix solar-noon-ish, 2026-12-06 (winter)", 33.4484, -112.0740, "2026-12-06T19:19:00"),
    ("Phoenix 2026-06-21 solstice noon",            33.4484, -112.0740, "2026-06-21T19:30:00"),
    ("Phoenix 2026-03-20 equinox noon",             33.4484, -112.0740, "2026-03-20T19:20:00"),
    ("Phoenix 2026-12-06 civil dusk (local 17:40)", 33.4484, -112.0740, "2026-12-07T00:40:00"),
    ("Phoenix 2026-12-06 nautical (local 18:10)",   33.4484, -112.0740, "2026-12-07T01:10:00"),
    ("Phoenix 2026-12-06 astronomical (local 18:40)",33.4484, -112.0740, "2026-12-07T01:40:00"),
    ("Phoenix 2026-12-06 midnight local",           33.4484, -112.0740, "2026-12-07T07:00:00"),
    ("Phoenix 2026-12-06 dawn civil (local 06:55)", 33.4484, -112.0740, "2026-12-06T13:55:00"),
    ("Phoenix 2027-01-15 morning (local 09:00)",    33.4484, -112.0740, "2027-01-15T16:00:00"),
    ("Phoenix 2026-09-22 equinox sunset-ish",       33.4484, -112.0740, "2026-09-23T01:30:00"),
    ("Equator/Greenwich 2026-03-20 noon",            0.0,      0.0,    "2026-03-20T12:00:00"),
    ("Sydney 2026-12-21 noon-ish",                 -33.8688, 151.2093, "2026-12-21T01:50:00"),
    ("Tromso 2026-12-21 polar night noon",          69.6492,  18.9553, "2026-12-21T10:30:00"),
    ("Tromso 2026-06-21 midnight sun",              69.6492,  18.9553, "2026-06-21T22:30:00"),
    ("Reykjavik 2026-06-21 local midnight",         64.1466, -21.9426, "2026-06-22T00:00:00"),
    ("Anchorage 2027-01-10 midday",                 61.2181, -149.9003,"2027-01-10T21:30:00"),
    ("Date-line east Fiji 2026-12-06 noon-ish",    -17.7134, 178.0650, "2026-12-06T00:00:00"),
    ("Honolulu 2030-07-04 noon",                    21.3069, -157.8583,"2030-07-04T22:30:00"),
    ("Phoenix 2050-06-21 noon",                     33.4484, -112.0740,"2050-06-21T19:30:00"),
    ("Greenwich 1969-07-20 midday (pre-epoch time)", 51.4779, -0.0015, "1969-07-20T12:00:00"),
    ("Phoenix 1925-06-21 noon (pre-1970)",          33.4484, -112.0740,"1925-06-21T19:30:00"),
    ("Phoenix 2052-12-21 noon",                     33.4484, -112.0740,"2052-12-21T19:20:00"),
]

ts = load.timescale()
eph = load("de421.bsp")
earth, sun = eph["earth"], eph["sun"]
print("// name | lat | lon | unix | geometric elevation (deg, DE421)")
for name, lat, lon, iso in CASES:
    dt = datetime.fromisoformat(iso).replace(tzinfo=timezone.utc)
    t = ts.from_datetime(dt)
    obs = earth + wgs84.latlon(lat, lon)
    alt, az, _ = obs.at(t).observe(sun).apparent().altaz()  # no refraction arg => geometric
    print(f'    {{"{name}", {lat}, {lon}, {int(dt.timestamp())}LL, {alt.degrees:.4f}}},')
