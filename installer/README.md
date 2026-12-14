# Airspace Personal firmware for Waveshare 7B

This candidate is for Waveshare ESP32-P4-WIFI6-Touch-LCD-7B, SKU 32510.
Choose the ZIP for your P4 chip revision. The `early` ZIP supports chip
revisions v0.1 through v1.99. The `rev3` ZIP supports v3.0 through v3.99.
Use the flash tool's detected chip revision or board purchase documentation.
It uses the board's existing ESP32-C6 companion firmware. Keep the factory
recovery image handy if the board currently has factory software you need.
A new partition layout can make existing applications inaccessible.

## Install with the Windows Flash Download Tool

1. Extract the firmware ZIP. Download and run Espressif's
   [Flash Download Tool](https://www.espressif.com/en/support/download/other-tools).
2. Connect a data-capable USB cable to the board's **USB TO UART** USB-C port
   and turn on the power switch. Select **ESP32-P4**, **Develop**, **UART**.
3. Add and check all three rows. Enter the offsets exactly as shown.

   | File | Flash address |
   | --- | --- |
   | `bootloader.bin` | `0x2000` |
   | `partition-table.bin` | `0x8000` |
   | `airspace_personal.bin` | `0x10000` |

4. Set DIO, 80 MHz, 32 MB, and 115200 baud, or use **DoNotChgBin** with the
   supplied images. Select the board's COM port and press **Start**. Leave
   **Erase** unused. If connection fails, hold BOOT, briefly press RESET,
   release BOOT, and retry at 115200.
5. After **FINISH**, press RESET. Photo mode uses the dedicated 16 MiB onboard
   flash cache; no microSD is required. First boot may format the replaceable
   imagery cache. Use **Wi-Fi** to connect, then **Set home
   location** to enter decimal latitude and longitude and confirm. The device
   uses that saved location until you explicitly confirm a new one.
6. For phone controls, connect to the same trusted Wi-Fi and tap **Phone**.
   Open the displayed address on the phone within five minutes. Tap **Phone**
   again to close the session. Phone controls can change range, display mode,
   radar background, ring color and airport lookup. Home confirmation stays on the touchscreen.

For future compatible updates, flash only the application at `0x10000`.
The three-image procedure avoids writing the location-storage partition.
The device is intended for personal informational use on the ground.

## Recovery and verification

Verify the SHA-256 checksums in `SHA256SUMS`. Restore the exact 7B factory
firmware with the instructions from [Waveshare's 7B repository](https://github.com/waveshareteam/ESP32-P4-WIFI6-Touch-LCD-7B)
if you want the factory application back. Restoring factory software may
replace the partition layout and erase settings. Keep a separate backup of
settings or location if restoring the factory flash.

Host and cross-compile evidence is under `reviews/chatgpt/`. Physical
flashing, screen/touch, companion-radio compatibility and all-day use must
be validated on hardware.
