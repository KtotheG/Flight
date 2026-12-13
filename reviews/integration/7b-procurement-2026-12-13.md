# Flight 7B sourcing and bench readiness

Merchant product pages were checked on December 13, 2026. Prices are USD.
The best verified parts subtotal is **$67.47**. With the earlier **$14.00**
enclosure materials allowance, the planning subtotal is **$81.47**.
The $125 delivered budget remains open until freight, fees, tax, stock, and
the enclosure materials quote are verified for the actual destination.

| Item | Current listing | Availability evidence |
| --- | ---: | --- |
| Waveshare 7B, standard no-camera SKU 32510 | $48.99 | Exact selectable manufacturer SKU. An add-to-cart control is present. Quantity and ship date were unavailable. The listed box includes one speaker and one USB-A-to-USB-C cable. [Waveshare 32510](https://www.waveshare.com/esp32-p4-wifi6-touch-lcd-7b.htm?sku=32510) |
| Waveshare US USB-C supply, SKU 17131, ORD-PSU-5V3A-USB-C-US | $6.49 | Exact selectable US variant. The manufacturer specifies fixed 5 V/3 A output and a USB-C connector. Quantity and ship date were unavailable. Confirm the 7B power arrangement during open-bench setup. [Waveshare 17131](https://www.waveshare.com/ord-psu-5v3a-usb-c.htm?sku=17131) |
| SanDisk Ultra PLUS 32 GB microSDHC UHS-I, SDSQUB3-032G-ANCIA | $11.99 | Product offer is marked InStock. Destination-specific delivery and store inventory are pending. Prepare it as FAT32, then verify reads and writes on the board. [Best Buy SKU 6346822](https://www.bestbuy.com/product/sandisk-ultra-plus-32gb-microsdhc-uhs-i-memory-card/JXJ62C9XGC) |
| Enclosure stock, feet or stand, insulating standoffs, and fasteners | $14.00 allowance | Material cost remains unquoted. Confirm stock thickness, actual fastener thread and height, and fabrication cost before committing to an enclosure. [Panel revision B](https://github.com/KtotheG/Flight/pull/32) |

RobotShop lists the exact no-camera 7B at **$55.78** and the same US 5 V/3 A
USB-C supply at **$8.20**. Both pages report On Demand and BackOrder with no
confirmed arrival. With the Best Buy card and enclosure allowance this route
is **$89.97** before shipping, tax, and fees. The RobotShop subtotal is
$63.98, below its $100 free-standard-shipping threshold in the contiguous
states. The previous $5.95 Adafruit 5802 supply is still out of stock.
[RobotShop board](https://www.robotshop.com/products/waveshare-esp32-p4-7-touch-display-development-board-1024600-5-point-touch-wi-fi-6-bluetooth-5-no-camera) ·
[RobotShop supply](https://www.robotshop.com/products/waveshare-raspberry-pi-4-usb-c-power-supply-5v-3a-us) ·
[RobotShop shipping](https://www.robotshop.com/policies/shipping-policy) ·
[Adafruit 5802](https://www.adafruit.com/product/5802)

Waveshare calculates freight from order weight, courier, and delivery address.
A 9% illustrative tax applied to goods and freight would leave up to **$33.20**
freight on the $81.47 route or **$24.70** on the $89.97 route, before other
fees. These thresholds assume the enclosure stays at $14 and the supplied
cable works with the flash host. Collect the actual payable total from both
sellers, including delivery dates and any import or handling fees. The
manufacturer selection and product stock flag do not establish delivery
within December 14–16. No order was placed.
[Waveshare shipping](https://www.waveshare.com/shipping)

## First physical session

1. Use an insulated open bench. Confirm the exact 7B label, fitted ESP32-C6,
   1024 × 600 display, GT911 touch, and 32 MB flash. Check factory screen,
   touch, audio and radio first. Keep the factory C6 image and exact 7B
   recovery files. Identify the P4 revision before writing.
   [Waveshare hardware](https://github.com/waveshareteam/ESP32-P4-WIFI6-Touch-LCD-7B)
2. Use one verified matched package. The first-flash procedure uses a
   temporarily available Windows USB host and the Espressif Flash Download Tool.
   The iPhone is suitable for the phone-control check. USB flashing from iOS
   is unvalidated. A USB-C-only computer requires a compatible data lead or
   adapter, whose cost counts if one must be acquired. Leave **Erase** unused,
   keep the C6 untouched, and follow the known installer offsets. The c7953c7
   bench checklist has reference digests and a short first-session sequence.
   Refresh those digests against the final head before preparing its ZIPs.
   [Installer](https://github.com/KtotheG/Flight/blob/c7953c76cf404124267db449c8e3c3e4f90e6e46/installer/README.md) ·
   [First-session checklist](https://github.com/KtotheG/Flight/blob/6bd6776/reviews/bench/README.md) ·
   [c7953c7 successful package run](https://github.com/KtotheG/Flight/actions/runs/49034422658)
3. Record display and touch startup, saved settings across restart, FAT32
   caching, live position and weather age, and phone control. Use a separate
   test hotspot for interruptions. Leave the Starlink router configuration
   alone. Record automatic return to fresh data and any manual recovery.
   Keep logs free of coordinates, credentials and phone session URLs.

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
   port, controls and card, and a clear antenna and vent path on the board.
   The 190 × 134 × 52 mm envelope remains a concept. Begin fabrication only
   after the first bench checks and fit clearance are confirmed.
   [Revision B review](https://github.com/KtotheG/Flight/pull/32)
5. Record ambient, USB input power, P4, C6, display-back and airflow
   temperatures through an open-bench run and a 24-hour enclosed upright run
   with full brightness and Wi-Fi and SD activity. Check the highest intended
   ambient. Require measured margin below component limits, stable power and
   responsive controls. Stop on abnormal heat, resets or corruption. Thermal
   simulation is bulk air sensitivity evidence. Physical acceptance is open.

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

## Updated bench package after the radar and marker landings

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
