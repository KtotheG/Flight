# Paired application frame measurement

Run frame_trial.sh with a C6 slave build and an existing output directory.
Source ESP-IDF 5.4.5 first and set ESP_EMU to ESP-EMU 1.4.0. The paired network
test runs this after its original checks when the CI IDF is installed.
It builds a clean rev3 copy at HEAD with FLIGHT_FRAME_TRIAL=ON. A prepared
trial build can also be specified using FLIGHT_TRIAL_BUILD. Never flash
this test build. It connects to the simulator's fixed public fixture AP.
Normal firmware has neither test provisioning nor measurement hooks.

The saved home is the public JFK fixture. No SD card or user credentials
are required. The application uses its normal quota, backoff, transport,
parser, publication and LVGL screen. After a new snapshot the nearest
visible primary marker must actually receive its draw event and the final
display flush callback must return. No physical panel output is inferred.
Only the nearest record is monitored. A missing, hidden or offscreen first
marker is not counted. Sequence gaps must be investigated.

Read trial-p4.log and the frame_stats.py summary together. Device UTC is
set by SNTP. Position age is that clock at flush minus the provider position
timestamp, so provider skew and simulated clock drift matter. Missing time
is reported as -1. Same-track source steps exclude identity changes (also
-1). Repeated timestamps count as zero advance. An HTTP response, a new
snapshot and a changed source position are distinct. A run with fewer
than two frames fails. The summary is diagnostic and cannot certify
sustained 3–5 second freshness or replace the hardware soak.

The UART reader stamps each event before the harness replays logs.
Runner gaps use monotonic time. Source-to-UART age is the runner UTC
at line receipt minus the original provider position timestamp. This
includes serial and pipe delays and depends on runner/provider clock
agreement. Check for buffered bursts. Compare against device time and
never interpret simulated seconds as wall seconds without calibration.
Exclude -1 identity changes from the same-track denominator.

The host comparison skips HTTP errors and waits 335 s after transport failures.
It issues at most six
requests to each existing public source at least five seconds apart.
A failure ends that provider sample. No redirects or retries. Do not
run on an exhausted or cooling-down IP. Compare warm and cold host
connections separately. This is an independent set of observations at
the same public airport, not simultaneous aircraft or a panel test.
OPEN to CONNECTED includes DNS, TCP, TLS and sending the request.
HEADERS to FETCH includes response reading and cleanup.

The frame-only clean build enables IDF dynamic TLS record buffers.
Check CONFIG_MBEDTLS_DYNAMIC_BUFFER in a supplied build before comparing.
TLS allocations stay internal. Check RAIN_HEAP, RAIN_HTTP, RAIN_RESULT
and RAIN_FLUSH in order. The low watermark covers the entire boot.
A successful fetch alone does not establish that a tile reached LVGL.
Check the underlying certificate and allocation logs on HTTP status zero.

Compare device_begin_gap with runner_begin_gap across all consecutive
request starts, including failed requests. The former is based on ESP log
ticks and the latter on the receiving process monotonic clock. Missing
ticks or non-increasing device time break the pair. runner_minus_device_gap
includes transport jitter. Host age_0_5 counts receipt ages in [0,5000] ms
among tracks with usable positions and seen_pos in [0,60] seconds.
Future positions are counted separately. p95_age uses nearest rank.
