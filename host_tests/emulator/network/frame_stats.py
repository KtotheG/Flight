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
source = [r["source_delta_ms"] for r in rows[1:]]
for name, values in (("flush_gap", gaps), ("age", age), ("source_step", source),
                     ("receipt_to_flush", [r["receipt_to_flush_ms"] for r in rows])):
    print(name, "ms min/median/max", min(values), median(values), max(values))
print("duration_ms", sum(gaps), "skipped", sum(b["seq"] != a["seq"] + 1 for a,b in pairs))
print("intervals_3_to_5s", sum(3000 <= v <= 5000 for v in gaps), "/", len(gaps))
print("age_0_to_5s", sum(0 <= v <= 5000 for v in age), "/", len(age))
print("same_track_source_3_to_5s", sum(3000 <= v <= 5000 for v in source), "/", len(source))
