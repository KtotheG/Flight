"""Summarize P4 LVGL flushes. A successful run alone cannot close the freshness gate."""
import re
import sys
from pathlib import Path
from statistics import median

rows = []
fetches = 0
for line in Path(sys.argv[1]).read_text(errors="replace").splitlines():
    if "trial: FETCH " in line:
        fetches += 1
    if "trial: FRAME " in line:
        rows.append({k: int(v) for k, v in re.findall(r"(\w+)=(-?\d+)", line)})
        print(line)
print("FETCHES", fetches, "FRAMES", len(rows))
if len(rows) < 2:
    sys.exit("Insufficient rendered samples")
pairs = list(zip(rows, rows[1:]))
gaps = [b["utc"] - a["utc"] for a, b in pairs]
age = [r["age_ms"] for r in rows]
source = [r["source_delta_ms"] for r in rows[1:] if r["source_delta_ms"] != -1]
for name, values in (("flush_gap", gaps), ("age", age), ("source_step", source),
                     ("receipt_to_flush", [r["receipt_to_flush_ms"] for r in rows])):
    if values:
        print(name, "ms min/median/max", min(values), median(values), max(values))
    else:
        print(name, "unavailable")
print("duration_ms", sum(gaps), "skipped", sum(b["seq"] != a["seq"] + 1 for a,b in pairs))
print("intervals_3_to_5s", sum(3000 <= v <= 5000 for v in gaps), "/", len(gaps))
print("age_0_to_5s", sum(0 <= v <= 5000 for v in age), "/", len(age))
print("same_track_source_3_to_5s", sum(3000 <= v <= 5000 for v in source), "/", len(source))
print("unmatched_source_intervals", len(gaps) - len(source))
if all("mono_ms" in r and "runner_ms" in r for r in rows):
    wall = [b["mono_ms"] - a["mono_ms"] for a, b in pairs]
    observed = [r["runner_ms"] - r["utc"] + r["age_ms"] for r in rows if r["age_ms"] != -1]
    print("runner_gap ms min/median/max", min(wall), median(wall), max(wall))
    print("runner_intervals_3_to_5s", sum(3000 <= v <= 5000 for v in wall), "/", len(wall))
    if observed:
        print("source_to_uart ms min/median/max", min(observed), median(observed), max(observed))
        print("source_to_uart_0_to_5s", sum(0 <= v <= 5000 for v in observed), "/", len(observed))
