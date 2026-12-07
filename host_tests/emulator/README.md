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
