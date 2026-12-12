"""Replay archived timestamp pairs with artificial marker geometry and identities."""
import csv
import json
from math import ceil
from pathlib import Path
from statistics import median
import subprocess

root = Path(__file__).resolve().parents[2]
with (root / 'reviews/aircraft/paired.csv').open() as fh:
    pairs = [(int(r['provider']), int(r['position'])) for r in csv.DictReader(fh)
             if r['frame_utc']]


def fixture(provider, position):
    rows = [dict(hex='000000', lat=33.4484, lon=-112.074,
                 seen_pos=(provider-position)/1000)]
    for i in range(1, 64):
        rows.append(dict(hex=f'{i:06x}', lat=33.4484 + (i//9-3)*.06,
                         lon=-112.074 + (i%9-4)*.06 + .01, seen_pos=1))
    return json.dumps(dict(now=provider, ac=rows)) + '\n'


result = subprocess.run(['bash', 'host_tests/aircraft/run.sh', '--replay'], cwd=root,
                        input=''.join(fixture(*p) for p in pairs),
                        text=True, capture_output=True)
if result.returncode:
    raise SystemExit(result.stderr or result.returncode)
rows = [tuple(map(int, line.split()[1:])) for line in result.stdout.splitlines()
        if line.startswith('T ')]
assert [r[:2] for r in rows] == pairs
assert all(r[2] == 64 and 0 <= r[3] <= r[4] for r in rows)
print(len(rows), 'timestamp pairs verified with 64 marker draws each')
for index, stage in [(3, 'parser'), (4, 'parser through SDL final flush')]:
    values = sorted(r[index] for r in rows)
    print(stage, 'ms (min median p95 max)', min(values), median(values),
          values[ceil(len(values)*.95)-1], max(values))
