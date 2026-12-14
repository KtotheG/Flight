# Waveshare 7B enclosure and power

Waveshare SKU **32510**, without camera, remains the target. The manufacturer
drawing shows a 164 × 97 mm PCB, 156 × 89 mm mounting centers, 164.28 × 99.17 mm
glass and a 154.58 × 86.42 mm active area. The rectangular concept envelope is
190 × 134 × 52 mm. Blue guides in the SVG show the PCB and mounting envelope.
Red paths show the rear vent and outline concept. Verify depth, glass position,
mounting-hole diameter, connector recesses and cable clearance on the actual
board before cutting. Keep the USB-UART port, BOOT, RESET, power switch and
microSD accessible. Use electrically isolating standoffs and preserve about
15 mm behind and 10 mm below the board. Use RF-transparent material over the
antenna region and retain clearance behind both vent banks.
[Waveshare dimensions and board documentation](https://docs.waveshare.com/ESP32-P4-WIFI6-Touch-LCD-7B).

Revision B moves the vents clear of all four board mounting centers.
Each bank has four outer 42 × 4 mm slots and four inner 32 × 5 mm slots.
The rounded ends yield 1,276.81 mm² per bank with centroid separation
100.31 mm. The blue circles reserve 6 mm radius around each center.
Minimum center-to-vent clearance is 8 mm. Verify actual standoff and
fastener diameters before cutting. These guides are not toolpaths.
Run `python3 hardware/check_panel.py` to verify the drawing and
`python3 hardware/thermal.py` to compare open, half-open and blocked vents.

A single independent USB-meter measurement on this board reported 3.1 W at full
brightness, 1.56 W in the author's ordinary home-screen setup, and 1.2 W with
the panel off. The load did not characterize Flight's concurrent Wi-Fi and
SD workload. The model treats the full 2/4/6/8 W as enclosure heat and sweeps
25/30/35/40 °C ambient using an effective wall conductance of 0.18 W/K and
discharge coefficient of 0.48. These are model assumptions. Bulk air
temperatures cannot establish junction temperature or a safe ambient rating.
[Independent power measurements](https://auxfilsdesidees.fr/en/waveshare-esp32-p4-7b/).

Before fabrication, check a 1:1 paper fit and measure enclosure thickness
and actual clearances. For acceptance, use an external USB power meter and
external thermocouples at the P4 package, C6 area, display rear and intake/
outlet air. Log cold boot and steady state at full backlight, SD writes,
network reconnects and active aircraft/imagery over 24 hours. Repeat at the
highest intended ambient. Require no reset, brownout, thermal fault, loss of
touch, or data corruption and measured component temperatures below their
rated limits with margin. Retain passive ventilation if the measurements pass.
No added sensing hardware or fan is in the BOM.


**Hold purchase and machining.** Verify the board on an insulated bench before fabricating an enclosure. Neither the combined delivered price nor physical thermal performance is established. No orders or changes to network settings.

## First bench kit

| Quantity | Part | Planning USD | Confidence |
|---|---|---:|---|
| 1 | [Waveshare 7B SKU 32510 without camera](https://www.waveshare.com/esp32-p4-wifi6-touch-lcd-7b.htm) · [RobotShop US](https://www.robotshop.com/products/waveshare-esp32-p4-7-touch-display-development-board-1024600-5-point-touch-wi-fi-6-bluetooth-5-no-camera) | 55.78 | Dec 7 on demand. Confirm 7B, fitted C6, USB data cable and speaker in box. |
| 1 | [Official Raspberry Pi USB-C 15 W family](https://www.raspberrypi.com/products/type-c-power-supply/) US variant | 8.74 | Historical allowance only. Verify plug, cable, USB-C sink behavior and 5.1 V input tolerance with Waveshare first. |
| 1 | [SanDisk Ultra 32 GB microSDHC](https://shop.sandisk.com/products/memory-cards/microsd-cards/sandisk-ultra-uhs-i-microsd?sku=SDSQUA4-032G-GN6MA) candidate SDSQUA4-032G-GN6MA | 22.28 | Allowance for class of card. Require FAT32, genuine capacity and successful write/read. |
| 1 set | RF-transparent enclosure, feet, isolated standoffs and fasteners | 14.00 | Fabrication allowance only. Confirm threads and depth on delivered board before specifying hardware. |

Based on [historical sourcing](https://github.com/KtotheG/Flight/blob/55a77c1/reviews/integration/bom-55.md). Current public merchant requests including a network retry failed at proxy CONNECT 403. No authenticated inventory, shipping quote, current sales tax or delivery date. The old $89.42 list depended on unavailable parts.

- Bench kit $86.80 before tax and freight. Complete goods $100.80. Assuming 9% tax on both goods and $10 combined freight gives $105.51 bench or $120.77 complete.
- With [optional USB data cable](https://www.adafruit.com/product/4474) at historical $4.95, that complete scenario costs $126.17 and fails the $125 limit. Require a delivered quote including all sellers, shipping, tax, speaker, cabling and enclosure. Maximum combined freight at that tax assumption is $13.87 without the spare or $8.92 with it.

## Compatibility and installation

Verified [Waveshare hardware and interfaces](https://github.com/waveshareteam/ESP32-P4-WIFI6-Touch-LCD-7B/blob/452e998af0fdf200f9ce154efb1f5509854b8b6b/README.md) and [silicon profile guidance](https://github.com/waveshareteam/ESP32-P4-WIFI6-Touch-LCD-7B/blob/452e998af0fdf200f9ce154efb1f5509854b8b6b/docs/ESP32P4_REVISION_CONFIG.md) at upstream HEAD. Both vendor P4 profiles use 1024 × 600, 52 MHz pixel clock and two 1 Gbit/s DSI lanes. Confirm the actual board is the GT911 7B with 32 MB flash, 32 MB PSRAM and ESP32-C6 over SDIO. Do not substitute a 7 or 7C.

Verify factory display, touch, audio and radio before writing. Record PCB and P4 revision separately. Preserve the C6 firmware and confirm recovery image suitability. Use [Flight's own matched installer](https://github.com/KtotheG/Flight/blob/c7953c76cf404124267db449c8e3c3e4f90e6e46/installer/README.md) after clearance. The vendor Brookesia example uses a partition table at 0x9000, which is Flight's NVS start. Flight's table belongs at 0x8000. Never mix those downloads or address lists. Stop if the detected silicon is unknown, unsupported, or inconsistent with the package.

## Mechanical and passive cooling checks

**Reject [revision A](https://github.com/KtotheG/Flight/blob/c7953c76cf404124267db449c8e3c3e4f90e6e46/hardware/rear-vents-review.svg) for fabrication.** Independently parsed both SVGs. For every slot, measured point-to-centerline distance minus the end radius. Each of the four proposed mount centers lies 1.50 mm inside an A vent. [Revision B](https://github.com/KtotheG/Flight/blob/1b422bac67ccf48331b69bcdf9fd3543a522d301/hardware/rear-vents-review.svg) clears every center by at least 8.012 mm, leaving 2.012 mm beyond the 6 mm keep-out before fabrication tolerances. Only use B for a 1:1 paper fit. The SVG omits drilled holes, cutouts and sidewall details.

Check the 190 × 134 × 52 mm vertical envelope against actual glass, 164 × 97 mm PCB and 156 × 89 mm hole centers. Maintain about 15 mm rear and 10 mm lower clearance, accessible USB TO UART, BOOT, RESET, switch and card. Keep wires off both vent banks and antenna. Avoid stress on glass and flex cables. Verify electrical isolation, fastener clearance, ventilation and cable strain relief with a dry fit.

Recomputed capsule area as (width − height) × height + π × radius². The eight B slots per bank provide 1,276.805 mm² and their area-weighted centroids are 100.311 mm apart. Using the [existing heat-balance assumptions](https://github.com/KtotheG/Flight/blob/1b422bac67ccf48331b69bcdf9fd3543a522d301/hardware/thermal.py), at 40 °C ambient and 8 W assumed heat, bulk air estimates are 62.03 °C upright, 63.59 °C tilted 45° from upright, 68.25 °C upright with half area, and 84.44 °C blocked. Tilt uses vertical separation times cosine of tilt. At 3.1 W upright and fully open the estimate is 50.15 °C. These are sensitivity estimates only. A 15 W supply rating does not imply a 15 W heat load.

For physical acceptance first measure open-bench voltage, current and temperatures under full brightness, radio, imagery, audio and SD activity. Repeat enclosed upright in the intended conditions with inlet, outlet, display rear, P4 and C6 probes. Record ambient and temperatures until stable and through a 24-hour reliability run. Stop on unsafe heat, electrical faults, resets or loss of function. Require margin to documented component limits and no brownouts, data corruption or touchscreen loss. Do not physically block vents for stress testing. No passive cooling signoff without measured results.
