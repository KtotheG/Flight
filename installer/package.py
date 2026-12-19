"""Package the three validated P4 flash segments from ESP-IDF's build output."""
import argparse
import hashlib
import json
import struct
from functools import reduce
from operator import xor
from pathlib import Path
import zipfile
from tempfile import TemporaryDirectory


FILES = {
    0x2000: ("bootloader/bootloader.bin", "bootloader.bin"),
    0x8000: ("partition_table/partition-table.bin", "partition-table.bin"),
    0x10000: ("airspace_personal.bin", "airspace_personal.bin"),
}


# Fail closed on a board/layout change until the installer is reviewed.
PARTITIONS = (
    (1, 2, 0x9000, 0x6000, b"nvs"),
    (1, 1, 0xf000, 0x1000, b"phy_init"),
    (0, 0, 0x10000, 8 * 1024**2, b"factory"),
    (1, 0x81, 0x810000, 16 * 1024**2, b"mapcache"),
)
LIMITS = {0x2000: 0x8000 - 0x2000, 0x8000: PARTITIONS[0][2] - 0x8000,
          0x10000: PARTITIONS[2][3]}


def validate_table(data):
    records = b"".join(struct.pack("<HBBII16sI", 0x50aa, *row, 0) for row in PARTITIONS)
    # ESP-IDF stores an MD5 record followed by erased bytes.
    trailer = b"\xeb\xeb" + b"\xff" * 14 + hashlib.md5(records, usedforsecurity=False).digest()
    if data != (records + trailer).ljust(0xc00, b"\xff"):
        raise ValueError("Unexpected partition layout, digest or padding")


def validate_image(data, revisions, *, application):
    # Unsigned ESP-IDF P4 images with an appended SHA-256 digest.
    if (len(data) < 24 or data[0] != 0xe9 or not 1 <= data[1] <= 16
            or data[12:14] != b"\x12\x00" or data[23] != 1):
        raise ValueError("Invalid ESP32-P4 image header")
    # ESP image header bytes 2 and 3 encode DIO, 32 MB and 80 MHz.
    if data[2:4] != b"\x02\x5f":
        raise ValueError("Unexpected SPI mode, capacity or frequency")
    if struct.unpack_from("<HH", data, 15) != revisions:
        raise ValueError("Image revision range differs from configured ESP32-P4 profile")
    # ESP-IDF esp_app_desc_t and esp_bootloader_desc_t must fit the first segment.
    magic, extent = (b"\x32\x54\xcd\xab", 256) if application else (b"\x50\0\0\0", 80)
    pos, checksum = 24, 0xef
    for index in range(data[1]):
        if pos + 8 > len(data):
            raise ValueError("Truncated segment header")
        size = struct.unpack_from("<I", data, pos + 4)[0]
        pos += 8
        if size % 4 or pos + size > len(data):
            raise ValueError("Invalid segment size")
        if index == 0 and (size < extent or data[pos:pos + 4] != magic):
            raise ValueError("Missing descriptor in first image segment")
        if index == 0 and application:
            # project_name[32] follows 16 bytes of metadata and version[32].
            if data[pos + 48:pos + 80] != struct.pack("32s", b"airspace_personal"):
                raise ValueError("Unexpected ESP-IDF application project name")
        checksum = reduce(xor, memoryview(data)[pos:pos + size], checksum)
        pos += size
    end = (pos + 16) & ~15
    if (end + 32 != len(data) or any(data[pos:end - 1]) or data[end - 1] != checksum
            or hashlib.sha256(data[:end]).digest() != data[end:]):
        raise ValueError("Invalid image length, padding, checksum or digest")


def unique_fields(pairs):
    fields = dict(pairs)
    if len(fields) != len(pairs):
        raise ValueError("Duplicate flash manifest field")
    return fields


def package(build, output):
    flash = json.loads((build / "flasher_args.json").read_text(), object_pairs_hook=unique_fields)
    entries = {int(offset, 16): path for offset, path in flash["flash_files"].items()}
    if len(entries) != len(flash["flash_files"]):
        raise ValueError("Duplicate numeric flash offset")
    if entries != {offset: source for offset, (source, _) in FILES.items()}:
        raise ValueError(f"Unexpected flash layout: {entries}")
    if flash["extra_esptool_args"]["chip"] != "esp32p4":
        raise ValueError("Expected ESP32-P4 build")
    config = json.loads((build / "config/sdkconfig.json").read_text(), object_pairs_hook=unique_fields)
    expected = {"BOOTLOADER_OFFSET_IN_FLASH": 0x2000, "PARTITION_TABLE_OFFSET": 0x8000,
                "ESPTOOLPY_FLASHMODE": "dio", "ESPTOOLPY_FLASHFREQ": "80m",
                "PARTITION_TABLE_FILENAME": "partitions.csv", "ESPTOOLPY_FLASHSIZE": "32MB"}
    settings = flash.get("flash_settings", {})
    if (any(config.get(key) != value for key, value in expected.items())
            or settings.get("flash_size") != "32MB" or settings.get("flash_mode") != "dio"
            or settings.get("flash_freq") != "80m"):
        raise ValueError("Unexpected board flash configuration")
    revisions = (config.get("ESP32P4_REV_MIN_FULL"), config.get("ESP32P4_REV_MAX_FULL"))
    if (config.get("IDF_TARGET") != "esp32p4" or
            any(type(value) is not int for value in revisions) or
            revisions not in ((1, 199), (300, 399))):
        raise ValueError("Unsupported ESP32-P4 revision profile")
    payload = {}
    for offset, (src, dest) in FILES.items():
        with (build / src).open("rb") as stream:
            data = stream.read(LIMITS[offset] + 1)
        if len(data) > LIMITS[offset]:
            raise ValueError(f"{src} exceeds its flash region")
        payload[dest] = data
    validate_table(payload["partition-table.bin"])
    validate_image(payload["bootloader.bin"], revisions, application=False)
    validate_image(payload["airspace_personal.bin"], revisions, application=True)
    profile = "early" if revisions == (1, 199) else "rev3"
    # The CI matrix names downloads before the installer instructions are visible.
    release_names = {"airspace-personal-7b-early.zip": "early", "airspace-personal-7b-rev3.zip": "rev3"}
    if release_names.get(output.name.casefold(), profile) != profile:
        raise ValueError("Release filename conflicts with verified ESP32-P4 revision profile")
    instructions = (f"Package profile **{profile}**. Confirm the detected chip revision before flashing.\n\n"
                    .encode("ascii") + Path(__file__).with_name("README.md").read_bytes())
    hashes = "".join(
        f"{hashlib.sha256(data).hexdigest()}  {name}\n" for name, data in payload.items()
    )
    payload["README.md"] = instructions
    payload["SHA256SUMS"] = hashes.encode("ascii")
    # Fixed metadata and stored entries eliminate clock, platform and zlib variance.
    with TemporaryDirectory(dir=output.parent) as tmp:
        candidate = Path(tmp) / "candidate.zip"
        with zipfile.ZipFile(candidate, "w") as archive:
            for name, data in payload.items():
                entry = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
                entry.create_system = 3
                entry.external_attr = 0o100644 << 16
                archive.writestr(entry, data)
        with zipfile.ZipFile(candidate) as archive:
            if archive.testzip():
                raise ValueError("ZIP verification failed")
        candidate.replace(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    package(args.build, args.output)
