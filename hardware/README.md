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

## Provisional USD budget

| Item | Allowance | Source |
| --- | ---: | --- |
| Waveshare 7B, SKU 32510 | $55.78 | [Manufacturer](https://www.waveshare.com/esp32-p4-wifi6-touch-lcd-7b.htm), [RobotShop](https://www.robotshop.com/products/waveshare-esp32-p4-7-touch-display-development-board-1024600-5-point-touch-wi-fi-6-bluetooth-5-no-camera) |
| 5 V, 3 A USB-C power supply with cable | $5.95 | [Adafruit 5802](https://www.adafruit.com/product/5802) |
| 32 GB microSD, FAT32 | $13.69 | [Adafruit 6010](https://www.adafruit.com/product/6010) |
| USB data cable for installation | Included | RobotShop lists a USB-A-to-C cable. [Adafruit 4474](https://www.adafruit.com/product/4474) is a $4.95 backup. |
| Enclosure stock, feet and isolated mounts | $14.00 | Material allowance, excludes paid machining |
| Total before tax and shipping | **$89.42** | Estimate |

RobotShop listed SKU 32510 for $55.78 on demand with no ETA on 2026-12-07.
The USB supply, microSD and backup cable prices come from the linked
Adafruit listings. The estimate includes a $14 enclosure material allowance.
The manufacturer shop returned HTTP 403 to the build environment.
Recheck checkout prices and lead time before ordering. The cheaper Guition
JC1060P470 family warrants consideration only with verified panel and
touch revisions. Elecrow's comparable 7-inch P4 uses a different board
support path. Waveshare's 8-inch 800×1280 family needs a different layout,
panel BSP and about 1.67× the pixels. No material verified advantage
justifies restarting the 7B integration.
[Elecrow 7-inch](https://www.elecrow.com/crowpanel-advanced-7inch-esp32-p4-hmi-ai-display-1024x600-ips-touch-screen-with-wifi-6-compatible-with-arduino-lvgl-micropython.html).
[Waveshare 7/8/10.1 family](https://www.waveshare.com/product/iot-communication/short-range-wireless/esp32-p4-wifi6-touch-lcd-7-8-10.1.htm).

Dec 12 desk check. Vendor access returned proxy CONNECT 403. For planning
only, at a hypothetical 9% tax on goods plus shipping and $15 combined
shipping, $89.42 becomes $113.82 delivered, or $119.22 with the spare
cable. At $25 shipping with spare cable the estimate is $130.11 and
exceeds the cap. With that cable and tax assumption shipping must stay
at or below $20.30. No destination quote, current stock, mounting kit
or enclosure fabrication price is verified. Confirm 5 V input at the
board under combined display, SD and radio load before physical signoff.

Independent cross-check against the [Waveshare 7B repository](https://github.com/waveshareteam/ESP32-P4-WIFI6-Touch-LCD-7B/tree/452e998af0fdf200f9ce154efb1f5509854b8b6b)
supports 32 MB NOR, 32 MB PSRAM, C6 over SDIO and 1024 × 600
GT911/EK79007 setup with 52 MHz pixel clock and two 1 Gbit/s lanes.
The vendor Wi-Fi example uses esp_wifi_remote 1.2.5. Flight locks 0.14.5.
Matching panel parameters do not establish factory C6 firmware compatibility.
Do not combine the newer adapter-based BSP with the existing LVGL port.
