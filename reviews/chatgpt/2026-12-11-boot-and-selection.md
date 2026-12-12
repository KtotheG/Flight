# Boot failure isolation and aircraft selection

## Terminal control experiment

The GitHub job runs ubuntu-24.04 and esp-idf-ci-action v1 with docker run -t.
The local host is Debian 13 x86_64, cgroup quota 2 CPUs and 8 GiB RAM.
Remote cgroup caps were not printed. Both use ESP-IDF 5.4.5 and the ESP-EMU
1.4.0 x86_64 archive whose SHA-256 is
d08a3370075530d305dd60aa6ad032c818e7357fdfcc779c15768d688c76e66a.

Artifacts 16579817783 and 16581571228 reached emulator startup, then TERM
and KILL. Extending the wall watchdog to 90s produced the same failure.
The restored 25s guard with explicit user networking and smaller batches
also failed in job 150381711251. Neither pipes nor closed stdin hung locally.

To reproduce, run the emulator command under GNU timeout from a noninteractive
shell with a controlling PTY. Keep the shell in the foreground with a command
following timeout. The shell remains the terminal foreground group. GNU
timeout gives its child a separate process group. With inherited terminal
stdin the emulator stopped in do_signal_stop. A local signal-only strace
recorded SIGTTIN from the kernel and stopped by SIGTTIN. With the emulator
in the foreground or its stdin redirected to /dev/null, the same binary
completed normally. Changing only stdin in #12 75f3ed9 leaves the UART log,
8s emulator run, 25s watchdog, 5s kill grace and firmware assertions intact.
Use script -qec with a shell invoking boot.sh to repeat the PTY test.

## Combined application

The old traffic label could extend into weather controls. A 230x64 scroll
viewport now bounds details and resets on selection. A production helper
formats callsign or hex, altitude or ground/unknown, position age rounded
up, distance from home when known, squawk and emergency flags. It suppresses
expired data and fails closed on truncation. Current position age is
provider-reported age plus time since receipt. No prediction or live timing
claim. Prior-range and stale status remain visible.

Run host_tests/data/run_tests.sh with CJSON_DIR set to cJSON 1.7.19.
Parser-backed tests cover selection, missing fields, age, expiry and small
buffers. LVGL 9.3.0 SDL touch_workflow uses simulated aircraft. Set
FLIGHT_SIM_DETAIL to a BMP path to inspect the 1024x600 view. Pointer tests
scroll aircraft details, shrink the report, verify scroll reset and then
exercise all five weather tabs and report scrolling. Visually checked that
the fixture's four lines fit above the weather heading.

## Hardware review can start before application sign-off

The pinned 7B BSP 2.0.0 and SKU 32510 no-camera design, installer offsets
and BOM are ready for desk review. Both generated manifests agree with
installer/README.md on filenames, offsets, DIO, 80 MHz and 32 MB. Both
disable format on SD mount failure. The arithmetic in hardware/README.md
is $89.42 or $94.37 with the spare cable before tax and shipping. These
are dated estimates. Verify current availability, total, power lead, card,
board revision, recovery path and clearances independently before purchase.
The passive thermal model's 40 C ambient and 8 W case predicts 62.02 C
bulk air with open vents and 84.44 C blocked. These are estimates, not
safe operating limits. Do not infer thermal acceptance. Require the real
board, power measurement, enclosure checks, recovery and sustained soak.

## Remote confirmation

[Rev3 job 150386582147](https://github.com/KtotheG/Flight/actions/runs/48899503669/job/150386582147)
passed at 75f3ed9. The only functional difference from the preceding failed
job was the stdin redirect. Each fixture took 8s and reported the expected
50.0, 2.5 and 25.0 NM. The combined selection build subsequently passed the
same fixtures locally with script -qec on early and rev3. Local selection
installer SHA-256 values follow.

- Early 9062ec8e7bc7bc29322ba5d224bb93319aefb932be3db1aec93d421a18efd48a
- Rev3 09b1da1c4ee9bd4c82a07519655ac30149693129b90f1f5a1fc0c54c1f9a6a28

## Provider content probe

An HTTP success can carry unusable content. The paired probe now passes the
existing KTUS weather response and Tucson aircraft response through production
parsing, position projection and nearest-aircraft formatting. It records station
freshness, provider clock skew, nearest position age and ring membership without
logging identities. A future-clock test expires the parsed snapshot. This is
synthetic expiry, not a measured outage. Empty responses are distinct from a
positive data observation. IEM remains a transport check. No additional
requests were added. A host sanitizer harness exercised the production probe
function with valid, empty and invalid fixtures for both parsers. The P4 probe
linked with ESP-IDF 5.4.5. Direct local HTTPS attempts returned 403, so use
the exact GitHub job logs to assess live content.
