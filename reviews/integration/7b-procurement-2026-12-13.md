# Flight 7B sourcing and bench readiness

## Current no-SD bench prerequisites

This checklist uses the onboard-flash map-cache design from [Flight #59](https://github.com/KtotheG/Flight/pull/59). **Do not buy, prepare, or insert a microSD card for the current install.** The December 13 SD-dependent packages named below are historical, not installation candidates.

| Required for the bench | Confirm before committing |
| --- | --- |
| Waveshare 7B, standard no-camera SKU 32510 | Exact board marking and P4 chip revision. |
| Fixed 5 V/3 A USB-C power supply | Confirm the power arrangement and stable input on the insulated bench. |
| Data-capable lead for the board's USB TO UART port and the actual host | Check the supplied lead; a USB-C-only host may need a compatible data lead or adapter. Host/cable fit remains unverified. |
| Insulated setup and later enclosure materials | Check stock, mounting hardware and revision B fit before fabrication. |

The **$125 delivered target is unverified**. The December 13 prices and SD-inclusive totals are not current quotes. Obtain a destination-specific payable total, availability and lead time for the actual bench parts, including any necessary cable or adapter, enclosure materials, freight, tax and fees. No order or fabrication is assumed.

## Pinned no-SD package evidence

Use a single, chip-matched package from the independently inspected [Actions run 50135993250](https://github.com/KtotheG/Flight/actions/runs/50135993250), built at [`edaacd39b4e281eadef130459c25bc41f658d669`](https://github.com/KtotheG/Flight/commit/edaacd39b4e281eadef130459c25bc41f658d669). This is a pinned no-SD evidence set, not a claim that it is the latest integration or has passed a physical bench test.

| Profile | Actions artifact | Actions archive SHA-256 |
| --- | --- | --- |
| Rev3 (P4 v3.x) | [17155811141](https://github.com/KtotheG/Flight/actions/runs/50135993250/artifacts/17155811141) | `051502da701e42dc3d525acf12be6c274feccce3a85970fcde36d27766fdada1` |
| Early (P4 v0.1–v1.99), **HOLD** | [17154661828](https://github.com/KtotheG/Flight/actions/runs/50135993250/artifacts/17154661828) | `f2b3cd87b0f085857f060bfd34bf77b5542a949ad7ddf7df7ec3cbb0f61ccd50` |

These are GitHub's **outer archive** digests. After extraction, compare each of the three binaries to that selected package's own `SHA256SUMS` following the [matching installer](https://github.com/KtotheG/Flight/blob/edaacd39b4e281eadef130459c25bc41f658d669/installer/README.md). Never mix bootloader, partition table, or application across packages or revisions. The [independent review](https://github.com/KtotheG/Flight/pull/37#issuecomment-7867108519) records matching manifest hashes for all six binaries and a 16 MiB `mapcache` at `0x810000` in both profiles. Initial formatting is limited to that replaceable map cache.

**Early-silicon HOLD remains:** an early image packaging successfully does not clear the known boot-ROM compatibility issue. Do not flash the early profile as part of normal first-bench work. Verify the exact chip and retain the separate [early-silicon qualification and owner decision](https://github.com/KtotheG/Flight/blob/edaacd39b4e281eadef130459c25bc41f658d669/docs/physical-7b-flash-guide.md#L7-L18). If a newer build is selected, record its immutable source SHA, artifact IDs and archive digests and verify its packaged checksums before use.

## First physical session

1. Use an insulated open bench. Confirm the exact 7B label, fitted ESP32-C6,
   1024 × 600 display, GT911 touch, and 32 MB flash. Check factory screen,
   touch, audio and radio first. Keep the factory C6 image and exact 7B
   recovery files. Identify the P4 revision before writing.
   [Waveshare hardware](https://github.com/waveshareteam/ESP32-P4-WIFI6-Touch-LCD-7B)
2. Use the chip-matched no-SD package and installer documented above. The first-flash procedure uses a data-capable USB connection and the Espressif Flash Download Tool. Leave **Erase** unused and keep the C6 untouched. An iPhone is suitable for the phone-control check, not a validated USB flash host.
3. Record first-boot display, touch, saved settings, C6/Wi-Fi, live position and weather age, and phone control. With **no card inserted**, populate the photo-mode cache online, fully power-cycle with Wi-Fi off, and check that cached imagery renders offline ([P5](https://github.com/KtotheG/Flight/blob/edaacd39b4e281eadef130459c25bc41f658d669/docs/physical-7b-flash-guide.md#L74-L89)). Use a separate test hotspot for interruption/recovery; leave the Starlink router configuration alone. Record automatic recovery or any manual action. Keep logs free of location, credentials and phone session URLs.

   On a build containing both the precipitation and airplane marker changes,
   verify **Weather radar** on the bare map starts Off and cycles through
   On (45%), On (75%) and Off independently of **Map: Radar** or **Map: Photo**.
   Record the frame UTC, attribution, stale or unavailable status, map range,
   and whether colored precipitation is actually present. A blank frame may
   mean no coverage. Select a visible airplane, verify the inspector opens,
   and check that its circle halo does not obscure the callsign. Verify
   heading and ground-track fallback against the input source where the
   respective fields are available. A question mark indicates unknown
   direction. Track motion alone cannot establish 3–5 second source freshness.
   [Precipitation landing](https://github.com/KtotheG/Flight/commit/f454eb3) ·
   [Airplane marker landing](https://github.com/KtotheG/Flight/commit/f253c7a)
4. Use revision B only for a full-size paper fit. The prior A layout overlaps
   the four board fastener sites. Verify glass, standoffs, access to the USB
   port and controls, and a clear antenna and vent path on the board.
   The 190 × 134 × 52 mm envelope remains a concept. Begin fabrication only
   after the first bench checks and fit clearance are confirmed.
   [Revision B review](https://github.com/KtotheG/Flight/pull/32)
5. Record ambient, USB input power, P4, C6, display-back and airflow
   temperatures through an open-bench run and a 24-hour enclosed upright run
   with full brightness, Wi-Fi and onboard map-cache activity. Check the highest intended
   ambient. Require measured margin below component limits, stable power and
   responsive controls. Stop on abnormal heat, resets or corruption. Thermal
   simulation is bulk air sensitivity evidence. Physical acceptance is open.

## Historical evidence only: SD-dependent packages (do not install)

The following bench/package and simulation results precede #59. The c7953c7 and f253c7a artifacts do not validate the current no-SD install. Their package digests below are retained for historical traceability only.

Local verification on integration c7953c7 passed all 20 installer tests with
`python -B -m unittest discover -s installer`. The revision B drawing at
5f2ca2d also passed `python -B hardware/check_panel.py` and
`python -B hardware/thermal.py`. Both banks measured 1,276.81 mm², separation
was 100.31 mm, and each mount center cleared its nearest vent by at least
8.0 mm. At assumed 8 W heat and 40 °C ambient, the model gives 62.03 °C
bulk air upright with open vents, 68.25 °C half-open and 84.44 °C blocked.
This is not a measured device temperature. Downloaded both c7953c7
package artifacts through the GitHub connector after the shell download
redirect returned 403. The outer and inner archive digests matched the
run metadata and bench checklist. All three binary hashes matched each
package manifest. The offline bench helper prepared both revisions and
reported the expected addresses with no device attached.
[Package run](https://github.com/KtotheG/Flight/actions/runs/49034422658)

### Historical bench package after the radar and marker landings

The December 13 integration candidate
[f253c7a7888db81edff2040fd05f733a19483156](https://github.com/KtotheG/Flight/commit/f253c7a7888db81edff2040fd05f733a19483156)
completed its [landing build](https://github.com/KtotheG/Flight/actions/runs/49070785550).
Downloaded both artifacts and verified Actions archive digests, all six
manifest entries, P4 revision headers and segment/digest validity, and
the partition table boundaries. The NVS region still starts at 0x9000
and is outside the three packaged writes.

| Profile | Package | Inner ZIP SHA-256 |
| --- | --- | --- |
| Early | [Artifact 16657773085](https://github.com/KtotheG/Flight/actions/runs/49070785550/artifacts/16657773085) | `f71895a1c6728e23548dd907f2faf6e85db9b3ce75b862981970e4b0af0815a6` |
| Rev3 | [Artifact 16657738349](https://github.com/KtotheG/Flight/actions/runs/49070785550/artifacts/16657738349) | `08d88c5f8c1bbc34cbff34157700d54b3c8a1dc1a608f44abb84e86722bb15d8` |

The [rev3 emulator logs](https://github.com/KtotheG/Flight/actions/runs/49070785550/artifacts/16657962500)
showed three successful boots with saved home. Legacy 50 NM settings were
restored, invalid settings fell back to 25 NM and white, and saved 2.5 NM and
amber settings were retained. The separate
[production network run](https://github.com/KtotheG/Flight/actions/runs/49070789070)
was canceled. These are bench package checks. Live networking and physical
acceptance remain open.
