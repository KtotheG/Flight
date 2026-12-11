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
