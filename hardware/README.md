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

Each low and high vent bank has eight nominal 40 × 4 mm slots in two rows.
Their centroids are 100 mm apart. Rounded slots yield about 1,253 mm² open
area per bank. The model uses 1,280 mm² nominal and also computes half-open
and blocked cases. The enclosure is designed for vertical use. A single
independent USB-meter measurement on this board reported 3.1 W at full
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

### Purchase decision · 2026-12-12 UTC

Hold the order. Keep the no-camera 7B as the primary candidate and omit
the spare cable only if a data cable is confirmed in the box. All six
linked store pages returned proxy CONNECT 403 on the latest check. This
is an access error, not an indication of inventory. The previous on-demand
listing has no confirmed ship date. The enclosure allowance still lacks
a verified stock, mount and feet quote. No payment or order was made.

[Manufacturer source at 452e998](https://github.com/waveshareteam/ESP32-P4-WIFI6-Touch-LCD-7B/tree/452e998af0fdf200f9ce154efb1f5509854b8b6b)
supports the 1024×600 display, GT911 touch, 32 MB flash and C6 SDIO
configuration. Confirm the shipped P4 revision, matching C6 firmware,
power connector and cable, FAT32 card access, enclosure clearance
and sustained full-brightness power before accepting the device.

| Model only, 9% tax on items and freight | No spare | With spare |
|---|---:|---:|
| Parts including enclosure allowance | $89.42 | $94.37 |
| Delivered with $15 combined freight | $113.82 | $119.21 |
| Delivered with $25 combined freight | $124.72 | $130.11 |
| Maximum combined freight to stay below $125 at this rate | $25.25 | $20.30 |

Use the actual destination tax, combined shipping across vendors and any
fees at checkout. These scenarios are not delivered quotes. Do not order
until all item prices, stock, delivery dates and the final total are
confirmed and the owner authorizes the purchase.
