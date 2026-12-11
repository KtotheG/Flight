# Combined Flight capability rehearsal, 11 December 2026

Codex author observations. Independent reproduction requested in issue #1.
The authoritative integration branch and hardware have no new acceptance credit.
Reference candidate 9433a9554864af4e0e7affd163bad6cf592bdf0f in #25 combines
#7, #8/#12, #10, #11, #21, #6 and #24 product sources. CI definitions
were left unchanged. Preserve dependency PR tests when reconciling branches.

## Production firmware and controls

Local rehearsal 57aa38b used identical main, components, BSP config, partition,
emulator and UI sources (checked with git diff). IDF v5.4.5, esp32p4, idf.py
build in separate clean checkouts, appending sdkconfig.rev3 to sdkconfig.defaults
only for rev3. Both linked. On each, run host_tests/emulator/boot.sh with
build and each of legacy-ui, saved-ui and invalid-ui. ESP-EMU 1.4.0 with
the matching early ROM/eFuse or default rev3 fixture reached UI ready and
restored 50.0, 2.5 and 25.0 NM respectively. SD absent. No physical touch.

CMake host_tests/ui with LVGL 9.3.0, SDL2 and SDL_VIDEODRIVER=dummy ctest
passed touch_workflow at 1024x600. Pointer input exercised range, mode, theme,
track, weather tabs, scrolling, full screen, controls, keyboard, relocation,
offline view and ring colors. No visual design sign-off. Core, data and phone
run_tests.sh with cJSON 1.7.19 and python3 host_tests/network/test_lost_ip.py
passed. Combined data tests also exercised all nine range choices through the
map and provider query planner at Phoenix. Independent live timing still needed.

## Actual CI package round trip

[Build run](https://github.com/KtotheG/Flight/actions/runs/48896432501).
Downloaded both actual CI archives, extracted only the three named payloads
and used matching locally generated flash_args, flasher_args.json and
config/sdkconfig.json for each profile. Repackaged with installer/package.py.
Both inner ZIPs were byte-identical to CI. SHA-256 follows.

- Early artifact 16579859650, d6581a551852b0bf966b5be667783bacee1a29e343c6db46ab0f8976f9cf2416
- Rev3 artifact 16581430753, c6819d026c5a0a999d9ed7cb988b2e78db08cd28c1e4024b80c8888853938a3f

Ran the same migration fixtures again with the downloaded payloads and no
local ELF, using a temporary copy of the #12 1af9f42 boot harness without
the --elf argument. Both profiles again produced all three expected settings.
This supplements the required CI run. The original #12 job 150368070627
recorded emulator startup then TERM and KILL, with no device marker in
artifact 16579817783. The 90s outer process guard in 1af9f42 keeps the
8s emulator timeout, all display assertions and fatal error checks.

Adversarial check on 9433a95: replacing either early image with the genuine
rev3 counterpart passed digest checks. The follow-up requires revision fields
at bytes 15 through 18 in each image to match generated configuration.
Both real substitutions now fail, both intact packages round-trip and
python3 -B -m unittest discover -s installer passes including rehashed fixtures.

## Network boundary

Local ESP-Hosted C6 slave built from the probe dependency with idf.py
set-target esp32c6 and idf.py build. Ran ESP-EMU bridge:slave with user
networking and --save-state on a disposable flash copy. Paired production
network probe acquired DHCP and reconnected. DNS failed for example.com,
also unresolved by host getent. Saved the emulated C6 with the public test
SSID fixture. Paired that state with the full rev3 application via bridge:host
and the boot harness GT911 register fixture. Observed the following device log.

    I (629) flight: UI ready, home=EMPTY, SD=unavailable
    I (1859) H_SDIO_DRV: Received INIT event
    I (2779) H_API: esp_wifi_remote_connect
    I (4129) esp_netif_handlers: sta ip: 192.168.4.2, mask: 255.255.255.0, gw: 192.168.4.1

This exercises saved association and DHCP with an empty home. Full application
provider retrieval, source-to-display age, outage recovery, LAN controls,
physical Wi-Fi and sustained operation remain open.

The [9433a95 standalone network job](https://github.com/KtotheG/Flight/actions/runs/48896432473/job/150376026504)
logged DHCP, reconnect, DNS, SNTP and TLS with HTTP 200 for AWC (439 bytes),
IEM (657) and ADSB (3219). This exercised production network.c separately
from the application UI. It does not resolve the local DNS failure.

## Clean-build comparison

The first pair of early builds had identical production source, sdkconfig and
dependency lock but different application SHA-256 values, ff5696fe… and
4e3c9c18… . Their bootloaders differed too. The tables matched. Firmware
included compile timestamps. Identical ZIP bytes for given inputs did not
establish repeatable firmware.

To test the corrective setting, start in two fresh checkouts with ESP-IDF
v5.4.5 and CONFIG_APP_REPRODUCIBLE_BUILD=y in sdkconfig.defaults. Use the
same target revision in both directories. For rev3 append sdkconfig.rev3.
In each run idf.py build and python3 installer/package.py build firmware.zip.
Compare bootloader/bootloader.bin, partition_table/partition-table.bin and
airspace_personal.bin under each build directory and then the ZIPs with cmp.

Two separate clean early worktrees built concurrently on the same host with
the reproducible option. All three segments and the complete archives
matched. SHA-256 values follow. Cross-host and rev3 comparisons remain open.

- App d20b11a7b81e5da10df1498fecc532cb6542bc9069b8ffb0faf8a34fc153e708
- Bootloader b5eb73bc431d8b1dc95ed8988212e00e49efd21d7903a9f6509eb085f2c6ee47
- Table d55f770ce72c56f7766b761b56fd8783349e9620de179646fc9d1cdf8f5e7280
- ZIP 3df08fa54cd72fed27182ac7d0cba5720346cad47b728474e1b76d6a933261bc
