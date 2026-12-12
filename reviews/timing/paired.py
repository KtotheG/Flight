"""Read paired ESP log ticks and host UART observations without adjusting source age."""
from collections import defaultdict
from pathlib import Path
import re
from statistics import median
import sys

LINE = re.compile(r'runner_ms=(\d+) mono_ms=(\d+) I \((\d+)\) trial: (BEGIN|FETCH|PUBLISH|SUBMIT|FRAME) (.*)')


def analyze(lines):
    samples = defaultdict(list)
    requests, frames = {}, {}
    last = {}
    clock = None
    for line in lines:
        m = LINE.search(line)
        if not m:
            continue
        utc, host, device = map(int, m.groups()[:3])
        if clock and (host < clock[0] or device < clock[1]):
            raise ValueError("Clock reset or reordered log. Split capture at boot.")
        clock = host, device
        samples["offset"].append(utc-host)
        phase = m[4]
        row = {k: int(v) for k, v in re.findall(r'(\w+)=(-?\d+)', m[5])}
        if phase in ('BEGIN', 'FRAME'):
            if phase in last:
                old_host, old_device = last[phase]
                samples[phase.lower()].append((device-old_device, host-old_host))
            last[phase] = clock
        if phase == 'BEGIN':
            if row['req'] in requests:
                raise ValueError('Repeated request ID')
            requests[row['req']] = [clock]
        elif phase == 'FETCH':
            if row['status'] == 200 and row['req'] in requests:
                requests[row['req']].append(clock)
        elif phase == 'PUBLISH':
            frames[row['seq']] = (requests.get(row['req'], []) + [clock], row['position_ms'])
        elif phase == 'SUBMIT' and row['seq'] in frames:
            frames[row['seq']][0].append(clock)
        elif phase == 'FRAME':
            times, pos = frames.pop(row['seq'], ([], 0))
            if pos > 0:
                samples['age'].append(utc-pos)
            if len(times) != 4:
                samples['unmatched'].append(row['seq'])
                continue
            for label, (h0, d0), (h1, d1) in zip(
                    ('request', 'processing', 'ui_wait', 'display'), times, times[1:] + [clock]):
                samples[label].append((d1-d0, h1-h0))
    if not samples['display'] or not samples['frame']:
        raise ValueError('Insufficient frame evidence')
    return samples


def summarize(data):
    for phase in ('begin','frame','request','processing','ui_wait','display'):
        pairs = data[phase]
        if not pairs:
            continue
        d, h = zip(*pairs)
        print(phase, len(pairs), median(d), median(h), median(y-x for x,y in pairs),
              sum(d), sum(h))
        if phase in ('begin','frame'):
            print('intervals in band (device, host)', *(sum(3000 <= x <= 5000 for x in s) for s in (d,h)))
    print('host UTC offset span', max(data['offset']) - min(data['offset']))
    ages = data['age']
    print('age in band / valid', sum(0 <= x <= 5000 for x in ages), '/', len(ages),
          'negative', sum(x < 0 for x in ages), 'unmatched frames', len(data['unmatched']))


if __name__ == '__main__':
    for source in sys.argv[1:]:
        print(Path(source).name, 'stage count median_device median_host median_excess total_device total_host (ms)')
        summarize(analyze(Path(source).read_text(errors='replace').splitlines()))
