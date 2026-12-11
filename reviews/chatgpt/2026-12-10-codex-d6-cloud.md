# D6 range and simulator validation

Published Flight cloud environment. Integration baseline `2fd8fc3`; PR #8 base
`c5ac251`; tested D6 code `0eb1fc35c020ddd03e6aac441b1c275072646987`
in [PR #12](https://github.com/KtotheG/Flight/pull/12).

| Command or check | Result |
|---|---|
| `CJSON_DIR=/workspace/flight-tools/cjson bash host_tests/data/run_tests.sh` | Passed data, viewport-bound and ICAO regressions |
| `CJSON_DIR=/workspace/flight-tools/cjson bash host_tests/phone/run_tests.sh` | Passed production phone handler regression |
| `cmake --build build/simulator --parallel 4` and `ctest --test-dir build/simulator --repeat until-fail:25 --output-on-failure` | 25 passes |
| SDL dummy-driver `flight_simulator --test` with synthetic photo and night-lights inputs and all screenshot options | 12 passes, including during firmware build load. Captures were 1024×600 |
| ESP-IDF v5.4.5 `idf.py build` with the documented early and rev3 profiles | Both builds passed in isolated source exports |
| `python3 installer/package.py` for both builds | Both ZIPs passed CRC, flash-offset, payload and SHA-256 verification |
| `bash host_tests/emulator/boot.sh` for `legacy-ui`, `saved-ui`, `invalid-ui` on both builds | Six passes with ESP-EMU v1.4.0. Both variants reported 50.0, 2.5 and 25.0 NM respectively |

The earlier failure reported duplicate weather events in a screenshot-enabled
run. The test now advances its own LVGL clock in fixed increments while
sending SDL pointer events to production callbacks. The failure did not
recur in the runs above. Host scheduling and application behavior remain
separate concerns, and the historical failure was not attributed to a
specific LVGL timer.

The viewport query covers the rendered rectangle on the spherical model.
The ranges of the on-screen Web Mercator rings still vary with bearing and
latitude. Exact-head GitHub CI and independent review are required for
merge. The NVS fixtures exercise boot-time resolution of seeded values.
Interrupted writes, physical display/touch, Wi-Fi, and on-board flashing
were outside this run.

## GitHub rev3 emulator timeout

At `9288b931431b18e6da0a419c08aa0e89cfb5d4d4`, the firmware built,
then the rev3 job stalled after printing `Boot 1/1, fixture legacy-ui`.
GitHub canceled the action after six hours. The log contains no billing
error and does not identify where ESP-EMU stalled.
[GitHub job log](https://github.com/KtotheG/Flight/actions/runs/48643385400/job/149498770980)

The host runner now sends SIGKILL five seconds after its existing 25-second
SIGTERM deadline and retains the emulator output and signal diagnostics. A mock
that ignored SIGTERM reproduced the hang with the original timeout behavior.
With the updated runner, the same mock exited in 30 seconds and the saved log
included both signals and status 137. Two consecutive simulated successful
boots and a mock exit with status 9 also passed.
`bash -n host_tests/emulator/boot.sh` and `git diff --check` passed.
The runner change still needs an exact-head GitHub firmware and emulator run.
