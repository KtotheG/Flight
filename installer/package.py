"""Package the three validated P4 flash segments from ESP-IDF's build output."""
import argparse
import hashlib
import json
from pathlib import Path
import zipfile
from tempfile import TemporaryDirectory


FILES = {
    0x2000: ("bootloader/bootloader.bin", "bootloader.bin"),
    0x8000: ("partition_table/partition-table.bin", "partition-table.bin"),
    0x10000: ("airspace_personal.bin", "airspace_personal.bin"),
}


# End of bootloader, start of NVS, and end of factory app in partitions.csv.
LIMITS = {0x2000: 0x8000 - 0x2000, 0x8000: 0x9000 - 0x8000, 0x10000: 8 * 1024**2}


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
    payload = {}
    for offset, (src, dest) in FILES.items():
        with (build / src).open("rb") as stream:
            data = stream.read(LIMITS[offset] + 1)
        if len(data) > LIMITS[offset]:
            raise ValueError(f"{src} exceeds its flash region")
        payload[dest] = data
    if any(not data or data[0] != 0xE9 for name, data in payload.items()
           if name != "partition-table.bin"):
        raise ValueError("Expected ESP app and bootloader image headers")
    if payload["partition-table.bin"][:2] != b"\xaa\x50":
        raise ValueError("Expected ESP partition table header")
    instructions = Path(__file__).with_name("README.md").read_bytes()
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
