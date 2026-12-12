"""Analyze UART observations using only same-clock differences within a stage."""
import re
import sys
from collections import defaultdict
from pathlib import Path
from statistics import median


def measure(lines):
    events = defaultdict(dict)
    results = defaultdict(list)
    last = {}
    request = None
    for line in lines:
        phase = re.search(r"trial: (OPEN|CONNECTED|HEADERS)\b", line)
        if phase and request is not None:
            stamp = re.search(r"mono_ms=(\d+)", line)
            if stamp:
                events[phase[1]][request] = int(stamp[1])
            continue
        match = re.search(r"trial: (BEGIN|FETCH|PUBLISH|SUBMIT|FRAME) ", line)
        if not match:
            continue
        stage = match[1]
        row = {k: int(v) for k, v in re.findall(r"(\w+)=(-?\d+)", line)}
        if "mono_ms" not in row:
            continue
        if stage != "FRAME":
            key = row["req" if stage in ("BEGIN", "FETCH") else "seq"]
            if stage == "BEGIN":
                request = key
            events[stage][key] = row
            continue
        seq = row["seq"]
        pub = events["PUBLISH"].get(seq)
        submit = events["SUBMIT"].get(seq)
        if not pub or not submit:
            continue
        req = pub["req"]
        fetch = events["FETCH"].get(req)
        start = events["BEGIN"].get(req)
        if not start or not fetch or fetch["status"] != 200:
            continue
        times = [e["mono_ms"] for e in (start, fetch, pub, submit, row)]
        if times != sorted(times):
            raise ValueError("Inconsistent event order")
        for name, a, b in zip(("request", "processing", "ui_wait", "display"), times, times[1:]):
            results[name].append(b - a)
        phases = [events[k].get(req) for k in ("OPEN", "CONNECTED", "HEADERS")]
        if None not in phases and times[0] <= phases[0] <= phases[1] <= phases[2] <= times[1]:
            results["open_including_dns_tcp_tls_write"].append(phases[1] - phases[0])
            results["response_headers"].append(phases[2] - phases[1])
            results["body_and_cleanup"].append(times[1] - phases[2])
        source, position, feed = pub["provider_ms"], pub["position_ms"], pub["feed"]
        if source > 0:
            if feed in last:
                results["provider_snapshot_step"].append(source - last[feed])
            last[feed] = source
            results["provider_to_receipt"].append(fetch["runner_ms"] - source)
            if position > 0:
                results["individual_age_at_provider"].append(source - position)
    return results


if __name__ == "__main__":
    data = measure(Path(sys.argv[1]).read_text(errors="replace").splitlines())
    if not data["request"]:
        sys.exit("No complete request-to-frame event chains")
    for name, values in data.items():
        print(name, len(values), "ms min/median/max", min(values), median(values), max(values))
