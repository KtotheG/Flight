# Aircraft timing on the combined rehearsal

**Freshness remains open.** The same 169 frame intervals produced 164 in band on the ESP clock and two on the runner. Only 68/175 nearest-marker positions reached the runner within five seconds of their provider position timestamp. The samples span six revisions and different runner loads. These totals describe the captures, not a comparative performance ranking.

| Run | Median frame gap ESP / host (ms) | ESP 3–5 s | Host 3–5 s | Age 0–5 s |
|---|---:|---:|---:|---:|
| [b94c6f0](https://github.com/KtotheG/Flight/actions/runs/48912861962) | 4010 / 16478.5 | 13/14 | 0/14 | 0/15 |
| [fd45333](https://github.com/KtotheG/Flight/actions/runs/48915153418) | 4080 / 9793 | 34/35 | 0/35 | 7/36 |
| [1d3c70e](https://github.com/KtotheG/Flight/actions/runs/48916988158) | 4005 / 12688 | 26/26 | 0/26 | 6/27 |
| [90c71f6](https://github.com/KtotheG/Flight/actions/runs/48918853492) | 3960 / 9278 | 28/29 | 1/29 | 14/30 |
| [0832401](https://github.com/KtotheG/Flight/actions/runs/48924697476) | 4030 / 8995 | 34/35 | 0/35 | 21/36 |
| [9cb73e8](https://github.com/KtotheG/Flight/actions/runs/48926303228) | 4030 / 8992.5 | 29/30 | 1/30 | 20/31 |

Run `python3 -B -m unittest -v` and `python3 -B paired.py *.txt` in this directory. The numeric event extracts omit response bodies and identifiers. Their analysis matched the original trial-p4.log in each run. BEGIN and FETCH use request ID. PUBLISH links that ID to the sequence used by SUBMIT and FRAME. Include failed requests in start intervals and retain skipped-frame gaps. Compare monotonic differences for each matched pair, not differences of unrelated medians. Reject clock regressions and analyze separate boots separately.

In 9cb73e8 the same 30 intervals spanned 117.840 simulated seconds and 263.957 host seconds. The excess includes emulator scheduling and UART delivery. ESP ticks measure simulated elapsed time, not CPU time. Request, processing, UI wait and display medians were 360/863, 30/184, 300/623 and 160/382 ms respectively (ESP/host). The ratios vary by stage. Never divide position age or network delay by a global speed factor. Runner UTC minus monotonic time varied by at most 1 ms in every capture. This rules out a large host clock jump but cannot establish provider clock accuracy.

For hardware comparison replay the same saved-home workload, range, enabled layers and feed policy on the target with synchronized UART timestamps. Record the real panel flush and source timestamps independently. Compare the same stages and per-aircraft source steps, count missing or negative ages, and repeat after network recovery. Runner receipt includes logging delay. Simulated clocks cannot certify the 3–5 second gate or actual panel performance.
