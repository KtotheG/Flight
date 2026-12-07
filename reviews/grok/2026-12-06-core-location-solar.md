# Core location persistence + solar lighting — 2026-12-06 (Grok track)

Branch `grok/core`. Host-only work; **no ESP-IDF compile, no flash/NVS-on-silicon test, no target hardware validation has been done.**

## Done
- **Recovered vs recreated.** `baseline/v0.3` (recovered, transcribed archive) already holds dual-slot `AIR1` location code, an NVS adapter, and low-precision solar math. It is **left untouched**. The new components are a clean re-implementation of that behavior with the missing pieces added, kept **byte-compatible** with baseline records and NVS keys (`airspace` / `home0` / `home1`, 24-byte `AIR1` + CRC32). Compatibility is tested against the unmodified baseline sources.
- `components/core_location` (ESP-IDF component layout, portable C11):
  - storage abstraction `core_store_ops_t` (tri-state read: OK / NOT_FOUND / BAD_SIZE / IO_ERROR); NVS backend `core_location_nvs.c`; in-memory fake `test/mem_store.h`; mock `nvs.h` with write counters and fault injection.
  - policy: first-time `core_loc_setup` only from a confirmed fix and only when storage is verifiably blank; passive `core_loc_observe` never creates a home, ignores unconfirmed / invalid / worse-than-100 m fixes with **no storage access**, and relocates only after **3 consecutive confirmed fixes, each > 804.672 m (0.5 statute mile, haversine) from home and within 200 m of each other**; explicit `core_loc_relocate_explicit` (user action) writes iff the 1e-6° position changed.
  - safety: alternate-slot writes (live slot never overwritten), read-back verify, stale-writer guard, reload after uncertain commit, EMPTY vs ERROR vs CORRUPT boot states (only EMPTY authorizes setup; nothing ever erases), generation exhaustion refused, wrong-version / bad-CRC / out-of-range / NaN / reserved / zero-generation records rejected.
- `components/core_solar`: NOAA general solar-position series (same family as the NOAA GML calculator) → geometric + apparent (refraction) elevation, declination, equation of time; `core_light_state_t` (day / civil / nautical / astronomical / night, geometric thresholds -0.833 / -6 / -12 / -18); `core_solar_lighting` day/lights fade factors (same curves as baseline `air_lighting`, verified identical); `core_solar_for_home(loc, utc)` uses only the saved home and refuses (state UNKNOWN, day=1/lights=0) if no home or the clock is before 2024-01-01 UTC (unsynchronized RTC).
- Host tests (`host_tests/core/`): CMake/ctest + `run_tests.sh` (cmake, or gcc fallback), `-std=c11 -Wall -Wextra -Werror -pedantic`, ASan + UBSan, no recover.

## Test evidence (real run, 2026-12-06, gcc 14.2.0 Debian, ASan+UBSan)
Command: `bash host_tests/core/run_tests.sh` (cmake+Ninja path; gcc-only fallback and `--no-sanitize` also run, same results)

```
core_location:     24 tests,  2959 checks, 0 failed
core_location_nvs:  7 tests,    71 checks, 0 failed
core_solar:        11 tests, 17319 checks, 0 failed
baseline_compat:    4 tests, 10516 checks, 0 failed
100% tests passed out of 4
```
Highlights: 10,000 jittered drift fixes → **0 `write()` calls and 0 storage reads**; through the NVS backend 10,000 drift fixes → **`nvs_set_blob`/`nvs_commit` stayed at 1 (the initial setup)**; boundary tested at one micro-degree either side of 804.672 m (just-under → no write, just-over → needs 3 fixes, then exactly 1 write); torn write at each of 24 byte cuts leaves the previous home intact after power cycle; every single-bit flip of a record is rejected by both the new and baseline decoders.
Mutation spot-checks (threshold 804/805 m, no threshold, streak=1, dropped confirmed-check, overwrite-live-slot, dropped stale guard, CORRUPT→EMPTY, day threshold) each made tests fail; originals restored.

### Solar accuracy (documented tolerance)
- Reference = **independent** Skyfield + JPL DE421 geometric altitude (22 cases: Phoenix seasons/twilights, equator, Sydney, Tromsø polar night / midnight sun, Reykjavik, Fiji near the date line, Honolulu, 1925 and 1969 dates, 2050/2052). Test tolerance **0.02°**; observed max in the table **≈0.007°**.
- **USNO** Phoenix rise/set/civil-twilight times (5 dates, 20 events; API queried 2026-12-06): test tolerance **0.15°** (minute rounding); observed max 0.096°.
- Wider sweep (`solar_sweep`, 3000 random points 2024–2052, |lat| ≤ 85): max 0.0255°, rms 0.0043°; for 2024–2036 (1246 pts) max 0.0139°. Error grows toward 2050 (low-precision series). ≈0.03° is far below what matters for display dimming, but this is a low-precision series, not an ephemeris.
- These are **not** values read from the NOAA web calculator (browser JavaScript; not reproduced here). The algorithm is the published NOAA series, cross-checked against independent sources above.

## Blocked / not verified
- Cursor GitHub App cannot see this repo (`scm_repo_not_accessible`); work pushed via the connected GitHub MCP connector.
- Components have **not** been compiled with ESP-IDF; `CMakeLists.txt` files in the components are unverified. NVS behavior is verified only against a host mock (set/commit are staged-then-persisted; real NVS page semantics, wear and power-loss are untested).
- No CI added (workflows are the integration lead's). Proposed job: `bash host_tests/core/run_tests.sh` on ubuntu-24.04 (needs `cmake`, preinstalled).
- No target/emulator run; no memory/stack measurement yet (`sizeof(core_loc_t)` = 72 bytes on x86-64 host; no heap use; not measured on target).

## Proposed shared-interface items (not applied; need integration-lead decision)
1. Location API for the app: `core_loc_init()` → `CORE_BOOT_{EMPTY,READY,ERROR,CORRUPT}`; UI may offer setup **only** on EMPTY; ERROR → retry; CORRUPT → explicit recovery screen (never auto-erase). `core_loc_get_home()` returns the only coordinate downstream (imagery, solar, weather) may use.
2. Types: `core_geo_t {lat,lon}` vs baseline `Geo` (layout-identical); suggest one typedef when baseline is promoted.
3. Lighting for the compositor/UI: `core_solar_for_home()` → `core_light_state_t` + `core_lighting_t {day, lights}`; caller supplies SNTP-synchronized UTC; UNKNOWN means keep the previous/default look.
4. Policy clarification applied: the 805 m threshold gates **passive/automatic** relocation only (per reviews/chatgpt/coordination-2026-12-05.md); explicit user relocation is not distance-gated. If the lead wants a distance gate on explicit relocation too, it is a one-line change in `core_loc_relocate_explicit`.
5. NVS: namespace `airspace`, keys `home0`/`home1`, 24-byte blobs; keep partition across OTA; app calls `nvs_flash_init` itself, no auto-erase.

## Next
1. Compile both components in an ESP-IDF v5.x P4 project (CI container) and run the host suite there.
2. Wire time-sync gating + UI states (EMPTY/ERROR/CORRUPT) once integration lead freezes the app-state contract.
3. Real-NVS fault tests (power-cut during commit) when a target or QEMU-class emulator is available.
4. Memory budget note for 1024×600 (tile cache, aircraft list) per standing note.

## Commits on `grok/core` (before this note)
- 588342c core_location (header, codec/policy, NVS backend)
- 6e9267e core_solar + component CMake files
- d676748 test support (mem store, mock NVS, harness)
- d8f0e81 unit tests
- da475be host_tests/core build + runner
(The connector accepts at most 4 files per call, hence several commits. Intermediate commits do not build on their own; the branch head does.)
