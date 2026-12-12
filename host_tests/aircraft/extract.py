"""Reduce paired, single-boot UART trials to numeric timing evidence only."""
import csv
from pathlib import Path
import re
import sys

columns = 'trial seq provider position fetch_utc frame_utc same_track_delta'.split()
pattern = re.compile(r'runner_ms=(\d+) mono_ms=(\d+).*trial: (FETCH|PUBLISH|FRAME) (.*)')


def extract(trial, lines):
    fetch, published = {}, {}
    prior = None
    for line in lines:
        match = pattern.search(line)
        if not match:
            continue
        utc, mono = map(int, match.groups()[:2])
        row = {k: int(v) for k, v in re.findall(r'(\w+)=(-?\d+)', match[4])}
        if match[3] == 'FETCH':
            assert row['status'] == 200 and row['req'] not in fetch
            fetch[row['req']] = utc
        elif match[3] == 'PUBLISH':
            seq = row['seq']
            assert row['feed'] == 0 and seq not in published
            published[seq] = [trial, seq, row['provider_ms'], row['position_ms'],
                              fetch.pop(row['req']), '', '']
        else:
            item = published[row['seq']]
            assert not item[5] and row['utc'] - row['age_ms'] == item[3]
            step = row['source_delta_ms']
            if step != -1:
                assert prior is not None and item[3] - prior == step
            item[5:] = [utc, step]
            prior = item[3]
    return published.values()


if __name__ == '__main__':
    writer = csv.writer(sys.stdout, lineterminator='\n')
    writer.writerow(columns)
    for arg in sys.argv[1:]:
        trial, path = arg.split('=', 1)
        writer.writerows(extract(trial, Path(path).read_text(errors='replace').splitlines()))
