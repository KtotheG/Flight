"""Per-frame sensitivity only. No emulator speed scaling or polling changes."""
from pathlib import Path
from statistics import median
from itertools import groupby
import csv, sys
reviews = Path(sys.argv[1])/'reviews'
sys.path.insert(0, str(reviews/'timing'))
from paired import analyze
with (reviews/'aircraft'/'paired.csv').open() as f:
    rows = [row for row in csv.DictReader(f) if row['frame_utc']]
host = [list(map(int,row.split()[1:])) for row in Path('host.txt').read_text().splitlines() if row.startswith('T ')]
assert len(rows)==len(host)==175
measurements=[]
for trial, grouped in groupby(rows,lambda r:r['trial']):
    sample=analyze((reviews/'timing'/f'{trial}.txt').read_text().splitlines())
    group=list(grouped)
    assert not sample['unmatched'] and len(sample['ui_wait'])==len(group)
    for i,r in enumerate(group):
        provider,pos,fetch,frame,delta=[int(r[k]) for k in ('provider','position','fetch_utc','frame_utc','same_track_delta')]
        age=frame-pos
        assert age==sample['age'][i]
        assert abs(sum(sample[stage][i][1] for stage in ('processing','ui_wait','display'))-(frame-fetch))<=1
        hp,ht,markers,parser,cost=host[len(measurements)]
        assert (hp,ht,markers)==(provider,pos,64) and 0<=parser<=cost
        wait=sample['ui_wait'][i][1]
        measurements.append((trial,delta,dict(observed=age,half_wait=age-wait//2,no_wait=age-wait,host_replay=fetch-pos+cost,no_delay=fetch-pos,source=provider-pos)))
print("scenario   median_ms <=5s both_step_and_age longest_fresh_streak")
for scenario in measurements[0][-1]:
    ages=[m[scenario] for _,_,m in measurements]
    longest=0
    for _,group in groupby(measurements,lambda item:item[0]):
        streak=0
        for _,_,m in group:
            streak=streak+1 if 0<=m[scenario]<=5000 else 0
            longest=max(longest,streak)
    print(scenario, median(ages),sum(0<=x<=5000 for x in ages),sum(3000<=d<=5000 and 0<=m[scenario]<=5000 for _,d,m in measurements),longest)
print('scenario counts per trial')
for trial,group in groupby(measurements,lambda item:item[0]):
    subset=list(group)
    print(trial,len(subset),*[sum(0<=m[s]<=5000 for _,_,m in subset) for s in subset[0][-1]])
