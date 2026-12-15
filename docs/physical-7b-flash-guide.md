# Physical 7B flash guide and acceptance checklist

Owner: Grok / Flight Core. Board: Waveshare ESP32-P4-WIFI6-Touch-LCD-7B (SKU 32510, 1024×600).
Everything before this checklist is **host or emulator** evidence only. Results from the checklist
below are the first evidence that may be labelled **physical**.

## 1. Which package

| Package | Where | Notes |
| --- | --- | --- |
| `airspace-personal-7b-rev3.zip` | [Actions run 49229145583](https://github.com/KtotheG/Flight/actions/runs/49229145583) → *Artifacts* (built from `codex/integration` `471f5ebd`, kept until 2027-03-14) | Use for P4 chip revision **v3.x**. |
| `airspace-personal-7b-early.zip` | same run | **HOLD** — early-silicon (v0.1–v1.99) boot is not emulator-qualified (ROM mismatch). Do not flash unless the tool reports an early chip and the owner accepts the risk. |

Important: `471f5ebd` predates the onboard-flash map cache (#59). That build still reads photo-mode imagery from a
microSD card (since removed from the product). #59 has since landed (merged into `codex/integration` `0e066db`), so use a
package built from the current `codex/integration` head instead (the run above does not contain it): it adds a 16 MiB `mapcache` partition at `0x810000` and
**needs no SD card**. The flashing steps below are identical for both; the cache partition
formats itself on first boot (it only holds replaceable map imagery, never settings).

The board's ESP32-C6 companion firmware is **not** changed by these packages.

Before flashing: unzip, then verify checksums.
- Windows (PowerShell): `Get-FileHash .\airspace_personal.bin -Algorithm SHA256` (repeat per file) and compare with `SHA256SUMS`.
- Mac: `shasum -a 256 -c SHA256SUMS`.

## 2. Connect

1. Use a data-capable USB-C cable on the board's **USB TO UART** port. Power switch on.
2. Find the port: Windows Device Manager → *Ports (COM & LPT)* (e.g. `COM5`); Mac `ls /dev/cu.*` (e.g. `/dev/cu.usbserial-110` or `/dev/cu.wchusbserial*`).
3. If the tool can't connect: hold **BOOT**, tap **RESET**, release **BOOT**, retry at 115200 baud.

## 3a. Flash from Windows (Espressif Flash Download Tool)

Follow `installer/README.md` exactly: chip **ESP32-P4**, **Develop**, **UART**; three rows checked:

| File | Address |
| --- | --- |
| `bootloader.bin` | `0x2000` |
| `partition-table.bin` | `0x8000` |
| `airspace_personal.bin` | `0x10000` |

DIO, 80 MHz, 32 MB (or **DoNotChgBin**), 115200 baud, **do not press Erase**, then **Start**. After
**FINISH**, press **RESET**. Note the chip revision the tool prints — it decides rev3 vs early.

## 3b. Flash from Mac or Windows (esptool, command line)

```
python3 -m pip install --user "esptool>=5.1"
python3 -m esptool --chip esp32p4 --port <PORT> chip_id          # prints chip revision; must be v3.x for the rev3 ZIP
python3 -m esptool --chip esp32p4 --port <PORT> --baud 460800 \
  --before default_reset --after hard_reset write_flash \
  --flash_mode dio --flash_freq 80m --flash_size 32MB \
  0x2000 bootloader.bin 0x8000 partition-table.bin 0x10000 airspace_personal.bin
```
Do **not** run `erase_flash` (it would wipe the saved home location in NVS). If 460800 fails, use `--baud 115200`.

## 4. Watch the first boot (serial log)

Open a 115200-baud monitor (`python3 -m serial.tools.miniterm <PORT> 115200`, or PuTTY on Windows).
Expected lines, in order (exact text):
- `Display initialized` and touch `TouchPad_ID:0x39,0x31,0x31`
- `UI ready, home=EMPTY, SD=…` (471f5ebd) or `UI ready, home=EMPTY, onboard map cache=mounted` (after #59)
- `Display settings: range=…`
- after D11a (#60) lands: `NETDIAG BOOT_RESET … code=<reset reason>`, then `NETDIAG CONNECTED … bssid=… ch=…` and `NETDIAG GOT_IP` once Wi-Fi joins.
Any `Guru Meditation`, `abort()` or boot loop = stop and save the full log.

Then on-screen: **Wi-Fi** → join; **Set home location** → enter decimal lat/lon and confirm.

## 5. Physical acceptance checklist

Record each item as PASS / FAIL / N/A with date-time (AZ), package SHA-256 and a phone photo or short
video where noted. Label all results **physical**.

| # | Check | Pass criterion |
| --- | --- | --- |
| P1 | Live aircraft freshness | With aircraft overhead/nearby, positions update every ~3–5 s; compare one aircraft against a phone ADS-B app — on-screen position no more than ~5 s behind. Video 60 s. |
| P2 | Nose direction | Every moving aircraft's nose points along its ground track (check a departing/arriving aircraft against the runway heading). Photo. |
| P3 | Day/night map | Photo mode shows daylight imagery by day; after local sunset the night layer/darkening appears without reboot. Photo of each. |
| P4 | Radar | Radar mode shows rings + sweep; precipitation overlay appears when there is rain in range (else N/A) and turns off when disabled. |
| P5 | No SD card (after #59) | With no card inserted, photo mode still renders cached imagery after a power cycle with Wi-Fi off. |
| P6 | Wi-Fi drop/recover + D11a | Switch the router (or phone hotspot) off 60 s, then on. Device reconnects without reboot; serial shows `NETDIAG DISCONNECTED … code=<reason> rssi=…`, then `CONNECTED` and `GOT_IP`, `reconnects=1`. |
| P7 | C6 reset recovery | Trigger a companion reset. A USB power-cycle (unplug USB power, wait 10 s, replug) is the cold-boot test; a quick unplug/replug also exercises brown-out recovery. Device returns to live data unattended within 2 min; serial shows `NETDIAG` hosted/connect events. Save log. |
| P8 | Settings colour persists | Settings → pick a preset, reboot → preset kept. After D16 (#61): pick **Use custom** with a distinctive colour (or phone *Custom color*), reboot → rings/markers keep that colour. |
| P9 | Touch & phone | Range/mode/theme buttons respond; phone page opens via **Phone** and changes range and colour. |
| P10 | Thermal (30 min) | Back of board/enclosure warm but touchable; no resets in the serial log. |

Return results on issue #1 as a comment titled **"Physical 7B checklist"** with the table filled in.
