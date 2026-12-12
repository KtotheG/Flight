#!/usr/bin/env python3
"""Write a CSV sweep (lat,lon,unix,elevation) from Skyfield/DE421 for solar_sweep.c.
usage: gen_solar_sweep.py out.csv [N=2000]   (deterministic: fixed seed, 2024..2052, |lat|<=85)"""
import random, sys
from datetime import datetime, timezone
from skyfield.api import load, wgs84
out = sys.argv[1]; n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
rnd = random.Random(20261206)
ts = load.timescale(); eph = load("de421.bsp"); earth, sun = eph["earth"], eph["sun"]
t0 = datetime(2024, 1, 1, tzinfo=timezone.utc).timestamp(); t1 = datetime(2052, 12, 31, tzinfo=timezone.utc).timestamp()
with open(out, "w") as f:
    for _ in range(n):
        lat = rnd.uniform(-85, 85); lon = rnd.uniform(-180, 180); t = int(rnd.uniform(t0, t1))
        dt = datetime.fromtimestamp(t, tz=timezone.utc)
        alt, _, _ = (earth + wgs84.latlon(lat, lon)).at(ts.from_datetime(dt)).observe(sun).apparent().altaz()
        f.write(f"{lat:.6f},{lon:.6f},{t},{alt.degrees:.5f}\n")
