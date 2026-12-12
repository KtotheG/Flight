"""Summarize the paired trials, keeping boot boundaries and clock domains."""
from collections import defaultdict
import csv
from math import ceil
from statistics import median
import sys

samples = defaultdict(list)
previous = {}
fresh_snapshot_only = repeated = joint = 0
for trial, seq, provider, position, fetch, frame, delta in list(csv.reader(sys.stdin))[1:]:
    seq, provider, position, fetch = map(int, (seq, provider, position, fetch))
    assert 0 < position <= provider
    if trial in previous:
        last_seq, last_provider = previous[trial]
        assert seq > last_seq
        samples['snapshot step'].append(provider - last_provider)
    previous[trial] = seq, provider
    if not frame:
        continue
    frame, delta = int(frame), int(delta)
    assert frame >= fetch
    samples['position age at source'].append(provider - position)
    samples['snapshot age at FETCH'].append(fetch - provider)
    samples['position age at FETCH'].append(fetch - position)
    samples['FETCH to FRAME'].append(frame - fetch)
    samples['snapshot age at FRAME'].append(frame - provider)
    samples['position age at FRAME'].append(frame - position)
    fresh_snapshot_only += frame-provider <= 5000 < frame-position
    repeated += delta == 0
    joint += 3000 <= delta <= 5000 and 0 <= frame-position <= 5000
    if delta != -1:
        samples['same-track step'].append(delta)

print('ms                         N    min    median    p95    max  in band')
for name, values in samples.items():
    values.sort()
    low = 3000 if name.endswith('step') else 0
    print(f'{name:24} {len(values):3} {min(values):6} {median(values):9g} '
          f'{values[ceil(.95*len(values))-1]:6} {max(values):6} '
          f'{sum(low <= x <= 5000 for x in values):8}')
print('Fresh snapshot with older position (>5 s):', fresh_snapshot_only)
print('Same-track repeats:', repeated)
print('Same-track step 3–5 s and position age 0–5 s:', joint)
