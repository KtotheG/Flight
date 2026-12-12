# ESP-EMU smoke tests

Use the official [ESP-EMU v1.4.0](https://github.com/espressif/esp-emulator/releases/tag/v1.4.0)
executable and verify the archive's SHA-256 using the accompanying release checksum.
Build both firmware variants first. The script creates temporary merged images
for emulation. Flash separate segments to a physical board.

```sh
export ESP_EMU=/path/to/esp-emu
bash host_tests/emulator/boot.sh build/rev3 empty
bash host_tests/emulator/boot.sh build/rev3 saved
bash host_tests/emulator/boot.sh build/rev3 corrupt
```

The early silicon variant needs the Espressif `esp32p4_rev0_rom.elf` and
an eFuse fixture matching an early revision. Generate an eFuse fixture with
ESP-EMU's `tools/make-efuse.py --chip esp32p4 --chip-rev 0.1 -o early-efuse.bin`.
Set `FLIGHT_EMU_ROM` and `FLIGHT_EMU_EFUSE` to the absolute paths before
running the same command against `build/early`.

The emulator uses its real P4 boot chain and ESP-IDF NVS, MIPI DSI panel
initialization and GT911 driver. The GT911's I2C register-file fixture
supplies an idle controller ID. It does not model real touch timing or gestures.
No SD card is attached for this test. The ESP-Hosted companion is absent
unless running a separate bridge test. Real pointer events are covered by the
SDL runner. UART output is saved via `FLIGHT_EMU_LOG`.

## Repeated virtual boots

Pass a boot count as the third argument to rerun the same generated flash
image. If using `FLIGHT_EMU_SD`, use a disposable copy of the FAT32 fixture.
Each boot must independently initialize the display, recognize the GT911
fixture and report the expected home and SD states.

```sh
FLIGHT_EMU_LOG=flight-rev3-restarts.log bash host_tests/emulator/boot.sh build/rev3 saved 3
```

This checks that the candidate can repeatedly start with the same saved
record. The runner seeds a fixture before the first boot. It does not drive
the settings UI to write that record or interrupt a flash write in progress.

## Target phone server over TCP loopback

The standalone test app compiles the production phone server against the
ESP-IDF HTTP server, HTTP client and lwIP. A test-only station descriptor
provides the IP identity expected by the server. Requests travel over the
emulated target's loopback interface and verify status codes and the
resulting command queue. This runs independently of the hosted radio and
does not establish Wi-Fi association or DHCP coverage.

With ESP-IDF 5.4.5 activated and the early-revision emulator ROM and eFuse
variables set as above:

```sh
idf.py -C host_tests/emulator/phone -B /tmp/flight-phone-target \
  -DIDF_TARGET=esp32p4 -DSDKCONFIG=/tmp/flight-phone-target-sdkconfig build
FLIGHT_EMU_LOG=/tmp/flight-phone-loopback.log \
  bash host_tests/emulator/phone/run.sh /tmp/flight-phone-target
```

The test app is separate from both installable firmware variants.

## Production network module over ESP-Hosted

The production network emulator project links `main/network.c` directly with
ESP-IDF 5.4.5 and the same ESP-Hosted 1.4.7 / Wi-Fi Remote 0.14 dependency
families as the 7B firmware. It starts the P4/C6 bridge, explicitly supplies
the emulator's synthetic `myssid` network, then requires the production event
handler to report DHCP, recover after a station disconnect, resolve DNS, sync
time and retrieve AviationWeather.gov, Iowa Environmental Mesonet and adsb.lol
responses through `flight_https_text` with certificate validation enabled.

The `production-network-emulator.yml` workflow builds the P4 probe and the
managed C6 bridge, runs the paired ESP-EMU instances, and uploads UART logs and
dependency lock evidence even on failure. A pass establishes that the
production network module traverses the emulated stack. It does not verify the
7B touchscreen provisioning callback, real router interoperability, provider
API schemas, or physical radio performance; live host provider checks and
physical Wi-Fi acceptance remain separate.

## Display preferences from NVS

The same boot runner can seed `legacy-ui` (50 NM, photo mode and theme 1
without a ring-color key), `saved-ui` (the same settings with amber rings),
or `invalid-ui` (an unsupported radius and ring color). It checks the
resolved display settings from the production firmware on every boot.
The invalid values should fall back to 25 NM and white while the valid
photo and theme values still load.
