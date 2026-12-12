# Flight 7B • First bench session

**Ground-use prototype only.** This checklist applies to [c7953c7](https://github.com/KtotheG/Flight/commit/c7953c76cf404124267db449c8e3c3e4f90e6e46). It includes the installer and aircraft redraw fixes. It excludes pending changes to Wi-Fi recovery, the expanded aircraft inspector and precipitation. The Radar button here selects the aircraft map. Keep other builds in separate folders.

## Before writing anything

1. Check the board label against **Waveshare ESP32-P4-WIFI6-Touch-LCD-7B, SKU 32510**. Start on an open, dry, nonconductive surface with cables clear of the antenna. Use the board manufacturer's approved power arrangement. Keep the factory ESP32-C6 firmware intact.
2. Save any settings you need and obtain [the exact 7B factory recovery files](https://github.com/waveshareteam/ESP32-P4-WIFI6-Touch-LCD-7B). The first installation replaces the bootloader, partition table and application. Existing software may become inaccessible. Stop if recovery is uncertain.
3. Connect a USB data cable to **USB TO UART** and turn on the board. Identify the **P4 silicon revision** from the tool or board documentation. If ESP-IDF with esptool 4.14 is installed, the read-only command below reports chip and flash information. Replace COM5 with the actual port. Close other serial programs first.

   ```
   esptool.py --chip esp32p4 --port COM5 flash_id
   ```

4. Confirm 32 MB flash. Stop if the revision or capacity is unknown or outside the table. Choose **one** package. The board model alone cannot select the package.

| P4 revision | [Verified build](https://github.com/KtotheG/Flight/actions/runs/49034422658) | Inner firmware ZIP SHA-256 |
|---|---|---|
| v0.1 through v1.99 | [early](https://github.com/KtotheG/Flight/actions/runs/49034422658/artifacts/16642138649) | `d455a9a408e4c077064253e464a36c4ac69c17d9e54efcffe4ef1fbe0699260b` |
| v3.0 through v3.99 | [rev3](https://github.com/KtotheG/Flight/actions/runs/49034422658/artifacts/16642184467) | `68677e0dfc36b9bda4371765035895d04ecbfbd65dec1bd149ba7ae31948c94a` |

GitHub places the firmware ZIP inside a download archive. Extract the outer layer first. If you already have the inner ZIP, skip that step. On Windows, open PowerShell in its folder and run `Get-FileHash -Algorithm SHA256 .\airspace-personal-7b-early.zip | Format-List` or substitute the rev3 filename. Compare every character with the corresponding row, ignoring case. Extract the verified ZIP to a fresh folder. Check the first line of README.md for the matching profile. Run `Get-FileHash -Algorithm SHA256 .\*.bin | Format-List` inside the extracted folder and compare all three hashes by filename with SHA256SUMS. Stop on any mismatch.

### Optional offline preparation with Python 3.9 or newer

Extract the bench kit into a fresh folder and leave the two inner archives beside `prepare.py`. Confirm the detected P4 silicon revision and 32 MB capacity first. In that folder run `python prepare.py REVISION`, replacing REVISION with the actual dotted silicon revision, including the minor number. The script checks the matching c7953c7 archive digest and all three binaries, creates a new profile folder, checks readback and prints the three offsets. It cannot detect the connected board. Use the files only if it reports **Verified three files**. On any error stop and use a fresh extraction. This optional path requires no network or device access.

## Flash once

Open Espressif's [Windows Flash Download Tool](https://www.espressif.com/en/support/download/other-tools). Choose **ESP32-P4 → Develop → UART**, the board's COM port, 115200 baud, DIO, 80 MHz and 32 MB. Check exactly these three rows from that same folder.

| Binary | Address |
|---|---|
| bootloader.bin | `0x2000` |
| partition-table.bin | `0x8000` |
| airspace_personal.bin | `0x10000` |

Leave **Erase** unused. Press **Start** and maintain power until **FINISH**. If the tool cannot connect, hold BOOT, briefly press RESET, release BOOT and retry at 115200. Stop on a persistent error and record the tool message. After FINISH press RESET. Do not substitute a combined image or write into the settings region.

## First physical checks

- [ ] **Startup.** Confirm the 1024 × 600 screen responds across the display. Tap **Controls** to expose the toolbar if necessary. Record blank screen, repeated reset, flicker, dead touch zones or heat concerns before proceeding.
- [ ] **Network and location.** Select **Wi-Fi**, enter a trusted 2.4 GHz network and tap **Connect**. Look for **Wi-Fi connected**. Leave Starlink unchanged. Select **Set home location → Continue**, enter decimal latitude and longitude with the correct signs, then **Confirm home**. Check the displayed values privately.
- [ ] **Live data.** With known nearby traffic, select a marker and check its label and altitude or unavailable indication. Look up a reporting airport by four-letter ICAO. Check METAR and TAF times against a trusted reference. Record unavailable services as gaps. A moving display or the aggregate oldest-position label alone cannot establish per-aircraft 3–5 second freshness.
- [ ] **Settings.** Change range, Theme and **Settings → Radar ring color**. Once idle, power off, insert a spare FAT32 microSD, then power on. Check saved location and settings. Select Photo and check imagery and credit. Never pull the card during a write.
- [ ] **Phone.** On the same trusted LAN tap **Phone**, open the address shown and change range. Tap **Phone** again and verify a new request fails. The session also expires after five minutes. Keep the address private.
- [ ] **Recovery.** On a separate test hotspot only, interrupt connectivity for 5, 41 and 90 seconds in separate trials. Wait for recovery between trials. Observe stale or unavailable data and time to automatic reconnection and fresh reports. Record any need for reboot or password reentry. Hotspot loss does not verify a companion restart or a WAN-only failure.
- [ ] **Endurance.** After short checks pass, log ambient and measured board temperatures, power stability, network gaps, refresh failures and resets through at least 24 hours on the default network. Stop on abnormal heating or instability. Repeat thermal validation in the proposed passive enclosure. Keep cooling acceptance open without measured limits and readings.

Record build, profile, board revision, supply, card, UTC start/end, expected and observed behavior and any manual intervention. Redact coordinates, credentials and phone-session URLs before sharing evidence. Keep physical acceptance open until the remaining features, recovery and thermal checks are verified.
