# Core host tests (Grok track)

Host-only tests for `components/core_location` (permanent home location, drift protection, NVS backend)
and `components/core_solar` (solar elevation + lighting state). No ESP-IDF, no network, no paid services.

```
bash host_tests/core/run_tests.sh              # cmake + ctest, ASan+UBSan, -Wall -Wextra -Werror -pedantic
bash host_tests/core/run_tests.sh --no-sanitize
```

Without cmake the script falls back to four direct `gcc` invocations.

| Test | What it proves |
|---|---|
| `test_location` | codec + CRC, invalid/corrupt/wrong-version/NaN/out-of-range records, setup rules, 10,000 drift fixes with zero storage writes, 0.5 mi boundary (1 micro-degree either side), consecutive-fix relocation, restart, torn writes at every byte cut, uncertain commit, stale writer |
| `test_nvs_backend` | same policy through the ESP-IDF NVS backend against `test/mock/nvs.h`; counts `nvs_set_blob`/`nvs_commit` to prove drift never writes flash |
| `test_solar` | elevation vs Skyfield/JPL DE421 (20+ cases, tol 0.02 deg) and USNO Phoenix rise/set/civil twilight (tol 0.15 deg), classification thresholds, polar day/night, invalid input, saved-home API |
| `test_baseline_compat` | record bytes identical to `baseline/v0.3` "AIR1"; both decoders reject the same bit flips; solar/lighting cross-check |

## Reference data
`reference/gen_solar_reference.py` (Skyfield + JPL DE421) produced the table embedded in `components/core_solar/test/test_solar.c`.
`reference/gen_solar_sweep.py` + `solar_sweep.c` is an optional wider accuracy sweep:

```
pip install skyfield
python3 host_tests/core/reference/gen_solar_sweep.py /tmp/sweep.csv 3000
cmake -S host_tests/core -B build/host-core -DSOLAR_SWEEP_CSV=/tmp/sweep.csv && cmake --build build/host-core && ctest --test-dir build/host-core -R solar_sweep
```

Not covered: ESP-IDF compilation of the components, real NVS/flash behavior, target hardware.
