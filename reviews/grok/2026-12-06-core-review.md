# Core location + solar review — 2026-12-06

Independent review of `grok/core` (`components/core_location`, `components/core_solar`, `host_tests/core`). Fixes are on `cursor/core-review-3aee`, opened against `grok/core`. Nothing was merged. No hardware, no flash, no paid services.

## Done

### Host tests

`bash host_tests/core/run_tests.sh` on the unmodified tree failed to link. `cc` is Ubuntu clang 18.1.3, and the ASan runtime was not installed:

```
/usr/bin/ld: cannot find /usr/lib/llvm-18/lib/clang/18/lib/linux/libclang_rt.asan_static-x86_64.a
/usr/bin/ld: cannot find /usr/lib/llvm-18/lib/clang/18/lib/linux/libclang_rt.asan-x86_64.a
```

`CC=gcc bash host_tests/core/run_tests.sh` (gcc 13.3.0, ASan+UBSan, `-Wall -Wextra -Werror -pedantic`) on that same tree:

```
core_location:     24 tests,  2959 checks, 0 failed
core_location_nvs:  7 tests,    71 checks, 0 failed
core_solar:        11 tests, 17319 checks, 0 failed
baseline_compat:    4 tests, 10516 checks, 0 failed
100% tests passed, 0 tests failed out of 4
```

After `libclang-rt-18-dev` was installed in this environment (not a repo change) and the streak fix plus the new tests were in place, both of these passed with the same counts:

- `bash host_tests/core/run_tests.sh` (clang 18.1.3, ASan+UBSan)
- `CC=gcc CXX=g++ bash host_tests/core/run_tests.sh` (gcc 13.3.0, ASan+UBSan)

```
core_location:     29 tests,  3157 checks, 0 failed
core_location_nvs:  7 tests,    71 checks, 0 failed
core_solar:        12 tests, 23088 checks, 0 failed
baseline_compat:    4 tests, 10516 checks, 0 failed
100% tests passed, 0 tests failed out of 4
```

`build/host-core/test_solar` printed `equator equinox-day min geometric elevation = -89.7391 deg (1440 samples)`.

Dropping `loc->streak = 0` from the same-position path and rebuilding `test_location` made `test_explicit_reaffirm_cancels_pending_streak` fail (4 checks, exit 1). The line was put back; the suite above is the restored tree.

### ESP-IDF esp32p4

Throwaway project `/tmp/idf-core-check` (not committed). `EXTRA_COMPONENT_DIRS=/workspace/components`. `main` calls `core_loc_nvs_open` and `core_solar_position`.

```
git clone --depth 1 --branch v5.4.2 https://github.com/espressif/esp-idf.git /tmp/esp-idf
cd /tmp/esp-idf && ./install.sh esp32p4
. ./export.sh
idf.py set-target esp32p4
idf.py build
```

`git -C /tmp/esp-idf describe --tags` → `v5.4.2`. Compiler: `riscv32-esp-elf-gcc (crosstool-NG esp-14.2.0_20241119) 14.2.0`. CMake registered both components. Ninja compiled `core_location.c`, `core_location_nvs.c`, and `core_solar.c`, linked `libcore_location.a` and `libcore_solar.a`, and produced `core_check.elf` / `core_check.bin`. Log ended `EXIT:0`. No `warning:` lines in that log. Not flashed and not run.

`sizeof(core_loc_t)` measured as 72 on x86-64 (host gcc) and 64 on the rv32 ILP32 ABI (`char core_loc_t_bytes[sizeof(core_loc_t)]`, `readelf -s` size 64).

## Findings (by severity)

1. **Medium, fixed.** `core_loc_relocate_explicit` returned `CORE_FIX_UNCHANGED` for the same micro-degree point and left the passive streak untouched. `commit_home` already clears that streak on a real write, so a 1 µ° explicit move cancelled a pending relocation and a 0 µ° reaffirmation did not. Two far fixes, an explicit reaffirm of the saved home, and one more far fix then relocated. Same-position confirmation now sets `streak` to 0 and still does not write. Covered by `test_explicit_reaffirm_cancels_pending_streak`.

2. **Low, tests added, logic left as it was.** Dateline and polar drift were untested. Haversine already treats them as short distances, and the new tests lock that:
   - `(0, 179.999)` vs `(0, -179.999)` stays under 804.672 m and does not write; `(0, 180)` vs `(0, -180)` does not write either.
   - A real crossing, `(0, 179)` → `(0, -179)`, relocates on the third fix. Alternating `(0, 179.9997)` and `(0, -179.9997)` (about 67 m apart, both far from lon 0) is one cluster and relocates.
   - `(90, 0)` vs `(90, 90)` does not write. `(89.999, 0)` vs `(89.999, 180)` is under the threshold (about 222 m) and does not write. `(89.99, 30°)` does not write; `(89.99, 50°)` and a 0.01° northward step do relocate after three fixes.
   - Python, using `PI = 3.14159265358979323846` and `R = 6371008.8`, gives about `1.6e-9` m between lon ±180 and about `5.5e-10` m between two longitudes at lat 90. That residual is under the strict `>` threshold, so it does not write. The tests allow `< 1e-6` m.

3. **Low, test added, behavior unchanged.** A failed passive commit already clears the streak, so a stuck `write()` is attempted every third far fix rather than on every sample. `test_failed_passive_relocation_does_not_retry_every_fix` locks that, including a later success once the fault is cleared and `core_loc_reload` drops `needs_reload`.

4. **Checked, no code change.** Solar apparent elevation stayed finite across that equator day, including refraction in `(-0.1°, 1.5°)`, and lon ±180 matched within `1e-9°`. The series' deepest sample was −89.7391°, not exactly −90°. Python `math.tan(-90 * PI/180)` with the same `PI` constant was finite (about `-1.6e16`), so the NOAA `-20.772/tan` branch does not overflow at that representable angle on this libm. Geometric elevation still matches the embedded Skyfield table within 0.02° and baseline `air_solar_elevation` with max abs difference 0.000000° over the existing 5000-case cross-check. Lighting curves stayed bit-identical to baseline.

5. **Checked against ESP-IDF v5.4.2 sources, not executed on flash.** Fetched `components/nvs_flash/src/nvs_handle_simple.cpp` and `nvs_api.cpp` from tag `v5.4.2`. `NVSHandleSimple::commit()` returns `ESP_OK` with the comment that it is a no-op until an intermediate cache exists. `nvs_set_blob` writes immediately through `Storage::writeItem` → `mPartition->write`. `nvs.h` still says storage is updated at `nvs_commit`, and it documents `ESP_ERR_NVS_REMOVE_FAILED` as "the value was written however, and update will be finished after re-initialization of nvs". The backend already calls `nvs_commit` after `nvs_set_blob`. The core treats any `write()` failure as uncertain and reloads before the next decision (`test_uncertain_commit_is_reloaded_before_next_decision`, `fail_commit == 2`). That matches a set that returns an error after the new blob is already visible. I did not add a handle reopen: this IDF version has no dirty commit cache to drop, and I have no flash run of `ESP_ERR_NVS_REMOVE_FAILED`.

6. **Contract, not changed.** A first setup whose inactive slot is missing and whose written slot is a torn 24-byte image boots `CORE_BOOT_CORRUPT` and refuses another setup. That is the existing "only EMPTY authorizes setup" rule (already tested as one corrupt slot plus one missing slot). On v5.4.2, `Page::writeEntry` programs the payload before the WRITTEN state bits, so a power cut mid-entry should leave the key absent. That recovery was not run on a partition.

Records stay byte-compatible with `baseline/v0.3` (`test_baseline_compat` still 0 failed). Explicit relocation between the lon `180` and lon `-180` encodings can still write once, because the stored microdegrees differ; passive observation of one while the other is saved does not.

## Blocked

- No board, no flash, no power-cut on a real NVS partition. The esp32p4 result is a host cross-compile and link only.
- `ESP_ERR_NVS_REMOVE_FAILED` and page-CRC recovery were read from the v5.4.2 sources, not observed on device.
- CI workflows were left alone.

## Next

- Keep the host suite (`bash host_tests/core/run_tests.sh`) in the integration-lead CI when that track is open. This image needed `libclang-rt-18-dev` for the default `cc` (clang); `CC=gcc` linked without it.
- On a board or a flash-backed NVS emulator, cut power during `nvs_set_blob` of both the first setup and a later relocation and confirm the previous home (or a still-empty install) comes back.
- UI still must offer setup only on `CORE_BOOT_EMPTY`, retry on `CORE_BOOT_ERROR`, and require an explicit recovery action on `CORE_BOOT_CORRUPT`.
