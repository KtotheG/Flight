"""Small host-side comparison at JFK. Log aggregates only. No retries or redirects."""
import http.client
import json
import math
import statistics
import time

SOURCES = (
    ("opendata.adsb.fi", "/api/v3/lat/40.64130/lon/-73.77810/dist/25"),
    ("api.adsb.lol", "/v2/point/40.64130/-73.77810/25"),
)


def snapshot(data):
    value = data["now"]
    if isinstance(value, bool) or not isinstance(value, (float, int)) or not math.isfinite(value):
        raise ValueError("Missing provider timestamp")
    stamp = round(value * 1000 if value < 1e11 else value)
    if not 1e12 <= stamp < 1e14:
        raise ValueError("Invalid epoch")
    positions = {}
    for ac in data["ac"]:
        age = ac.get("seen_pos")
        if (not isinstance(age, bool) and isinstance(age, (int, float)) and math.isfinite(age) and 0 <= age <= 60
                and ac.get("hex") and ac.get("lat") is not None and ac.get("lon") is not None):
            positions[ac["hex"]] = stamp - round(age * 1000)
    return stamp, positions


def age_summary(received, positions):
    ages = sorted(received - p for p in positions.values())
    return (statistics.median(ages) if ages else None,
            ages[math.ceil(.95 * len(ages)) - 1] if ages else None,
            sum(0 <= age <= 5000 for age in ages),
            sum(age < 0 for age in ages))


def compare(host, path):
    previous, last, started = {}, None, None
    conn = http.client.HTTPSConnection(host, timeout=7)
    try:
        for index in range(6):
            if started is not None:
                time.sleep(max(0, started + 5 - time.monotonic()))
            started = time.monotonic()
            cold = conn.sock is None
            conn.request("GET", path, headers={"User-Agent": "AirspacePersonal/0.4"})
            response = conn.getresponse()
            if response.status != 200:
                print(host, "stop", response.status)
                return
            body = response.read(262145)
            received = time.time_ns() // 1000000
            elapsed = round((time.monotonic() - started) * 1000)
            if len(body) > 262144:
                raise ValueError("Oversize")
            stamp, positions = snapshot(json.loads(body))
            middle, tail, fresh, future = age_summary(received, positions)
            changes = [positions[k] - previous[k] for k in positions.keys() & previous.keys()]
            print("BENCH", host, index, "cold", cold, "http_ms", elapsed,
                  "snapshot_step", stamp - last if last else None,
                  "receipt_lag", received - stamp, "tracks", len(positions),
                  "median_age", middle, "p95_age", tail, "age_0_5", fresh, "future", future,
                  "matched", len(changes), "steps_3_5", sum(3000 <= d <= 5000 for d in changes))
            previous, last = positions, stamp
    except (OSError, http.client.HTTPException, ValueError, TypeError, KeyError, AttributeError) as error:
        print(host, "stop", type(error).__name__)
    finally:
        conn.close()


if __name__ == "__main__":
    print("Sources https://adsb.fi and https://www.adsb.lol (ODbL 1.0)")
    for source in SOURCES:
        compare(*source)
